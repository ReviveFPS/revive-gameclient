// R2Revive.Stats: appends one JSON line per match event to <profile>/stats/r2revive_stats.jsonl via the native
// R2R_StatsAppend (primedev/r2revive/statslog.cpp), which adds the timestamp and session id.
// Kills, titan dooms and hits between the local player and other players come from the R2R_AddCallback_* hooks in our
// client/cl_player.gnut and client/cl_damage_indicator.gnut; game state, scores, titans, assists and the roster are
// polled. Every entry point catches its own errors: a client script error would otherwise drop us from the match.

global function R2R_Stats_Init

const int R2R_STATS_SCHEMA = 3 // 3: `clock` on match lines
const float R2R_STATS_POLL_INTERVAL = 0.5
const float R2R_STATS_SCORE_INTERVAL = 5.0
const float R2R_STATS_ENGAGEMENT_WINDOW = 8.0 // hits further apart than this start a new fight with that player
const float R2R_STATS_TITANFALL_MIN_GAP = 1.0 // shorter gaps without a titan are embark blips, not a new titanfall
const float R2R_STATS_TITANFALL_MIN_REPEAT = 15.0 // closer is one titan seen twice: real gaps were 8 s or less, or 40 s or more
const float R2R_STATS_EMBARK_RANGE = 400.0
const float R2R_STATS_EMBARK_MEMORY = 1.0 // the kill can clear the victim's embark state before the event reaches us
const float R2R_STATS_RIDE_MEMORY = 1.0 // likewise for the titan or dropship the victim was attached to
const float R2R_STATS_RIDE_OFFSET_MAX = 150.0 // an attached position is this close to 0 0 0; the longest seen was about 95
const float R2R_STATS_EJECT_WINDOW = 1.0 // how soon after being in a titan a launch counts as an eject
const float R2R_STATS_EJECT_MIN_SPEED = 500.0 // upward; the server launches at 1500+, a normal disembark has no launch
const float R2R_STATS_EJECT_MIN_RISE = 200.0 // in case another player's velocity doesn't reach this client

struct {
	table<int, string> damageSourceNames
	table<int, string> gameStateNames
	table<string, int> roster
	table<string, string> playerIds
	int gameState = -1
	bool gameEnded = false
	float nextScoreTime = 0.0
	string lastScore = ""
	table<string, int> assists
	table<string, float> noTitanSince // negative while the player has a titan
	table<string, float> lastTitanfallTime
	table<string, float> embarkingAt
	table<string, entity> ride // what each pilot was last attached to (a titan they rodeo, a dropship)
	table<string, vector> ridePos
	table<string, float> rideTime
	table<string, float> lastTitanTime
	table<string, float> lastTitanZ
	table<string, bool> ejecting
	bool inTitan = false
	bool titanInbound = false
	table<string, string> firstHitBy
	table<string, float> lastHitTime
} file

void function R2R_Stats_Init()
{
	if ( IsLobby() )
	{
		// There's no event for leaving a match, and this script is gone by then; back in the lobby, the match before
		// is over, finished or left. Readers end the last game here (the launcher's Stats page).
		try
		{
			// A game left part way has its accuracy summary still staged: it belongs to that game, before this line
			R2R_AccuracyFlush()
		}
		catch ( flushEx ) // a second "ex" in this block won't compile
		{
			printt( "[R2Revive.Stats] accuracy flush failed:", flushEx )
		}

		try
		{
			Append( { event = "lobby" } )
		}
		catch ( ex )
		{
			printt( "[R2Revive.Stats] lobby event failed:", ex )
		}
		return
	}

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
	R2R_AddCallback_OnPlayerDidDamage( OnPlayerDidDamage )
	R2R_AddCallback_OnLocalPlayerTookDamage( OnLocalPlayerTookDamage )
	R2R_Accuracy_Start() // r2revive_accuracy.nut; catches its own errors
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
		table event = KillEvent( "kill", attacker, victim, scriptDamageType, damageSourceId )
		AddFirstHit( event, attacker, victim )
		if ( IsGoose( attacker, victim ) )
			event[ "goose" ] <- true
		Append( event )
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
	AddEntityInfo( event, "attacker", attacker )
	AddEntityInfo( event, "victim", victim )
	return event
}

// Team, position and, for players, view angles and whether they were getting into their titan.
// Catches its own errors so a problem reading these can't lose the kill itself.
void function AddEntityInfo( table event, string prefix, entity ent )
{
	if ( !IsValid( ent ) )
		return

	try
	{
		entity player = ent
		if ( ent.IsTitan() && !ent.IsPlayer() )
			player = ent.GetBossPlayer() // auto-titans go by their owner, as in EntityName
		if ( IsValid( player ) && player.IsPlayer() )
			AddPlayerId( event, prefix + "_id", player )

		event[ prefix + "_team" ] <- ent.GetTeam()
		AddEntityPosition( event, prefix, ent )
		if ( ent.IsPlayer() )
		{
			vector angles = ent.EyeAngles()
			event[ prefix + "_pitch" ] <- int( angles.x )
			event[ prefix + "_yaw" ] <- int( angles.y )
			if ( WasEmbarking( ent ) )
				event[ prefix + "_embarking" ] <- true
		}
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] entity info failed:", ex )
	}
}

// While something is attached to a titan or dropship, this client can report its position relative to that instead of the
// map: a rodeoing pilot killed anywhere showed up beside 0 0 0. Those get the position of what they were attached to, and
// <prefix>_riding. The servers read map positions either way.
void function AddEntityPosition( table event, string prefix, entity ent )
{
	vector origin = ent.GetOrigin()
	if ( Length( origin ) < R2R_STATS_RIDE_OFFSET_MAX && ( ent.IsPlayer() || ent.IsNPC() ) )
	{
		vector ridePos = RidePosition( ent, origin )
		// A ride that is itself near 0 0 0 can't be told apart, and there the error is small
		if ( Distance( ridePos, origin ) > R2R_STATS_RIDE_OFFSET_MAX * 2.0 )
		{
			origin = ridePos
			event[ prefix + "_riding" ] <- true
		}
	}
	AddPosition( event, prefix + "_", origin )
}

// Where the thing `ent` is attached to is, or was up to a moment ago; `fallback` when it isn't attached to anything
vector function RidePosition( entity ent, vector fallback )
{
	entity ride = ent.GetParent()
	if ( IsValid( ride ) )
		return ride.GetOrigin()

	if ( !ent.IsPlayer() )
		return fallback

	string name = ent.GetPlayerName()
	if ( !( name in file.rideTime ) || Time() - file.rideTime[ name ] > R2R_STATS_RIDE_MEMORY )
		return fallback

	if ( IsValid( file.ride[ name ] ) )
		return file.ride[ name ].GetOrigin()
	return file.ridePos[ name ] // destroyed along with the pilot
}

// Remembers what each pilot is attached to, since dying detaches them
void function PollRides()
{
	foreach ( p in GetPlayerArray() )
	{
		if ( p.IsTitan() || !IsAlive( p ) )
			continue

		entity ride = p.GetParent()
		if ( !IsValid( ride ) )
			continue

		string name = p.GetPlayerName()
		file.ride[ name ] <- ride
		file.ridePos[ name ] <- ride.GetOrigin()
		file.rideTime[ name ] <- Time()
	}
}

void function AddPlayerId( table event, string key, entity player )
{
	string id = PlayerId( player )
	if ( id != "" )
		event[ key ] <- id
}

// The player's account id, or "" if this client can't read it. Remembered by name so it's still known when they leave.
string function PlayerId( entity player )
{
	string name = player.GetPlayerName()
	if ( name in file.playerIds )
		return file.playerIds[ name ]

	try
	{
		var uid = R2R_GetPlayerUID( player )
		if ( uid == null || uid == "" )
			return ""

		string id = expect string( uid )
		if ( name != "unconnected" )
			file.playerIds[ name ] <- id
		return id
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] player id failed:", ex )
	}

	return ""
}

// Separate fields because the compiler won't put a typed array in a table value
void function AddPosition( table event, string prefix, vector position )
{
	event[ prefix + "x" ] <- int( position.x )
	event[ prefix + "y" ] <- int( position.y )
	event[ prefix + "z" ] <- int( position.z )
}

// Who landed the first hit of the fight that just ended, for kills and deaths of the local player against another player
void function AddFirstHit( table event, entity attacker, entity victim )
{
	entity localPlayer = GetLocalClientPlayer()
	entity opponent
	if ( victim == localPlayer )
		opponent = attacker
	else if ( attacker == localPlayer )
		opponent = victim

	if ( !IsValid( opponent ) || !opponent.IsPlayer() )
		return

	string name = opponent.GetPlayerName()
	if ( !( name in file.lastHitTime ) || Time() - file.lastHitTime[ name ] > R2R_STATS_ENGAGEMENT_WINDOW )
		return

	event[ "first_hit" ] <- file.firstHitBy[ name ]
	file.lastHitTime[ name ] <- -1000.0 // the fight is over
}

// A goose: a player or titan killing a pilot who has ejected and hasn't landed yet
bool function IsGoose( entity attacker, entity victim )
{
	if ( !IsValid( attacker ) || attacker == victim || !( attacker.IsPlayer() || attacker.IsTitan() ) )
		return false

	if ( !victim.IsPlayer() || victim.IsTitan() )
		return false

	string name = victim.GetPlayerName()
	if ( !( name in file.ejecting ) || !file.ejecting[ name ] || victim.IsOnGround() )
		return false

	return true
}

void function OnPlayerDidDamage( entity victim )
{
	try
	{
		if ( victim.IsPlayer() && victim != GetLocalClientPlayer() )
			NoteHit( victim.GetPlayerName(), "me" )
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] did damage failed:", ex )
	}
}

void function OnLocalPlayerTookDamage( entity attacker )
{
	try
	{
		if ( IsValid( attacker ) && attacker.IsPlayer() && attacker != GetLocalClientPlayer() )
			NoteHit( attacker.GetPlayerName(), "them" )
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] took damage failed:", ex )
	}
}

void function NoteHit( string name, string by )
{
	float now = Time()
	if ( !( name in file.lastHitTime ) || now - file.lastHitTime[ name ] > R2R_STATS_ENGAGEMENT_WINDOW )
		file.firstHitBy[ name ] <- by
	file.lastHitTime[ name ] <- now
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

		RunPoll( PollGameState )
		RunPoll( PollScore )
		RunPoll( PollTitans )
		RunPoll( PollRides )
		RunPoll( PollLocalTitan )
		RunPoll( PollAssists )
		RunPoll( PollRoster )
	}
}

// Separately, so one failing poll can't stop the others
void function RunPoll( void functionref() poll )
{
	try
	{
		poll()
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] poll failed:", ex )
	}
}

void function LogGameStart()
{
	entity player = GetLocalClientPlayer()

	array<table> players
	foreach ( p in GetPlayerArray() )
	{
		table row = { name = p.GetPlayerName(), team = p.GetTeam() }
		AddPlayerId( row, "id", p )
		players.append( row )
		file.roster[ p.GetPlayerName() ] <- p.GetTeam()
	}

	file.gameState = GetGameState()

	table event = {
		event = "game_start",
		schema = R2R_STATS_SCHEMA,
		source = "client",
		map = GetMapName(),
		mode = GAMETYPE,
		playlist = GetCurrentPlaylistName(), // "private_match" for a custom game
		team = player.GetTeam(),
		state = GameStateName( file.gameState ),
		players = players
	}
	event[ "local" ] <- player.GetPlayerName()
	AddPlayerId( event, "local_id", player )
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
		try
		{
			LogGameEnd()
		}
		catch ( ex )
		{
			printt( "[R2Revive.Stats] game_end failed:", ex )
		}
		R2R_Accuracy_End() // the accuracy line, after game_end; catches its own errors
	}
}

// Team scores and titans in play, when they change. There's no event for leaving a match, so the last of these is the
// score when you left, at most one interval old; the `lobby` line written on getting back says the match is over. The game state is -1 and the scores aren't valid until the match syncs.
void function PollScore()
{
	if ( GetGameState() < 0 || Time() < file.nextScoreTime )
		return

	entity player = GetLocalClientPlayer()
	int team = player.GetTeam()
	if ( team != TEAM_IMC && team != TEAM_MILITIA && !IsFFAGame() )
		return

	file.nextScoreTime = Time() + R2R_STATS_SCORE_INTERVAL

	int scoreUs = GameRules_GetTeamScore( team )
	int scoreThem = ScoreThem( team )
	int titansUs = 0
	int titansThem = 0
	foreach ( p in GetPlayerArray() )
	{
		if ( !HasTitan( p ) )
			continue

		if ( p.GetTeam() == team )
			titansUs++
		else
			titansThem++
	}

	string score = "" + scoreUs + "/" + scoreThem + "/" + titansUs + "/" + titansThem
	if ( score == file.lastScore )
		return

	file.lastScore = score
	Append( { event = "score", score_us = scoreUs, score_them = scoreThem, titans_us = titansUs, titans_them = titansThem } )
}

// The best other team's score (works for two teams and FFA)
int function ScoreThem( int team )
{
	if ( !IsFFAGame() )
		return GameRules_GetTeamScore( team == TEAM_IMC ? TEAM_MILITIA : TEAM_IMC )

	int best = 0
	foreach ( p in GetPlayerArray() )
	{
		if ( p.GetTeam() != team && GameRules_GetTeamScore( p.GetTeam() ) > best )
			best = GameRules_GetTeamScore( p.GetTeam() )
	}
	return best
}

// Win/loss by team score: ours vs the best other team
void function LogGameEnd()
{
	entity player = GetLocalClientPlayer()
	int team = player.GetTeam()
	int scoreUs = GameRules_GetTeamScore( team )
	int scoreThem = ScoreThem( team )

	string result = "draw"
	if ( scoreUs > scoreThem )
		result = "win"
	else if ( scoreUs < scoreThem )
		result = "loss"

	array<table> scoreboard
	foreach ( p in GetPlayerArray() )
	{
		table row = {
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
		}
		AddPlayerId( row, "id", p )
		scoreboard.append( row )
	}

	Append( {
		event = "game_end",
		result = result,
		score_us = scoreUs,
		score_them = scoreThem,
		scoreboard = scoreboard
	} )
}

bool function HasTitan( entity player )
{
	return player.IsTitan() || IsValid( player.GetPetTitan() )
}

bool function IsEmbarking( entity player )
{
	if ( player.IsTitan() || !player.ContextAction_IsBusy() )
		return false

	entity titan = player.GetPetTitan()
	return IsValid( titan ) && Distance( player.GetOrigin(), titan.GetOrigin() ) < R2R_STATS_EMBARK_RANGE
}

bool function WasEmbarking( entity player )
{
	if ( IsEmbarking( player ) )
		return true

	string name = player.GetPlayerName()
	return ( name in file.embarkingAt ) && Time() - file.embarkingAt[ name ] < R2R_STATS_EMBARK_MEMORY
}

// A titanfall is a player going from no titan to having one, in it or as an auto-titan, only while the match is in play.
// A brief gap doesn't count, and neither does already having a titan when we first see the player.
void function PollTitans()
{
	float now = Time()
	foreach ( p in GetPlayerArray() )
	{
		string name = p.GetPlayerName()
		if ( IsEmbarking( p ) )
			file.embarkingAt[ name ] <- now

		UpdateEjecting( p, name, now )

		if ( !HasTitan( p ) )
		{
			if ( !( name in file.noTitanSince ) || file.noTitanSince[ name ] < 0.0 )
				file.noTitanSince[ name ] <- now
			continue
		}

		if ( ( name in file.noTitanSince ) && file.noTitanSince[ name ] >= 0.0 && now - file.noTitanSince[ name ] >= R2R_STATS_TITANFALL_MIN_GAP && GamePlayingOrSuddenDeath()
			&& ( !( name in file.lastTitanfallTime ) || now - file.lastTitanfallTime[ name ] >= R2R_STATS_TITANFALL_MIN_REPEAT ) )
		{
			file.lastTitanfallTime[ name ] <- now
			table event = { event = "titanfall", player = name, team = p.GetTeam() }
			AddPosition( event, "", p.GetOrigin() )
			event[ "local" ] <- SelfRole( p )
			AddPlayerId( event, "id", p )
			Append( event )
		}
		file.noTitanSince[ name ] <- -1.0
	}
}

// Follows the server's EjectFlightTracker, whose flag the client can't read: a pilot is ejecting from being launched out
// of a titan until they land or board something. Being sampled, the landing can be up to one poll late.
void function UpdateEjecting( entity player, string name, float now )
{
	vector origin = player.GetOrigin()
	if ( player.IsTitan() )
	{
		file.lastTitanTime[ name ] <- now
		file.lastTitanZ[ name ] <- origin.z
		file.ejecting[ name ] <- false
		return
	}

	if ( !IsAlive( player ) || player.IsOnGround() || IsValid( player.GetParent() ) )
	{
		file.ejecting[ name ] <- false
		return
	}

	if ( !( name in file.lastTitanTime ) || now - file.lastTitanTime[ name ] > R2R_STATS_EJECT_WINDOW || file.ejecting[ name ] )
		return

	vector velocity = player.GetVelocity()
	if ( velocity.z < R2R_STATS_EJECT_MIN_SPEED && origin.z - file.lastTitanZ[ name ] < R2R_STATS_EJECT_MIN_RISE )
		return

	file.ejecting[ name ] <- true

	table event = { event = "eject", player = name, team = player.GetTeam() }
	AddPosition( event, "", origin )
	event[ "local" ] <- SelfRole( player )
	AddPlayerId( event, "id", player )
	Append( event )
}

// The local player's titan: called in (inbound), then getting in and out of it. Dying between titan_call and embark is a
// death before getting into the titan.
void function PollLocalTitan()
{
	entity player = GetLocalClientPlayer()
	if ( !IsValid( player ) )
		return

	var impactTime = player.GetHotDropImpactTime()
	bool inbound = false
	if ( impactTime )
		inbound = true

	if ( inbound && !file.titanInbound )
		LogLocalTitanEvent( "titan_call", player )
	file.titanInbound = inbound

	bool inTitan = player.IsTitan()
	if ( inTitan != file.inTitan )
	{
		file.inTitan = inTitan
		LogLocalTitanEvent( inTitan ? "embark" : "disembark", player )
	}
}

void function LogLocalTitanEvent( string kind, entity player )
{
	table event = { event = kind }
	AddPosition( event, "", player.GetOrigin() )
	Append( event )
}

// The kill feed doesn't say who assisted, so log each player's assist count going up. Counts already there when we first
// see a player aren't logged.
void function PollAssists()
{
	foreach ( p in GetPlayerArray() )
	{
		string name = p.GetPlayerName()
		var stat = p.GetPlayerGameStat( PGS_ASSISTS )
		int total = expect int( stat )
		if ( ( name in file.assists ) && total > file.assists[ name ] )
		{
			table event = { event = "assist", name = name, team = p.GetTeam(), total = total }
			event[ "local" ] <- SelfRole( p )
			AddPlayerId( event, "id", p )
			Append( event )
		}
		file.assists[ name ] <- total
	}
}

string function SelfRole( entity player )
{
	return player == GetLocalClientPlayer() ? "self" : ""
}

void function PollRoster()
{
	table<string, int> current
	foreach ( p in GetPlayerArray() )
	{
		string name = p.GetPlayerName()
		current[ name ] <- p.GetTeam()
		if ( !( name in file.roster ) )
		{
			table event = { event = "player_join", name = name, team = p.GetTeam() }
			AddPlayerId( event, "id", p )
			Append( event )
		}
	}

	foreach ( name, team in file.roster )
	{
		if ( !( name in current ) )
		{
			table event = { event = "player_leave", name = name, team = team }
			if ( name in file.playerIds )
				event[ "id" ] <- file.playerIds[ name ]
			Append( event )
		}
	}

	file.roster = current
}

void function Append( table event )
{
	AddClock( event )
	R2R_StatsAppend( EncodeJSON( event ) )
}

// `clock`: seconds since play started by the match's own clock (the server's gameStartTime), so a reader can place a
// late join at its real point in the match; the line's `ts` is only when this client heard about it. Left out before
// play starts and in the lobby. Catches its own errors so a problem here can't lose the line.
void function AddClock( table event )
{
	try
	{
		if ( IsLobby() || GetGameState() < eGameState.Playing || level.nv.gameStartTime == null )
			return

		// As in the stock typed cl_classic_mp.gnut: a method call on a var (.tofloat()) only compiles in untyped files.
		float clock = Time() - expect float( level.nv.gameStartTime )
		if ( clock >= 0.0 )
			event[ "clock" ] <- floor( clock * 10.0 + 0.5 ) / 10.0
	}
	catch ( ex )
	{
		printt( "[R2Revive.Stats] clock failed:", ex )
	}
}
