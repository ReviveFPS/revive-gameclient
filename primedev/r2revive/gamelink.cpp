#include "squirrel/squirrel.h"
#include "gamelink.h"

#include <rapidjson/document.h>

#include <windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <thread>

// R2Revive's link to the Revive launcher (Phase 2F; workspace docs/research/stock-party-findings.md, section 7, and
// revive-platform apps/launcher/src/main/gamelink.ts). The launcher opens a named pipe for each game start and passes
// its name and a key in RV_PIPE and RV_PIPE_KEY; both are read once and removed from the environment, and neither is
// logged. One background thread owns the pipe (overlapped reads and writes, so a waiting read never blocks a write),
// reconnects every two seconds while the launcher is away, and speaks newline-delimited JSON:
//   game -> launcher  {"type":"hello","key","version":3}, then {"type":"action","id","action":{kind,...}} and
//                     {"type":"status","playing"} (in multiplayer or not; after hello and on every change)
//                     {"type":"show","page":"party"} (bring the launcher forward on its Party page)
//   launcher -> game  {"type":"social","connection","state","chat"} (friends and party), {"type":"result","id","ok","error"?}
// The game never holds the Revive session; the launcher runs each action through the api.
// Scripts (UI and client VMs) use R2R_LinkConnected, R2R_LinkSocialVersion, R2R_LinkSocial, R2R_LinkAction and
// R2R_LinkNextResult, and decode the JSON with DecodeJSON. Native code (party.cpp) uses the R2R_GameLink functions in
// gamelink.h; the answers to its actions go back to it, not to the scripts.

namespace
{
	constexpr int LINK_VERSION = 3; // 2: sends {"type":"status","playing"}; 3: {"type":"show","page"}
	constexpr size_t MAX_INBOX = 1024 * 1024; // one social message holds up to 200 friends: tens of KB
	constexpr size_t MAX_RESULTS = 64;
	constexpr DWORD RETRY_MS = 2000;

	struct Link
	{
		std::mutex mutex;
		bool connected = false;
		DWORD launcherPid = 0; // the pipe's server: the launcher's main process, which owns its window
		bool playing = false; // in multiplayer (the lobby or a match), told to the launcher for presence
		std::string social; // the latest {"type":"social",...} line
		int socialVersion = 0;
		std::deque<std::string> results; // answers to the scripts' actions
		std::set<int> nativeIds; // actions sent by native code that still wait for their answer
		std::deque<R2RGameLinkResult> nativeResults;
		std::deque<std::string> outbox;
		int nextId = 1;
		HANDLE wake = nullptr; // set when the outbox has lines
	};

	Link& L()
	{
		static Link* link = new Link; // never freed: the thread may run during process exit
		return *link;
	}

	std::string TakeEnv(const char* name)
	{
		char buffer[512] = {};
		const DWORD length = GetEnvironmentVariableA(name, buffer, sizeof(buffer));
		SetEnvironmentVariableA(name, nullptr); // nothing the game starts later inherits it
		if (length == 0 || length >= sizeof(buffer))
			return {};
		return std::string(buffer, length);
	}

	bool IsHex(const std::string& value, size_t length)
	{
		if (value.size() != length)
			return false;
		for (char c : value)
			if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
				return false;
		return true;
	}

	// \\.\pipe\revivefps-<32 hex>
	bool IsPipeName(const std::string& value)
	{
		const std::string prefix = "\\\\.\\pipe\\revivefps-";
		return value.rfind(prefix, 0) == 0 && IsHex(value.substr(prefix.size()), 32);
	}

	void OnLine(const std::string& line)
	{
		rapidjson::Document doc;
		doc.Parse(line.c_str(), line.size());
		if (doc.HasParseError() || !doc.IsObject() || !doc.HasMember("type") || !doc["type"].IsString())
			return;
		const std::string type = doc["type"].GetString();
		Link& link = L();
		std::lock_guard<std::mutex> lock(link.mutex);
		if (type == "social")
		{
			link.social = line;
			link.socialVersion++;
		}
		else if (type == "result")
		{
			const int id = doc.HasMember("id") && doc["id"].IsInt() ? doc["id"].GetInt() : 0;
			if (link.nativeIds.erase(id) > 0)
			{
				R2RGameLinkResult result;
				result.id = id;
				result.ok = doc.HasMember("ok") && doc["ok"].IsBool() && doc["ok"].GetBool();
				if (doc.HasMember("error") && doc["error"].IsString())
					result.error = doc["error"].GetString();
				link.nativeResults.push_back(std::move(result));
				while (link.nativeResults.size() > MAX_RESULTS)
					link.nativeResults.pop_front();
				return;
			}
			link.results.push_back(line);
			while (link.results.size() > MAX_RESULTS)
				link.results.pop_front();
		}
	}

	std::string StatusLine(bool playing)
	{
		return fmt::format("{{\"type\":\"status\",\"playing\":{}}}", playing ? "true" : "false");
	}

	// Writes one line and waits for it (the read stays pending on its own event).
	bool WriteLine(HANDLE pipe, const std::string& line, HANDLE event)
	{
		const std::string data = line + "\n";
		OVERLAPPED overlapped = {};
		overlapped.hEvent = event;
		ResetEvent(event);
		if (!WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), nullptr, &overlapped) && GetLastError() != ERROR_IO_PENDING)
			return false;
		DWORD written = 0;
		return GetOverlappedResult(pipe, &overlapped, &written, TRUE) && written == data.size();
	}

	// Runs one connection until it fails.
	void Serve(HANDLE pipe, const std::string& key)
	{
		Link& link = L();
		HANDLE readEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		HANDLE writeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

		bool ok = WriteLine(pipe, fmt::format("{{\"type\":\"hello\",\"key\":\"{}\",\"version\":{}}}", key, LINK_VERSION), writeEvent);
		if (ok)
		{
			std::lock_guard<std::mutex> lock(link.mutex);
			link.connected = true;
			ULONG pid = 0;
			link.launcherPid = GetNamedPipeServerProcessId(pipe, &pid) ? pid : 0;
			link.outbox.clear(); // actions queued while away would answer to nobody
			link.outbox.push_back(StatusLine(link.playing));
			SetEvent(link.wake);
		}

		std::string inbox;
		char buffer[16384];
		OVERLAPPED read = {};
		read.hEvent = readEvent;
		bool pending = false;
		while (ok)
		{
			if (!pending)
			{
				ResetEvent(readEvent);
				if (!ReadFile(pipe, buffer, sizeof(buffer), nullptr, &read) && GetLastError() != ERROR_IO_PENDING)
					break;
				pending = true;
			}
			HANDLE handles[2] = {readEvent, link.wake};
			const DWORD which = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
			if (which == WAIT_OBJECT_0)
			{
				pending = false;
				DWORD got = 0;
				if (!GetOverlappedResult(pipe, &read, &got, FALSE) && GetLastError() != ERROR_MORE_DATA)
					break;
				inbox.append(buffer, got);
				for (size_t end = inbox.find('\n'); end != std::string::npos; end = inbox.find('\n'))
				{
					OnLine(inbox.substr(0, end));
					inbox.erase(0, end + 1);
				}
				if (inbox.size() > MAX_INBOX)
					break;
			}
			else if (which == WAIT_OBJECT_0 + 1)
			{
				std::deque<std::string> lines;
				{
					std::lock_guard<std::mutex> lock(link.mutex);
					lines.swap(link.outbox);
				}
				for (const std::string& line : lines)
				{
					if (!WriteLine(pipe, line, writeEvent))
					{
						ok = false;
						break;
					}
				}
			}
			else
				break;
		}

		if (pending)
		{
			CancelIoEx(pipe, &read);
			DWORD ignored = 0;
			GetOverlappedResult(pipe, &read, &ignored, TRUE);
		}
		{
			std::lock_guard<std::mutex> lock(link.mutex);
			if (link.connected)
				spdlog::info("[R2Revive] launcher link lost");
			link.connected = false;
			link.outbox.clear();
			link.nativeIds.clear(); // their answers will not come
		}
		CloseHandle(readEvent);
		CloseHandle(writeEvent);
	}

	void Run(std::wstring pipeName, std::string key)
	{
		for (;;)
		{
			HANDLE pipe =
				CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
			if (pipe == INVALID_HANDLE_VALUE)
			{
				if (GetLastError() == ERROR_PIPE_BUSY)
					WaitNamedPipeW(pipeName.c_str(), RETRY_MS);
				else
					Sleep(RETRY_MS);
				continue;
			}
			spdlog::info("[R2Revive] launcher link connected");
			Serve(pipe, key);
			CloseHandle(pipe);
			Sleep(RETRY_MS);
		}
	}

	void Start()
	{
		const std::string pipe = TakeEnv("RV_PIPE");
		const std::string key = TakeEnv("RV_PIPE_KEY");
		if (pipe.empty() && key.empty())
		{
			spdlog::info("[R2Revive] launcher link: none (the game was not started from the Revive launcher)");
			return;
		}
		if (!IsPipeName(pipe) || !IsHex(key, 64))
		{
			spdlog::warn("[R2Revive] launcher link: ignored, not a Revive launcher pipe");
			return;
		}
		L().wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); // auto-reset
		std::thread(Run, std::wstring(pipe.begin(), pipe.end()), key).detach();
	}

	// Queues one action for the launcher and returns its id; 0 when not connected, or when it is not one line of JSON.
	int QueueAction(const std::string& action, bool native)
	{
		if (action.size() < 2 || action.size() > 8192 || action.front() != '{' || action.back() != '}' ||
			action.find_first_of("\r\n") != std::string::npos)
			return 0;
		Link& link = L();
		std::lock_guard<std::mutex> lock(link.mutex);
		if (!link.connected || !link.wake)
			return 0;
		const int id = link.nextId++;
		if (native)
			link.nativeIds.insert(id);
		link.outbox.push_back(fmt::format("{{\"type\":\"action\",\"id\":{},\"action\":{}}}", id, action));
		SetEvent(link.wake);
		return id;
	}
} // namespace

bool R2R_GameLinkAvailable()
{
	return L().wake != nullptr;
}

bool R2R_GameLinkConnected()
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	return link.connected;
}

int R2R_GameLinkSocialVersion()
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	return link.socialVersion;
}

std::string R2R_GameLinkSocial(int& version)
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	version = link.socialVersion;
	return link.social;
}

int R2R_GameLinkSend(const std::string& actionJson)
{
	return QueueAction(actionJson, true);
}

bool R2R_GameLinkShowParty()
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	if (!link.connected || !link.wake)
		return false;
	// Windows lets only the program in front give the foreground away: without this the launcher can restore a minimized
	// window but not bring an open one in front of the game. Works while the game is the foreground program (a click).
	if (link.launcherPid)
		AllowSetForegroundWindow(link.launcherPid);
	link.outbox.push_back("{\"type\":\"show\",\"page\":\"party\"}");
	SetEvent(link.wake);
	return true;
}

bool R2R_GameLinkNextResult(R2RGameLinkResult& result)
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	if (link.nativeResults.empty())
		return false;
	result = std::move(link.nativeResults.front());
	link.nativeResults.pop_front();
	return true;
}

// bool function R2R_LinkConnected()
ADD_SQFUNC(
	"bool",
	R2R_LinkConnected,
	"",
	"Whether the game is connected to the Revive launcher (friends and party come through it)",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	g_pSquirrel[context]->pushbool(sqvm, link.connected);
	return SQRESULT_NOTNULL;
}

// int function R2R_LinkSocialVersion()
ADD_SQFUNC(
	"int",
	R2R_LinkSocialVersion,
	"",
	"Goes up by one each time the launcher sends new friends and party state",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	g_pSquirrel[context]->pushinteger(sqvm, link.socialVersion);
	return SQRESULT_NOTNULL;
}

// string function R2R_LinkSocial()
ADD_SQFUNC(
	"string",
	R2R_LinkSocial,
	"",
	"The launcher's latest friends and party state as JSON ({type, connection, state, chat}), or an empty string",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	Link& link = L();
	std::string social;
	{
		std::lock_guard<std::mutex> lock(link.mutex);
		social = link.social;
	}
	g_pSquirrel[context]->pushstring(sqvm, social.c_str(), static_cast<int>(social.size()));
	return SQRESULT_NOTNULL;
}

// void function R2R_LinkSetPlaying( bool playing )
ADD_SQFUNC(
	"void",
	R2R_LinkSetPlaying,
	"bool playing",
	"Tells the launcher whether the player is in multiplayer (the lobby or a match): party members who are not show as "
	"away. Sent only when it changes, and again after a reconnect",
	ScriptContext::UI)
{
	const bool playing = g_pSquirrel[context]->getbool(sqvm, 1);
	Link& link = L();
	std::lock_guard<std::mutex> lock(link.mutex);
	if (playing != link.playing)
	{
		link.playing = playing;
		if (link.connected && link.wake)
		{
			link.outbox.push_back(StatusLine(playing));
			SetEvent(link.wake);
		}
	}
	return SQRESULT_NULL;
}

// int function R2R_LinkAction( string actionJson )
ADD_SQFUNC(
	"int",
	R2R_LinkAction,
	"string actionJson",
	"Asks the launcher to do a friends or party action ({kind, ...}); returns its id for R2R_LinkNextResult, or 0 when "
	"not connected",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	const std::string action = g_pSquirrel[context]->getstring(sqvm, 1);
	g_pSquirrel[context]->pushinteger(sqvm, QueueAction(action, false));
	return SQRESULT_NOTNULL;
}

// string function R2R_LinkNextResult()
ADD_SQFUNC(
	"string",
	R2R_LinkNextResult,
	"",
	"The next answer from the launcher as JSON ({type: \"result\", id, ok, error}), or an empty string",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	Link& link = L();
	std::string result;
	{
		std::lock_guard<std::mutex> lock(link.mutex);
		if (!link.results.empty())
		{
			result = link.results.front();
			link.results.pop_front();
		}
	}
	g_pSquirrel[context]->pushstring(sqvm, result.c_str(), static_cast<int>(result.size()));
	return SQRESULT_NOTNULL;
}

ON_DLL_LOAD_CLIENT("engine.dll", R2ReviveGameLink, (CModule module))
{
	NOTE_UNUSED(module);
	Start();
}
