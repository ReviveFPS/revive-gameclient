global function RvConnTest_OnButton
global function RvConnTest_ShowDialog

// R2Revive: the Connection test button in the in-match menu (menu_ingame.nut). Alpha only: it measures for 60 seconds how
// evenly the player's moves reach the server, to find out why some players look choppy to others. The client VM
// (client/revive_conntest.gnut) runs the test, shows it on the HUD and uploads the result. It also knows whether the server
// offers the test and whether one is running, so the button asks it first and it answers with RvConnTest_ShowDialog.

void function RvConnTest_OnButton( var button )
{
	if ( !IsConnected() || IsLobby() )
		return
	RunClientScript( "RvConnTest_AskMenu" )
}

// state: "unavailable", "running" or "ready"
void function RvConnTest_ShowDialog( string state )
{
	DialogData dialogData
	dialogData.header = "Connection test"

	if ( state == "unavailable" )
	{
		dialogData.message = "The connection test isn't available on this server."
		AddDialogButton( dialogData, "#OK" )
		OpenDialog( dialogData )
		return
	}
	if ( state == "running" )
	{
		dialogData.message = "A connection test is already running. Its results are on your screen."
		AddDialogButton( dialogData, "#OK" )
		OpenDialog( dialogData )
		return
	}

	dialogData.message = "For 60 seconds this measures how evenly your movement reaches the server, then sends the result to Revive to help fix choppy movement. Keep playing normally while it runs.\n\nHow is this PC connected to the internet?"
	AddDialogButton( dialogData, "Wi-Fi", RvConnTest_StartWifi )
	AddDialogButton( dialogData, "Cable (Ethernet)", RvConnTest_StartCable )
	AddDialogButton( dialogData, "Not sure", RvConnTest_StartUnsure )
	AddDialogButton( dialogData, "#CANCEL" )
	OpenDialog( dialogData )
}

void function RvConnTest_StartWifi()
{
	RvConnTest_Start( "wifi" )
}

void function RvConnTest_StartCable()
{
	RvConnTest_Start( "cable" )
}

void function RvConnTest_StartUnsure()
{
	RvConnTest_Start( "unsure" )
}

void function RvConnTest_Start( string connection )
{
	if ( !IsConnected() || IsLobby() )
		return
	RunClientScript( "RvConnTest_Begin", connection )
	// Back to the match: the test runs while the player plays.
	CloseAllMenus()
}
