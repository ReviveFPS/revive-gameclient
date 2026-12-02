#pragma once

#include <cstdint>

// R2Revive queue matches (Phase 3, primedev/r2revive/queuematch.cpp).

// Remembers the team revive-api reserved for a player (2 IMC, 3 Militia), from the gateway's signed connect message.
// Called by masterserver.cpp on the connect thread, before the player is let in.
void R2R_NoteQueueTeam(uint64_t uid, int team);
