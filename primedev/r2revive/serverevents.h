#pragma once

// R2Revive server capture (primedev/r2revive/serverevents.cpp).

// Remembers why a client was disconnected, so the server script can attach the reason to its player_disconnected
// event. Called from the engine's client-disconnect hook, before the script callback runs.
void R2R_NoteClientDisconnect(const char* uid, const char* reason);

// Remembers that a playlist variable was overridden (setplaylistvaroverrides), so a match's ruleset can say which
// rules differ from the playlist's own (ruleset.overrides_hash). Called from the engine's override hook.
void R2R_NotePlaylistVarOverride(const char* name);
