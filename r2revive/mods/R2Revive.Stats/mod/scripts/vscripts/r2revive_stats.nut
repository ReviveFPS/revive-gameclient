// R2Revive.Stats: appends one JSON line per match event to <profile>/stats/r2revive_stats.jsonl via the native
// R2R_StatsAppend (primedev/r2revive/statslog.cpp), which adds the timestamp and session id.
// Kills and titan dooms come from the R2R_AddCallback_* hooks in our client/cl_player.gnut; game state, the local
// player's titanfalls and the roster are polled. Every entry point catches its own errors: a client script error
// would otherwise drop us from the match.

global function R2R_Stats_Init

const float R2R_STATS_POLL_INTERVAL = 0.5

struct {
	table<int, string> damageSourceNames
	table<string, int> roster
	int gameState = -1
	bool gameEnded = false
	entity titanSoul
} file

void function R2R_Stats_Init()
{
	if ( IsLobby() )
		return

	table damageSourceIdEnum = expect table( getconsttable().eDamageSourceId )
	foreach ( name, id in damageSourceIdEnum )
		file.damageSourceNames[ expect int( id ) ] <- expect string( name )

	R2R_AddCallback_OnEntityKilled( OnEntityKilled )
	R2R_AddCallback_OnTitanKilled( OnTitanKilled )
	thread PollThink()
}

void function OnEntityKilled( entity attacker, entity victim, int scriptDamageType, int damageSourceId )
{
	try
	{
		Append( KillEvent( "kill", attacker, victim, scriptDamageType, damageSourceId ) )
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] kill event failed:", ex )
	}
}

void function OnTitanKilled( entity attacker, entity victim, int scriptDamageType, int damageSourceId )
{
	try
	{
		Append( KillEvent( "titan_kill", attacker, victim, scriptDamageType, damageSourceId ) )
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] titan_kill event failed:", ex )
	}
}

table function KillEvent( string kind, entity attacker, entity victim, int scriptDamageType, int damageSourceId )
{
	entity localPlayer = GetLocalClientPlayer()
	string role = ""
	if ( victim == localPlayer )
		role = "victim"
	else if ( attacker == localPlayer )
		role = "attacker"
	else if ( IsValid( attacker ) && attacker.IsTitan() && !attacker.IsPlayer() && attacker.GetBossPlayer() == localPlayer )
		role = "pet"

	table event = {
		event = kind,
		attacker = EntityName( attacker ),
		attacker_type = EntityType( attacker ),
		victim = EntityName( victim ),
		victim_type = EntityType( victim ),
		weapon = ( damageSourceId in file.damageSourceNames ) ? file.damageSourceNames[ damageSourceId ] : string( damageSourceId ),
		headshot = ( scriptDamageType & DF_HEADSHOT ) > 0
	}
	event[ "local" ] <- role // "local" is a squirrel keyword, so it can't be a literal key
	return event
}

// Players by name; auto-titans by their owner's name
string function EntityName( entity ent )
{
	if ( !IsValid( ent ) )
		return ""

	if ( ent.IsPlayer() )
		return ent.GetPlayerName()

	if ( ent.IsTitan() )
	{
		entity owner = ent.GetBossPlayer()
		if ( IsValid( owner ) )
			return owner.GetPlayerName()
	}

	return ""
}

// "pilot" / "titan" for players (on foot / in a titan), otherwise what kind of NPC or thing it is
string function EntityType( entity ent )
{
	if ( !IsValid( ent ) )
		return "world"

	if ( ent.IsPlayer() )
		return ent.IsTitan() ? "titan" : "pilot"

	if ( ent.IsTitan() )
		return "auto_titan"

	var signifierName = ent.GetSignifierName()
	if ( signifierName == null )
		return "other"

	string signifier = expect string( signifierName )
	switch ( signifier )
	{
		case "npc_soldier":
			return "grunt"
		case "npc_spectre":
			return "spectre"
		case "npc_stalker":
			return "stalker"
		case "npc_super_spectre":
			return "reaper"
		case "npc_drone":
			return "drone"
		case "npc_frag_drone":
			return "tick"
		case "npc_turret_sentry":
		case "npc_turret_mega":
			return "turret"
		case "npc_marvin":
			return "marvin"
		case "npc_prowler":
			return "prowler"
		case "npc_dropship":
			return "dropship"
		case "worldspawn":
		case "trigger_hurt":
			return "world"
	}

	return signifier
}

void function PollThink()
{
	while ( !IsValid( GetLocalClientPlayer() ) )
		wait R2R_STATS_POLL_INTERVAL

	try
	{
		LogGameStart()
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] game_start failed:", ex )
	}

	while ( true )
	{
		wait R2R_STATS_POLL_INTERVAL

		try
		{
			PollGameState()
			PollTitanfall()
			PollRoster()
		}
		catch ( ex )
		{
			printt( "[R2Revive.Stats] poll failed:", ex )
		}
	}
}

void function LogGameStart()
{
	entity player = GetLocalClientPlayer()

	array<table> players
	foreach ( p in GetPlayerArray() )
	{
		players.append( { name = p.GetPlayerName(), team = p.GetTeam() } )
		file.roster[ p.GetPlayerName() ] <- p.GetTeam()
	}

	file.gameState = GetGameState()

	table event = {
		event = "game_start",
		map = GetMapName(),
		mode = GAMETYPE,
		team = player.GetTeam(),
		state = GameStateToString(),
		players = players
	}
	event[ "local" ] <- player.GetPlayerName()
	Append( event )
}

// Logs every state change; the match ends at WinnerDetermined, or for round-based modes at Epilogue/Postmatch
void function PollGameState()
{
	int state = GetGameState()
	if ( state == file.gameState )
		return

	file.gameState = state
	Append( { event = "game_state", state = GameStateToString() } )

	if ( file.gameEnded )
		return

	if ( ( state == eGameState.WinnerDetermined && !IsRoundBased() ) || state == eGameState.Epilogue || state == eGameState.Postmatch )
	{
		file.gameEnded = true
		LogGameEnd()
	}
}

void function LogGameEnd()
{
	entity player = GetLocalClientPlayer()
	int team = player.GetTeam()
	int winner = GetWinningTeam()

	string result = "loss"
	if ( winner == team )
		result = "win"
	else if ( winner == TEAM_UNASSIGNED )
		result = "draw"

	array<table> scoreboard
	foreach ( p in GetPlayerArray() )
	{
		scoreboard.append( {
			name = p.GetPlayerName(),
			team = p.GetTeam(),
			score = p.GetPlayerGameStat( PGS_SCORE ),
			assault = p.GetPlayerGameStat( PGS_ASSAULT_SCORE ),
			defense = p.GetPlayerGameStat( PGS_DEFENSE_SCORE ),
			kills = p.GetPlayerGameStat( PGS_KILLS ),
			pilot_kills = p.GetPlayerGameStat( PGS_PILOT_KILLS ),
			titan_kills = p.GetPlayerGameStat( PGS_TITAN_KILLS ),
			npc_kills = p.GetPlayerGameStat( PGS_NPC_KILLS ),
			assists = p.GetPlayerGameStat( PGS_ASSISTS ),
			deaths = p.GetPlayerGameStat( PGS_DEATHS )
		} )
	}

	table event = {
		event = "game_end",
		result = result,
		score_us = GameRules_GetTeamScore( team ),
		scoreboard = scoreboard
	}
	if ( !IsFFAGame() )
		event[ "score_them" ] <- GameRules_GetTeamScore( GetOtherTeam( team ) )
	Append( event )
}

// A titan soul lives from titanfall until the titan dies and survives embark/disembark, so a new soul = a new titanfall
void function PollTitanfall()
{
	entity player = GetLocalClientPlayer()
	if ( !IsValid( player ) )
		return

	entity soul
	if ( player.IsTitan() )
		soul = player.GetTitanSoul()
	else if ( IsValid( player.GetPetTitan() ) )
		soul = player.GetPetTitan().GetTitanSoul()

	if ( !IsValid( soul ) || soul == file.titanSoul )
		return

	file.titanSoul = soul
	Append( { event = "titanfall", player = player.GetPlayerName() } )
}

void function PollRoster()
{
	table<string, int> current
	foreach ( p in GetPlayerArray() )
		current[ p.GetPlayerName() ] <- p.GetTeam()

	foreach ( name, team in current )
	{
		if ( !( name in file.roster ) )
			Append( { event = "player_join", name = name, team = team } )
	}

	foreach ( name, team in file.roster )
	{
		if ( !( name in current ) )
			Append( { event = "player_leave", name = name, team = team } )
	}

	file.roster = current
}

void function Append( table event )
{
	R2R_StatsAppend( EncodeJSON( event ) )
}
