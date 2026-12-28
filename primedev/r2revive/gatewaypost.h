#pragma once

#include <string>

// R2Revive: what the game sends to Revive's gateway with the player's login, one JSON object at a time
// (primedev/r2revive/gatewaypost.cpp). Used by conntest.cpp and accuracyupload.cpp.

struct R2RGatewayAnswer
{
	long status = 0; // HTTP; 0: no answer, and `reason` says why
	std::string reason; // the gateway's word for a refusal
};

// {"uid":...,"playerToken":...,<members>}, or "" when the game is not signed in to Revive. The token is a secret like the
// EA one: it goes in the body, never in a URL or a log.
std::string R2R_GatewayBody(const std::string& members);

// Waits for the answer: call it on a thread of its own.
R2RGatewayAnswer R2R_GatewayPost(const char* path, const std::string& body);
