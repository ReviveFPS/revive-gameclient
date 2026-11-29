global function LeaveParty
global function LeaveMatchAndParty

global function StartMatchmakingPlaylists

// R2Revive: the stock file with one change. LeaveParty (the "Yes, leave party" buttons of the Back dialog, in the lobby
// and in a match) leaves the Revive party through the launcher. The stock `party_leave` command does nothing in Revive
// mode: other menus run it on the way out (back to the title screen, a cancelled connect), and a Revive party outlives
// those.
void function LeaveParty()
{
	R2R_PartyLeave()
	Signal( uiGlobal.signalDummy, "LeaveParty" )
}

void function LeaveMatchAndParty()
{
	LeaveParty()
	LeaveMatch()
}

void function StartMatchmakingPlaylists( string playlists )
{
	bool hasValidPlaylists = false
	string validPlaylists = ""
	array< string > playlistsList = split( playlists, "," )
	foreach ( string playlist in playlistsList )
	{
		if ( CanPlaylistFitMyParty( playlist ) )
		{
			if ( hasValidPlaylists )
				validPlaylists += ","

			validPlaylists += playlist
			hasValidPlaylists = true
		}
	}

	if ( !hasValidPlaylists )
	{
		printt( "Party is too large to auto-matchmake with playlists:", playlists )
		string playlistMenuName = GetPlaylistMenuName()
		AdvanceMenu( GetMenu( playlistMenuName ) )
		return
	}

	StartMatchmaking( validPlaylists )
}
