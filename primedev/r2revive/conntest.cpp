#include "r2revive/conntest.h"

#include "client/r2client.h"
#include "config/profile.h"
#include "dedicated/dedicated.h"
#include "engine/hoststate.h"
#include "masterserver/masterserver.h"
#include "squirrel/squirrel.h"
#include "tier1/cmd.h"
#include "tier1/convar.h"
#include "r2r_client_version.h" // generated from r2revive/client-version.txt (primedev/Northstar.cmake)

#include <rapidjson/document.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// R2Revive Connection test (alpha). Playtests showed players' movement reaching the server in bunches (a player's moves
// arrived about 10 times a second, 15 at a time, so others saw them freeze and jump). The test answers where the
// bunching starts, for any player, with one button:
//
//   client  the game packets engine.dll hands to Windows (its sendto and recvfrom imports, swapped below), per second:
//           how many went to the server and came back, the longest pause between them, and the client's frames
//   server  when the player's moves (user commands) arrive, per second: the server frames that brought new moves, the
//           longest pause between them, moves run, the most run in one frame, moves that never arrived
//
// The scripts (R2Revive.Client revive_conntest.gnut, R2Revive.Server r2revive_conntest.nut) run it for 60 seconds, put
// both sides on screen, and the client uploads the result to Revive's gateway (/revive/connection_test), which stores it
// through Revive's api. Off unless the server has rv_conntest 1, which the api asks for on queue matches while its
// setting diagnostics.connection_test is on. Meant to be switched off at beta.
//
// Network recording (rv_netrec, a console command in both modes, also on EA's servers): the client's side alone, kept
// packet by packet, for comparing how the game sends and receives on EA's servers and on Revive's. Nothing runs unless
// the command is typed, and nothing is sent anywhere: the result is a text file in <profile>/logs.
//   rv_netrec [seconds]   records for 60 seconds (5 to 300), then writes logs/netrec-<start>.txt and prints a summary
//   rv_netrec stop        ends a running recording now and writes it
// The file has a header (map, frame and network settings), one row per second, then every packet to and from the game
// server (time, size) and every frame.

// masterserver/masterserver.cpp
void SetCommonHttpClientOptions(CURL* curl);
size_t CurlWriteToStringBufferCallback(char* contents, size_t size, size_t nmemb, void* userp);

namespace
{
	using Clock = std::chrono::steady_clock;

	constexpr double STALL_SECONDS = 0.050; // three 60 Hz ticks: players notice
	constexpr double MAX_TEST_SECONDS = 180.0; // a test nobody stopped ends by itself
	constexpr size_t MAX_RESULT_BYTES = 48 * 1024; // the gateway takes 48 KiB of result

	// Engine.dll's imports from wsock32 (by ordinal) for the current Titanfall 2 build: sendto (20) and recvfrom (17).
	// Checked before they are swapped; another build leaves them alone and the test runs without the client's side.
	constexpr uintptr_t ENGINE_IAT_SENDTO = 0x5BEAD8;
	constexpr uintptr_t ENGINE_IAT_RECVFROM = 0x5BEAD0;
	constexpr WORD WSOCK_ORDINAL_SENDTO = 20;
	constexpr WORD WSOCK_ORDINAL_RECVFROM = 17;

	// One stream of moments (packets sent, packets received, frames), measured a window at a time.
	struct Moments
	{
		bool have = false;
		Clock::time_point last;
		int count = 0;
		double gapMax = 0.0;
		int stalls = 0;

		void Add(Clock::time_point now)
		{
			count++;
			if (have)
			{
				const double gap = std::chrono::duration<double>(now - last).count();
				gapMax = std::max(gapMax, gap);
				if (gap > STALL_SECONDS)
					stalls++;
			}
			have = true;
			last = now;
		}

		// The longest pause this window, counting a pause still open at its end.
		int GapMs(Clock::time_point now) const
		{
			const double open = have ? std::chrono::duration<double>(now - last).count() : 0.0;
			return static_cast<int>(std::max(gapMax, open) * 1000.0 + 0.5);
		}

		void NextWindow()
		{
			count = stalls = 0;
			gapMax = 0.0;
		}
	};

	int WindowMs(Clock::time_point start, Clock::time_point now)
	{
		return static_cast<int>(std::chrono::duration<double>(now - start).count() * 1000.0 + 0.5);
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Client: the game's own packets.

	struct Peer
	{
		std::array<uint8_t, 16> ip {}; // IPv6; IPv4 addresses as ::ffff:a.b.c.d
		uint16_t port = 0; // network order
		Moments sent;
		Moments received;
	};

	struct ClientState
	{
		std::mutex mutex;
		std::atomic<bool> active = false;
		Clock::time_point started;
		Clock::time_point windowStart;
		std::array<Peer, 8> peers;
		int peerCount = 0;
		int server = -1; // the peer that gets the most packets: the game server
		Moments frames;
	};

	ClientState& Client()
	{
		static ClientState* state = new ClientState; // never freed: the network may run during process exit
		return *state;
	}

	bool g_clientHooked = false;

	using SendToFn = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);
	using RecvFromFn = int(WSAAPI*)(SOCKET, char*, int, int, sockaddr*, int*);
	SendToFn o_sendto = nullptr;
	RecvFromFn o_recvfrom = nullptr;

	// The engine's sockets are IPv6, also for IPv4 servers (::ffff:a.b.c.d). Plain IPv4 addresses are taken too.
	bool ReadAddress(const sockaddr* address, int length, std::array<uint8_t, 16>& ip, uint16_t& port)
	{
		if (!address || length < static_cast<int>(sizeof(sockaddr_in)))
			return false;
		if (address->sa_family == AF_INET6 && length >= static_cast<int>(sizeof(sockaddr_in6)))
		{
			const sockaddr_in6* in6 = reinterpret_cast<const sockaddr_in6*>(address);
			memcpy(ip.data(), &in6->sin6_addr, ip.size());
			port = in6->sin6_port;
			return true;
		}
		if (address->sa_family == AF_INET)
		{
			const sockaddr_in* in = reinterpret_cast<const sockaddr_in*>(address);
			ip = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
			memcpy(ip.data() + 12, &in->sin_addr, 4);
			port = in->sin_port;
			return true;
		}
		return false;
	}

	// Caller holds the mutex.
	Peer* FindPeer(ClientState& c, const sockaddr* address, int length, bool add)
	{
		std::array<uint8_t, 16> ip;
		uint16_t port;
		if (!ReadAddress(address, length, ip, port))
			return nullptr;
		for (int i = 0; i < c.peerCount; i++)
			if (c.peers[i].ip == ip && c.peers[i].port == port)
				return &c.peers[i];
		if (!add || c.peerCount >= static_cast<int>(c.peers.size()))
			return nullptr;
		Peer& p = c.peers[c.peerCount++];
		p = Peer {};
		p.ip = ip;
		p.port = port;
		return &p;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Client: the network recording (rv_netrec).

	constexpr double REC_DEFAULT_SECONDS = 60.0;
	constexpr double REC_MIN_SECONDS = 5.0;
	constexpr double REC_MAX_SECONDS = 300.0;
	constexpr size_t REC_MAX_EVENTS = 1000000; // 8 MB; 300 seconds at 1000 frames a second fit

	enum RecKind : uint8_t
	{
		REC_SENT = 0,
		REC_RECEIVED = 1,
		REC_FRAME = 2,
	};

	struct RecEvent
	{
		uint32_t us; // since the recording began
		uint16_t bytes;
		uint8_t kind;
		uint8_t peer;
	};

	struct RecPeer
	{
		std::array<uint8_t, 16> ip {};
		uint16_t port = 0;
		int sent = 0;
		int received = 0;
	};

	struct Recording
	{
		Clock::time_point started;
		double seconds = REC_DEFAULT_SECONDS;
		std::vector<RecEvent> events;
		std::array<RecPeer, 8> peers;
		int peerCount = 0;
		std::string header;
		std::string stamp;
		fs::path dir;
	};

	struct RecorderState
	{
		std::mutex mutex;
		std::atomic<bool> active = false;
		Recording rec;
	};

	RecorderState& Recorder()
	{
		static RecorderState* state = new RecorderState; // never freed, like the client state
		return *state;
	}

	uint32_t RecUs(Clock::time_point start, Clock::time_point now)
	{
		return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - start).count());
	}

	void RecordPacket(RecKind kind, const sockaddr* address, int length, int bytes)
	{
		RecorderState& r = Recorder();
		const Clock::time_point now = Clock::now();
		std::array<uint8_t, 16> ip;
		uint16_t port;
		if (!ReadAddress(address, length, ip, port))
			return;

		std::lock_guard<std::mutex> lock(r.mutex);
		Recording& rec = r.rec;
		if (!r.active || rec.events.size() >= REC_MAX_EVENTS)
			return;
		int peer = -1;
		for (int i = 0; i < rec.peerCount; i++)
			if (rec.peers[i].ip == ip && rec.peers[i].port == port)
				peer = i;
		if (peer < 0)
		{
			// Only addresses the game itself sent to are kept.
			if (kind != REC_SENT || rec.peerCount >= static_cast<int>(rec.peers.size()))
				return;
			peer = rec.peerCount++;
			rec.peers[peer] = RecPeer {};
			rec.peers[peer].ip = ip;
			rec.peers[peer].port = port;
		}
		(kind == REC_SENT ? rec.peers[peer].sent : rec.peers[peer].received)++;
		RecEvent event;
		event.us = RecUs(rec.started, now);
		event.bytes = static_cast<uint16_t>(std::clamp(bytes, 0, 65535));
		event.kind = kind;
		event.peer = static_cast<uint8_t>(peer);
		rec.events.push_back(event);
	}

	// One stream of a recording (packets sent, packets received, frames), a second at a time.
	struct RecStream
	{
		bool have = false;
		uint32_t last = 0;
		int count = 0;
		int bytes = 0;
		uint32_t gapMax = 0;
		int stalls = 0;
		std::vector<uint32_t> gaps; // every gap of the recording, microseconds

		void Add(uint32_t us, int size)
		{
			count++;
			bytes += size;
			if (have)
			{
				const uint32_t gap = us - last;
				gaps.push_back(gap);
				gapMax = std::max(gapMax, gap);
				if (gap > static_cast<uint32_t>(STALL_SECONDS * 1000000.0))
					stalls++;
			}
			have = true;
			last = us;
		}

		void NextSecond()
		{
			count = bytes = stalls = 0;
			gapMax = 0;
		}

		// The gap that `percent` of all gaps stay under, in milliseconds.
		double GapMs(size_t percent)
		{
			if (gaps.empty())
				return 0.0;
			std::sort(gaps.begin(), gaps.end());
			return gaps[std::min(gaps.size() - 1, gaps.size() * percent / 100)] / 1000.0;
		}
	};

	int Median(std::vector<int> values)
	{
		if (values.empty())
			return 0;
		std::sort(values.begin(), values.end());
		return values[values.size() / 2];
	}

	int RoundMs(uint32_t us)
	{
		return static_cast<int>((us + 500) / 1000);
	}

	// Runs on its own thread: the recording is no longer shared.
	void WriteRecording(Recording rec)
	{
		// The game server gets far more packets than anything else the game talks to.
		int server = -1;
		for (int i = 0; i < rec.peerCount; i++)
			if (server < 0 || rec.peers[i].sent > rec.peers[server].sent)
				server = i;

		std::string out = rec.header;
		out += fmt::format("# addresses the game sent to: {}; packets sent/received each:", rec.peerCount);
		for (int i = 0; i < rec.peerCount; i++)
			out +=
				fmt::format(" {}/{}{}", rec.peers[i].sent, rec.peers[i].received, i == server ? " (game server, the only one below)" : "");
		out += "\n# gaps are the longest pause inside that second, stalls the pauses over 50 ms\n";
		out += "# second sent sent_gap_ms sent_stalls sent_bytes received received_gap_ms received_stalls received_bytes frames "
			   "frame_gap_ms\n";

		RecStream sent, received, frames;
		std::vector<int> sentPerS, sentGap, receivedPerS, receivedGap, framesPerS;
		uint32_t second = 0;
		uint32_t lastUs = 0;
		const auto closeSecond = [&]()
		{
			out += fmt::format(
				"S {} {} {} {} {} {} {} {} {} {} {}\n",
				second + 1,
				sent.count,
				RoundMs(sent.gapMax),
				sent.stalls,
				sent.bytes,
				received.count,
				RoundMs(received.gapMax),
				received.stalls,
				received.bytes,
				frames.count,
				RoundMs(frames.gapMax));
			sentPerS.push_back(sent.count);
			sentGap.push_back(RoundMs(sent.gapMax));
			receivedPerS.push_back(received.count);
			receivedGap.push_back(RoundMs(received.gapMax));
			framesPerS.push_back(frames.count);
			sent.NextSecond();
			received.NextSecond();
			frames.NextSecond();
			second++;
		};
		for (const RecEvent& e : rec.events)
		{
			if (e.kind != REC_FRAME && e.peer != server)
				continue;
			while (e.us >= (second + 1) * 1000000u)
				closeSecond();
			(e.kind == REC_SENT ? sent : e.kind == REC_RECEIVED ? received : frames).Add(e.us, e.bytes);
			lastUs = e.us;
		}
		// A last part second counts when it is most of a second.
		if (lastUs >= second * 1000000u + 900000u)
			closeSecond();

		out += "# every packet to (s) and from (r) the game server and every frame (f): kind, milliseconds since the start, bytes\n";
		for (const RecEvent& e : rec.events)
		{
			if (e.kind == REC_FRAME)
				out += fmt::format("f {:.3f}\n", e.us / 1000.0);
			else if (e.peer == server)
				out += fmt::format("{} {:.3f} {}\n", e.kind == REC_SENT ? 's' : 'r', e.us / 1000.0, e.bytes);
		}

		const fs::path path = rec.dir / fmt::format("netrec-{}.txt", rec.stamp);
		std::error_code error;
		fs::create_directories(rec.dir, error);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << out;
		file.close();
		if (!file)
		{
			spdlog::error("[R2Revive] network recording: could not write {}", path.string());
			return;
		}

		spdlog::info("[R2Revive] network recording done: {} seconds, written to {}", second, path.string());
		if (server < 0)
		{
			spdlog::info("[R2Revive]   the game sent no packets: record while in a match");
			return;
		}
		spdlog::info(
			"[R2Revive]   sent {} packets a second, pause between them usually {:.0f} ms, 95% under {:.0f} ms, longest in a typical "
			"second {} ms",
			Median(sentPerS),
			sent.GapMs(50),
			sent.GapMs(95),
			Median(sentGap));
		spdlog::info(
			"[R2Revive]   received {} a second, pause usually {:.0f} ms, 95% under {:.0f} ms, longest in a typical second {} ms; {} "
			"frames a second",
			Median(receivedPerS),
			received.GapMs(50),
			received.GapMs(95),
			Median(receivedGap),
			Median(framesPerS));
	}

	// Caller holds the mutex. Ends the recording and writes it on another thread.
	void FinishRecording(RecorderState& r)
	{
		r.active = false;
		Recording rec = std::move(r.rec);
		r.rec = Recording {};
		std::thread(WriteRecording, std::move(rec)).detach();
	}

	// Once per client frame.
	void RecordFrame()
	{
		RecorderState& r = Recorder();
		const Clock::time_point now = Clock::now();
		std::lock_guard<std::mutex> lock(r.mutex);
		if (!r.active)
			return;
		Recording& rec = r.rec;
		if (rec.events.size() < REC_MAX_EVENTS)
		{
			RecEvent event;
			event.us = RecUs(rec.started, now);
			event.bytes = 0;
			event.kind = REC_FRAME;
			event.peer = 0;
			rec.events.push_back(event);
		}
		if (std::chrono::duration<double>(now - rec.started).count() >= rec.seconds)
			FinishRecording(r);
	}

	std::string ConVarText(const char* name)
	{
		ConVar* var = g_pCVar->FindVar(name);
		return var ? var->GetString() : "?";
	}

	void ConCommand_rv_netrec(const CCommand& args)
	{
		RecorderState& r = Recorder();
		if (args.ArgC() >= 2 && !_stricmp(args.Arg(1), "stop"))
		{
			std::lock_guard<std::mutex> lock(r.mutex);
			if (r.active)
				FinishRecording(r);
			else
				spdlog::info("[R2Revive] network recording: none is running");
			return;
		}
		if (!g_clientHooked)
		{
			spdlog::warn("[R2Revive] network recording: the game's packets cannot be timed in this build");
			return;
		}

		double seconds = REC_DEFAULT_SECONDS;
		if (args.ArgC() >= 2)
		{
			seconds = atof(args.Arg(1));
			if (seconds < REC_MIN_SECONDS || seconds > REC_MAX_SECONDS)
			{
				spdlog::info("[R2Revive] network recording: usage: rv_netrec [seconds, 5 to 300] | rv_netrec stop");
				return;
			}
		}

		const std::time_t wall = std::time(nullptr);
		std::tm utc;
		gmtime_s(&utc, &wall);
		char stamp[32];
		std::strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%SZ", &utc);

		std::lock_guard<std::mutex> lock(r.mutex);
		if (r.active)
		{
			spdlog::info("[R2Revive] network recording: one is already running (rv_netrec stop ends it)");
			return;
		}
		Recording& rec = r.rec;
		rec = Recording {};
		rec.seconds = seconds;
		rec.stamp = stamp;
		rec.dir = fs::path(GetNorthstarPrefix()) / "logs";
		rec.events.reserve(100000);
		rec.header = fmt::format(
			"# R2Revive network recording v1\n# start {} profile {} client {} map {} seconds {:.0f}\n"
			"# fps_max {} cl_updaterate_mp {} cl_cmdrate {} rate {} net_compresspackets {}\n",
			stamp,
			fs::path(GetNorthstarPrefix()).filename().string(),
			R2R_CLIENT_VERSION,
			g_pHostState && g_pHostState->m_levelName[0] ? g_pHostState->m_levelName : "?",
			seconds,
			ConVarText("fps_max"),
			ConVarText("cl_updaterate_mp"),
			ConVarText("cl_cmdrate"),
			ConVarText("rate"),
			ConVarText("net_compresspackets"));
		rec.started = Clock::now();
		r.active = true;
		spdlog::info("[R2Revive] network recording started: {:.0f} seconds, a summary is printed here when it is done", seconds);
	}

	int WSAAPI h_sendto(SOCKET s, const char* buf, int len, int flags, const sockaddr* to, int tolen)
	{
		const int result = o_sendto(s, buf, len, flags, to, tolen);
		if (result >= 0 && Recorder().active.load(std::memory_order_relaxed))
			RecordPacket(REC_SENT, to, tolen, result);
		ClientState& c = Client();
		if (result >= 0 && c.active.load(std::memory_order_relaxed))
		{
			const Clock::time_point now = Clock::now();
			std::lock_guard<std::mutex> lock(c.mutex);
			if (Peer* p = FindPeer(c, to, tolen, true))
				p->sent.Add(now);
		}
		return result;
	}

	int WSAAPI h_recvfrom(SOCKET s, char* buf, int len, int flags, sockaddr* from, int* fromlen)
	{
		const int result = o_recvfrom(s, buf, len, flags, from, fromlen);
		if (result > 0 && Recorder().active.load(std::memory_order_relaxed))
			RecordPacket(REC_RECEIVED, from, fromlen ? *fromlen : 0, result);
		ClientState& c = Client();
		if (result > 0 && c.active.load(std::memory_order_relaxed))
		{
			const Clock::time_point now = Clock::now();
			std::lock_guard<std::mutex> lock(c.mutex);
			if (Peer* p = FindPeer(c, from, fromlen ? *fromlen : 0, false))
				p->received.Add(now);
		}
		return result;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Server: each tested player's moves.

	struct ServerTest
	{
		bool active = false;
		std::string uid;
		Clock::time_point started;
		Clock::time_point windowStart;
		uint64_t windowFrame = 0; // the server frame number when the window began
		bool haveCommand = false;
		uint32_t lastCommand = 0;
		bool haveFrame = false;
		uint64_t lastFrame = 0;
		int frameCmds = 0;
		Moments arrivals; // server frames that brought new moves
		int cmds = 0;
		int burstMax = 0;
		int lost = 0;
	};

	struct ServerState
	{
		std::mutex mutex;
		std::atomic<int> running = 0;
		std::atomic<uint64_t> frameNumber = 0;
		std::array<ServerTest, 8> tests; // at once; more players wait
	};

	ServerState& Server()
	{
		static ServerState* state = new ServerState;
		return *state;
	}

	// Caller holds the mutex.
	ServerTest* FindTest(ServerState& s, const std::string& uid)
	{
		for (ServerTest& t : s.tests)
			if (t.active && t.uid == uid)
				return &t;
		return nullptr;
	}

	// Caller holds the mutex.
	void EndTest(ServerState& s, ServerTest& t)
	{
		if (t.active)
			s.running--;
		t = ServerTest {};
	}

	// Caller holds the mutex. Tests nobody stopped (the script errored, the player left) end by themselves.
	void ExpireTests(ServerState& s, Clock::time_point now)
	{
		for (ServerTest& t : s.tests)
			if (t.active && std::chrono::duration<double>(now - t.started).count() > MAX_TEST_SECONDS)
				EndTest(s, t);
	}

	bool ValidUid(const std::string& uid)
	{
		if (uid.empty() || uid.size() > 20)
			return false;
		for (char ch : uid)
			if (ch < '0' || ch > '9')
				return false;
		return true;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// Upload.

	enum UploadState : int
	{
		UPLOAD_IDLE = 0,
		UPLOAD_SENDING = 1,
		UPLOAD_DONE = 2,
		UPLOAD_FAILED = 3,
		UPLOAD_OFF = 4, // Revive's api has the test switched off
		UPLOAD_TOO_MANY = 5, // one upload per 20 seconds
		UPLOAD_NOT_SIGNED_IN = 6,
	};
	std::atomic<int> g_uploadState = UPLOAD_IDLE;

	bool TokenSafe(const char* token)
	{
		if (!token || !*token)
			return false;
		for (const char* ch = token; *ch; ch++)
			if (!isalnum(static_cast<unsigned char>(*ch)) && *ch != '-' && *ch != '_')
				return false;
		return true;
	}

	void Upload(std::string body)
	{
		CURL* curl = curl_easy_init();
		if (!curl)
		{
			g_uploadState = UPLOAD_FAILED;
			return;
		}
		SetCommonHttpClientOptions(curl);

		std::string reply;
		curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
		const std::string url = fmt::format("{}/revive/connection_test", Cvar_ns_masterserver_hostname->GetString());
		curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, CurlWriteToStringBufferCallback);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply);

		const CURLcode result = curl_easy_perform(curl);
		long status = 0;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
		curl_slist_free_all(headers);
		curl_easy_cleanup(curl);

		if (result != CURLE_OK)
		{
			spdlog::warn("[R2Revive] connection test upload failed: {}", curl_easy_strerror(result));
			g_uploadState = UPLOAD_FAILED;
			return;
		}

		std::string reason;
		rapidjson::Document doc;
		doc.Parse(reply.c_str());
		if (!doc.HasParseError() && doc.IsObject() && doc.HasMember("reason") && doc["reason"].IsString())
			reason = doc["reason"].GetString();

		if (status == 200)
		{
			spdlog::info("[R2Revive] connection test uploaded");
			g_uploadState = UPLOAD_DONE;
		}
		else if (reason == "off")
			g_uploadState = UPLOAD_OFF;
		else if (reason == "too_many")
			g_uploadState = UPLOAD_TOO_MANY;
		else
		{
			spdlog::warn("[R2Revive] connection test upload refused: HTTP {} {}", status, reason);
			g_uploadState = UPLOAD_FAILED;
		}
	}
} // namespace

void R2R_ConnTestFrame()
{
	if (IsDedicatedServer())
	{
		Server().frameNumber.fetch_add(1, std::memory_order_relaxed);
		return;
	}

	ClientState& c = Client();
	if (c.active.load(std::memory_order_relaxed))
	{
		const Clock::time_point now = Clock::now();
		std::lock_guard<std::mutex> lock(c.mutex);
		c.frames.Add(now);
	}
	if (Recorder().active.load(std::memory_order_relaxed))
		RecordFrame();
}

void R2R_ConnTestUserCmd(const char* uid, uint32_t commandNumber)
{
	ServerState& s = Server();
	if (s.running.load(std::memory_order_relaxed) <= 0 || !uid)
		return;

	const Clock::time_point now = Clock::now();
	const uint64_t frame = s.frameNumber.load(std::memory_order_relaxed);
	std::lock_guard<std::mutex> lock(s.mutex);
	ServerTest* t = FindTest(s, std::string(uid, strnlen(uid, 32)));
	if (!t)
		return;

	// Command numbers start over after a reconnect: start counting again.
	if (t->haveCommand && commandNumber + 1000 < t->lastCommand)
		t->haveCommand = false;
	if (t->haveCommand)
	{
		if (commandNumber <= t->lastCommand)
			return; // a copy of a move already run
		if (commandNumber > t->lastCommand + 1)
			t->lost += static_cast<int>(commandNumber - t->lastCommand - 1);
	}
	t->haveCommand = true;
	t->lastCommand = commandNumber;

	// Moves that arrive in one packet, or in packets that came in together, run in the same server frame.
	if (!t->haveFrame || t->lastFrame != frame)
	{
		t->haveFrame = true;
		t->lastFrame = frame;
		t->frameCmds = 0;
		t->arrivals.Add(now);
	}
	t->frameCmds++;
	t->burstMax = std::max(t->burstMax, t->frameCmds);
	t->cmds++;
}

// ---------------------------------------------------------------------------------------------------------------------
// Client functions (R2Revive.Client revive_conntest.gnut)

// bool function R2R_ConnTestClientStart()
ADD_SQFUNC(
	"bool",
	R2R_ConnTestClientStart,
	"",
	"Starts timing the game's packets for the Connection test. Returns false when they cannot be timed in this build (the test "
	"then has the server's side only)",
	ScriptContext::CLIENT)
{
	ClientState& c = Client();
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		c.peers = {};
		c.peerCount = 0;
		c.server = -1;
		c.frames = Moments {};
		c.started = c.windowStart = Clock::now();
	}
	c.active = g_clientHooked;
	g_pSquirrel[context]->pushbool(sqvm, g_clientHooked);
	return SQRESULT_NOTNULL;
}

// string function R2R_ConnTestClientTake()
ADD_SQFUNC(
	"string",
	R2R_ConnTestClientTake,
	"",
	"The client's side since the last call, as numbers: window_ms sent sent_gap_ms sent_stalls received received_gap_ms "
	"received_stalls frames frame_gap_ms",
	ScriptContext::CLIENT)
{
	ClientState& c = Client();
	const Clock::time_point now = Clock::now();
	std::string line;
	{
		std::lock_guard<std::mutex> lock(c.mutex);
		if (c.server < 0)
		{
			// The game server gets far more packets than anything else the game talks to.
			int best = -1;
			for (int i = 0; i < c.peerCount; i++)
				if (c.peers[i].sent.count >= 5 && (best < 0 || c.peers[i].sent.count > c.peers[best].sent.count))
					best = i;
			c.server = best;
		}
		static const Peer none;
		const Peer& p = c.server >= 0 ? c.peers[c.server] : none;
		line = fmt::format(
			"{} {} {} {} {} {} {} {} {}",
			WindowMs(c.windowStart, now),
			p.sent.count,
			p.sent.GapMs(now),
			p.sent.stalls,
			p.received.count,
			p.received.GapMs(now),
			p.received.stalls,
			c.frames.count,
			c.frames.GapMs(now));
		for (int i = 0; i < c.peerCount; i++)
		{
			c.peers[i].sent.NextWindow();
			c.peers[i].received.NextWindow();
		}
		c.frames.NextWindow();
		c.windowStart = now;
	}
	g_pSquirrel[context]->pushstring(sqvm, line.c_str(), -1);
	return SQRESULT_NOTNULL;
}

// void function R2R_ConnTestClientStop()
ADD_SQFUNC("void", R2R_ConnTestClientStop, "", "Stops timing the game's packets", ScriptContext::CLIENT)
{
	Client().active = false;
	return SQRESULT_NULL;
}

// void function R2R_ConnTestUpload( string resultJson )
ADD_SQFUNC(
	"void",
	R2R_ConnTestUpload,
	"string resultJson",
	"Sends a Connection test result (a JSON object) to Revive's gateway with the player's login; R2R_ConnTestUploadState says how it went",
	ScriptContext::CLIENT)
{
	const std::string result = g_pSquirrel[context]->getstring(sqvm, 1);
	if (g_uploadState == UPLOAD_SENDING)
		return SQRESULT_NULL;

	if (result.size() < 2 || result.size() > MAX_RESULT_BYTES || result.front() != '{' || result.back() != '}')
	{
		spdlog::warn("[R2Revive] connection test result not sent: not a JSON object of at most {} bytes", MAX_RESULT_BYTES);
		g_uploadState = UPLOAD_FAILED;
		return SQRESULT_NULL;
	}

	const std::string uid = g_pLocalPlayerUserID ? std::string(g_pLocalPlayerUserID, strnlen(g_pLocalPlayerUserID, 32)) : "";
	const char* token = g_pMasterServerManager ? g_pMasterServerManager->m_sOwnClientAuthToken : nullptr;
	if (!ValidUid(uid) || !TokenSafe(token))
	{
		g_uploadState = UPLOAD_NOT_SIGNED_IN;
		return SQRESULT_NULL;
	}

	// The token is a secret like the EA one: it goes in the body, never in the URL or a log.
	std::string body = fmt::format("{{\"uid\":\"{}\",\"playerToken\":\"{}\",\"result\":{}}}", uid, token, result);
	g_uploadState = UPLOAD_SENDING;
	std::thread(Upload, std::move(body)).detach();
	return SQRESULT_NULL;
}

// int function R2R_ConnTestUploadState()
ADD_SQFUNC(
	"int",
	R2R_ConnTestUploadState,
	"",
	"0 nothing sent, 1 sending, 2 uploaded, 3 failed, 4 switched off, 5 too many uploads, 6 not signed in",
	ScriptContext::CLIENT)
{
	g_pSquirrel[context]->pushinteger(sqvm, g_uploadState.load());
	return SQRESULT_NOTNULL;
}

// ---------------------------------------------------------------------------------------------------------------------
// Server functions (R2Revive.Server r2revive_conntest.nut)

// bool function R2R_ConnTestServerStart( string uid )
ADD_SQFUNC(
	"bool",
	R2R_ConnTestServerStart,
	"string uid",
	"Starts timing a player's moves for the Connection test (dedicated server). False when 8 tests already run",
	ScriptContext::SERVER)
{
	const std::string uid = g_pSquirrel[context]->getstring(sqvm, 1);
	bool started = false;
	if (IsDedicatedServer() && ValidUid(uid))
	{
		ServerState& s = Server();
		const Clock::time_point now = Clock::now();
		std::lock_guard<std::mutex> lock(s.mutex);
		ExpireTests(s, now);
		ServerTest* t = FindTest(s, uid);
		if (!t)
			for (ServerTest& slot : s.tests)
				if (!slot.active)
				{
					t = &slot;
					s.running++;
					break;
				}
		if (t)
		{
			*t = ServerTest {};
			t->active = true;
			t->uid = uid;
			t->started = t->windowStart = now;
			t->windowFrame = s.frameNumber.load();
			started = true;
		}
	}
	g_pSquirrel[context]->pushbool(sqvm, started);
	return SQRESULT_NOTNULL;
}

// string function R2R_ConnTestServerTake( string uid )
ADD_SQFUNC(
	"string",
	R2R_ConnTestServerTake,
	"string uid",
	"The player's moves since the last call, as numbers: window_ms arrivals arrival_gap_ms arrival_stalls moves burst_max lost "
	"server_frames. \"\" when no test runs for them",
	ScriptContext::SERVER)
{
	const std::string uid = g_pSquirrel[context]->getstring(sqvm, 1);
	std::string line;
	ServerState& s = Server();
	const Clock::time_point now = Clock::now();
	{
		std::lock_guard<std::mutex> lock(s.mutex);
		ExpireTests(s, now);
		if (ServerTest* t = FindTest(s, uid))
		{
			const uint64_t frame = s.frameNumber.load();
			line = fmt::format(
				"{} {} {} {} {} {} {} {}",
				WindowMs(t->windowStart, now),
				t->arrivals.count,
				t->arrivals.GapMs(now),
				t->arrivals.stalls,
				t->cmds,
				t->burstMax,
				t->lost,
				frame - t->windowFrame);
			t->arrivals.NextWindow();
			t->cmds = t->burstMax = t->lost = 0;
			t->windowStart = now;
			t->windowFrame = frame;
		}
	}
	g_pSquirrel[context]->pushstring(sqvm, line.c_str(), -1);
	return SQRESULT_NOTNULL;
}

// void function R2R_ConnTestServerStop( string uid )
ADD_SQFUNC("void", R2R_ConnTestServerStop, "string uid", "Stops timing the player's moves", ScriptContext::SERVER)
{
	const std::string uid = g_pSquirrel[context]->getstring(sqvm, 1);
	ServerState& s = Server();
	std::lock_guard<std::mutex> lock(s.mutex);
	if (ServerTest* t = FindTest(s, uid))
		EndTest(s, *t);
	return SQRESULT_NULL;
}

ON_DLL_LOAD_RELIESON("engine.dll", R2ReviveConnTest, ConVar, (CModule module))
{
	NOTE_UNUSED(module);
	new ConVar(
		"rv_conntest",
		"0",
		FCVAR_NONE,
		"R2Revive: 1 offers players the in-game Connection test (alpha); Revive's api turns it on through the server wrapper");
}

ON_DLL_LOAD_CLIENT("engine.dll", R2ReviveConnTestClient, (CModule module))
{
	const HMODULE wsock = GetModuleHandleW(L"wsock32.dll");
	if (!wsock)
	{
		spdlog::warn("[R2Revive] connection test: no wsock32.dll; the client's side is not measured");
		return;
	}
	const FARPROC sendto = GetProcAddress(wsock, MAKEINTRESOURCEA(WSOCK_ORDINAL_SENDTO));
	const FARPROC recvfrom = GetProcAddress(wsock, MAKEINTRESOURCEA(WSOCK_ORDINAL_RECVFROM));
	CMemory sendSlot = module.Offset(ENGINE_IAT_SENDTO);
	CMemory recvSlot = module.Offset(ENGINE_IAT_RECVFROM);
	if (!sendto || !recvfrom || *sendSlot.RCast<FARPROC*>() != sendto || *recvSlot.RCast<FARPROC*>() != recvfrom)
	{
		spdlog::warn("[R2Revive] connection test: engine.dll's sendto/recvfrom imports are not where expected; the client's side is not "
					 "measured");
		return;
	}

	o_sendto = reinterpret_cast<SendToFn>(sendto);
	o_recvfrom = reinterpret_cast<RecvFromFn>(recvfrom);
	const SendToFn sendHook = &h_sendto;
	const RecvFromFn recvHook = &h_recvfrom;
	sendSlot.Patch(reinterpret_cast<const uint8_t*>(&sendHook), sizeof(sendHook));
	recvSlot.Patch(reinterpret_cast<const uint8_t*>(&recvHook), sizeof(recvHook));
	g_clientHooked = true;
}

ON_DLL_LOAD_CLIENT_RELIESON("engine.dll", R2ReviveNetRec, ConCommand, (CModule module))
{
	NOTE_UNUSED(module);
	RegisterConCommand(
		"rv_netrec",
		ConCommand_rv_netrec,
		"R2Revive: record the game's own packets and frames to a file in logs: rv_netrec [seconds] | rv_netrec stop",
		FCVAR_CLIENTDLL);
}
