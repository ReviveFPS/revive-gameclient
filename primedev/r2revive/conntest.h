#pragma once

#include <cstdint>

// R2Revive Connection test (alpha, for the choppiness seen in playtests): while a player runs the in-game test
// (R2Revive.Client revive_conntest.gnut, R2Revive.Server r2revive_conntest.nut), the client times the game packets it
// hands to Windows and the server times when that player's moves arrive. Both report once a second.

// Called by the host frame hook (engine/hoststate.cpp) after every engine frame, on clients and dedicated servers.
void R2R_ConnTestFrame();

// Called for every user command the server runs (the CPlayerMove::RunCommand hook in shared/exploit_fixes/ns_limits.cpp),
// with the player's m_UID. Only measures while that player's test runs on a dedicated server.
void R2R_ConnTestUserCmd(const char* uid, uint32_t commandNumber);
