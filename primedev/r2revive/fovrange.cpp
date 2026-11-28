#include <cstdint>
#include <cstring>

// R2Revive: the FOV setting goes to 120 instead of 110 (Video settings), in both Revive and EA mode.
// The slider's range is in video.menu, one copy each in R2Revive.Client and R2Revive.EA (cl_fovScale 1.0 to 1.6875; the
// box shows 70 + (scale - 1) / 0.55 * 40, so 1.6875 is 120). client.dll registers cl_fovScale with a maximum of 1.7, so
// the game itself takes the value. Only the number box clamps on its own: VideoOptions_FOVTextChanged (client.dll
// 0x5615f0) limits what is typed to 70-110:
//   0x561645  B9 6E 00 00 00   mov ecx, 110    the upper limit
//   0x561693  83 FB 6E         cmp ebx, 110    rewrites the box when the typed number was above the limit
// Both become 120.
// Stim's FOV kick adds 15 degrees on top of the setting (client.dll 0x2c5e10, capped at 179), so it still shows at 120.
// Offsets are for the current Titanfall 2 build; the bytes are checked first and nothing is written if they differ.
ON_DLL_LOAD_CLIENT("client.dll", R2ReviveFovRange, (CModule module))
{
	static const uint8_t limitStock[] = {0xB9, 0x6E, 0x00, 0x00, 0x00};
	static const uint8_t rewriteStock[] = {0x83, 0xFB, 0x6E};
	CMemory limit = module.Offset(0x561645);
	CMemory rewrite = module.Offset(0x561693);
	if (memcmp(limit.RCast<const void*>(), limitStock, sizeof(limitStock)) != 0 ||
		memcmp(rewrite.RCast<const void*>(), rewriteStock, sizeof(rewriteStock)) != 0)
	{
		spdlog::warn("[R2Revive] client.dll's FOV box code is not the expected build; typed FOV stays limited to 110");
		return;
	}

	limit.Offset(1).Patch("78");
	rewrite.Offset(2).Patch("78");
}
