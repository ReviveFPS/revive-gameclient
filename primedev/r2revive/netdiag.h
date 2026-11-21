#pragma once

// R2Revive network diagnostics (rv_netdiag 1): called by the host frame hook (engine/hoststate.cpp) after every engine
// frame, on dedicated servers and on clients. workSeconds is how long the frame's work took.
void R2R_NetDiagFrame(double workSeconds);
