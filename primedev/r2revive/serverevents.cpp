#include "r2revive/serverevents.h"

#include "squirrel/squirrel.h"
#include "config/profile.h"
#include "dedicated/dedicated.h"
#include "engine/r2engine.h"
#include "shared/playlist.h"
#include "util/version.h"

#include "rapidjson/document.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>
#include <unordered_map>

// R2Revive server capture: trusted match events from the dedicated server's SERVER script VM.
//
// The R2Revive.Server mod calls R2R_ServerMatchBegin once per map load and then R2R_ServerEvent for every event. Each
// event becomes one JSON line (telemetry envelope v1) in <profile>/matches/<match_id>/events.jsonl. The game thread only
// builds the line and queues it; a writer thread does the file I/O, so a slow disk never stalls a server frame. The
// queue is bounded: when it is full the event is dropped, and because dropped events still take a sequence number the
// reader sees the loss as a gap in "seq".
//
// Every line also carries the server tick ("tick"), the key shared with replay and input data. The ruleset gets
// "overrides_hash" here: a hash of the playlist variables whose value differs from the playlist's own, so matches
// played with modified rules can be told apart.
//
// The wrapper (revive-gameserver, rvwrap) tails these files, cuts them into gzip chunks and writes the manifest. It
// tells us who we are through <profile>/rv_server.json: {"server_id": "...", "build": {"northstar": "...", "game": "..."}}.
//
// Capture is only active on a dedicated server. On a listen server R2R_ServerMatchBegin returns "" and nothing is written.

namespace
{
	constexpr size_t MAX_QUEUED_BYTES = 8 * 1024 * 1024;
	constexpr size_t MAX_EVENT_BYTES = 256 * 1024;
	constexpr size_t MAX_DISCONNECT_REASONS = 256;
	constexpr auto FLUSH_WAIT = std::chrono::milliseconds(250);

	struct QueueItem
	{
		bool openFile; // true: text is the path of the file the following lines go to
		std::string text;
	};

	// Allocated once and never freed: the writer thread may still be running when the process exits.
	struct State
	{
		std::mutex mutex;
		std::condition_variable wake; // for the writer: work arrived
		std::condition_variable idle; // for R2R_ServerFlush: everything queued is on disk
		std::deque<QueueItem> queue;
		size_t queuedBytes = 0;
		bool writing = false;
		bool writerStarted = false;

		// game thread only
		std::string matchId;
		std::string envelopePrefix;
		uint64_t seq = 0;
		uint64_t dropped = 0;
		std::set<std::string> overrideNames; // every playlist variable overridden since the process started

		std::mutex disconnectMutex;
		std::unordered_map<std::string, std::string> disconnectReasons;
	};

	State& S()
	{
		static State* state = new State;
		return *state;
	}

	int64_t NowUnixMillis()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	}

	// UUID version 7: 48 bits of Unix milliseconds, then random bits, so match ids sort by creation time.
	std::string NewMatchId()
	{
		std::random_device random;
		uint8_t bytes[16];
		for (int i = 0; i < 16; i += 4)
		{
			const uint32_t value = random();
			bytes[i] = uint8_t(value);
			bytes[i + 1] = uint8_t(value >> 8);
			bytes[i + 2] = uint8_t(value >> 16);
			bytes[i + 3] = uint8_t(value >> 24);
		}

		const uint64_t millis = uint64_t(NowUnixMillis());
		for (int i = 0; i < 6; i++)
			bytes[i] = uint8_t(millis >> (8 * (5 - i)));
		bytes[6] = uint8_t(0x70 | (bytes[6] & 0x0F));
		bytes[8] = uint8_t(0x80 | (bytes[8] & 0x3F));

		static const char* hex = "0123456789abcdef";
		std::string id;
		id.reserve(36);
		for (int i = 0; i < 16; i++)
		{
			if (i == 4 || i == 6 || i == 8 || i == 10)
				id += '-';
			id += hex[bytes[i] >> 4];
			id += hex[bytes[i] & 0x0F];
		}
		return id;
	}

	std::string JsonString(const std::string& value)
	{
		std::string out = "\"";
		for (const char c : value)
		{
			switch (c)
			{
			case '"':
				out += "\\\"";
				break;
			case '\\':
				out += "\\\\";
				break;
			default:
				if (static_cast<unsigned char>(c) < 0x20)
					out += fmt::format("\\u{:04x}", static_cast<unsigned char>(c));
				else
					out += c;
			}
		}
		out += '"';
		return out;
	}

	bool IsJsonObject(const std::string& json)
	{
		rapidjson_document document;
		document.Parse(json.c_str(), json.size());
		return !document.HasParseError() && document.IsObject();
	}

	struct ServerInfo
	{
		std::string serverId = "unknown";
		std::string northstar;
		std::string game;
	};

	ServerInfo ReadServerInfo()
	{
		ServerInfo info;
		const fs::path path = fs::path(GetNorthstarPrefix()) / "rv_server.json";
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return info;

		std::stringstream contents;
		contents << file.rdbuf();
		const std::string json = contents.str();

		rapidjson_document document;
		document.Parse(json.c_str(), json.size());
		if (document.HasParseError() || !document.IsObject())
		{
			spdlog::warn("[R2Revive] {} is not a JSON object, ignoring it", path.string());
			return info;
		}

		if (document.HasMember("server_id") && document["server_id"].IsString())
			info.serverId = document["server_id"].GetString();
		if (document.HasMember("build") && document["build"].IsObject())
		{
			const auto& build = document["build"];
			if (build.HasMember("northstar") && build["northstar"].IsString())
				info.northstar = build["northstar"].GetString();
			if (build.HasMember("game") && build["game"].IsString())
				info.game = build["game"].GetString();
		}
		return info;
	}

	// The overrides in force: of the variables ever overridden, those whose value now differs from the playlist's own.
	// The engine is asked for the values (instead of remembering what was set) because it drops overrides by itself at
	// start-up, and an override equal to the playlist's value changes nothing. max_players never shows up here:
	// Northstar reads it with overrides always on (shared/playlist.cpp); it is in the ruleset itself.
	std::map<std::string, std::string> ActivePlaylistOverrides()
	{
		std::map<std::string, std::string> overrides;
		for (const std::string& name : S().overrideNames)
		{
			const char* with = R2::GetCurrentPlaylistVar(name.c_str(), true);
			const std::string overridden = with ? with : "";
			const char* without = R2::GetCurrentPlaylistVar(name.c_str(), false);
			const std::string own = without ? without : "";
			if (overridden != own)
				overrides[name] = overridden;
		}
		return overrides;
	}

	// FNV-1a (64 bit) over "name=value\n" in name order, as 16 hex digits. Empty when nothing is overridden.
	std::string OverridesHash(const std::map<std::string, std::string>& overrides)
	{
		if (overrides.empty())
			return "";

		uint64_t hash = 0xcbf29ce484222325ull;
		const auto add = [&hash](const std::string& text)
		{
			for (const char c : text)
			{
				hash ^= static_cast<unsigned char>(c);
				hash *= 0x100000001b3ull;
			}
		};
		for (const auto& [name, value] : overrides)
		{
			add(name);
			add("=");
			add(value);
			add("\n");
		}
		return fmt::format("{:016x}", hash);
	}

	void WriterThread()
	{
		State& s = S();
		std::ofstream file;
		std::string path;
		std::deque<QueueItem> batch;

		for (;;)
		{
			{
				std::unique_lock<std::mutex> lock(s.mutex);
				s.writing = false;
				if (s.queue.empty())
					s.idle.notify_all();
				s.wake.wait(lock, [&s] { return !s.queue.empty(); });
				batch.swap(s.queue);
				s.queuedBytes = 0;
				s.writing = true;
			}

			for (const QueueItem& item : batch)
			{
				if (item.openFile)
				{
					if (file.is_open())
						file.close();
					file.clear();
					path = item.text;
					std::error_code error;
					fs::create_directories(fs::path(path).parent_path(), error);
					file.open(fs::path(path), std::ios::app | std::ios::binary);
					if (!file)
						spdlog::error("[R2Revive] server events: could not open {}", path);
				}
				else if (file.is_open())
				{
					file.write(item.text.data(), std::streamsize(item.text.size()));
				}
			}

			if (file.is_open())
			{
				file.flush();
				if (!file)
				{
					spdlog::error("[R2Revive] server events: write to {} failed, closing it", path);
					file.close();
					file.clear();
				}
			}
			batch.clear();
		}
	}

	// Returns false when the queue is full (the item is dropped).
	bool Enqueue(QueueItem&& item)
	{
		State& s = S();
		{
			std::lock_guard<std::mutex> lock(s.mutex);
			if (!item.openFile && s.queuedBytes + item.text.size() > MAX_QUEUED_BYTES)
				return false;

			s.queuedBytes += item.text.size();
			s.queue.push_back(std::move(item));
			if (!s.writerStarted)
			{
				s.writerStarted = true;
				std::thread(WriterThread).detach();
			}
		}
		s.wake.notify_one();
		return true;
	}
} // namespace

void R2R_NotePlaylistVarOverride(const char* name)
{
	if (name && *name && strlen(name) < 128)
		S().overrideNames.insert(name);
}

void R2R_NoteClientDisconnect(const char* uid, const char* reason)
{
	if (!uid || !reason || !IsDedicatedServer())
		return;

	State& s = S();
	std::lock_guard<std::mutex> lock(s.disconnectMutex);
	if (s.disconnectReasons.size() >= MAX_DISCONNECT_REASONS)
		s.disconnectReasons.clear();
	s.disconnectReasons[uid] = reason;
}

// string function R2R_ServerMatchBegin( string rulesetJson )
ADD_SQFUNC(
	"string",
	R2R_ServerMatchBegin,
	"string rulesetJson",
	"Starts a new match capture file and returns its match id, or an empty string when capture is off (not a dedicated server)",
	ScriptContext::SERVER)
{
	std::string ruleset = g_pSquirrel[context]->getstring(sqvm, 1);

	State& s = S();
	s.matchId.clear();
	s.envelopePrefix.clear();

	if (!IsDedicatedServer())
	{
		g_pSquirrel[context]->pushstring(sqvm, "", -1);
		return SQRESULT_NOTNULL;
	}

	if (!IsJsonObject(ruleset))
	{
		spdlog::warn("R2R_ServerMatchBegin: expected a JSON object, got \"{}\"", ruleset);
		g_pSquirrel[context]->pushstring(sqvm, "", -1);
		return SQRESULT_NOTNULL;
	}

	// {..., "overrides_hash": "<hash>"}: ours, appended to the script's fields
	while (!ruleset.empty() && ruleset.back() != '}')
		ruleset.pop_back();
	const bool rulesetEmpty = ruleset.find_first_not_of(" \t{}") == std::string::npos;
	ruleset.pop_back();
	ruleset += fmt::format("{}\"overrides_hash\":{}}}", rulesetEmpty ? "" : ",", JsonString(OverridesHash(ActivePlaylistOverrides())));

	const ServerInfo info = ReadServerInfo();
	const std::string matchId = NewMatchId();

	s.matchId = matchId;
	s.seq = 0;
	s.dropped = 0;
	s.envelopePrefix = fmt::format(
		"{{\"v\":1,\"prov\":\"server\",\"match_id\":\"{}\",\"server_id\":{},\"build\":{{\"r2revive\":{},\"northstar\":{},\"game\":{}}},"
		"\"ruleset\":{},",
		matchId,
		JsonString(info.serverId),
		JsonString(version),
		JsonString(info.northstar),
		JsonString(info.game),
		ruleset);

	const fs::path path = fs::path(GetNorthstarPrefix()) / "matches" / matchId / "events.jsonl";
	Enqueue({true, path.string()});
	spdlog::info("[R2Revive] match {} started, events go to {}", matchId, path.string());

	g_pSquirrel[context]->pushstring(sqvm, matchId.c_str(), -1);
	return SQRESULT_NOTNULL;
}

// void function R2R_ServerEvent( string json )
ADD_SQFUNC(
	"void",
	R2R_ServerEvent,
	"string json",
	"Appends a JSON object {st, type, data} as one telemetry envelope line to the current match's event file",
	ScriptContext::SERVER)
{
	State& s = S();
	if (s.matchId.empty())
		return SQRESULT_NULL;

	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);
	if (json.size() < 3 || json.size() > MAX_EVENT_BYTES || json.front() != '{' || json.back() != '}' ||
		json.find_first_of("\r\n") != std::string::npos)
	{
		spdlog::warn("R2R_ServerEvent: expected a one-line JSON object, got {} bytes", json.size());
		return SQRESULT_NULL;
	}

	// Our fields go in front of the script's: {<envelope>,"seq":n,"ts":ms,"tick":n,<script fields>}
	const uint64_t seq = ++s.seq;
	std::string line;
	line.reserve(s.envelopePrefix.size() + json.size() + 64);
	line += s.envelopePrefix;
	line += fmt::format("\"seq\":{},\"ts\":{},\"tick\":{},", seq, NowUnixMillis(), g_pGlobals->m_nTickCount);
	line.append(json, 1, std::string::npos);
	line += '\n';

	if (!Enqueue({false, std::move(line)}))
	{
		if (s.dropped++ == 0)
			spdlog::error("[R2Revive] server events: write queue is full, dropping events (match {})", s.matchId);
	}
	else if (s.dropped > 0)
	{
		spdlog::warn("[R2Revive] server events: writing again after dropping {} events (match {})", s.dropped, s.matchId);
		s.dropped = 0;
	}

	return SQRESULT_NULL;
}

// string function R2R_ServerPlaylistOverrides()
ADD_SQFUNC(
	"string",
	R2R_ServerPlaylistOverrides,
	"",
	"Returns the playlist variables whose value differs from the playlist's own, as a JSON object of name and value",
	ScriptContext::SERVER)
{
	std::string json = "{";
	for (const auto& [name, value] : ActivePlaylistOverrides())
	{
		if (json.size() > 1)
			json += ',';
		json += JsonString(name);
		json += ':';
		json += JsonString(value);
	}
	json += '}';

	g_pSquirrel[context]->pushstring(sqvm, json.c_str(), -1);
	return SQRESULT_NOTNULL;
}

// void function R2R_ServerFlush()
ADD_SQFUNC(
	"void",
	R2R_ServerFlush,
	"",
	"Waits (at most a quarter of a second) until all queued server events are written to disk",
	ScriptContext::SERVER)
{
	NOTE_UNUSED(sqvm);
	State& s = S();
	std::unique_lock<std::mutex> lock(s.mutex);
	if (s.writerStarted)
		s.idle.wait_for(lock, FLUSH_WAIT, [&s] { return s.queue.empty() && !s.writing; });
	return SQRESULT_NULL;
}

// string function R2R_ServerDisconnectReason( string uid )
ADD_SQFUNC(
	"string",
	R2R_ServerDisconnectReason,
	"string uid",
	"Returns the engine's reason for the latest disconnect of this player (empty if unknown) and forgets it",
	ScriptContext::SERVER)
{
	const std::string uid = g_pSquirrel[context]->getstring(sqvm, 1);

	std::string reason;
	{
		State& s = S();
		std::lock_guard<std::mutex> lock(s.disconnectMutex);
		const auto found = s.disconnectReasons.find(uid);
		if (found != s.disconnectReasons.end())
		{
			reason = found->second;
			s.disconnectReasons.erase(found);
		}
	}

	g_pSquirrel[context]->pushstring(sqvm, reason.c_str(), -1);
	return SQRESULT_NOTNULL;
}
