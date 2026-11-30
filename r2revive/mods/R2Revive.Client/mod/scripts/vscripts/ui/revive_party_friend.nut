global function InitRevivePartyFriend

// R2Revive: clicking a name in the lobby's party row. In the stock game a click opened the EA app's profile overlay; in
// Revive mode a member who is not your friend yet gets "Add <name> as a friend?", greyed or not, and any other
// name (you, a friend) does nothing. R2Revive (primedev/r2revive/party.cpp) catches
// the click and sends the friend request through the launcher; the result is written into the lobby's chat box.

struct
{
	string id
	string name
	bool accepting
} file

void function InitRevivePartyFriend()
{
	thread RvPartyFriend_Watch()
}

void function RvPartyFriend_Watch()
{
	while ( true )
	{
		string json = R2R_PartyTakeFriendClick()
		if ( json != "" )
			RvPartyFriend_Ask( DecodeJSON( json ) )
		WaitFrame()
	}
}

void function RvPartyFriend_Ask( table clicked )
{
	file.id = ReviveJson_String( clicked, "id" )
	file.name = ReviveJson_String( clicked, "name" )
	string relation = ReviveJson_String( clicked, "relation" )
	file.accepting = relation == "incoming"

	DialogData dialogData
	if ( relation == "outgoing" )
	{
		dialogData.header = "Friend request sent"
		dialogData.message = "You already asked " + file.name + " to be friends. They show as a friend once they accept."
		AddDialogButton( dialogData, "#OK" )
	}
	else if ( file.accepting )
	{
		dialogData.header = "Accept " + file.name + "'s friend request?"
		AddDialogButton( dialogData, "Accept", RvPartyFriend_Add )
		AddDialogButton( dialogData, "#CANCEL" )
	}
	else
	{
		dialogData.header = "Add " + file.name + " as a friend?"
		dialogData.message = "They get a friend request in the Revive launcher."
		AddDialogButton( dialogData, "Add friend", RvPartyFriend_Add )
		AddDialogButton( dialogData, "#CANCEL" )
	}
	AddDialogFooter( dialogData, "#A_BUTTON_SELECT" )
	AddDialogFooter( dialogData, "#B_BUTTON_BACK" )
	OpenDialog( dialogData )
}

void function RvPartyFriend_Add()
{
	R2R_PartyAddFriend( file.id, file.name, file.accepting )
}
