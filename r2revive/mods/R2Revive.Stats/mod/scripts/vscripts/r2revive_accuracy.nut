// R2Revive accuracy: the local player's shots and hits per weapon, in both modes. On an EA server they are the only shots
// this client can see, and Revive's servers leave them to it, so this is never about anyone else.
// The same file in R2Revive.Stats (EA mode) and R2Revive.Client (Revive mode).
// - A shot is one unit of ammo leaving the active main weapon, read every frame: half the guns fire from engine code,
//   with no script callback on the client. A burst is several shots; a shotgun blast is one.
// - A hit is a damage event the server sends for the hit marker. A shotgun shot is a hit if any pellet hit, and a splash
//   weapon's shot if it damaged anything: their damage events close together are one shot (GroupWindow), and each kind
//   of target counts once for it.
// - Misses are shots minus shots that hit; a miss has no target.
// Only while the match is in play (evac never counts). The counts per weapon are staged every second as one `accuracy`
// object and go out at the end of the game, or, when the game was left, back in the lobby or at the next game's start.
// EA mode: out is a line in the stats log, staged is stats/accuracy_pending.json, and every shot and hit is also a line in
// <profile>/stats/shots_current.jsonl, which holds the current game only (statslog.cpp).
// Revive mode: out is to Revive, staged is in memory, and nothing is written to disk (accuracyupload.cpp).

global function R2R_Accuracy_Start
global function R2R_Accuracy_End

const int R2R_ACC_SCHEMA = 6 // 1 and 2 counted no hit from a projectile (the launcher shows those weapons as shots only); 4 adds ranges; 5 caps shots hit at shots and widens the aim cone by range; 6 ranges count pilots only
const float R2R_ACC_STAGE_INTERVAL = 1.0
const int R2R_ACC_MAX_SHOTS_PER_FRAME = 4 // more ammo gone in one frame is one special shot, such as Legion's Power Shot
const int R2R_ACC_MAX_ERRORS_PRINTED = 5
const int R2R_ACC_MAX_ERRORS_RAW = 40

// Kinds of target
const int R2R_ACC_PILOT = 0
const int R2R_ACC_TITAN = 1 // a player in their titan
const int R2R_ACC_AUTO_TITAN = 2 // a player's titan on its own
const int R2R_ACC_AI = 3
const int R2R_ACC_OTHER = 4 // holo decoys, dropships, anything else

// Counts per weapon, by slot
const int R2R_ACC_SHOTS = 0
const int R2R_ACC_SHOTS_HIT = 1
const int R2R_ACC_PILOT_HITS = 2
const int R2R_ACC_PILOT_HEAD = 3
const int R2R_ACC_TITAN_HITS = 4
const int R2R_ACC_TITAN_CRIT = 5
const int R2R_ACC_AUTO_TITAN_HITS = 6
const int R2R_ACC_AUTO_TITAN_CRIT = 7
const int R2R_ACC_AI_HITS = 8
const int R2R_ACC_AI_HEAD = 9
const int R2R_ACC_OTHER_HITS = 10
// Then per range: shots, shots that hit, headshots (pilots and AI)
const int R2R_ACC_RANGE_BASE = 11
const int R2R_ACC_SLOTS = 23

// Ranges. A shot's range is that of the enemy nearest the crosshair, if one is close enough to it; a hit's is its own
// distance, and moves its shot there. A shot with no enemy near the crosshair is "none".
const int R2R_ACC_RANGE_SHORT = 0
const int R2R_ACC_RANGE_MEDIUM = 1
const int R2R_ACC_RANGE_LONG = 2
const int R2R_ACC_RANGE_NONE = 3
const int R2R_ACC_RANGES = 4
const float R2R_ACC_SHORT_M = 15.0
const float R2R_ACC_LONG_M = 40.0
const float R2R_ACC_METERS_PER_UNIT = 0.0254
// An enemy this close to the crosshair (degrees from its edge) is the shot's target, wider the nearer it is (5 deg
// alone left a third of CAR shots in no range). The raw file keeps the angle of any visible enemy
// within R2R_ACC_AIM_LOGGED
const float R2R_ACC_CONE_SHORT = 20.0
const float R2R_ACC_CONE_MEDIUM = 10.0
const float R2R_ACC_CONE_LONG = 5.0
const float R2R_ACC_AIM_LOGGED = 20.0
const float R2R_ACC_PILOT_RADIUS = 20.0 // rough half-widths, in game units, for the edge of a target
const float R2R_ACC_TITAN_RADIUS = 80.0

struct AimTarget
{
	bool found = false
	float angle = 180.0
	float meters = 0.0
	bool targeted = false // an enemy within its range's cone: the nearest such to the crosshair sets the shot's range
	float targetAngle = 180.0
	float targetMeters = 0.0
}

struct {
	bool counting = false // from the start of the game until its end
	bool raw = false // every shot and hit is also a line in the shots file (EA mode)
	table< string, array<int> > counts
	bool dirty = false
	float nextStageTime = 0.0
	entity shotWeapon
	int shotAmmo = 0
	string lastShotName = "" // the main weapon that fired last, and when: kept with skipped hits in the raw file
	float lastShotTime = 0.0
	table<string, int> lastShotRange // by weapon: the range its last shot was counted in
	table<string, int> unhit // by weapon: shots fired that no hit has been credited to yet, so shots hit never pass shots
	// For weapons whose shot can do damage several times: when that shot's first hit came, and the kinds of target
	// (one bit each) whose hit, and headshot or crit, it has already counted
	table<string, float> groupTime
	table<string, int> groupKinds
	table<string, int> groupMarks
	table<string, int> errors // by what failed
} file

// At the start of a game, before its game_start line
void function R2R_Accuracy_Start()
{
	try
	{
		// A summary still staged is from a game that was left without getting back to the lobby: it goes before this one
		R2R_AccuracyFlush()
		file.raw = R2R_ShotsBegin()
		file.counting = true
		R2R_AddCallback_OnPlayerDidDamageParams( OnAccuracyDamage )
		thread ShotThink()
	}
	catch ( ex )
	{
		NoteError( "start", ex )
	}
}

// At the end of the game, after its game_end line
void function R2R_Accuracy_End()
{
	try
	{
		if ( !file.counting )
			return

		file.counting = false
		Stage( true )
		R2R_AccuracyFlush()
	}
	catch ( ex )
	{
		NoteError( "end", ex )
	}
}

bool function Counting()
{
	return file.counting && GamePlayingOrSuddenDeath()
}

void function ShotThink()
{
	while ( true )
	{
		WaitFrame()

		try
		{
			PollShots()
			R2R_Probe_Think( GetLocalClientPlayer() ) // debug probe, temporary
			if ( file.dirty && file.counting && Time() >= file.nextStageTime )
				Stage( false )
		}
		catch ( ex )
		{
			NoteError( "shots", ex )
		}
	}
}

// The active main weapon's ammo going down is shots fired. A new weapon, a reload or ammo coming back only moves the mark.
void function PollShots()
{
	entity player = GetLocalClientPlayer()
	entity weapon
	// Not during a kill replay: its player is not the local one, and the weapon calls fail ("Cannot be called on
	// non-local players")
	if ( IsValid( player ) && IsAlive( player ) && !IsWatchingKillReplay() )
		weapon = player.GetActiveWeapon()

	if ( !IsValid( weapon ) || weapon.IsWeaponOffhand() || weapon.GetWeaponOwner() != player )
	{
		file.shotWeapon = null
		return
	}

	int ammo = AmmoOf( weapon )
	if ( weapon != file.shotWeapon || weapon.IsReloading() || ammo >= file.shotAmmo )
	{
		file.shotWeapon = weapon
		file.shotAmmo = ammo
		return
	}

	int used = file.shotAmmo - ammo
	file.shotAmmo = ammo

	int perShot = weapon.GetAmmoPerShot()
	int shots = perShot > 1 ? used / perShot : used
	if ( shots < 1 )
		shots = 1
	if ( shots > R2R_ACC_MAX_SHOTS_PER_FRAME )
		shots = 1

	AimTarget aim
	try
	{
		aim = FindAimTarget( player )
	}
	catch ( aimEx )
	{
		NoteError( "aim", aimEx )
	}

	NoteShots( weapon.GetWeaponClassName(), shots, used, aim )
}

// The clip, or for a weapon without one (the Charge Rifle) its ammo
int function AmmoOf( entity weapon )
{
	if ( weapon.GetWeaponPrimaryClipCountMax() > 0 )
		return weapon.GetWeaponPrimaryClipCount()
	return weapon.GetWeaponPrimaryAmmoCount()
}

void function NoteShots( string name, int shots, int ammoUsed, AimTarget aim )
{
	file.lastShotName = name
	file.lastShotTime = Time()
	int range = aim.targeted ? RangeOf( aim.targetMeters ) : R2R_ACC_RANGE_NONE
	file.lastShotRange[ name ] <- range
	file.unhit[ name ] <- Unhit( name ) + shots

	bool counted = Counting()
	if ( counted )
	{
		array<int> c = Counts( name )
		c[ R2R_ACC_SHOTS ] += shots
		c[ RangeSlot( range, 0 ) ] += shots
		file.dirty = true
	}

	table line = { t = RawTime(), w = name, n = shots, p = counted ? 1 : 0 }
	if ( ammoUsed != shots )
		line[ "ammo" ] <- ammoUsed
	if ( aim.found )
	{
		line[ "a" ] <- floor( aim.angle * 10.0 + 0.5 ) / 10.0 // degrees from the nearest visible enemy's edge
		line[ "r" ] <- floor( aim.meters + 0.5 ) // its distance, meters
	}
	WriteRaw( line )
}

void function OnAccuracyDamage( PlayerDidDamageParams params )
{
	try
	{
		NoteAccuracyHit( params )
	}
	catch ( ex )
	{
		NoteError( "hit", ex )
	}
}

void function NoteAccuracyHit( PlayerDidDamageParams params )
{
	entity player = GetLocalClientPlayer()
	entity weapon = params.weapon
	entity victim = params.victim
	if ( !IsValid( player ) || !IsValid( victim ) || victim == player )
		return

	// Main weapons only: no melee, ordnance, abilities or cores, and nothing your auto-titan did. A projectile's hit (the
	// 40mm, the Thunderbolt, launchers) seems to carry the projectile in place of the gun (schema 1 counted none of
	// them): the projectile names its weapon, which must be one of yours that is not an offhand.
	string skip = ""
	string name = ""
	bool projectile = false
	string weaponClass = IsValid( weapon ) ? weapon.GetClassName() : ""
	if ( !IsValid( weapon ) )
	{
		// Projectile hits come with no weapon (seen in testing), as do grenades, abilities, cores and burns. Yours
		// land soon after your last main-weapon shot, with that weapon still in hand: 40mm 0.07-0.16 s, Thunderbolt up
		// to 0.8 s; the others come with an offhand in hand or seconds later.
		skip = "no_weapon"
		entity active = player.GetActiveWeapon()
		if ( file.lastShotName != "" && IsValid( active ) && !active.IsWeaponOffhand()
			&& active.GetWeaponClassName() == file.lastShotName
			&& Time() - file.lastShotTime <= FlightWindow( file.lastShotName ) )
		{
			skip = ""
			projectile = true
			name = file.lastShotName
		}
	}
	else if ( weaponClass != "weaponx" )
	{
		projectile = true
		name = weapon.ProjectileGetWeaponClassName()
		if ( weapon.GetOwner() != player )
			skip = "owner"
		else if ( !IsMainWeaponName( player, name ) )
			skip = "offhand"
	}
	else
	{
		name = weapon.GetWeaponClassName()
		if ( weapon.IsWeaponOffhand() )
			skip = "offhand"
		else if ( weapon.GetWeaponOwner() != player )
			skip = "owner"
	}
	if ( skip == "" && ( params.damageType & DF_MELEE ) != 0 )
		skip = "melee"
	if ( skip != "" )
	{
		NoteSkippedHit( skip, params, player, weapon, weaponClass, name, victim )
		return
	}

	int kind = TargetKind( victim )
	int bit = 1 << kind
	bool mark = IsMark( kind, params.damageType )

	// Each shot is credited with one hit at most. A hit that would start a new shot when every shot fired already has
	// one is not that weapon's: with no weapon named it is a burn tick or a stray (in testing, thermite ticks every 0.2 s
	// with the Thunderbolt in hand made 8 hit shots of 7); named, it still counts its target but not another shot
	float window = GroupWindow( name, params.damageType )
	float now = Time()
	bool inGroup = window >= 0.0 && ( name in file.groupTime ) && now - file.groupTime[ name ] <= window
	bool spare = Unhit( name ) > 0
	if ( !inGroup && !spare && !IsValid( weapon ) )
	{
		NoteSkippedHit( "no_shot", params, player, weapon, weaponClass, name, victim )
		return
	}

	bool newShot = !inGroup && spare
	bool newKind = true
	bool newMark = mark
	if ( newShot )
		file.unhit[ name ] = Unhit( name ) - 1
	if ( window >= 0.0 )
	{
		if ( inGroup )
		{
			newKind = ( file.groupKinds[ name ] & bit ) == 0
			newMark = mark && ( file.groupMarks[ name ] & bit ) == 0
		}
		else
		{
			file.groupTime[ name ] <- now
			file.groupKinds[ name ] <- 0
			file.groupMarks[ name ] <- 0
		}

		file.groupKinds[ name ] = file.groupKinds[ name ] | bit
		if ( mark )
			file.groupMarks[ name ] = file.groupMarks[ name ] | bit
	}

	bool counted = Counting()
	if ( counted )
	{
		array<int> c = Counts( name )
		if ( newShot )
			c[ R2R_ACC_SHOTS_HIT ]++
		if ( newKind )
			c[ HitsSlot( kind ) ]++
		if ( newMark )
			c[ MarkSlot( kind ) ]++
		if ( newShot )
		{
			// Ranges count pilots only. A hit on a pilot has its own distance as its range, and the shot that made it
			// moves there if the crosshair had put it elsewhere; a shot that hit something else is in no range
			int range = kind == R2R_ACC_PILOT ? RangeOf( params.distanceFromAttackOrigin * R2R_ACC_METERS_PER_UNIT ) : R2R_ACC_RANGE_NONE
			int shotRange = ( name in file.lastShotRange ) ? file.lastShotRange[ name ] : range
			if ( shotRange != range && c[ RangeSlot( shotRange, 0 ) ] > 0 )
			{
				c[ RangeSlot( shotRange, 0 ) ]--
				c[ RangeSlot( range, 0 ) ]++
			}
			if ( kind == R2R_ACC_PILOT )
			{
				c[ RangeSlot( range, 1 ) ]++
				if ( mark )
					c[ RangeSlot( range, 2 ) ]++
			}
		}
		file.dirty = true
	}

	table line = { t = RawTime(), w = name, k = KindName( kind ), d = int( params.damageAmount ), p = counted ? 1 : 0 }
	line[ "r" ] <- floor( params.distanceFromAttackOrigin * R2R_ACC_METERS_PER_UNIT + 0.5 ) // the hit's distance, meters
	R2R_Probe_Tag( line, params.damagePosition ) // debug probe, temporary
	if ( mark )
		line[ "m" ] <- 1 // headshot on a pilot or AI, crit on a titan
	if ( inGroup )
		line[ "g" ] <- 1 // the same shot as an earlier hit
	else if ( !newShot )
		line[ "extra" ] <- 1 // every shot fired already had its hit
	if ( projectile )
		line[ "proj" ] <- 1 // named by the projectile
	WriteRaw( line )
}

int function Unhit( string name )
{
	return ( name in file.unhit ) ? file.unhit[ name ] : 0
}

float function ConeOf( int range )
{
	if ( range == R2R_ACC_RANGE_SHORT )
		return R2R_ACC_CONE_SHORT
	if ( range == R2R_ACC_RANGE_MEDIUM )
		return R2R_ACC_CONE_MEDIUM
	return R2R_ACC_CONE_LONG
}

int function RangeOf( float meters )
{
	if ( meters < R2R_ACC_SHORT_M )
		return R2R_ACC_RANGE_SHORT
	if ( meters < R2R_ACC_LONG_M )
		return R2R_ACC_RANGE_MEDIUM
	return R2R_ACC_RANGE_LONG
}

// what: 0 shots, 1 shots that hit, 2 headshots
int function RangeSlot( int range, int what )
{
	return R2R_ACC_RANGE_BASE + range * 3 + what
}

// The visible enemy nearest the crosshair, within R2R_ACC_AIM_LOGGED degrees of its edge, and the nearest within its
// range's cone (players, titans and AI, as the game's own depth of field finds them)
AimTarget function FindAimTarget( entity player )
{
	AimTarget best
	int team = player.GetTeam()
	vector eye = player.EyePosition()
	vector forward = player.GetViewForward()

	array<entity> enemies = GetPlayerArrayOfEnemies_Alive( team )
	enemies.extend( GetNPCArrayOfEnemies( team ) )
	foreach ( entity enemy in enemies )
	{
		if ( !IsValid( enemy ) || !IsAlive( enemy ) )
			continue

		vector toEnemy = enemy.GetWorldSpaceCenter() - eye
		float dist = Length( toEnemy )
		if ( dist < 1.0 )
			continue
		float cosine = DotProduct( forward, toEnemy ) / dist
		if ( cosine <= 0.0 )
			continue

		float radius = enemy.IsTitan() ? R2R_ACC_TITAN_RADIUS : R2R_ACC_PILOT_RADIUS
		float angle = acos( clamp( cosine, -1.0, 1.0 ) ) * RAD_TO_DEG - atan( radius / dist ) * RAD_TO_DEG
		if ( angle < 0.0 )
			angle = 0.0
		float meters = dist * R2R_ACC_METERS_PER_UNIT
		bool nearest = angle <= R2R_ACC_AIM_LOGGED && angle < best.angle
		// Ranges are about pilots only: AI and titans at the crosshair leave a shot in no range
		bool target = enemy.IsPlayer() && !enemy.IsTitan() && angle <= ConeOf( RangeOf( meters ) ) && angle < best.targetAngle
		if ( !nearest && !target )
			continue
		if ( !CanSeeEnemy( enemy ) )
			continue

		if ( nearest )
		{
			best.found = true
			best.angle = angle
			best.meters = meters
		}
		if ( target )
		{
			best.targeted = true
			best.targetAngle = angle
			best.targetMeters = meters
		}
	}
	return best
}

// As the game's depth of field checks it (cl_dof.gnut)
bool function CanSeeEnemy( entity enemy )
{
	if ( !enemy.IsPlayer() )
		return enemy.TraceToLocalPlayerSimple() >= 1.0

	TraceResults ornull trace = enemy.TraceToLocalPlayer()
	if ( trace == null )
		return false
	expect TraceResults( trace )
	return trace.fraction >= 1.0
}

// How long after its shot a projectile can still land
float function FlightWindow( string name )
{
	switch ( name )
	{
		case "mp_weapon_arc_launcher":
		case "mp_weapon_rocket_launcher":
		case "mp_weapon_softball":
		case "mp_weapon_mgl":
		case "mp_weapon_smr":
			return 1.5
	}
	return 1.0
}

bool function IsMainWeaponName( entity player, string name )
{
	foreach ( entity mainWeapon in player.GetMainWeapons() )
	{
		if ( IsValid( mainWeapon ) && mainWeapon.GetWeaponClassName() == name )
			return true
	}
	return false
}

// Not counted, only a raw line, to see what these hits are
void function NoteSkippedHit( string reason, PlayerDidDamageParams params, entity player, entity weapon, string weaponClass, string name, entity victim )
{
	table line = {
		t = RawTime(),
		skip = reason,
		k = KindName( TargetKind( victim ) ),
		d = int( params.damageAmount ),
		dt = params.damageType,
		df = params.damageFlags,
		titan = player.IsTitan() ? 1 : 0
	}
	if ( name != "" )
		line[ "w" ] <- name
	if ( weaponClass != "" )
		line[ "cls" ] <- weaponClass
	if ( reason == "owner" && IsValid( weapon ) )
	{
		entity owner = weaponClass == "weaponx" ? weapon.GetWeaponOwner() : weapon.GetOwner()
		if ( IsValid( owner ) )
			line[ "owner" ] <- owner.GetClassName()
	}
	entity active = player.GetActiveWeapon()
	if ( IsValid( active ) )
		line[ "active" ] <- active.GetWeaponClassName()
	R2R_Probe_Tag( line, params.damagePosition ) // debug probe, temporary
	if ( file.lastShotName != "" )
	{
		line[ "last" ] <- file.lastShotName
		line[ "last_age" ] <- floor( ( Time() - file.lastShotTime ) * 100.0 + 0.5 ) / 100.0
	}
	WriteRaw( line )
}

// How long after a shot's first hit its other damage events can come, for weapons whose one shot can do damage several
// times; -1 for weapons where each damage event is its own shot
float function GroupWindow( string name, int damageType )
{
	switch ( name )
	{
		case "mp_weapon_arc_launcher": // Thunderbolt: the ball zaps as it flies
		case "mp_titanweapon_meteor": // T-203: the thermite burns on
			return 0.5

		case "mp_weapon_shotgun":
		case "mp_weapon_shotgun_pistol":
		case "mp_weapon_mastiff":
		case "mp_weapon_doubletake":
		case "mp_titanweapon_leadwall":
		case "mp_titanweapon_particle_accelerator": // Splitter Rifle: a split shot is three bolts
			return 0.1 // pellets can land a server update apart

		case "mp_weapon_epg":
		case "mp_weapon_pulse_lmg":
		case "mp_weapon_softball":
		case "mp_weapon_smr":
		case "mp_weapon_rocket_launcher":
		case "mp_weapon_mgl":
		case "mp_titanweapon_sticky_40mm":
			return 0.0 // one explosion: the same frame
	}

	if ( ( damageType & ( DF_SHOTGUN | DF_EXPLOSION ) ) != 0 )
		return 0.0

	return -1.0
}

int function TargetKind( entity victim )
{
	if ( victim.IsPlayer() )
		return victim.IsTitan() ? R2R_ACC_TITAN : R2R_ACC_PILOT

	if ( victim.IsTitan() )
		return IsValid( victim.GetBossPlayer() ) ? R2R_ACC_AUTO_TITAN : R2R_ACC_AI

	var signifierName = victim.GetSignifierName()
	if ( signifierName == null )
		return R2R_ACC_OTHER

	switch ( expect string( signifierName ) )
	{
		case "npc_soldier":
		case "npc_spectre":
		case "npc_stalker":
		case "npc_super_spectre":
		case "npc_drone":
		case "npc_frag_drone":
		case "npc_turret_sentry":
		case "npc_turret_mega":
		case "npc_marvin":
		case "npc_prowler":
		case "npc_pilot_elite":
			return R2R_ACC_AI
	}

	return R2R_ACC_OTHER
}

string function KindName( int kind )
{
	switch ( kind )
	{
		case R2R_ACC_PILOT:
			return "pilot"
		case R2R_ACC_TITAN:
			return "titan"
		case R2R_ACC_AUTO_TITAN:
			return "auto_titan"
		case R2R_ACC_AI:
			return "ai"
	}
	return "other"
}

// A headshot on a pilot or AI, a crit on a titan
bool function IsMark( int kind, int damageType )
{
	if ( kind == R2R_ACC_PILOT || kind == R2R_ACC_AI )
		return ( damageType & DF_HEADSHOT ) != 0
	if ( kind == R2R_ACC_TITAN || kind == R2R_ACC_AUTO_TITAN )
		return ( damageType & DF_CRITICAL ) != 0
	return false
}

int function HitsSlot( int kind )
{
	switch ( kind )
	{
		case R2R_ACC_PILOT:
			return R2R_ACC_PILOT_HITS
		case R2R_ACC_TITAN:
			return R2R_ACC_TITAN_HITS
		case R2R_ACC_AUTO_TITAN:
			return R2R_ACC_AUTO_TITAN_HITS
		case R2R_ACC_AI:
			return R2R_ACC_AI_HITS
	}
	return R2R_ACC_OTHER_HITS
}

// Only called for kinds that have one (IsMark)
int function MarkSlot( int kind )
{
	switch ( kind )
	{
		case R2R_ACC_PILOT:
			return R2R_ACC_PILOT_HEAD
		case R2R_ACC_TITAN:
			return R2R_ACC_TITAN_CRIT
		case R2R_ACC_AUTO_TITAN:
			return R2R_ACC_AUTO_TITAN_CRIT
	}
	return R2R_ACC_AI_HEAD
}

array<int> function Counts( string name )
{
	if ( !( name in file.counts ) )
	{
		array<int> c
		c.resize( R2R_ACC_SLOTS, 0 )
		file.counts[ name ] <- c
	}
	return file.counts[ name ]
}

// The summary line: per weapon, shots, shots that hit, and hits per kind of target with its headshots or crits.
// Kinds never hit are left out. `complete` is false when it was staged during the game and written after leaving it.
void function Stage( bool complete )
{
	table weapons = {}
	foreach ( name, c in file.counts )
	{
		table w = { shots = c[ R2R_ACC_SHOTS ], shots_hit = c[ R2R_ACC_SHOTS_HIT ] }
		AddKind( w, "pilot", c[ R2R_ACC_PILOT_HITS ], "head", c[ R2R_ACC_PILOT_HEAD ] )
		AddKind( w, "titan", c[ R2R_ACC_TITAN_HITS ], "crit", c[ R2R_ACC_TITAN_CRIT ] )
		AddKind( w, "auto_titan", c[ R2R_ACC_AUTO_TITAN_HITS ], "crit", c[ R2R_ACC_AUTO_TITAN_CRIT ] )
		AddKind( w, "ai", c[ R2R_ACC_AI_HITS ], "head", c[ R2R_ACC_AI_HEAD ] )
		AddKind( w, "other", c[ R2R_ACC_OTHER_HITS ], "", 0 )
		table ranges = {}
		array<string> rangeNames = [ "short", "medium", "long", "none" ]
		foreach ( int range, string rangeName in rangeNames )
		{
			int rangeShots = c[ RangeSlot( range, 0 ) ]
			int rangeHits = c[ RangeSlot( range, 1 ) ]
			if ( rangeShots > 0 || rangeHits > 0 )
				ranges[ rangeName ] <- { shots = rangeShots, shots_hit = rangeHits, head = c[ RangeSlot( range, 2 ) ] }
		}
		w[ "ranges" ] <- ranges
		weapons[ name ] <- w
	}

	R2R_AccuracyStage( EncodeJSON( { event = "accuracy", schema = R2R_ACC_SCHEMA, complete = complete, weapons = weapons } ) )
	file.dirty = false
	file.nextStageTime = Time() + R2R_ACC_STAGE_INTERVAL
}

void function AddKind( table weapon, string kind, int hits, string markName, int marks )
{
	if ( hits == 0 && marks == 0 )
		return

	table counts = { hits = hits }
	if ( markName != "" )
		counts[ markName ] <- marks
	weapon[ kind ] <- counts
}

float function RawTime()
{
	return floor( Time() * 100.0 + 0.5 ) / 100.0
}

void function WriteRaw( table line )
{
	if ( file.raw )
		R2R_ShotsAppend( EncodeJSON( line ) )
}

// Printed a few times only for each kind of error, as a poll that fails every frame would flood the console; kept as raw
// lines too, where a test reads them, a few dozen of each
void function NoteError( string what, var ex )
{
	if ( !( what in file.errors ) )
		file.errors[ what ] <- 0
	int count = file.errors[ what ] + 1
	file.errors[ what ] = count

	if ( count <= R2R_ACC_MAX_ERRORS_PRINTED )
		printt( "[R2Revive] accuracy " + what + " failed:", ex )

	if ( count <= R2R_ACC_MAX_ERRORS_RAW )
	{
		try
		{
			table line = { t = RawTime(), error = what }
			line[ "message" ] <- ex
			WriteRaw( line )
		}
		catch ( rawEx )
		{
		}
	}
}
