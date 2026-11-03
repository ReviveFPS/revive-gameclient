#include "squirrel/squirrel.h"
#include "config/profile.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <mutex>

// R2Revive stats log: one JSON object per line in <profile>/stats/r2revive_stats.jsonl.
// Scripts build each event with EncodeJSON(); we stamp it with UTC wall-clock time and this launch's session id,
// so lines from separate game launches can be told apart when aggregating later.

static std::mutex s_StatsLogMutex;

static std::string FormatUtc(std::chrono::system_clock::time_point time, bool compact)
{
	const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
	std::tm utc;
	gmtime_s(&utc, &seconds);

	std::ostringstream stream;
	if (compact)
		stream << std::put_time(&utc, "%Y%m%dT%H%M%SZ");
	else
	{
		const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()) % 1000;
		stream << std::put_time(&utc, "%Y-%m-%dT%H:%M:%S") << '.' << std::setw(3) << std::setfill('0') << millis.count() << 'Z';
	}
	return stream.str();
}

static const std::string& GetSessionId()
{
	static const std::string sessionId = FormatUtc(std::chrono::system_clock::now(), true);
	return sessionId;
}

// void function R2R_StatsAppend( string json )
ADD_SQFUNC(
	"void",
	R2R_StatsAppend,
	"string json",
	"Appends a JSON object as one timestamped line to the R2Revive stats log",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);
	if (json.size() < 2 || json.front() != '{' || json.back() != '}')
	{
		spdlog::warn("R2R_StatsAppend: expected a JSON object, got \"{}\"", json);
		return SQRESULT_NULL;
	}

	// splice our fields in front of the script's: {"ts":...,"session":...,<script fields>}
	const std::string members = json.substr(1, json.size() - 2);
	const std::string line = fmt::format(
		"{{\"ts\":\"{}\",\"session\":\"{}\"{}{}}}",
		FormatUtc(std::chrono::system_clock::now(), false),
		GetSessionId(),
		members.empty() ? "" : ",",
		members);

	std::lock_guard<std::mutex> lock(s_StatsLogMutex);

	const std::filesystem::path dir = std::filesystem::path(GetNorthstarPrefix()) / "stats";
	std::error_code error;
	std::filesystem::create_directories(dir, error);

	std::ofstream file(dir / "r2revive_stats.jsonl", std::ios::app | std::ios::binary);
	if (!file)
	{
		spdlog::error("R2R_StatsAppend: could not open {}", (dir / "r2revive_stats.jsonl").string());
		return SQRESULT_NULL;
	}
	file << line << '\n';

	return SQRESULT_NULL;
}
