#include "r2revive/launchcode.h"
#include "r2r_client_version.h" // generated from r2revive/client-version.txt (primedev/Northstar.cmake)
#include "squirrel/squirrel.h"

#include <windows.h>

namespace
{
	// "rvl_" and 43 base64url characters today; anything outside [A-Za-z0-9_-] or over 128 characters is ignored, so
	// the value can go into a URL as it is.
	bool IsLaunchCodeShape(const std::string& value)
	{
		if (value.empty() || value.size() > 128)
			return false;
		for (char c : value)
		{
			const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
			if (!ok)
				return false;
		}
		return true;
	}

	std::string ReadLaunchCode()
	{
		char buffer[256] = {};
		const DWORD length = GetEnvironmentVariableA("RV_LINK_CODE", buffer, sizeof(buffer));
		// Removed right away, so nothing the game starts later inherits it.
		SetEnvironmentVariableA("RV_LINK_CODE", nullptr);
		if (length == 0 || length >= sizeof(buffer))
		{
			spdlog::info("Revive launch code: none (the game was not started from the Revive launcher)");
			return {};
		}
		std::string value(buffer, length);
		if (!IsLaunchCodeShape(value))
		{
			spdlog::warn("Revive launch code: ignored, not a launch code");
			return {};
		}
		spdlog::info("Revive launch code: present");
		return value;
	}
} // namespace

const std::string& R2R_LaunchCode()
{
	// The first call reads it (the login happens once per game start; a retry reuses the same code).
	static const std::string code = ReadLaunchCode();
	return code;
}

const char* R2R_ClientVersion()
{
	static const bool logged = []
	{
		spdlog::info("Revive client {}", R2R_CLIENT_VERSION);
		return true;
	}();
	NOTE_UNUSED(logged);
	return R2R_CLIENT_VERSION;
}

// string function R2R_GetClientVersion()
ADD_SQFUNC(
	"string",
	R2R_GetClientVersion,
	"",
	"The Revive client release this build belongs to (r2revive/client-version.txt), e.g. \"0.2.0\"",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	g_pSquirrel[context]->pushstring(sqvm, R2R_ClientVersion());
	return SQRESULT_NOTNULL;
}
