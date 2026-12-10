// R2Revive.Gameplay: progression stays off on Revive servers.
//
// Revive has every item unlocked (the game server sets everything_unlocked 1) and its own ranks and badges instead of
// the stock unlocks. Northstar lets each player switch progression on with the client command "ns_progression 1"
// (Northstar.CustomServers sh_progression.nut). For that player, everything_unlocked then no longer counts: items lock
// by the stock level, every loadout holding a locked item is reset, and level-ups hand out random unlocks. Revive's
// client has no button for it any more (R2Revive.Client ui/menu_lobby.nut), but the client still sends the profile's
// ns_progression_enabled on every join, and the console can send the command too, so the server ignores it here.
global function ReviveProgressionOff_Init

void function ReviveProgressionOff_Init()
{
	// A client command has one handler (svGlobal.clientCommandCallbacks, _codecallbacks_common.gnut), and this runs
	// after every script's Before callback, Progression_Init included, so it replaces Northstar's. Nothing ever records
	// the player as opted in, so ProgressionEnabledForPlayer() stays false.
	svGlobal.clientCommandCallbacks[ "ns_progression" ] <- ClientCommand_IgnoreProgression
}

bool function ClientCommand_IgnoreProgression( entity player, array<string> args )
{
	return true
}
