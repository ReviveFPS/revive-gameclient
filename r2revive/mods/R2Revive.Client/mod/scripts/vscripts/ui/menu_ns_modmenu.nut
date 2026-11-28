untyped

global function AddNorthstarModMenu
global function AddNorthstarModMenu_MainMenuFooter
global function ReloadMods

// R2Revive: replaces Northstar.Client's menu_ns_modmenu.nut (Northstar 1.31.14). Revive has no mod list: the
// ModListMenu is never registered and the main menu gets no "Mods" footer button. Northstar.Client's mod.json still
// calls both callbacks, so they stay as empty functions. ReloadMods is Northstar's unchanged: the server browser calls
// it after downloading a server's mods (menu_ns_serverbrowser.nut).

void function AddNorthstarModMenu()
{
}

void function AddNorthstarModMenu_MainMenuFooter()
{
}

void function ReloadMods()
{
	NSReloadMods()
	ClientCommand( "reload_localization" )
	ClientCommand( "loadPlaylists" )

	int svCheatsOriginal = GetConVarInt( "sv_cheats" )
	ClientCommand( "sv_cheats 1;weapon_reparse;sv_cheats " + svCheatsOriginal ) // weapon_reparse only works if a server is running and sv_cheats is 1, gotta figure this out eventually

	// note: the logic for this seems really odd, unsure why it doesn't seem to update, since
	// the same code seems to get run irregardless of whether we've read weapon data before
	ClientCommand( "uiscript_reset" )
}
