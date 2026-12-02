#include "r2revive/queuematch.h"

#include "squirrel/squirrel.h"

#include <charconv>
#include <mutex>
#include <string>
#include <unordered_map>

// Queue matches (Phase 3). revive-api reserves each player's place and team; the gateway asks it on every join and sends
// the team in its signed connect message, masterserver.cpp hands the team here, and the server script
// (R2Revive.Server r2revive_queue.nut) puts the player on that team when they connect. A queue match starts as soon as
// its first player has loaded, as any Northstar server does (your call, 2026-12-02: no waiting for the others).

namespace
{
	constexpr int TEAM_IMC = 2;
	constexpr int TEAM_MILITIA = 3;
	constexpr size_t MAX_TEAMS = 4096; // one per player who ever joined this match; a match sees a few dozen

	std::mutex g_teamsMutex;
	std::unordered_map<uint64_t, int> g_teams; // by EA uid

	bool ParseUid(const std::string& text, uint64_t& uid)
	{
		if (text.empty())
			return false;
		const char* end = text.data() + text.size();
		const auto result = std::from_chars(text.data(), end, uid);
		return result.ec == std::errc() && result.ptr == end;
	}
} // namespace

void R2R_NoteQueueTeam(uint64_t uid, int team)
{
	if (team != TEAM_IMC && team != TEAM_MILITIA)
	{
		spdlog::warn("[R2Revive] queue: ignored team {} for uid {}", team, uid);
		return;
	}

	std::lock_guard<std::mutex> lock(g_teamsMutex);
	if (g_teams.size() >= MAX_TEAMS && !g_teams.count(uid))
	{
		spdlog::warn("[R2Revive] queue: team list full, uid {} keeps the game's team", uid);
		return;
	}
	g_teams[uid] = team;
}

// int function R2R_QueueTeam( string uid )
ADD_SQFUNC(
	"int",
	R2R_QueueTeam,
	"string uid",
	"The team revive-api reserved for this player in a queue match (2 IMC, 3 Militia), from the gateway's connect message; "
	"0 when there is none (servers the queue did not start, or the api could not answer)",
	ScriptContext::SERVER)
{
	uint64_t uid = 0;
	int team = 0;
	if (ParseUid(g_pSquirrel[context]->getstring(sqvm, 1), uid))
	{
		std::lock_guard<std::mutex> lock(g_teamsMutex);
		const auto found = g_teams.find(uid);
		if (found != g_teams.end())
			team = found->second;
	}
	g_pSquirrel[context]->pushinteger(sqvm, team);
	return SQRESULT_NOTNULL;
}
