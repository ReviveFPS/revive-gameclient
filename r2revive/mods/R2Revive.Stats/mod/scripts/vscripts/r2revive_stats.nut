// R2Revive.Stats: appends one JSON line per match event to <profile>/stats/r2revive_stats.jsonl via the native
// R2R_StatsAppend (primedev/r2revive/statslog.cpp), which adds the timestamp and session id.
// Kills and titan dooms come from the R2R_AddCallback_* hooks in our client/cl_player.gnut; game state, the local
// player's titanfalls and the roster are polled. Every entry point catches its own errors: a client script error
// would otherwise drop us from the match.

global function R2R_Stats_Init

const float R2R_STATS_POLL_INTERVAL = 0.5

struct {
	table<int, string> damageSourceNames
	table<int, string> gameStateNames
	table<string, int> roster
	int gameState = -1
	bool gameEnded = false
	entity titanSoul
} file

void function R2R_Stats_Init()
{
	if ( IsLobby() )
		return

	try
	{
		file.damageSourceNames = EnumNames( "eDamageSourceId" )
		file.gameStateNames = EnumNames( "eGameState" )
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] enum lookup failed:", ex )
	}

	R2R_AddCallback_OnEntityKilled( OnEntityKilled )
	R2R_AddCallback_OnTitanKilled( OnTitanKilled )
	thread PollThink()
}

// Script enums live in the const table, so their names can be looked up by value (e.g. damage source -> weapon)
table<int, string> function EnumNames( string enumName )
{
	table<int, string> names
	foreach ( name, value in expect table( getconsttable()[ enumName ] ) )
		names[ expect int( value ) ] <- expect string( name )
	return names
}

string function GameStateName( int state )
{
	return ( state in file.gameStateNames ) ? file.gameStateNames[ state ] : string( state )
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
		state = GameStateName( file.gameState ),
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
	Append( { event = "game_state", state = GameStateName( state ) } )

	if ( file.gameEnded )
		return

	if ( ( state == eGameState.WinnerDetermined && !IsRoundBased() ) || state == eGameState.Epilogue || state == eGameState.Postmatch )
	{
		file.gameEnded = true
		LogGameEnd()
	}
}

// Win/loss by team score: ours vs the best other team (works for two teams and FFA)
void function LogGameEnd()
{
	entity player = GetLocalClientPlayer()
	int team = player.GetTeam()
	int scoreUs = GameRules_GetTeamScore( team )
	int scoreThem = 0
	if ( IsFFAGame() )
	{
		foreach ( p in GetPlayerArray() )
		{
			if ( p.GetTeam() != team && GameRules_GetTeamScore( p.GetTeam() ) > scoreThem )
				scoreThem = GameRules_GetTeamScore( p.GetTeam() )
		}
	}
	else
	{
		scoreThem = GameRules_GetTeamScore( team == TEAM_IMC ? TEAM_MILITIA : TEAM_IMC )
	}

	string result = "draw"
	if ( scoreUs > scoreThem )
		result = "win"
	else if ( scoreUs < scoreThem )
		result = "loss"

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

	Append( {
		event = "game_end",
		result = result,
		score_us = scoreUs,
		score_them = scoreThem,
		scoreboard = scoreboard
	} )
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
