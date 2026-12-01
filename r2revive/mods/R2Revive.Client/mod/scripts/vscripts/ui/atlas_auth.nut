global function AtlasAuthDialog

// R2Revive: Northstar.Client's ui/atlas_auth.nut (1.31.14) without the Help button, which opened Northstar's
// troubleshooting wiki (docs.northstar.tf), also for Revive's own refusals such as an outdated client. The launcher
// handles what those messages ask for.

void function AtlasAuthDialog()
{
	thread AtlasAuthDialog_Threaded()
}

void function AtlasAuthDialog_Threaded()
{
	// wait at least 1 frame so that the main menu can be loaded first
	WaitFrame()

	while ( !NSIsMasterServerAuthenticated() || GetConVarBool( "ns_auth_allow_insecure" ) )
		WaitFrame()

	if ( GetConVarBool( "ns_auth_allow_insecure" ) )
		return

	MasterServerAuthResult res = NSGetMasterServerAuthResult()

	// do nothing on successful authentication
	if ( res.success )
		return

	EmitUISound( "blackmarket_purchase_fail" )

	DialogData dialogData
	dialogData.image = $"ui/menu/common/dialog_error"
	dialogData.header = Localize( "#AUTHENTICATION_FAILED_HEADER" )

	// if we got a special error message from Atlas, display it
	if ( res.errorMessage != "" )
		dialogData.message = res.errorMessage
	else
		dialogData.message = Localize( "#AUTHENTICATION_FAILED_BODY" )

	if ( res.errorCode != "" )
		dialogData.message += format( "\n\n%s", Localize( "#AUTHENTICATION_FAILED_ERROR_CODE", res.errorCode ) )

	CloseAllDialogs()
	AddDialogButton( dialogData, "#OK" )

	OpenDialog( dialogData )
}
