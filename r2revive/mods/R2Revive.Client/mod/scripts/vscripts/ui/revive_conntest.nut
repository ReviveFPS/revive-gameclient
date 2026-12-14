global function InitReviveConnTestUI
global function RvConnTest_SetAvailable
global function RvConnTest_SetRunning
global function RvConnTest_OnButton

// R2Revive: the Connection test button in the in-match menu (menu_ingame.nut). Alpha only: it measures for 60 seconds how
// evenly the player's moves reach the server, to find out why some players look choppy to others. The client VM
// (client/revive_conntest.gnut) runs the test, shows it on the HUD and uploads the result; it tells this menu whether the
// server offers the test (RvConnTest_SetAvailable) and whether one is running (RvConnTest_SetRunning).

struct
{
	bool available
	bool running
} file

void function InitReviveConnTestUI()
{
	AddUICallback_OnLevelInit( RvConnTest_OnLevelInit )
}

void function RvConnTest_OnLevelInit()
{
	// Every match asks again: the client VM says so once its server answers.
	file.available = false
	file.running = false
}

void function RvConnTest_SetAvailable( bool available )
{
	file.available = available
}

void function RvConnTest_SetRunning( bool running )
{
	file.running = running
}

void function RvConnTest_OnButton( var button )
{
	DialogData dialogData
	dialogData.header = "Connection test"

	if ( !file.available )
	{
		dialogData.message = "The connection test isn't available on this server."
		AddDialogButton( dialogData, "#OK" )
		OpenDialog( dialogData )
		return
	}
	if ( file.running )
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
	file.running = true
	RunClientScript( "RvConnTest_Begin", connection )
	// Back to the match: the test runs while the player plays.
	CloseAllMenus()
}
