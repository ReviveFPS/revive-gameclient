#include "inviteprompt.h"
#include "squirrel/squirrel.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <set>

// R2Revive: the in-game party invite prompt (Phase 2F; workspace docs/research/stock-party-findings.md, section 11).
// The prompt is drawn by scripts in two places, from the same state: R2Revive.Client ui/revive_invite_prompt.nut in the
// menus (the title screen and the lobby) and client/revive_invite_prompt.gnut on the HUD in a match. This file decides
// what they show and handles the keys.
//
// Keys: Y and N are fixed (decided 2026-11-26). Y is a chat key for many players (`say` or `say_team`), so while a
// prompt shows the game window's key-down and key-up messages for Y and N are taken here and never reach the game.
// Typed characters (WM_CHAR) still pass, so typing a y or n in an open chat box still works; only a 2-second hold acts.
// The window procedure is subclassed once per window, as soon as the window exists, and never again on that window:
// see HookWindow.

namespace
{
	constexpr ULONGLONG HOLD_MS = 2000;
	constexpr ULONGLONG SHOW_MS = 20000; // an untouched prompt declines its invitation after this

	enum Key : int
	{
		KEY_NONE = 0,
		KEY_ACCEPT = 1, // Y
		KEY_DECLINE = 2, // N
	};

	struct Prompt
	{
		std::mutex mutex;
		std::vector<R2RInvite> invites;
		std::set<std::string> handled; // acted on or timed out here; hidden even before the launcher's next state drops them
		std::map<std::string, ULONGLONG> firstShown; // when each invitation's prompt appeared (GetTickCount64)
		R2RInvite shown; // id empty: no prompt
		int key = KEY_NONE;
		ULONGLONG holdStart = 0;
	};

	Prompt g_prompt;

	// PROTOTYPE (party line-up spike, 2026-11-30): the lobby scene's camera adjust mode (R2Revive.Client
	// client/revive_party_scene.gnut, RvPartyScene_CamMode) flies the menu camera with these keys. While it is on, their
	// key messages never reach the game, so Space does not click the focused button and the arrows do not move the menu.
	std::atomic<bool> g_sceneCamCapture = false;
	// clang-format off
	constexpr int SCENE_CAM_KEYS[] = {
		'W', 'S', 'A', 'D', VK_SPACE, 'C', VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT,
		VK_SHIFT, VK_F5, VK_F6, '1', '2', '3', '4', '5', '6', VK_RETURN};
	// clang-format on

	bool SceneCamKey(WPARAM vk)
	{
		for (int key : SCENE_CAM_KEYS)
			if (static_cast<WPARAM>(key) == vk && key != VK_SHIFT)
				return true;
		return false;
	}

	HWND g_window = nullptr;
	WNDPROC g_previousProc = nullptr;
	bool g_unicode = true;
	bool g_otherHookLogged = false; // the note that another program hooked the window after us is written once per window
	uint64_t g_frame = 0;

	int64_t NowUnixMs()
	{
		FILETIME ft;
		GetSystemTimeAsFileTime(&ft);
		ULARGE_INTEGER t;
		t.LowPart = ft.dwLowDateTime;
		t.HighPart = ft.dwHighDateTime;
		return static_cast<int64_t>((t.QuadPart - 116444736000000000ull) / 10000ull);
	}

	// The invitation to show: the newest one that is still open. Caller holds the mutex.
	void ChooseShown(Prompt& p)
	{
		const int64_t now = NowUnixMs();
		const R2RInvite* best = nullptr;
		for (const R2RInvite& invite : p.invites)
		{
			if (invite.id.empty() || p.handled.count(invite.id))
				continue;
			if (invite.expiresAtMs != 0 && invite.expiresAtMs <= now)
				continue;
			if (!best || invite.expiresAtMs > best->expiresAtMs)
				best = &invite;
		}
		const std::string before = p.shown.id;
		p.shown = best ? *best : R2RInvite();
		if (p.shown.id != before)
		{
			p.key = KEY_NONE;
			p.holdStart = 0;
			if (!p.shown.id.empty())
				p.firstShown.emplace(p.shown.id, GetTickCount64()); // keeps the first time if it showed before
		}
	}

	// Milliseconds the shown prompt has left before it hides itself. Caller holds the mutex.
	ULONGLONG TimeLeftMs(const Prompt& p)
	{
		auto it = p.firstShown.find(p.shown.id);
		if (p.shown.id.empty() || it == p.firstShown.end())
			return 0;
		const ULONGLONG elapsed = GetTickCount64() - it->second;
		return elapsed >= SHOW_MS ? 0 : SHOW_MS - elapsed;
	}

	bool Showing()
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		return !g_prompt.shown.id.empty();
	}

	void KeyDown(int key)
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		if (g_prompt.shown.id.empty() || g_prompt.key != KEY_NONE)
			return; // the first key held wins until it is let go
		g_prompt.key = key;
		g_prompt.holdStart = GetTickCount64();
	}

	void KeyUp(int key)
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		if (g_prompt.key == key)
		{
			g_prompt.key = KEY_NONE;
			g_prompt.holdStart = 0;
		}
	}

	void CancelHold()
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		g_prompt.key = KEY_NONE;
		g_prompt.holdStart = 0;
	}

	LRESULT CALLBACK PromptWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
	{
		if ((msg == WM_KEYDOWN || msg == WM_KEYUP) && (wParam == 'Y' || wParam == 'N') && Showing())
		{
			const int key = wParam == 'Y' ? KEY_ACCEPT : KEY_DECLINE;
			if (msg == WM_KEYUP)
				KeyUp(key);
			else if (!(lParam & (1 << 30))) // not an auto-repeat of a key already down
				KeyDown(key);
			return 0;
		}
		if (g_sceneCamCapture && (msg == WM_KEYDOWN || msg == WM_KEYUP) && SceneCamKey(wParam))
			return 0;
		if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wParam))
			CancelHold();
		return g_unicode ? CallWindowProcW(g_previousProc, hwnd, msg, wParam, lParam)
						 : CallWindowProcA(g_previousProc, hwnd, msg, wParam, lParam);
	}

	BOOL CALLBACK FindGameWindow(HWND hwnd, LPARAM param)
	{
		DWORD pid = 0;
		GetWindowThreadProcessId(hwnd, &pid);
		if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER))
			return TRUE;
		HWND* best = reinterpret_cast<HWND*>(param);
		RECT a {}, b {};
		GetWindowRect(hwnd, &a);
		if (*best)
			GetWindowRect(*best, &b);
		if (!*best || (a.right - a.left) * (a.bottom - a.top) > (b.right - b.left) * (b.bottom - b.top))
			*best = hwnd;
		return TRUE;
	}

	LONG_PTR CurrentProc()
	{
		return g_unicode ? GetWindowLongPtrW(g_window, GWLP_WNDPROC) : GetWindowLongPtrA(g_window, GWLP_WNDPROC);
	}

	// Puts PromptWndProc in front of the game window's procedure, once per window. A program that subclasses the window
	// after us keeps PromptWndProc as its own previous procedure, so we still see every message. Going back in front of
	// it would make the two call each other until the stack runs out: that crashed the game on 2026-12-08 with
	// a third-party overlay when its hotkey was pressed. Earlier builds
	// re-hooked every second; no session before that ever needed it (the game never put its own procedure back).
	void HookWindow()
	{
		if (g_window && !IsWindow(g_window))
		{
			g_window = nullptr;
			g_previousProc = nullptr;
		}
		if (g_window)
		{
			if (!g_otherHookLogged && CurrentProc() != reinterpret_cast<LONG_PTR>(PromptWndProc))
			{
				g_otherHookLogged = true;
				spdlog::info("[R2Revive] invite prompt: another program hooked the game window after us (an overlay?); left as it is");
			}
			return;
		}

		HWND found = nullptr;
		EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&found));
		if (!found)
			return;
		g_window = found;
		g_unicode = IsWindowUnicode(found) != FALSE;
		g_otherHookLogged = false;
		const LONG_PTR current = CurrentProc();
		if (current == reinterpret_cast<LONG_PTR>(PromptWndProc))
			return;
		g_previousProc = reinterpret_cast<WNDPROC>(current);
		if (g_unicode)
			SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PromptWndProc));
		else
			SetWindowLongPtrA(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(PromptWndProc));
		spdlog::info("[R2Revive] invite prompt: listening for Y and N on the game window");
	}

	std::string TitleOf(const R2RInvite& invite)
	{
		if (invite.leader.empty() || invite.leader == invite.from)
			return invite.from + " invited you to their party";
		return invite.from + " invited you to " + invite.leader + "'s party";
	}
} // namespace

void R2R_InvitePromptSetInvites(std::vector<R2RInvite> invites)
{
	std::lock_guard<std::mutex> lock(g_prompt.mutex);
	// Forget ids the launcher no longer reports.
	auto reported = [&](const std::string& id)
	{ return std::any_of(invites.begin(), invites.end(), [&](const R2RInvite& invite) { return invite.id == id; }); };
	for (auto it = g_prompt.handled.begin(); it != g_prompt.handled.end();)
		it = reported(*it) ? std::next(it) : g_prompt.handled.erase(it);
	for (auto it = g_prompt.firstShown.begin(); it != g_prompt.firstShown.end();)
		it = reported(it->first) ? std::next(it) : g_prompt.firstShown.erase(it);
	g_prompt.invites = std::move(invites);
	ChooseShown(g_prompt);
}

std::string R2R_InvitePromptFrame()
{
	if (g_frame++ % 60 == 0)
		HookWindow();

	std::lock_guard<std::mutex> lock(g_prompt.mutex);
	ChooseShown(g_prompt); // an invitation may have expired
	// Untouched for SHOW_MS: decline it, so the inviter is not left waiting on a player who did not answer (a hold in
	// progress may still finish). Outside the game the invitation stays in the launcher until it expires there.
	if (!g_prompt.shown.id.empty() && g_prompt.key == KEY_NONE && TimeLeftMs(g_prompt) == 0)
	{
		const std::string id = g_prompt.shown.id;
		g_prompt.handled.insert(id);
		ChooseShown(g_prompt);
		spdlog::info("[R2Revive] invite prompt: timed out, declining the invitation");
		return fmt::format("{{\"kind\":\"decline-invite\",\"inviteId\":\"{}\"}}", id);
	}
	if (g_prompt.key == KEY_NONE || g_prompt.shown.id.empty())
		return {};

	// A key-up that never arrived (focus lost, another window took the key) ends the hold.
	const int vk = g_prompt.key == KEY_ACCEPT ? 'Y' : 'N';
	if (!(GetAsyncKeyState(vk) & 0x8000) || GetForegroundWindow() != g_window)
	{
		g_prompt.key = KEY_NONE;
		g_prompt.holdStart = 0;
		return {};
	}
	if (GetTickCount64() - g_prompt.holdStart < HOLD_MS)
		return {};

	const bool accept = g_prompt.key == KEY_ACCEPT;
	const std::string id = g_prompt.shown.id;
	g_prompt.handled.insert(id);
	ChooseShown(g_prompt);
	spdlog::info("[R2Revive] invite prompt: {} held, {} the invitation", accept ? "Y" : "N", accept ? "accepting" : "declining");
	return fmt::format("{{\"kind\":\"{}\",\"inviteId\":\"{}\"}}", accept ? "accept-invite" : "decline-invite", id);
}

// string function R2R_InvitePromptTitle()
ADD_SQFUNC(
	"string",
	R2R_InvitePromptTitle,
	"",
	"The party invitation on show (\"<name> invited you to their party\"), or an empty string when there is none",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	std::string title;
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		if (!g_prompt.shown.id.empty())
			title = TitleOf(g_prompt.shown);
	}
	g_pSquirrel[context]->pushstring(sqvm, title.c_str(), static_cast<int>(title.size()));
	return SQRESULT_NOTNULL;
}

// int function R2R_InvitePromptKey()
ADD_SQFUNC(
	"int",
	R2R_InvitePromptKey,
	"",
	"The key held on the invite prompt: 0 none, 1 Y (accept), 2 N (decline)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	int key;
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		key = g_prompt.key;
	}
	g_pSquirrel[context]->pushinteger(sqvm, key);
	return SQRESULT_NOTNULL;
}

// float function R2R_InvitePromptProgress()
ADD_SQFUNC(
	"float",
	R2R_InvitePromptProgress,
	"",
	"How far the held key is on the invite prompt, 0 to 1 (2 seconds to complete)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	float progress = 0.0f;
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		if (g_prompt.key != KEY_NONE)
			progress = std::min(1.0f, static_cast<float>(GetTickCount64() - g_prompt.holdStart) / static_cast<float>(HOLD_MS));
	}
	g_pSquirrel[context]->pushfloat(sqvm, progress);
	return SQRESULT_NOTNULL;
}

// float function R2R_InvitePromptTimeLeft()
ADD_SQFUNC(
	"float",
	R2R_InvitePromptTimeLeft,
	"",
	"How much of the invite prompt's 20 seconds is left, 1 to 0 (0 when no prompt shows)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	float left;
	{
		std::lock_guard<std::mutex> lock(g_prompt.mutex);
		left = static_cast<float>(TimeLeftMs(g_prompt)) / static_cast<float>(SHOW_MS);
	}
	g_pSquirrel[context]->pushfloat(sqvm, left);
	return SQRESULT_NOTNULL;
}

// void function R2R_SceneCamCapture( bool capture )
ADD_SQFUNC(
	"void",
	R2R_SceneCamCapture,
	"bool capture",
	"PROTOTYPE: while on, W A S D Space C and the arrow keys are kept from the game (the lobby scene's camera adjust mode)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	g_sceneCamCapture = g_pSquirrel[context]->getbool(sqvm, 1);
	HookWindow();
	return SQRESULT_NULL;
}

// int function R2R_SceneCamKeys()
ADD_SQFUNC(
	"int",
	R2R_SceneCamKeys,
	"",
	"PROTOTYPE: the camera keys held now, one bit each in this order: W S A D Space C Up Down Left Right Shift F5 F6 1 2 3 4 5 6 "
	"Enter (0 when the game window is not in front)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	int bits = 0;
	if (g_window && GetForegroundWindow() == g_window)
	{
		for (int i = 0; i < static_cast<int>(std::size(SCENE_CAM_KEYS)); i++)
			if (GetAsyncKeyState(SCENE_CAM_KEYS[i]) & 0x8000)
				bits |= 1 << i;
	}
	g_pSquirrel[context]->pushinteger(sqvm, bits);
	return SQRESULT_NOTNULL;
}
