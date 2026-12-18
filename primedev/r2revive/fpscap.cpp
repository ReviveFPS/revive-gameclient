#include "tier1/convar.h"

#include <cstdint>
#include <cstring>

// R2Revive: frame rates above 144 and a Max FPS choice that is kept between starts, in both Revive and EA mode.
// The choice itself is a row in Video settings (video.menu and ui/menu_revive_max_fps.nut, one copy each in
// R2Revive.Client and R2Revive.EA), bound to fps_max.
//
// The engine's frame limiter (engine.dll 0x1c84a0) takes its target from fps_max (-1, the default, follows the desktop
// refresh rate; 0 turns the limiter off) or from fps_max_vsync while v-sync is on, then clamps the target to the double
// 144.0 at 0x607920, so fps_max 240 ran at 144. Only the limiter reads that constant; it becomes 1000.0. fps_max 0 and
// targets up to 144 behave as before.
//
// fps_max is registered without an archive flag (engine.dll 0x5b13f0), so the game forgot it at every start. It gets
// FCVAR_ARCHIVE_PLAYERPROFILE here, which saves it in profile.cfg beside cl_fovScale. This runs when engine.dll loads,
// after its convars are constructed and before Host_Init reads profile.cfg.
//
// Client only: the dedicated server keeps the stock limiter (Revive's game servers set their own fps_max).
// Offsets are for the current Titanfall 2 build; each part is checked first and skipped if it differs.
ON_DLL_LOAD_CLIENT("engine.dll", R2ReviveFpsCap, (CModule module))
{
	static const uint8_t capStock[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x62, 0x40}; // the double 144.0
	CMemory cap = module.Offset(0x607920);
	if (memcmp(cap.RCast<const void*>(), capStock, sizeof(capStock)) != 0)
	{
		spdlog::warn("[R2Revive] engine.dll's frame limiter is not the expected build; frame rates stay capped at 144");
	}
	else
	{
		const double raisedCap = 1000.0;
		cap.Patch(reinterpret_cast<const uint8_t*>(&raisedCap), sizeof(raisedCap));
	}

	ConVar* fpsMax = module.Offset(0x13F0C9D0).RCast<ConVar*>();
	const char* name = fpsMax->m_ConCommandBase.m_pszName;
	if (name == nullptr || strcmp(name, "fps_max") != 0)
	{
		spdlog::warn("[R2Revive] engine.dll's fps_max is not where expected; the Max FPS choice is not kept between starts");
		return;
	}
	fpsMax->m_ConCommandBase.m_nFlags |= FCVAR_ARCHIVE_PLAYERPROFILE;
}
