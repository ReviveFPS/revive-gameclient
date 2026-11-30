#pragma once

#include <cstdint>
#include <string>
#include <vector>

// R2Revive: the in-game party invite prompt (Phase 2F). An invitation the launcher reports shows in the upper right,
// in the menus and in a match; holding Y for 2.5 seconds accepts it and holding N for 2.5 seconds declines it. Left
// untouched for 20 seconds the prompt hides itself; the invitation stays in the launcher.
// inviteprompt.cpp owns the prompt (the invitation on show, the keys, the hold timer) and gives the scripts what to
// draw; party.cpp feeds it the launcher's invitations and sends the action when a hold completes.

struct R2RInvite
{
	std::string id;
	std::string from; // EA name of the player who invited
	std::string leader; // EA name of the party's leader
	int size = 0; // members in that party
	int64_t expiresAtMs = 0; // Unix time in milliseconds; 0 when unknown
};

// The invitations the launcher reports now (empty when there are none or the launcher is gone).
void R2R_InvitePromptSetInvites(std::vector<R2RInvite> invites);

// Called every frame. Returns an action for the launcher ({"kind":"accept-invite"|"decline-invite","inviteId"}) when a
// hold just completed, otherwise an empty string.
std::string R2R_InvitePromptFrame();
