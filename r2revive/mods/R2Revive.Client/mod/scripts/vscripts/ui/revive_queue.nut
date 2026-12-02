global function ReviveQueue_Init
global function ReviveQueue_IsOn
global function ReviveQueue_OfferedIds
global function ReviveQueue_ModeName
global function ReviveQueue_AmLeader
global function ReviveQueue_IsSearching
global function ReviveQueue_Status
global function ReviveQueue_SearchModes
global function ReviveQueue_Online
global function ReviveQueue_StartSearch
global function ReviveQueue_CancelSearch

// R2Revive (Phase 3, 3D): the Revive queue in the game. The launcher passes revive-api's queue state to the game with
// the rest of its state ({queue, online} beside {state, chat}; launcher 0.1.14+, revive-platform main/gamelink.ts), and
// the leader's search and cancel go back through it (ReviveLink_Do). The stock screens show it: the lobby's
// matchmaking loop (menu_lobby.nut UpdateMatchmakingStatus) opens the stock search screen and its "Searching" line from
// this state instead of EA's matchmaking, and Find Game opens Revive's copy of the stock mode picker
// (menu_revive_find_game.nut). When the queue finds a match, every member's game joins its server by itself, through
// the calls Northstar's server browser uses (no native change).
//
// The queue is "on" while the api offers modes. Off (the api's queue off, or a launcher before 0.1.14), the lobby keeps
// the server browser.

// DecodeJSON leaves out null fields, so a missing `search` or `match` means none.

struct
{
	// The match this game last tried to join, and when it may try again.
	string joinMatch
	float joinNextTry
} file

void function ReviveQueue_Init()
{
	thread RvQueue_JoinThread()
}

table function RvQueue_State()
{
	return ReviveJson_Table( ReviveLink_Social(), "queue" )
}

table function RvQueue_Search()
{
	return ReviveJson_Table( RvQueue_State(), "search" )
}

bool function ReviveQueue_IsOn()
{
	return ReviveLink_Connected() && ReviveJson_Count( RvQueue_State(), "offered" ) > 0
}

// The modes on offer, in the api's order (the Find Game screen's order).
array<string> function ReviveQueue_OfferedIds()
{
	array<string> ids
	foreach ( mode in ReviveJson_Array( RvQueue_State(), "offered" ) )
	{
		if ( type( mode ) != "table" )
			continue
		string id = ReviveJson_String( expect table( mode ), "id" )
		if ( id != "" )
			ids.append( id )
	}
	return ids
}

string function ReviveQueue_ModeName( string id )
{
	foreach ( mode in ReviveJson_Array( RvQueue_State(), "offered" ) )
	{
		if ( type( mode ) == "table" && ReviveJson_String( expect table( mode ), "id" ) == id )
			return ReviveJson_String( expect table( mode ), "name" )
	}
	return id
}

// Alone, or the Revive party's leader: the one who starts and stops searches.
bool function ReviveQueue_AmLeader()
{
	table state = ReviveJson_Table( ReviveLink_Social(), "state" )
	table party = ReviveJson_Table( state, "party" )
	if ( party.len() == 0 )
		return true
	string me = ReviveJson_String( ReviveJson_Table( state, "me" ), "id" )
	return me != "" && ReviveJson_String( party, "leaderId" ) == me
}

// The party is searching, or matched and not on the server yet: the stock search screen shows.
bool function ReviveQueue_IsSearching()
{
	if ( !ReviveQueue_IsOn() )
		return false
	table search = RvQueue_Search()
	if ( search.len() == 0 )
		return false
	if ( ReviveJson_String( search, "stage" ) != "matched" )
		return true
	return !ReviveJson_Bool( ReviveJson_Table( search, "match" ), "admitted" )
}

// The stock matchmaking status the lobby's loop understands.
string function ReviveQueue_Status()
{
	if ( !ReviveQueue_IsSearching() )
		return ""
	switch ( ReviveJson_String( RvQueue_Search(), "stage" ) )
	{
		case "starting":
			return "#MATCHMAKING_ALLOCATING_SERVER"
		case "matched":
			return "#MATCHMAKING_MATCH_CONNECTING"
	}
	return "#MATCHMAKING_QUEUED"
}

// The modes searched for, comma-separated (the stock status's playlist list).
string function ReviveQueue_SearchModes()
{
	string modes = ""
	foreach ( mode in ReviveJson_Array( RvQueue_Search(), "modes" ) )
	{
		if ( type( mode ) != "string" )
			continue
		if ( modes != "" )
			modes += ","
		modes += expect string( mode )
	}
	return modes
}

// Players with the game open in Revive mode, all of Revive; -1 before the api said.
int function ReviveQueue_Online()
{
	return ReviveJson_Int( ReviveLink_Social(), "online", -1 )
}

// The leader's search. Call it in a thread; shows the api's refusal, if any.
void function ReviveQueue_StartSearch( array<string> modes )
{
	table result = ReviveLink_Do( { kind = "queue-search", modes = modes } )
	if ( !ReviveJson_Bool( result, "ok" ) )
		RvQueue_ShowError( ReviveJson_String( result, "error" ) )
}

// The leader's cancel. Call it in a thread.
void function ReviveQueue_CancelSearch()
{
	table result = ReviveLink_Do( { kind = "queue-cancel" } )
	if ( !ReviveJson_Bool( result, "ok" ) )
		RvQueue_ShowError( ReviveJson_String( result, "error" ) )
}

void function RvQueue_ShowError( string message )
{
	DialogData dialogData
	dialogData.header = "#ERROR"
	dialogData.message = message != "" ? message : "That did not work. Try again."
	dialogData.image = $"ui/menu/common/dialog_error"
	AddDialogButton( dialogData, "#DISMISS" )
	AddDialogFooter( dialogData, "#A_BUTTON_SELECT" )
	AddDialogFooter( dialogData, "#B_BUTTON_DISMISS_RUI" )
	OpenDialog( dialogData )
}

// Joins the match the queue found, from the lobby or the menus, once revive-gateway lists its server. A failed try
// comes back after a few seconds; the api gives the place up when the reservation runs out (the search then ends).
void function RvQueue_JoinThread()
{
	while ( true )
	{
		wait 0.5

		table search = RvQueue_Search()
		if ( !ReviveQueue_IsOn() || ReviveJson_String( search, "stage" ) != "matched" )
			continue
		table match = ReviveJson_Table( search, "match" )
		string matchId = ReviveJson_String( match, "id" )
		string serverId = ReviveJson_String( match, "serverId" )
		if ( serverId == "" || ReviveJson_Bool( match, "admitted" ) )
			continue
		// On a server already (a match, or loading into one): not from here.
		if ( IsConnected() && !IsLobby() )
			continue
		if ( matchId == file.joinMatch && Time() < file.joinNextTry )
			continue

		file.joinMatch = matchId
		bool connecting = RvQueue_Join( serverId )
		// Connecting takes a while (the gateway then tells the api, which says `admitted`); a failure retries sooner.
		file.joinNextTry = Time() + ( connecting ? 20.0 : 3.0 )
	}
}

// One try at joining revive-gateway's server `serverId`; true once the game connects.
bool function RvQueue_Join( string serverId )
{
	if ( NSIsRequestingServerList() || NSIsAuthenticatingWithServer() )
		return false

	NSRequestServerList()
	float deadline = Time() + 10.0
	while ( NSIsRequestingServerList() && Time() < deadline )
		WaitFrame()
	if ( NSIsRequestingServerList() || !NSMasterServerConnectionSuccessful() )
	{
		printt( "[R2Revive] queue: the server list did not come" )
		return false
	}

	array<ServerInfo> servers = NSGetGameServers()
	int found = -1
	for ( int i = 0; i < servers.len(); i++ )
	{
		if ( servers[ i ].id == serverId )
		{
			found = i
			break
		}
	}
	if ( found < 0 )
	{
		printt( "[R2Revive] queue: server " + serverId + " is not listed yet" )
		return false
	}
	ServerInfo server = servers[ found ]

	NSTryAuthWithServer( server.index, "" )
	while ( NSIsAuthenticatingWithServer() )
		WaitFrame()
	if ( !NSWasAuthSuccessful() )
	{
		printt( "[R2Revive] queue: joining the match failed: " + NSGetAuthFailReason() )
		return false
	}

	// The server browser's mod matching (Northstar.Client menu_ns_serverbrowser.nut, ConnectToServer): mods every
	// client needs, on exactly when the server runs them. Queue servers run the client's own Revive mods, so this
	// normally changes nothing. Nothing changes unless this game has every mod the match needs.
	foreach ( RequiredModInfo req in server.requiredMods )
	{
		bool have = false
		foreach ( ModInfo mod in NSGetModInformation( req.name ) )
		{
			if ( RvQueue_IsCoreMod( req.name ) || mod.version == req.version )
				have = true
		}
		if ( !have )
		{
			printt( "[R2Revive] queue: the match needs " + req.name + " " + req.version + ", which this game does not have" )
			return false
		}
	}

	bool modsChanged = false
	foreach ( ModInfo mod in NSGetModsInformation() )
	{
		if ( !mod.requiredOnClient || !mod.enabled )
			continue
		bool required = false
		foreach ( RequiredModInfo req in server.requiredMods )
		{
			if ( req.name == mod.name && ( RvQueue_IsCoreMod( mod.name ) || req.version == mod.version ) )
			{
				required = true
				break
			}
		}
		if ( !required )
		{
			NSSetModEnabled( mod.name, mod.version, false )
			modsChanged = true
		}
	}
	foreach ( RequiredModInfo req in server.requiredMods )
	{
		foreach ( ModInfo mod in NSGetModInformation( req.name ) )
		{
			if ( RvQueue_IsCoreMod( req.name ) || mod.version == req.version )
			{
				if ( !mod.enabled )
				{
					NSSetModEnabled( mod.name, mod.version, true )
					modsChanged = true
				}
				break
			}
		}
	}
	if ( modsChanged )
		ReloadMods()

	NSConnectToAuthedServer()
	return true
}

bool function RvQueue_IsCoreMod( string name )
{
	return name == "Northstar.Client" || name == "Northstar.Coop" || name == "Northstar.CustomServers" || name == "Northstar.Custom"
}
