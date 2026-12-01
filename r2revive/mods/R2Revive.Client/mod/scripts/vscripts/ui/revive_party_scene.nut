global function InitRevivePartySceneUI

// R2Revive PROTOTYPE (party line-up spike, 2026-11-30): tells the client's party scene (client/revive_party_scene.gnut)
// when the lobby's 3D scene changes view. sh_menu_models.gnut's UI_SetPresentationType records every view in
// uiGlobal.activePresentationType; when it leaves the lobby view (the pilot or titan screens, the store...) the extra
// pilots and titans hide, and when it comes back they are rebuilt (with any loadout just edited) and the party camera
// returns, after the stock camera has moved.

void function InitRevivePartySceneUI()
{
	thread RvPartySceneUI_Thread()
}

void function RvPartySceneUI_Thread()
{
	int last = -1
	for ( ;; )
	{
		WaitFrame()

		if ( !IsFullyConnected() || !uiGlobal.mapSupportsMenuModels )
		{
			last = -1
			continue
		}

		int now = uiGlobal.activePresentationType
		if ( now == last )
			continue

		bool wasDefault = last == ePresentationType.DEFAULT
		bool isDefault = now == ePresentationType.DEFAULT
		last = now
		if ( wasDefault != isDefault )
			RunClientScript( "RvPartyScene_OnLobbyView", GetLocalClientPlayer(), isDefault )
	}
}
