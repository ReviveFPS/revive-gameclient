#include <windows.h>

#include <string>

// R2Revive: the game window and its taskbar button show Titanfall 2's own icon, in both Revive and EA mode, so they are
// not mistaken for the Revive launcher, whose icon R2ReviveLauncher.exe has.
//
// The engine gives its window class the icon 101 of the exe that runs (LoadIconA at engine.dll 0x1cd3dd), which is
// R2ReviveLauncher.exe here. That import goes to LoadGameIcon below, which reads icon 101 from the player's
// Titanfall2.exe instead: the artwork is EA's, so we do not ship a copy. Without that file the window keeps the Revive
// icon.
//
// The offset is for the current Titanfall 2 build; it is checked first and skipped if it differs.

namespace
{
	HICON WINAPI LoadGameIcon(HINSTANCE instance, LPCSTR name)
	{
		if (name != MAKEINTRESOURCEA(101))
			return LoadIconA(instance, name);

		// Titanfall2.exe is beside the exe that runs.
		wchar_t exe[MAX_PATH];
		const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
		if (length > 0 && length < MAX_PATH)
		{
			std::wstring path(exe, length);
			path = path.substr(0, path.find_last_of(L"\\/") + 1) + L"Titanfall2.exe";
			// Stays loaded (as data, nothing in it runs): Windows may read the icon's other sizes from it later.
			static const HMODULE game = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
			const HICON icon = game ? LoadIconA(game, name) : nullptr;
			if (icon)
				return icon;
		}
		spdlog::warn("[R2Revive] no icon from Titanfall2.exe (error {}); the window keeps the Revive icon", GetLastError());
		return LoadIconA(instance, name);
	}
} // namespace

ON_DLL_LOAD_CLIENT("engine.dll", R2ReviveWindowIcon, (CModule module))
{
	CMemory import = module.Offset(0x5BE948);
	const HMODULE user32 = GetModuleHandleW(L"user32.dll");
	if (!user32 || *import.RCast<FARPROC*>() != GetProcAddress(user32, "LoadIconA"))
	{
		spdlog::warn("[R2Revive] engine.dll's LoadIconA import is not where expected; the window keeps the Revive icon");
		return;
	}
	const auto replacement = &LoadGameIcon;
	import.Patch(reinterpret_cast<const uint8_t*>(&replacement), sizeof(replacement));
}
