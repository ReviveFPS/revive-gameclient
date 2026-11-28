untyped
global function NS_SetVersionLabel

// R2Revive: replaces Northstar.Client's file of the same name (Northstar.Client's mod.json still calls it after the
// menus load). The main menu's version label shows the Revive client release instead of Northstar's versions, in the
// launcher's orange (--rv-accent, #ff8400) instead of Northstar's blue.
void function NS_SetVersionLabel()
{
	var mainMenu = GetMenu( "MainMenu" )
	var versionLabel = GetElementsByClassname( mainMenu, "nsVersionClass" )[ 0 ]
	Hud_SetText( versionLabel, "Revive " + R2R_GetClientVersion() )
	Hud_SetColor( versionLabel, 255, 132, 0, 255 )
}
