#pragma once

#include <cstdint>

// R2Revive network diagnostics (rv_netdiag 1): called by the host frame hook (engine/hoststate.cpp) after every engine
// frame, on dedicated servers and on clients. workSeconds is how long the frame's work took.
void R2R_NetDiagFrame(double workSeconds);

// Called for every user command (one client frame of movement and buttons) the server runs, from the
// CPlayerMove::RunCommand hook in shared/exploit_fixes/ns_limits.cpp. slot is the player's client index from 0, uid
// their m_UID. Only measures on a dedicated server with rv_netdiag on.
void R2R_NetDiagUserCmd(int slot, const char* uid, uint32_t commandNumber, float frameTime);
