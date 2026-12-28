#pragma once

#include <string>

// R2Revive: accuracy in Revive mode (primedev/r2revive/accuracyupload.cpp). The natives of the accuracy script
// (statslog.cpp) use these there, and their files in EA mode. All are called on the main thread.

// Whether the counts go to Revive and to no file: Revive mode.
bool R2R_AccuracyUploads();

// A game starts: the counts that follow are of one stay on the server the game is on.
void R2R_AccuracyUploadBegin();

// The counts so far, a JSON object. They replace the ones before.
void R2R_AccuracyUploadKeep(const std::string& counts);

// The game was decided or left: what was kept goes out, and nothing is kept any more.
void R2R_AccuracyUploadEnd();
