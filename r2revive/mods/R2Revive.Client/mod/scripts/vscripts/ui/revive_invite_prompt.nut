global function AddReviveInvitePrompt

// R2Revive: the party invite prompt in the menus (the title screen, the main menu and the lobby), upper right. R2Revive
// (primedev/r2revive/inviteprompt.cpp) decides what shows and handles the keys: hold Y for 2 seconds to accept, hold
// N to dismiss (declines the invitation). In a match the HUD draws the same prompt (client/revive_invite_prompt.gnut).

const vector RV_PROMPT_ACCEPT_COLOR = <1.0, 0.55, 0.1> // Revive orange
const vector RV_PROMPT_DECLINE_COLOR = <0.7, 0.7, 0.7>

struct
{
	var menu
	var title
	var barBack
	var barFill
	var timer
} file

void function AddReviveInvitePrompt()
{
	AddMenu( "ReviveInvitePrompt", $"resource/ui/menus/revive_invite_prompt.menu", RvPrompt_Init )
}

void function RvPrompt_Init()
{
	var menu = GetMenu( "ReviveInvitePrompt" )
	file.menu = menu
	file.title = Hud_GetChild( menu, "PromptTitle" )
	file.barBack = Hud_GetChild( menu, "PromptBarBack" )
	file.barFill = Hud_GetChild( menu, "PromptBarFill" )
	file.timer = Hud_GetChild( menu, "PromptTimer" )

	var background = Hud_GetRui( Hud_GetChild( menu, "PromptBackground" ) )
	RuiSetFloat3( background, "basicImageColor", <0.035, 0.035, 0.04> )
	RuiSetFloat( background, "basicImageAlpha", 0.97 )
	var timer = Hud_GetRui( file.timer )
	RuiSetFloat3( timer, "basicImageColor", <1.0, 1.0, 1.0> )
	RuiSetFloat( timer, "basicImageAlpha", 0.45 )
	var accent = Hud_GetRui( Hud_GetChild( menu, "PromptAccent" ) )
	RuiSetFloat3( accent, "basicImageColor", RV_PROMPT_ACCEPT_COLOR )
	RuiSetFloat( accent, "basicImageAlpha", 1.0 )
	var barBack = Hud_GetRui( file.barBack )
	RuiSetFloat3( barBack, "basicImageColor", <1.0, 1.0, 1.0> )
	RuiSetFloat( barBack, "basicImageAlpha", 0.15 )
	RuiSetFloat( Hud_GetRui( file.barFill ), "basicImageAlpha", 1.0 )

	Hud_Hide( menu )
	thread RvPrompt_Update()
}

// Shown where the HUD cannot show it: with no level (title screen, main menu) and in the lobby.
bool function RvPrompt_ShowInMenus()
{
	return !IsConnected() || IsLobby()
}

void function RvPrompt_Update()
{
	string shownTitle = ""
	while ( true )
	{
		// Party presence: members count as there to play only once in multiplayer (the lobby or a match).
		R2R_LinkSetPlaying( IsConnected() )
		string title = R2R_InvitePromptTitle()
		if ( title == "" || !RvPrompt_ShowInMenus() )
		{
			if ( Hud_IsVisible( file.menu ) )
				Hud_Hide( file.menu )
			shownTitle = ""
		}
		else
		{
			if ( title != shownTitle )
			{
				Hud_SetText( file.title, title )
				shownTitle = title
			}
			int key = R2R_InvitePromptKey()
			float progress = R2R_InvitePromptProgress()
			Hud_SetWidth( file.barFill, int( Hud_GetWidth( file.barBack ) * progress ) )
			Hud_SetWidth( file.timer, int( Hud_GetWidth( file.menu ) * R2R_InvitePromptTimeLeft() ) )
			RuiSetFloat3( Hud_GetRui( file.barFill ), "basicImageColor", key == 2 ? RV_PROMPT_DECLINE_COLOR : RV_PROMPT_ACCEPT_COLOR )
			if ( !Hud_IsVisible( file.menu ) )
				Hud_Show( file.menu )
		}
		WaitFrame()
	}
}
