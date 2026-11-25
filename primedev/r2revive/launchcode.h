#pragma once

#include <string>

// R2Revive: the Revive launch code (Phase 2, 2D). The Revive launcher asks revive-api for a one-time code right before
// starting the game and passes it in the RV_LINK_CODE environment variable (not on the command line, which the log
// records). The game sends it with its EA login to revive-gateway (/client/origin_auth, `link`), which links the EA
// account to the player's Revive account. Read once, then removed from the environment; never logged.
// Empty when the game was not started by the Revive launcher.
const std::string& R2R_LaunchCode();
