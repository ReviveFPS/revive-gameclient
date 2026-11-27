global function AddReviveInviteFriendsMenu

// R2Revive (2F): Invite Friends in Revive mode. The game's own friends picker, which Respawn built for Networks and
// never shipped (ui/menu_invite_friends_to_network.nut, opened only behind #if NETWORK_INVITE), fed from the Revive
// friends list the launcher passes over its link (revive_link.nut). A search box filters the names as you type; the
// grid pages left and right (30 names a page). Friends in another party are marked, and inviting one asks first.

const float RV_INVITE_UPDATE_RATE = 0.25

struct ReviveFriend
{
	string id
	string name
	string status
	bool inParty
	bool inOtherParty
	bool invited
}

struct
{
	var menu
	var searchBox
	var statusLabel
	GridMenuData gridData
	array<ReviveFriend> friends
	array<ReviveFriend> shown
	int version = -2
	string search = ""
	string message = ""
	bool partyFull = false
	bool busy = false
	string pendingId = ""
	string pendingName = ""
} file

void function AddReviveInviteFriendsMenu()
{
	AddMenu( "ReviveInviteFriendsMenu", $"resource/ui/menus/revive_invite_friends.menu", RvInvite_InitReviveInviteFriendsMenu )
}

void function RvInvite_InitReviveInviteFriendsMenu()
{
	RegisterSignal( "EndUpdateReviveInviteFriendsMenu" )

	var menu = GetMenu( "ReviveInviteFriendsMenu" )
	file.menu = menu
	file.searchBox = Hud_GetChild( menu, "SearchBox" )
	file.statusLabel = Hud_GetChild( menu, "StatusLabel" )

	// The stock picker's grid settings.
	file.gridData.initCallback = RvInvite_FriendButton_Init
	file.gridData.clickCallback = RvInvite_FriendButton_Activate
	file.gridData.getFocusCallback = RvInvite_FriendButton_GetFocus
	file.gridData.rows = 15
	file.gridData.columns = 2
	file.gridData.pageFillDirection = eGridPageFillDirection.DOWN
	file.gridData.pageType = eGridPageType.HORIZONTAL
	file.gridData.tileWidth = 400
	file.gridData.tileHeight = 40
	file.gridData.paddingVert = 6
	file.gridData.paddingHorz = 6
	file.gridData.panelLeftPadding = 64
	file.gridData.panelRightPadding = 64
	file.gridData.panelBottomPadding = 64
	file.gridData.forceHeaderAndFooterLayoutForSinglePage = true

	Grid_AutoAspectSettings( menu, file.gridData )

	AddMenuEventHandler( menu, eUIEvent.MENU_OPEN, RvInvite_OnReviveInviteFriendsMenu_Open )
	AddButtonEventHandler( file.searchBox, UIE_CHANGE, RvInvite_OnSearchChanged )

	AddMenuFooterOption( menu, BUTTON_A, "#A_BUTTON_INVITE", "", null, RvInvite_IsFriendFocused )
	AddMenuFooterOption( menu, BUTTON_B, "#B_BUTTON_BACK", "#BACK" )
}

void function RvInvite_OnReviveInviteFriendsMenu_Open()
{
	UI_SetPresentationType( ePresentationType.NO_MODELS )
	RuiSetString( Hud_GetRui( Hud_GetChild( file.menu, "RuiMenuTitle" ) ), "labelText", Localize( "#MENU_TITLE_INVITE_FRIENDS" ) )

	file.version = -2
	file.message = ""
	file.search = ""
	file.gridData.currentPage = 0
	Hud_SetText( file.searchBox, "" )

	thread RvInvite_UpdateReviveInviteFriendsMenu()
	thread RvInvite_FocusSearchBox()
}

// Typing filters right away; the grid's own focus would land on it otherwise.
void function RvInvite_FocusSearchBox()
{
	WaitFrame()
	if ( GetTopNonDialogMenu() == file.menu )
		Hud_SetFocused( file.searchBox )
}

void function RvInvite_UpdateReviveInviteFriendsMenu()
{
	Signal( uiGlobal.signalDummy, "EndUpdateReviveInviteFriendsMenu" )
	EndSignal( uiGlobal.signalDummy, "EndUpdateReviveInviteFriendsMenu" )

	while ( GetTopNonDialogMenu() == file.menu )
	{
		int version = -1
		if ( ReviveLink_Connected() )
			version = ReviveLink_SocialVersion()

		if ( version != file.version )
		{
			file.version = version
			RvInvite_ReadFriends()
			RvInvite_RefreshGrid()
		}

		wait RV_INVITE_UPDATE_RATE
	}
}

void function RvInvite_ReadFriends()
{
	file.friends.clear()
	file.partyFull = false
	if ( !ReviveLink_Connected() )
		return

	table state = ReviveJson_Table( ReviveLink_Social(), "state" )
	array entries = ReviveJson_Array( state, "friends" )
	foreach ( entry in entries )
	{
		if ( type( entry ) != "table" )
			continue

		table data = expect table( entry )
		ReviveFriend friend
		friend.id = ReviveJson_String( data, "id" )
		friend.name = ReviveJson_String( data, "name" )
		friend.status = ReviveJson_String( ReviveJson_Table( data, "presence" ), "status" )
		friend.inParty = ReviveJson_Bool( data, "inParty" )
		friend.inOtherParty = ReviveJson_Bool( data, "inOtherParty" )
		friend.invited = ReviveJson_Bool( data, "invited" )
		if ( friend.id != "" )
			file.friends.append( friend )
	}
	file.friends.sort( RvInvite_SortFriends )

	// Members and open invitations count toward the party size; alone, you are one.
	table party = ReviveJson_Table( state, "party" )
	int taken = 1
	if ( "members" in party )
		taken = ReviveJson_Count( party, "members" ) + ReviveJson_Count( party, "invited" )
	int limit = ReviveJson_Int( ReviveJson_Table( state, "limits" ), "partySize", 6 )
	file.partyFull = taken >= limit
}

int function RvInvite_PresenceOrder( string status )
{
	if ( status == "on_server" )
		return 0
	if ( status == "in_game" )
		return 1
	if ( status == "online" )
		return 2
	return 3
}

// Online first (playing, in game, in the launcher), then offline; by name within each.
int function RvInvite_SortFriends( ReviveFriend a, ReviveFriend b )
{
	int orderA = RvInvite_PresenceOrder( a.status )
	int orderB = RvInvite_PresenceOrder( b.status )
	if ( orderA != orderB )
		return orderA - orderB

	string nameA = a.name.tolower()
	string nameB = b.name.tolower()
	if ( nameA > nameB )
		return 1
	if ( nameA < nameB )
		return -1
	return 0
}

void function RvInvite_OnSearchChanged( var button )
{
	string search = Hud_GetUTF8Text( file.searchBox )
	if ( search == file.search )
		return

	file.search = search
	file.message = ""
	file.gridData.currentPage = 0
	RvInvite_RefreshGrid()
}

// Applies the search and redraws the grid. A few hundred names at most: no need to wait for typing to pause.
void function RvInvite_RefreshGrid()
{
	string search = file.search.tolower()
	file.shown.clear()
	foreach ( friend in file.friends )
	{
		if ( search == "" || friend.name.tolower().find( search ) != null )
			file.shown.append( friend )
	}

	bool typing = GetFocus() == file.searchBox
	file.gridData.numElements = file.shown.len()
	int lastPage = Grid_GetNumPages( file.gridData ) - 1
	if ( file.gridData.currentPage > lastPage )
		file.gridData.currentPage = lastPage

	GridMenuInit( file.menu, file.gridData )
	Grid_SetReadyState( file.menu, true )
	if ( typing )
		Hud_SetFocused( file.searchBox )

	RvInvite_UpdateStatus()
	UpdateFooterOptions()
}

void function RvInvite_UpdateStatus()
{
	string text = file.message
	if ( text == "" )
	{
		if ( !ReviveLink_Connected() )
			text = "Start Titanfall 2 from the Revive launcher to invite your Revive friends."
		else if ( file.friends.len() == 0 )
			text = "No Revive friends yet. Add friends by EA ID on the Party page of the Revive launcher."
		else if ( file.shown.len() == 0 )
			text = "No friend matches \"" + file.search + "\"."
		else if ( file.partyFull )
			text = "Your party is full."
		else if ( file.search != "" )
			text = string( file.shown.len() ) + " of " + string( file.friends.len() ) + " friends"
		else
			text = string( file.friends.len() ) + " friends"
	}
	Hud_SetText( file.statusLabel, text )
}

string function RvInvite_PresenceText( string status )
{
	if ( status == "on_server" )
		return "Playing"
	if ( status == "in_game" )
		return "In game"
	if ( status == "online" )
		return "Online"
	return "Offline"
}

string function RvInvite_FriendLabel( ReviveFriend friend )
{
	string state = ""
	if ( friend.inParty )
		state = "In your party"
	else if ( friend.invited )
		state = "Invited"
	else if ( friend.inOtherParty )
		state = RvInvite_PresenceText( friend.status ) + ", in a party"
	else
		state = RvInvite_PresenceText( friend.status )
	return friend.name + "  -  " + state
}

bool function RvInvite_FriendButton_Init( var button, int elemNum )
{
	if ( elemNum >= file.shown.len() )
		return false

	ReviveFriend friend = file.shown[ elemNum ]
	RuiSetString( Hud_GetRui( button ), "buttonText", RvInvite_FriendLabel( friend ) )
	Hud_SetLocked( button, friend.inParty || friend.invited )
	return true
}

void function RvInvite_FriendButton_GetFocus( var button, int elemNum )
{
	UpdateFooterOptions()
}

bool function RvInvite_IsFriendFocused()
{
	var focus = GetFocus()
	if ( focus == null )
		return false

	table< int, var > buttons = Grid_GetActivePageButtons( file.menu )
	foreach ( button in buttons )
	{
		if ( button == focus )
			return true
	}
	return false
}

void function RvInvite_FriendButton_Activate( var button, int elemNum )
{
	if ( Hud_IsLocked( button ) || elemNum >= file.shown.len() || file.busy )
		return

	ReviveFriend friend = file.shown[ elemNum ]
	if ( file.partyFull )
	{
		file.message = "Your party is full."
		RvInvite_UpdateStatus()
		return
	}

	file.pendingId = friend.id
	file.pendingName = friend.name
	if ( !friend.inOtherParty )
	{
		thread RvInvite_SendInvite( friend.id, friend.name )
		return
	}

	// Accepting moves them out of their party: ask first, never refuse.
	DialogData dialogData
	dialogData.header = "Already in a party"
	dialogData.message = friend.name + " is already in a party. Are you sure you want to invite them to join yours?"
	AddDialogButton( dialogData, "#YES", RvInvite_ConfirmInvite )
	AddDialogButton( dialogData, "#NO" )
	AddDialogFooter( dialogData, "#A_BUTTON_SELECT" )
	AddDialogFooter( dialogData, "#B_BUTTON_BACK" )
	OpenDialog( dialogData )
}

void function RvInvite_ConfirmInvite()
{
	thread RvInvite_SendInvite( file.pendingId, file.pendingName )
}

void function RvInvite_SendInvite( string id, string name )
{
	if ( file.busy )
		return

	file.busy = true
	file.message = "Inviting " + name + "..."
	RvInvite_UpdateStatus()

	table result = ReviveLink_Do( { kind = "invite", playerId = id } )

	file.busy = false
	if ( ReviveJson_Bool( result, "ok" ) )
	{
		file.message = "Invited " + name + "."
	}
	else
	{
		file.message = ReviveJson_String( result, "error" )
		if ( file.message == "" )
			file.message = "The invitation was not sent. Try again."
	}
	RvInvite_UpdateStatus()
}
