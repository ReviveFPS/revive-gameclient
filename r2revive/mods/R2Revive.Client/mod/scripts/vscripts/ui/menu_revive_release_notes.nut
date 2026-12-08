global function AddReviveReleaseNotesMenu

// R2Revive: the Release Notes screen, opened from the main menu's tile (panel_mainmenu.nut). The stock FAQ screen's
// layout, which Respawn also used for its own patch notes (resource/ui/menus/knowledgebase_submenu.menu,
// ui/menu_knowledgebase_submenu.nut): one button per release on the left, newest first ("Client 0.3.7",
// "Server 0.1.0"), and the focused release's notes on the right. The notes come from revive_release_notes.nut.

const int RV_NOTES_BUTTONS = 20 // the buttons in revive_release_notes.menu; older releases are not shown

struct
{
	var menu
	var title
	var details
	array<var> buttons
	array<ReviveReleaseNote> shown
	int shownState = -1
	int shownRevision = -1
} file

void function AddReviveReleaseNotesMenu()
{
	AddMenu( "ReviveReleaseNotesMenu", $"resource/ui/menus/revive_release_notes.menu", RvNotesMenu_Init )
}

void function RvNotesMenu_Init()
{
	RegisterSignal( "EndUpdateReviveReleaseNotesMenu" )

	var menu = GetMenu( "ReviveReleaseNotesMenu" )
	file.menu = menu
	file.title = Hud_GetChild( menu, "MenuTitle" )
	file.details = Hud_GetRui( Hud_GetChild( menu, "LabelDetails" ) )

	for ( int i = 0; i < RV_NOTES_BUTTONS; i++ )
	{
		var button = Hud_GetChild( menu, "BtnNote" + format( "%02d", i ) )
		file.buttons.append( button )
		AddButtonEventHandler( button, UIE_GET_FOCUS, RvNotesMenu_OnButtonFocus )
	}

	AddMenuEventHandler( menu, eUIEvent.MENU_OPEN, RvNotesMenu_OnOpen )
	AddMenuFooterOption( menu, BUTTON_B, "#B_BUTTON_BACK", "#BACK" )
}

void function RvNotesMenu_OnOpen()
{
	Hud_SetText( file.title, "RELEASE NOTES" )

	ReviveReleaseNotes_Request()
	file.shownState = -1
	file.shownRevision = -1
	thread RvNotesMenu_Update()
}

// Redraws when the notes arrive, fail or are replaced by a newer copy.
void function RvNotesMenu_Update()
{
	Signal( uiGlobal.signalDummy, "EndUpdateReviveReleaseNotesMenu" )
	EndSignal( uiGlobal.signalDummy, "EndUpdateReviveReleaseNotesMenu" )

	while ( GetTopNonDialogMenu() == file.menu )
	{
		int state = ReviveReleaseNotes_State()
		int revision = ReviveReleaseNotes_Revision()
		if ( state != file.shownState || revision != file.shownRevision )
		{
			file.shownState = state
			file.shownRevision = revision
			RvNotesMenu_Fill( state )
		}
		WaitFrame()
	}
}

void function RvNotesMenu_Fill( int state )
{
	array<ReviveReleaseNote> notes = ReviveReleaseNotes_Notes()

	file.shown.clear()
	foreach ( int i, var button in file.buttons )
	{
		if ( state != eReviveNotesState.READY || i >= notes.len() )
		{
			Hud_SetVisible( button, false )
			continue
		}

		file.shown.append( notes[ i ] )
		Hud_SetVisible( button, true )
		RuiSetBool( Hud_GetRui( button ), "showButtonPrompt", false )
		SetButtonRuiText( button, RvNotesMenu_Name( notes[ i ] ) )
	}

	RuiSetGameTime( file.details, "initTime", Time() )

	if ( file.shown.len() == 0 )
	{
		string message = "Loading the release notes..."
		if ( state == eReviveNotesState.FAILED )
			message = "The release notes could not be loaded. Check your internet connection, then open this screen again."

		RuiSetString( file.details, "headerText", "" )
		RuiSetString( file.details, "messageText", message )
		RuiSetGameTime( file.details, "startTime", Time() )
		return
	}

	RvNotesMenu_Show( 0 )
	thread HACK_DelayedSetFocus_BecauseWhy( file.buttons[ 0 ] )
}

void function RvNotesMenu_OnButtonFocus( var button )
{
	RvNotesMenu_Show( int( Hud_GetScriptID( button ) ) )
}

void function RvNotesMenu_Show( int index )
{
	if ( index < 0 || index >= file.shown.len() )
		return
	ReviveReleaseNote note = file.shown[ index ]

	string header = RvNotesMenu_Name( note )
	if ( note.date != "" )
		header += "  -  " + note.date

	// One bullet per line, as the stock FAQ texts have them.
	string message = ""
	foreach ( string line in note.lines )
	{
		if ( message != "" )
			message += "\n"
		message += "%$rui/bullet_point%" + line
	}

	RuiSetString( file.details, "headerText", header )
	RuiSetString( file.details, "messageText", message )
	RuiSetGameTime( file.details, "startTime", Time() )
}

string function RvNotesMenu_Name( ReviveReleaseNote note )
{
	return ( note.kind == "server" ? "Server " : "Client " ) + note.version
}
