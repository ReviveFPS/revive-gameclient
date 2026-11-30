#pragma once

#include <string>

// R2Revive: the game's link to the Revive launcher (gamelink.cpp), for native code. Scripts use the R2R_Link natives.

// Whether the launcher opened a link for this game start (the game was started by the Revive launcher).
bool R2R_GameLinkAvailable();
// Whether the launcher is connected right now.
bool R2R_GameLinkConnected();
// Goes up by one each time the launcher sends new friends and party state.
int R2R_GameLinkSocialVersion();
// The launcher's latest {"type":"social","connection","state","chat"} line and its version; empty before the first.
std::string R2R_GameLinkSocial(int& version);
// Asks the launcher to do one action ({"kind":...}, one line of JSON). Returns its id, or 0 when not connected. The
// answer comes through R2R_GameLinkNextResult, not to the scripts.
int R2R_GameLinkSend(const std::string& actionJson);
// Asks the launcher to come forward on its Party page. False when not connected.
bool R2R_GameLinkShowParty();

struct R2RGameLinkResult
{
	int id = 0;
	bool ok = false;
	std::string error; // a sentence for the player when ok is false
};
// The next answer to an action sent with R2R_GameLinkSend; false when there is none.
bool R2R_GameLinkNextResult(R2RGameLinkResult& result);
