global function InitReviveMaxFps

// R2Revive: the Max FPS row in Video settings (SwchMaxFps in video.menu, bound to fps_max there; the list and the
// values live in the menu file). The stock video script labels its rows with a file-local SetupButton, so this does the
// same for the one row it does not know: the label, and the description shown while the row has focus. Runs after the
// menus are built (mod.json UICallback After). Same file in R2Revive.Client and R2Revive.EA.
// primedev/r2revive/fpscap.cpp lifts the engine's 144 cap and keeps fps_max between starts.
void function InitReviveMaxFps()
{
	var button = Hud_GetChild( GetMenu( "VideoMenu" ), "SwchMaxFps" )
	SetButtonRuiText( button, "Max FPS" )
	AddButtonEventHandler( button, UIE_GET_FOCUS, ReviveMaxFps_Focused )
}

void function ReviveMaxFps_Focused( var button )
{
	SetElementsTextByClassname( GetMenu( "VideoMenu" ), "MenuItemDescriptionClass",
		"Caps the frame rate. Auto follows your monitor's refresh rate, or 144 on slower monitors. With V-Sync on, your monitor's refresh rate sets the limit instead. Higher frame rates lower input lag. Takes effect immediately, no Apply needed." )
}
