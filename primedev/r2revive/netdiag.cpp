#include "r2revive/netdiag.h"

#include "squirrel/squirrel.h"
#include "config/profile.h"
#include "dedicated/dedicated.h"

#include <chrono>
#include <fstream>
#include <mutex>

// R2Revive network diagnostics, for finding the cause of ping spikes. Off unless rv_netdiag is 1 (a test match turns it
// on; it is never part of the match telemetry). While on, one JSON object per line goes to
//   dedicated server: <profile>/netdiag/server-<start>.jsonl   (rvwrap uploads the folder when the match ends)
//   client:           <profile>/logs/netdiag-client-<start>.jsonl
// Every line has "ts" (Unix milliseconds, wall clock) and "type":
//   frames  once a second: frames run, the time between frames (avg, max) and the time a frame's work took (avg, max),
//           and how many gaps were stalls (over STALL_SECONDS)
//   stall   at once, for every gap between frames over STALL_SECONDS
//   others  from scripts through R2R_NetDiag (the server mod adds each player's latency once a second)
// At one line a second the file grows about 1 MB per 15 minutes.

namespace
{
	constexpr double STALL_SECONDS = 0.050; // three 60 Hz ticks: players notice

	using Clock = std::chrono::steady_clock;

	struct State
	{
		std::mutex mutex;
		std::ofstream file;
		bool failed = false; // could not open the file: don't retry every frame

		bool haveLast = false;
		Clock::time_point lastFrameEnd;
		Clock::time_point windowStart;
		int frames = 0;
		double gapSum = 0.0, gapMax = 0.0;
		double workSum = 0.0, workMax = 0.0;
		int stalls = 0;
	};

	State& S()
	{
		static State* state = new State; // never freed: frames may run during process exit
		return *state;
	}

	ConVar* Cvar_rv_netdiag = nullptr;

	bool Enabled()
	{
		return Cvar_rv_netdiag && Cvar_rv_netdiag->GetBool();
	}

	int64_t NowUnixMillis()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	}

	std::string StartStamp()
	{
		const std::time_t seconds = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::tm utc;
		gmtime_s(&utc, &seconds);
		char buf[32];
		std::strftime(buf, sizeof(buf), "%Y%m%dT%H%M%SZ", &utc);
		return buf;
	}

	// Caller holds the mutex. Opens the file on first use.
	void WriteLine(State& s, const std::string& line)
	{
		if (!s.file.is_open())
		{
			if (s.failed)
				return;
			const bool server = IsDedicatedServer();
			const fs::path dir = fs::path(GetNorthstarPrefix()) / (server ? "netdiag" : "logs");
			const fs::path path = dir / fmt::format("{}-{}.jsonl", server ? "server" : "netdiag-client", StartStamp());
			std::error_code error;
			fs::create_directories(dir, error);
			s.file.open(path, std::ios::app | std::ios::binary);
			if (!s.file)
			{
				spdlog::error("[R2Revive] netdiag: could not open {}", path.string());
				s.file.clear();
				s.failed = true;
				return;
			}
			spdlog::info("[R2Revive] netdiag on: writing {}", path.string());
		}
		s.file << line << '\n';
	}

	void Close(State& s)
	{
		if (s.file.is_open())
		{
			s.file.close();
			spdlog::info("[R2Revive] netdiag off");
		}
		s.file.clear();
		s.failed = false;
		s.haveLast = false;
	}

	void ResetWindow(State& s, Clock::time_point now)
	{
		s.windowStart = now;
		s.frames = 0;
		s.gapSum = s.gapMax = s.workSum = s.workMax = 0.0;
		s.stalls = 0;
	}
} // namespace

void R2R_NetDiagFrame(double workSeconds)
{
	State& s = S();
	std::lock_guard<std::mutex> lock(s.mutex);

	if (!Enabled())
	{
		if (s.file.is_open() || s.haveLast)
			Close(s);
		return;
	}

	const Clock::time_point now = Clock::now();
	if (!s.haveLast)
	{
		s.haveLast = true;
		s.lastFrameEnd = now;
		ResetWindow(s, now);
		return;
	}

	const double gap = std::chrono::duration<double>(now - s.lastFrameEnd).count();
	s.lastFrameEnd = now;

	s.frames++;
	s.gapSum += gap;
	s.gapMax = std::max(s.gapMax, gap);
	s.workSum += workSeconds;
	s.workMax = std::max(s.workMax, workSeconds);

	if (gap > STALL_SECONDS)
	{
		s.stalls++;
		WriteLine(
			s,
			fmt::format(
				"{{\"ts\":{},\"type\":\"stall\",\"gap_ms\":{:.1f},\"work_ms\":{:.1f}}}",
				NowUnixMillis(),
				gap * 1000.0,
				workSeconds * 1000.0));
	}

	if (now - s.windowStart >= std::chrono::seconds(1))
	{
		WriteLine(
			s,
			fmt::format(
				"{{\"ts\":{},\"type\":\"frames\",\"frames\":{},\"gap_avg_ms\":{:.2f},\"gap_max_ms\":{:.1f},\"work_avg_ms\":{:.2f},\"work_"
				"max_ms\":{:.1f},"
				"\"stalls\":{}}}",
				NowUnixMillis(),
				s.frames,
				s.frames ? s.gapSum / s.frames * 1000.0 : 0.0,
				s.gapMax * 1000.0,
				s.frames ? s.workSum / s.frames * 1000.0 : 0.0,
				s.workMax * 1000.0,
				s.stalls));
		if (s.file.is_open())
			s.file.flush();
		ResetWindow(s, now);
	}
}

// bool function R2R_NetDiagEnabled()
ADD_SQFUNC("bool", R2R_NetDiagEnabled, "", "Whether network diagnostics (rv_netdiag) are on", ScriptContext::SERVER | ScriptContext::CLIENT)
{
	g_pSquirrel[context]->pushbool(sqvm, Enabled());
	return SQRESULT_NOTNULL;
}

// void function R2R_NetDiag( string json )
ADD_SQFUNC(
	"void",
	R2R_NetDiag,
	"string json",
	"Appends a one-line JSON object (with a \"type\") to the network diagnostics file, stamped with \"ts\"; does nothing while rv_netdiag "
	"is off",
	ScriptContext::SERVER | ScriptContext::CLIENT)
{
	if (!Enabled())
		return SQRESULT_NULL;

	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);
	if (json.size() < 3 || json.size() > 64 * 1024 || json.front() != '{' || json.back() != '}' ||
		json.find_first_of("\r\n") != std::string::npos)
	{
		spdlog::warn("R2R_NetDiag: expected a one-line JSON object, got {} bytes", json.size());
		return SQRESULT_NULL;
	}

	State& s = S();
	std::lock_guard<std::mutex> lock(s.mutex);
	std::string line = fmt::format("{{\"ts\":{},", NowUnixMillis());
	line.append(json, 1, std::string::npos);
	WriteLine(s, line);
	return SQRESULT_NULL;
}

ON_DLL_LOAD_RELIESON("engine.dll", R2ReviveNetDiag, ConVar, (CModule module))
{
	NOTE_UNUSED(module);
	Cvar_rv_netdiag = new ConVar(
		"rv_netdiag",
		"0",
		FCVAR_NONE,
		"R2Revive: 1 writes network diagnostics (frame times, stalls, player latency) to netdiag/ (server) or logs/ (client)");
}
