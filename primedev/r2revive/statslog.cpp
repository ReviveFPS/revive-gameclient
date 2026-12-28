#include "squirrel/squirrel.h"
#include "config/profile.h"
#include "r2revive/accuracyupload.h"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <iterator>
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

static std::filesystem::path StatsDir()
{
	const std::filesystem::path dir = std::filesystem::path(GetNorthstarPrefix()) / "stats";
	std::error_code error;
	std::filesystem::create_directories(dir, error);
	return dir;
}

static bool IsJsonObject(const std::string& json)
{
	return json.size() >= 2 && json.front() == '{' && json.back() == '}';
}

// Appends a JSON object to the stats log as one line, with our fields spliced in front of the script's:
// {"ts":...,"session":...,<script fields>}
static void AppendStatsLine(const std::string& json)
{
	const std::string members = json.substr(1, json.size() - 2);
	const std::string line = fmt::format(
		"{{\"ts\":\"{}\",\"session\":\"{}\"{}{}}}",
		FormatUtc(std::chrono::system_clock::now(), false),
		GetSessionId(),
		members.empty() ? "" : ",",
		members);

	std::lock_guard<std::mutex> lock(s_StatsLogMutex);

	const std::filesystem::path path = StatsDir() / "r2revive_stats.jsonl";
	std::ofstream file(path, std::ios::app | std::ios::binary);
	if (!file)
	{
		spdlog::error("R2Revive stats: could not open {}", path.string());
		return;
	}
	file << line << '\n';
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
	if (!IsJsonObject(json))
	{
		spdlog::warn("R2R_StatsAppend: expected a JSON object, got \"{}\"", json);
		return SQRESULT_NULL;
	}

	AppendStatsLine(json);
	return SQRESULT_NULL;
}

// Accuracy (r2revive_accuracy.nut, in both modes). In Revive mode nothing of it is written: the counts stay in memory and
// go to Revive (accuracyupload.cpp). The rest of this file is EA mode's.
// Every shot and hit of the local player is a line in
// <profile>/stats/shots_current.jsonl, which holds the current game only: R2R_ShotsBegin empties it when a game starts.
// It is kept open and flushed about once a second, as a game writes thousands of lines.
// The script keeps the game's counts and stages them here as a summary line (stats/accuracy_pending.json). The summary
// goes into the stats log once, on R2R_AccuracyFlush: at the end of the game, or, when the game was left (the script
// is gone by then, with no event), back in the lobby or at the next game's start. Being a file, it even survives a
// crash, and is then written on the next launch.

static std::mutex s_ShotsMutex;
static std::ofstream s_ShotsFile;
static std::chrono::steady_clock::time_point s_ShotsLastFlush;

static std::filesystem::path PendingAccuracyPath()
{
	return StatsDir() / "accuracy_pending.json";
}

// bool function R2R_ShotsBegin()
ADD_SQFUNC(
	"bool",
	R2R_ShotsBegin,
	"",
	"Starts a new game's accuracy. True: with a shots file started over, for R2R_ShotsAppend (EA mode)",
	ScriptContext::CLIENT)
{
	g_pSquirrel[context]->pushbool(sqvm, !R2R_AccuracyUploads());
	if (R2R_AccuracyUploads())
	{
		R2R_AccuracyUploadBegin();
		return SQRESULT_NOTNULL;
	}

	std::lock_guard<std::mutex> lock(s_ShotsMutex);
	if (s_ShotsFile.is_open())
		s_ShotsFile.close();

	const std::filesystem::path path = StatsDir() / "shots_current.jsonl";
	s_ShotsFile.open(path, std::ios::out | std::ios::trunc | std::ios::binary);
	if (!s_ShotsFile)
		spdlog::error("R2R_ShotsBegin: could not open {}", path.string());
	s_ShotsLastFlush = std::chrono::steady_clock::now();
	return SQRESULT_NOTNULL;
}

// void function R2R_ShotsAppend( string json )
ADD_SQFUNC("void", R2R_ShotsAppend, "string json", "Appends a line to this game's shots file", ScriptContext::CLIENT)
{
	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);

	std::lock_guard<std::mutex> lock(s_ShotsMutex);
	if (!s_ShotsFile.is_open())
		return SQRESULT_NULL;

	s_ShotsFile << json << '\n';
	const auto now = std::chrono::steady_clock::now();
	if (now - s_ShotsLastFlush >= std::chrono::seconds(1))
	{
		s_ShotsFile.flush();
		s_ShotsLastFlush = now;
	}
	return SQRESULT_NULL;
}

// void function R2R_AccuracyStage( string json )
ADD_SQFUNC(
	"void",
	R2R_AccuracyStage,
	"string json",
	"Keeps the game's accuracy summary until R2R_AccuracyFlush writes it to the stats log, or sends it in Revive mode",
	ScriptContext::CLIENT)
{
	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);
	if (!IsJsonObject(json))
	{
		spdlog::warn("R2R_AccuracyStage: expected a JSON object");
		return SQRESULT_NULL;
	}
	if (R2R_AccuracyUploads())
	{
		R2R_AccuracyUploadKeep(json);
		return SQRESULT_NULL;
	}

	std::ofstream file(PendingAccuracyPath(), std::ios::out | std::ios::trunc | std::ios::binary);
	if (!file)
		spdlog::error("R2R_AccuracyStage: could not open {}", PendingAccuracyPath().string());
	else
		file << json;
	return SQRESULT_NULL;
}

// void function R2R_AccuracyFlush()
ADD_SQFUNC(
	"void",
	R2R_AccuracyFlush,
	"",
	"Writes the staged accuracy summary, if there is one, to the stats log, or sends it in Revive mode",
	ScriptContext::CLIENT)
{
	if (R2R_AccuracyUploads())
	{
		R2R_AccuracyUploadEnd();
		return SQRESULT_NULL;
	}

	{
		std::lock_guard<std::mutex> lock(s_ShotsMutex);
		if (s_ShotsFile.is_open())
			s_ShotsFile.flush();
	}

	const std::filesystem::path path = PendingAccuracyPath();
	std::error_code error;
	if (!std::filesystem::exists(path, error))
		return SQRESULT_NULL;

	std::string json;
	{
		std::ifstream file(path, std::ios::binary);
		json.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
	std::filesystem::remove(path, error);

	if (IsJsonObject(json))
		AppendStatsLine(json);
	else
		spdlog::warn("R2R_AccuracyFlush: the staged summary was not a JSON object");
	return SQRESULT_NULL;
}
