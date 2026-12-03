global function AddReviveFindGameMenu

// R2Revive (Phase 3, 3D): Find Game in Revive mode. The stock Find Game screen (PlaylistMixtapeMenu: ui/
// menu_playlist_mixtape.nut and resource/ui/menus/playlist_mixtape.menu, copied unchanged as revive_find_game.menu),
// with its modes from the Revive queue (revive-api's `offered`, in its order) instead of playlist variables. Play MP
// starts the leader's search with the ticked modes; the lobby's matchmaking loop then shows the stock search screen
// (ui/revive_queue.nut). The right side's promo tiles stay empty for now (later The Lab, weekly specials, private
// match). The ticks are kept in the stock convar for them (match_mixtape_unchecked: the modes NOT ticked).

const int RV_FG_CHECK_SLOTS = 15
const int RV_FG_PROMO_SLOTS = 10

struct
{
	var menu
	array<var> checkButtons
	// Per slot: the mode id ("" for an unused slot) and whether it is ticked.
	array<string> modes
	array<bool> checked
	var playButton
	var descriptionTitle
	var description
	var focusDescription
	var playerCount
	bool onPlayButton
	int focusedSlot = -1
} file

void function AddReviveFindGameMenu()
{
	AddMenu( "ReviveFindGameMenu", $"resource/ui/menus/revive_find_game.menu", RvFindGame_Init )
}

void function RvFindGame_Init()
{
	var menu = GetMenu( "ReviveFindGameMenu" )
	file.menu = menu

	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
	{
		var button = Hud_GetChild( menu, "BtnPlaylistIcon" + format( "%02d", i ) )
		AddButtonEventHandler( button, UIE_CLICK, RvFindGame_OnCheckClick )
		AddButtonEventHandler( button, UIE_GET_FOCUS, RvFindGame_OnCheckFocus )
		AddButtonEventHandler( button, UIE_LOSE_FOCUS, RvFindGame_OnCheckFocusLost )
		file.checkButtons.append( button )
		file.modes.append( "" )
		file.checked.append( false )
	}

	file.playButton = Hud_GetChild( menu, "PlayButton" )
	AddButtonEventHandler( file.playButton, UIE_CLICK, RvFindGame_OnPlayClick )
	AddButtonEventHandler( file.playButton, UIE_GET_FOCUS, RvFindGame_OnPlayFocus )
	AddButtonEventHandler( file.playButton, UIE_LOSE_FOCUS, RvFindGame_OnPlayFocusLost )

	file.descriptionTitle = Hud_GetChild( menu, "ContentDescriptionTitle" )
	file.description = Hud_GetChild( menu, "ContentDescription" )
	file.focusDescription = Hud_GetChild( menu, "FocusDescription" )
	file.playerCount = Hud_GetChild( menu, "PlayerCount" )

	AddMenuEventHandler( menu, eUIEvent.MENU_OPEN, RvFindGame_OnOpen )
	AddMenuFooterOption( menu, BUTTON_B, "#B_BUTTON_BACK", "#BACK" )
	AddMenuFooterOption( menu, BUTTON_Y, "#Y_BUTTON_TOGGLE_ALL", "#TOGGLE_ALL", RvFindGame_ToggleAll, null )
}

void function RvFindGame_OnOpen()
{
	UI_SetPresentationType( ePresentationType.NO_MODELS )
	Hud_SetText( Hud_GetChild( file.menu, "MenuTitle" ), "#MENU_HEADER_FIND_GAME" )

	var playRui = Hud_GetRui( file.playButton )
	RuiSetBool( playRui, "bigPresentation", true )
	RuiSetImage( playRui, "itemImage", $"rui/menu/gametype_select/mixtape_play_image" )
	RuiSetString( playRui, "title", "#MATCHMAKING_MIXTAPE_PLAY_BUTTON" )

	// No promo tiles yet, no "Choose" button, no "New" note.
	for ( int i = 0; i < RV_FG_PROMO_SLOTS; i++ )
		Hud_SetVisible( Hud_GetChild( file.menu, "PromoButton" + format( "%02d", i ) ), false )
	Hud_SetVisible( Hud_GetChild( file.menu, "PickButton" ), false )
	Hud_SetVisible( Hud_GetChild( file.menu, "NotifyNewTitle" ), false )

	array<string> unchecked = split( GetConVarString( "match_mixtape_unchecked" ), "," )
	array<string> offered = ReviveQueue_OfferedIds()
	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
	{
		string mode = i < offered.len() ? offered[ i ] : ""
		file.modes[ i ] = mode
		file.checked[ i ] = mode != "" && !unchecked.contains( mode )

		var button = file.checkButtons[ i ]
		Hud_SetVisible( button, mode != "" )
		if ( mode == "" )
			continue
		var rui = Hud_GetRui( button )
		RuiSetImage( rui, "checkImage", GetPlaylistThumbnailImage( mode ) )
		RuiSetString( rui, "abbreviation", Localize( GetPlaylistVarOrUseValue( mode, "abbreviation", "" ) ) )
	}

	file.focusedSlot = -1
	RvFindGame_RefreshTitle()
	Hud_SetText( file.focusDescription, "" )
	thread RvFindGame_Update()
	thread RvFindGame_FocusLater( file.playButton )
}

// Keeps the ticks, the Play button and Players Online current while the screen is open.
void function RvFindGame_Update()
{
	while ( GetTopNonDialogMenu() == file.menu )
	{
		// The queue went off (or the launcher went): back to the lobby, which shows the server browser again.
		if ( !ReviveQueue_IsOn() )
		{
			if ( GetActiveMenu() == file.menu )
				CloseActiveMenu()
			return
		}

		int ticked = 0
		string single = ""
		for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
		{
			if ( file.modes[ i ] == "" )
				continue
			var rui = Hud_GetRui( file.checkButtons[ i ] )
			RuiSetBool( rui, "isLocked", false )
			RuiSetBool( rui, "isChecked", file.checked[ i ] )
			RuiSetBool( rui, "isMuted", false )
			RuiSetBool( rui, "isGlowing", file.onPlayButton )
			if ( file.checked[ i ] )
			{
				ticked++
				if ( ticked == 1 )
					single = ReviveQueue_ModeName( file.modes[ i ] )
			}
		}
		var playRui = Hud_GetRui( file.playButton )
		RuiSetInt( playRui, "enabledPlaylistCount", ticked )
		RuiSetString( playRui, "playlistNoteName", single )

		int online = ReviveQueue_Online()
		// Our own text: the stock #PLAYLIST_PLAYERCOUNT_MIXTAPE_SCREEN takes a region and a world count.
		if ( online >= 0 )
			Hud_SetText( file.playerCount, "Players Online: " + online )
		else
			Hud_SetText( file.playerCount, "" )

		WaitFrame()
	}
}

array<string> function RvFindGame_TickedModes()
{
	array<string> modes
	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
	{
		if ( file.modes[ i ] != "" && file.checked[ i ] )
			modes.append( file.modes[ i ] )
	}
	return modes
}

void function RvFindGame_SaveTicks()
{
	string unchecked = ""
	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
	{
		if ( file.modes[ i ] == "" || file.checked[ i ] )
			continue
		if ( unchecked != "" )
			unchecked += ","
		unchecked += file.modes[ i ]
	}
	SetConVarString( "match_mixtape_unchecked", unchecked )
}

// "Enabled Modes:" or, on a mode, its name: gold when ticked.
void function RvFindGame_RefreshTitle()
{
	int slot = file.focusedSlot
	if ( slot >= 0 && file.modes[ slot ] != "" )
	{
		Hud_SetText( file.descriptionTitle, ReviveQueue_ModeName( file.modes[ slot ] ) )
		Hud_SetText( file.description, "" )
		if ( file.checked[ slot ] )
			Hud_SetColor( file.descriptionTitle, 255, 184, 0, 255 )
		else
			Hud_SetColor( file.descriptionTitle, 128, 128, 128, 255 )
		return
	}
	Hud_SetText( file.descriptionTitle, "#MATCHMAKING_MIXTAPE_CHOOSE_INFO" )
	Hud_SetText( file.description, "" )
	Hud_SetColor( file.descriptionTitle, 192, 192, 192, 192 )
}

void function RvFindGame_OnCheckFocus( var button )
{
	file.onPlayButton = false
	file.focusedSlot = int( Hud_GetScriptID( button ) )
	RvFindGame_RefreshTitle()
	string mode = file.modes[ file.focusedSlot ]
	Hud_SetText( file.focusDescription, mode != "" ? GetPlaylistVarOrUseValue( mode, "description", "" ) : "" )
}

void function RvFindGame_OnCheckFocusLost( var button )
{
	file.focusedSlot = -1
	RvFindGame_RefreshTitle()
}

void function RvFindGame_OnCheckClick( var button )
{
	int slot = int( Hud_GetScriptID( button ) )
	if ( file.modes[ slot ] == "" )
		return
	file.checked[ slot ] = !file.checked[ slot ]
	RvFindGame_SaveTicks()
	file.focusedSlot = slot
	RvFindGame_RefreshTitle()
}

void function RvFindGame_ToggleAll( var button )
{
	bool anyOff = false
	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
	{
		if ( file.modes[ i ] != "" && !file.checked[ i ] )
			anyOff = true
	}
	for ( int i = 0; i < RV_FG_CHECK_SLOTS; i++ )
		file.checked[ i ] = file.modes[ i ] != "" && anyOff
	RvFindGame_SaveTicks()
	RvFindGame_RefreshTitle()
	EmitUISound( anyOff ? "Menu_LoadOut_Weapon_Select" : "Menu_LoadOut_PilotCamo_Select" )
}

void function RvFindGame_OnPlayFocus( var button )
{
	file.onPlayButton = true
	array<string> names
	foreach ( mode in RvFindGame_TickedModes() )
		names.append( ReviveQueue_ModeName( mode ) )
	Hud_SetText( file.focusDescription, names.len() > 0 ? "Searches for: " + RvFindGame_Join( names ) : "Tick at least one mode." )
}

void function RvFindGame_OnPlayFocusLost( var button )
{
	file.onPlayButton = false
}

void function RvFindGame_OnPlayClick( var button )
{
	array<string> modes = RvFindGame_TickedModes()
	if ( modes.len() == 0 )
	{
		thread RvFindGame_FocusLater( file.checkButtons[ 0 ] )
		return
	}
	// Members cannot open this screen (Find Game is locked for them), but the lead can pass while it is open.
	if ( !ReviveQueue_AmLeader() )
		return

	CloseActiveMenu()
	thread ReviveQueue_StartSearch( modes )
}

void function RvFindGame_FocusLater( var item )
{
	WaitFrame()
	Hud_SetFocused( item )
}

string function RvFindGame_Join( array<string> parts )
{
	string result = ""
	foreach ( part in parts )
	{
		if ( result != "" )
			result += ", "
		result += part
	}
	return result
}
