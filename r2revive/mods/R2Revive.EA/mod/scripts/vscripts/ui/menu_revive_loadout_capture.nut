global function InitReviveLoadoutCapture

// R2Revive: writes the player's EA loadouts and cosmetics to save_data\R2Revive.EA\ea_loadouts.json in the EA profile,
// so the launcher can copy them to the player's Revive account. Only the game can read them, and only while connected
// to EA's servers. Reads the same persistent data as the stock loadout menus (sh_loadouts.nut) and changes nothing.
// No stats, XP, credits or unlocks.
//
// Runs in the lobby: once when the player's data is there, then again when something changed. Every entry point catches
// its own errors, so a problem here can't break the lobby.

const int LOADOUT_CAPTURE_SCHEMA = 1
const string LOADOUT_CAPTURE_FILE = "ea_loadouts.json"
const float LOADOUT_CAPTURE_INTERVAL = 5.0

struct {
	string lastSaved = ""
	array<string> unreadable // paths the game would not give us; named in the file, so a reader knows it is incomplete
} file

void function InitReviveLoadoutCapture()
{
	AddUICallback_OnLevelInit( LoadoutCapture_OnLevelInit )
}

// Called on its own thread for every multiplayer level.
void function LoadoutCapture_OnLevelInit()
{
	EndSignal( uiGlobal.signalDummy, "LevelShutdown" )

	while ( !IsFullyConnected() )
		WaitFrame()

	if ( !IsLobby() )
		return

	file.lastSaved = "" // write it once per lobby visit: the file's date says when it was last checked

	while ( true )
	{
		LoadoutCapture_SaveIfChanged()
		wait LOADOUT_CAPTURE_INTERVAL
	}
}

void function LoadoutCapture_SaveIfChanged()
{
	try
	{
		entity player = GetUIPlayer()
		if ( player == null || !IsPersistenceAvailable() )
			return
		if ( player.GetPersistentVarAsInt( "initializedVersion" ) < PERSISTENCE_INIT_VERSION )
			return

		string json = EncodeJSON( LoadoutCapture_Read( player ) )
		if ( json == file.lastSaved )
			return

		NSSaveFile( LOADOUT_CAPTURE_FILE, json )
		file.lastSaved = json
		printt( "[R2Revive.EA] loadouts saved,", json.len(), "bytes,", file.unreadable.len(), "unreadable fields" )
	}
	catch ( ex )
	{
		printt( "[R2Revive.EA] loadout capture failed:", ex )
	}
}

table function LoadoutCapture_Read( entity player )
{
	// The field names are the persistent data's own (persistent_player_data_version_231.pdef).
	array<string> pilotStrings = [
		"name", "suit", "race", "execution",
		"primary", "primaryAttachment", "primaryMod1", "primaryMod2", "primaryMod3",
		"secondary", "secondaryMod1", "secondaryMod2", "secondaryMod3",
		"weapon3", "weapon3Mod1", "weapon3Mod2", "weapon3Mod3",
		"ordnance", "passive1", "passive2"
	]
	array<string> pilotInts = [
		"skinIndex", "camoIndex", "primarySkinIndex", "primaryCamoIndex",
		"secondarySkinIndex", "secondaryCamoIndex", "weapon3SkinIndex", "weapon3CamoIndex"
	]
	array<string> titanStrings = [
		"name", "titanClass", "primaryMod", "special", "antirodeo",
		"passive1", "passive2", "passive3", "passive4", "passive5", "passive6",
		"titanExecution", "isPrime"
	]
	array<string> titanInts = [
		"skinIndex", "camoIndex", "decalIndex", "primarySkinIndex", "primaryCamoIndex",
		"primeSkinIndex", "primeCamoIndex", "primeDecalIndex", "showArmBadge"
	]

	file.unreadable.clear()

	array pilotLoadouts = []
	for ( int i = 0; i < NUM_PERSISTENT_PILOT_LOADOUTS; i++ )
		pilotLoadouts.append( LoadoutCapture_ReadStruct( player, "pilotLoadouts[" + i + "].", pilotStrings, pilotInts ) )

	array titanLoadouts = []
	for ( int i = 0; i < NUM_PERSISTENT_TITAN_LOADOUTS; i++ )
		titanLoadouts.append( LoadoutCapture_ReadStruct( player, "titanLoadouts[" + i + "].", titanStrings, titanInts ) )

	array<string> profileStrings = [ "factionChoice" ]
	array<string> profileInts = [
		"pilotSpawnLoadout.index", "titanSpawnLoadout.index",
		"activeCallingCardIndex", "activeCallsignIconIndex", "activeCallsignIconStyleIndex"
	]

	table data = {}
	data[ "schema" ] <- LOADOUT_CAPTURE_SCHEMA
	data[ "pdataVersion" ] <- player.GetPersistentVarAsInt( "initializedVersion" )
	data[ "eaUid" ] <- GetPlayerUID() // a PC can have more than one EA account
	data[ "profile" ] <- LoadoutCapture_ReadStruct( player, "", profileStrings, profileInts )
	data[ "pilotLoadouts" ] <- pilotLoadouts
	data[ "titanLoadouts" ] <- titanLoadouts

	array unreadable = []
	foreach ( string path in file.unreadable )
		unreadable.append( path )
	data[ "unreadable" ] <- unreadable
	return data
}

// One table of fields under `prefix`. Empty choices (no mod, say) are "". A field that can't be read is left out and
// listed in file.unreadable.
table function LoadoutCapture_ReadStruct( entity player, string prefix, array<string> stringFields, array<string> intFields )
{
	table values = {}
	foreach ( string field in stringFields )
	{
		try
		{
			var value = player.GetPersistentVar( prefix + field )
			values[ field ] <- value == null ? "" : string( value )
		}
		catch ( ex )
		{
			file.unreadable.append( prefix + field )
		}
	}
	foreach ( string field in intFields )
	{
		try
		{
			values[ field ] <- player.GetPersistentVarAsInt( prefix + field )
		}
		catch ( ex )
		{
			file.unreadable.append( prefix + field )
		}
	}
	return values
}
