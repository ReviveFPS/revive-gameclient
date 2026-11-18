#pragma once

// R2Revive server capture (primedev/r2revive/serverevents.cpp).

// Remembers why a client was disconnected, so the server script can attach the reason to its player_disconnected
// event. Called from the engine's client-disconnect hook, before the script callback runs.
void R2R_NoteClientDisconnect(const char* uid, const char* reason);
