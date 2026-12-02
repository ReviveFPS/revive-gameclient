#include "party.h"
#include "gamelink.h"
#include "inviteprompt.h"
#include "client/localchatwriter.h"
#include "client/r2client.h"
#include "core/vanilla.h"
#include "squirrel/squirrel.h"
#include "tier1/cmd.h"
#include "tier1/convar.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_set>

// R2Revive: the Revive party in the stock lobby (Phase 2F, route B of docs/research/stock-party-findings.md in the
// workspace repo). The Revive launcher sends the player's party over the game link (gamelink.cpp); every frame this
// file keeps the engine's party data equal to it, so the stock menus and match scripts show a Revive party the way
// they showed a stock one, with no script changes:
//   the party structure    -> GetPartySize, AmIPartyLeader, GetPartyLeaderName, GetParty (the lobby's PARTY | #leader
//                             header, its leader and member layouts, the Leave Party dialog) and IsPartyMember in a
//                             match (green names)
//   the chat room users    -> the row of member names in the lobby's bottom panel
// The rest of the stock party talked to Respawn's servers, so in Revive mode (not -vanilla) it is turned off or sent
// to Revive instead:
//   the engine's party frame (create, update, keep-alive, long polls, following the leader's lobby) never runs
//   the party host convars are emptied, so nothing else can post a player's EA tokens for a party
//   `party_leave` and `createparty` do nothing: stock menus run party_leave on the way out too (back to the title
//   screen, a cancelled connect) and a Revive party outlives those, and createparty empties the structure. The
//   lobby's Leave Party footer and a match's "Leave match and party" call R2R_PartyLeave instead (through
//   LeaveParty in R2Revive.Client ui/menu_matchmaking_utility.nut)
//   a line typed in the lobby's chat box goes to the Revive party chat, and the party's lines are written into it
//   hovering a member's name opens no player card (the stock one asks Respawn's servers)
// The game holds no Revive session: the launcher runs each action through revive-api.

using namespace R2REngineParty;

namespace
{
	constexpr uintptr_t RVA_PARTY_FRAME = 0x1877b0; // engine: void(), the stock party client's frame
	constexpr uintptr_t RVA_NETWORK_CHAT_SEND = 0x1f32c0; // engine: void(const char*), a line typed into a "chatroom" chat box
	constexpr uintptr_t RVA_CLIENT_PARTY_UPDATED = 0x3c6b60; // client: void(), calls UICodeCallback_PartyUpdated
	constexpr uintptr_t RVA_CLIENT_SHOW_USER_INFO = 0x3c7a10; // client: void(hardware, uid), calls UICodeCallback_ShowUserInfo
	constexpr uint8_t NO_HARDWARE = 8; // with user id 0: what the member row sends when no name has the focus

	constexpr ULONGLONG LINK_GRACE_MS = 15000; // the launcher may be away this long before the party is taken down
	constexpr size_t HISTORY_LINES = 10; // chat lines from before the game started that are still shown
	constexpr size_t MAX_SEEN = 512;
	constexpr size_t MAX_LOOK_BYTES = 4096; // one member's look; a real one is a few hundred bytes

	struct ChatLine
	{
		std::string name; // empty: a notice from R2Revive, not a player's line
		std::string text;
	};

	struct Feed
	{
		bool hold = false; // the diagnostic owns the engine's party
		uint64_t frame = 0;
		int socialVersion = 0;
		R2RPartyView wanted; // the party the launcher last sent
		std::vector<R2RInvite> invites; // invitations the launcher last sent
		ULONGLONG lastConnected = 0;
		bool notifyPending = false;
		bool shownParty = false; // the lobby panel was put in party mode
		void* uiVm = nullptr;
		bool firstSocial = true;
		std::unordered_set<std::string> seen; // chat message ids
		std::deque<std::string> seenOrder;
		std::deque<ChatLine> lines; // waiting for the lobby's chat box
		std::set<int> actions; // sent to the launcher, answer pending
		std::map<int, std::string> confirmations; // action id -> what to write in the chat box when it worked
		bool linked = false; // the launcher is there (or was a moment ago): the party it sent counts
		// The lobby line-up (client/revive_party_scene.gnut): each member's look (pilot and titan loadout) as the launcher
		// sent it, raw JSON by Revive player id, and our own look as the client script last built it.
		std::map<std::string, std::string> looks;
		std::string myLook;
	};

	Feed g_feed;

	// Party members a click in the row can offer as friends (not you, not a friend yet), by the uid the
	// row holds, and the click waiting for the menus. The click arrives in an OriginSDK hook (any thread): own lock.
	enum class Relation
	{
		None,
		Outgoing, // you sent them a request
		Incoming, // they sent you one
	};
	struct ClickTarget
	{
		std::string id;
		std::string name;
		Relation relation = Relation::None;
	};
	std::mutex g_clickMutex;
	std::map<uint64_t, ClickTarget> g_clickTargets;
	ClickTarget g_clicked; // id empty: none waiting
	bool g_ready = false;
	void (*g_clientPartyUpdated)() = nullptr;
	FnCommandCallback_t o_party_leave = nullptr;
	FnCommandCallback_t o_createparty = nullptr;

	bool ReviveMode()
	{
		return !g_pVanillaCompatibility->GetVanillaCompatibility();
	}

	std::wstring Wide(const std::string& utf8)
	{
		if (utf8.empty())
			return {};
		const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
		std::wstring wide(length > 0 ? length : 0, L'\0');
		if (length > 0)
			MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), length);
		return wide;
	}

	std::string JsonString(const char* text)
	{
		std::string out = "\"";
		for (const unsigned char* c = reinterpret_cast<const unsigned char*>(text); *c; c++)
		{
			if (*c == '"' || *c == '\\')
			{
				out += '\\';
				out += static_cast<char>(*c);
			}
			else if (*c < 0x20)
				out += fmt::format("\\u{:04x}", *c);
			else
				out += static_cast<char>(*c);
		}
		return out + "\"";
	}

	// A stand-in user id for a member whose EA user id the api did not send: stable, never zero and outside EA's range.
	uint64_t StandInUid(const std::string& id)
	{
		uint64_t hash = 14695981039346656037ull;
		for (unsigned char c : id)
			hash = (hash ^ c) * 1099511628211ull;
		return hash | 0x8000000000000000ull;
	}

	const rapidjson::Value* Member(const rapidjson::Value* object, const char* key)
	{
		if (!object || !object->IsObject())
			return nullptr;
		const auto found = object->FindMember(key);
		return found == object->MemberEnd() || found->value.IsNull() ? nullptr : &found->value;
	}

	std::string Text(const rapidjson::Value* object, const char* key)
	{
		const rapidjson::Value* value = Member(object, key);
		return value && value->IsString() ? std::string(value->GetString(), value->GetStringLength()) : std::string();
	}

	// "2026-11-29T06:31:33.123Z" (the api's ISO times, always UTC) as Unix milliseconds; 0 when unreadable.
	int64_t UnixMsOf(const std::string& iso)
	{
		std::tm tm {};
		int millis = 0;
		if (sscanf_s(iso.c_str(), "%d-%d-%dT%d:%d:%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6)
			return 0;
		const size_t dot = iso.find('.');
		if (dot != std::string::npos)
			millis = atoi(iso.substr(dot + 1, 3).c_str());
		tm.tm_year -= 1900;
		tm.tm_mon -= 1;
		const time_t seconds = _mkgmtime(&tm);
		return seconds == -1 ? 0 : static_cast<int64_t>(seconds) * 1000 + millis;
	}

	// ---- chat ----

	bool LobbyChatBoxExists()
	{
		if (!CHudChat::allHuds)
			return false;
		for (CHudChat* hud = *CHudChat::allHuds; hud != nullptr; hud = hud->next)
			if (hud->m_unknownContext == static_cast<int>(LocalChatWriter::NetworkContext) && hud->m_richText)
				return true;
		return false;
	}

	// Wide text only: the writer's narrow InsertText also copies the line into the log.
	void WriteLine(const ChatLine& line)
	{
		LocalChatWriter writer(LocalChatWriter::NetworkContext);
		writer.InsertChar(L'\n');
		if (!line.name.empty())
		{
			writer.InsertSwatchColorChange(LocalChatWriter::NetworkNameColor);
			writer.InsertText(Wide(line.name + ": ").c_str());
		}
		writer.InsertSwatchColorChange(LocalChatWriter::MainTextColor);
		writer.InsertText(Wide(line.text).c_str());
	}

	void Notice(const std::string& text)
	{
		g_feed.lines.push_back({"", text});
	}

	void Remember(const std::string& id)
	{
		g_feed.seen.insert(id);
		g_feed.seenOrder.push_back(id);
		while (g_feed.seenOrder.size() > MAX_SEEN)
		{
			g_feed.seen.erase(g_feed.seenOrder.front());
			g_feed.seenOrder.pop_front();
		}
	}

	int Send(const std::string& action)
	{
		const int id = R2R_GameLinkSend(action);
		if (id != 0)
			g_feed.actions.insert(id);
		return id;
	}

	void(__fastcall* o_NetworkChatSend)(const char* text) = nullptr;
	void __fastcall h_NetworkChatSend(const char* text)
	{
		if (!ReviveMode())
		{
			o_NetworkChatSend(text);
			return;
		}
		// Never the original: it posts to Respawn's chat with the player's EA tokens.
		static ConVar* diag = g_pCVar->FindVar("rv_partydiag_chat");
		if (diag && diag->GetInt() >= 1)
			spdlog::info(
				"[R2Revive] partydiag: lobby chat line typed{}: \"{}\"", diag->GetInt() >= 2 ? " (dropped)" : "", text ? text : "(null)");
		if (!text || !*text || (diag && diag->GetInt() >= 2))
			return;
		if (Send(fmt::format("{{\"kind\":\"chat\",\"text\":{}}}", JsonString(text))) == 0)
			Notice("Party chat needs the Revive launcher. Start Titanfall 2 from it.");
	}

	// ---- commands ----

	void ConCommand_party_leave(const CCommand& args)
	{
		if (!ReviveMode())
			o_party_leave(args);
		// Revive mode: nothing. Stock menus run this on the way out too (back to the title screen, a cancelled connect),
		// and a Revive party outlives those. Leaving is R2R_PartyLeave, from the lobby's Leave Party footer.
	}

	void ConCommand_createparty(const CCommand& args)
	{
		if (!ReviveMode())
			o_createparty(args);
		// Revive mode: nothing. The stock command empties the party structure and asks Respawn's servers for a party.
	}

	void TakeCommands()
	{
		if (!o_party_leave)
		{
			if (ConCommand* command = g_pCVar->FindCommand("party_leave"))
			{
				o_party_leave = command->m_pCommandCallback;
				command->m_pCommandCallback = ConCommand_party_leave;
			}
		}
		if (!o_createparty)
		{
			if (ConCommand* command = g_pCVar->FindCommand("createparty"))
			{
				o_createparty = command->m_pCommandCallback;
				command->m_pCommandCallback = ConCommand_createparty;
			}
		}
	}

	void EmptyHosts()
	{
		for (const char* name : {"publication_hostname", "party_hostname", "subscription_hostname", "communities_hostname"})
		{
			ConVar* host = g_pCVar->FindVar(name);
			if (host && host->GetString()[0] != '\0')
			{
				host->SetValue("");
				spdlog::info("[R2Revive] party: {} emptied (Revive mode does not use Respawn's party servers)", name);
			}
		}
	}

	// Hovering a name in the member row opens the stock player card, which asks Respawn's servers for that player
	// (user.php, with the EA tokens) and shows "fetching" until they answer. In Revive mode no card opens until Revive
	// has the numbers to fill it with (banner, level, kills, wins: Phase 4).
	void(__fastcall* o_ShowUserInfo)(uint8_t hardware, uint64_t uid) = nullptr;
	void __fastcall h_ShowUserInfo(uint8_t hardware, uint64_t uid)
	{
		if (ReviveMode())
			o_ShowUserInfo(NO_HARDWARE, 0);
		else
			o_ShowUserInfo(hardware, uid);
	}

	// OriginSDK.dll's OriginShowFriendsProfileUISync, which engine.dll calls when a name in the party row is clicked (or
	// View Profile is chosen; a single left click): it opens the EA app's profile overlay. In Revive mode a click on a
	// member who is not a friend yet asks "Add <name> as a friend?" in the menus
	// (ui/revive_party_friend.nut takes it with R2R_PartyTakeFriendClick); any other name does nothing. The arguments
	// are passed through untouched in EA mode; their exact types do not matter here (four register arguments on x64).
	// The clicked player's uid is one of them, so each is looked up. May run on an engine worker thread: only the click
	// state, which has its own lock, is touched.
	int32_t(__fastcall* o_OriginShowFriendsProfileUISync)(uint64_t, uint64_t, uint64_t, uint64_t) = nullptr;
	int32_t __fastcall h_OriginShowFriendsProfileUISync(uint64_t a, uint64_t b, uint64_t c, uint64_t d)
	{
		if (!ReviveMode())
			return o_OriginShowFriendsProfileUISync(a, b, c, d);
		std::lock_guard<std::mutex> lock(g_clickMutex);
		for (uint64_t arg : {a, b, c, d})
		{
			auto it = g_clickTargets.find(arg);
			if (arg != 0 && it != g_clickTargets.end())
			{
				g_clicked = it->second;
				spdlog::info("[R2Revive] party: {} clicked, asking to add them as a friend", g_clicked.name);
				return 0; // ORIGIN_SUCCESS
			}
		}
		spdlog::info("[R2Revive] party: a name was clicked (you or a friend): nothing to do");
		return 0;
	}

	void(__fastcall* o_PartyFrame)() = nullptr;
	void __fastcall h_PartyFrame()
	{
		if (!ReviveMode())
			o_PartyFrame();
	}

	// ---- the launcher's state ----

	void ReadSocial(const std::string& json)
	{
		rapidjson::Document doc;
		doc.Parse(json.c_str(), json.size());
		if (doc.HasParseError() || !doc.IsObject())
			return;

		R2RPartyView view;
		const rapidjson::Value* state = Member(&doc, "state");
		const rapidjson::Value* party = Member(state, "party");
		const rapidjson::Value* members = Member(party, "members");

		// Revive friends and open friend requests: friends in the row's friend colour, the rest can be added by a click.
		auto idsOf = [](const rapidjson::Value* list)
		{
			std::set<std::string> ids;
			if (list && list->IsArray())
				for (const rapidjson::Value& entry : list->GetArray())
					ids.insert(Text(&entry, "id"));
			return ids;
		};
		const std::set<std::string> friends = idsOf(Member(state, "friends"));
		const std::set<std::string> requestsOut = idsOf(Member(Member(state, "requests"), "outgoing"));
		const std::set<std::string> requestsIn = idsOf(Member(Member(state, "requests"), "incoming"));
		std::map<uint64_t, ClickTarget> clickTargets;
		std::map<std::string, std::string> looks;

		if (members && members->IsArray())
		{
			const std::string me = Text(Member(state, "me"), "id");
			const std::string leader = Text(party, "leaderId");
			const uint64_t myUid = g_pLocalPlayerUserID ? strtoull(g_pLocalPlayerUserID, nullptr, 10) : 0;
			for (const rapidjson::Value& entry : members->GetArray())
			{
				if (static_cast<int>(view.members.size()) >= MAX_MEMBERS)
					break;
				const std::string id = Text(&entry, "id");
				R2RPartyMember member;
				member.name = Text(&entry, "name");
				member.me = !id.empty() && id == me;
				// Only members in multiplayer (the launcher reports it from the game: R2R_LinkSetPlaying) are there to
				// play; the others (launcher only, game on the main menu, offline) are drawn greyed.
				const std::string status = Text(Member(&entry, "presence"), "status");
				member.away = !member.me && status != "in_game" && status != "on_server";
				member.uid = strtoull(Text(&entry, "eaUid").c_str(), nullptr, 10);
				if (member.uid == 0)
					member.uid = member.me && myUid != 0 ? myUid : StandInUid(id);
				member.id = id;
				member.isFriend = friends.count(id) > 0;
				// What they look like in the lobby, when the launcher has it (not sent by any launcher yet).
				const rapidjson::Value* look = Member(&entry, "look");
				if (look && look->IsObject() && !id.empty())
				{
					rapidjson::StringBuffer buffer;
					rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
					look->Accept(writer);
					if (buffer.GetSize() <= MAX_LOOK_BYTES)
						looks[id] = buffer.GetString();
				}
				// Clickable: every member who is not a friend yet, in multiplayer or not (greyed).
				if (!member.me && !member.isFriend && !id.empty())
					clickTargets[member.uid] = {
						id,
						member.name,
						requestsOut.count(id)  ? Relation::Outgoing
						: requestsIn.count(id) ? Relation::Incoming
											   : Relation::None};
				if (id == leader)
					view.leader = static_cast<int>(view.members.size());
				view.members.push_back(std::move(member));
			}
			const rapidjson::Value* size = Member(Member(state, "limits"), "partySize");
			view.numSlots = std::max<int>(size && size->IsInt() ? size->GetInt() : 0, static_cast<int>(view.members.size()));
		}
		g_feed.wanted = std::move(view);
		g_feed.looks = std::move(looks);
		{
			std::lock_guard<std::mutex> lock(g_clickMutex);
			g_clickTargets = std::move(clickTargets);
		}

		// Invitations for the invite prompt (inviteprompt.cpp).
		std::vector<R2RInvite> invites;
		const rapidjson::Value* incoming = Member(state, "invites");
		if (incoming && incoming->IsArray())
		{
			for (const rapidjson::Value& entry : incoming->GetArray())
			{
				R2RInvite invite;
				invite.id = Text(&entry, "id");
				invite.from = Text(Member(&entry, "from"), "name");
				invite.leader = Text(Member(&entry, "leader"), "name");
				const rapidjson::Value* size = Member(&entry, "size");
				invite.size = size && size->IsInt() ? size->GetInt() : 0;
				invite.expiresAtMs = UnixMsOf(Text(&entry, "expiresAt"));
				if (!invite.id.empty() && !invite.from.empty())
					invites.push_back(std::move(invite));
			}
		}
		g_feed.invites = std::move(invites);

		const rapidjson::Value* chat = Member(&doc, "chat");
		if (chat && chat->IsArray())
		{
			std::deque<ChatLine> fresh;
			for (const rapidjson::Value& entry : chat->GetArray())
			{
				const std::string id = Text(&entry, "id");
				if (id.empty() || g_feed.seen.count(id))
					continue;
				Remember(id);
				fresh.push_back({Text(Member(&entry, "from"), "name"), Text(&entry, "text")});
			}
			// What was said before the game started: only the last few lines.
			while (g_feed.firstSocial && fresh.size() > HISTORY_LINES)
				fresh.pop_front();
			for (ChatLine& line : fresh)
				if (!line.name.empty() && !line.text.empty())
					g_feed.lines.push_back(std::move(line));
		}
		g_feed.firstSocial = false;
	}

	void CopyString(char* dest, size_t size, const char* src)
	{
		strncpy_s(dest, size, src, _TRUNCATE);
	}
} // namespace

const Globals& R2REngineParty::Get()
{
	static const Globals globals = []()
	{
		const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleA("engine.dll"));
		Globals g {};
		g.party = reinterpret_cast<Party*>(base + RVA_PARTY);
		g.lock = reinterpret_cast<SRWLOCK*>(base + RVA_PARTY_LOCK);
		g.change = reinterpret_cast<int32_t*>(base + RVA_CHANGE);
		g.searching = reinterpret_cast<bool*>(base + RVA_SEARCHING);
		g.numSlots = reinterpret_cast<int32_t*>(base + RVA_NUM_SLOTS);
		g.room = reinterpret_cast<char*>(base + RVA_ROOM);
		g.playlist = reinterpret_cast<char*>(base + RVA_PLAYLIST);
		g.serverAddr = reinterpret_cast<char*>(base + RVA_SERVER_ADDR);
		g.chatroomUi = reinterpret_cast<void**>(base + RVA_CHATROOM_UI);
		g.users = reinterpret_cast<ChatRoomUser*>(base + RVA_USERS);
		g.sortedUsers = reinterpret_cast<ChatRoomUser**>(base + RVA_SORTED_USERS);
		g.userCount = reinterpret_cast<int32_t*>(base + RVA_USER_COUNT);
		return g;
	}();
	return globals;
}

// The member row shows the player first, then the others in the order they joined; the same order is used for the
// chat room slots. The party structure keeps the order they joined.
static std::vector<int> RowOrder(const R2RPartyView& view, int count)
{
	std::vector<int> order;
	for (int i = 0; i < count; i++)
		if (view.members[i].me)
			order.push_back(i);
	for (int i = 0; i < count; i++)
		if (!view.members[i].me)
			order.push_back(i);
	return order;
}

void R2R_EnginePartyWrite(const R2RPartyView& view)
{
	const Globals& e = Get();
	const int count = view.IsParty() ? std::min<int>(static_cast<int>(view.members.size()), MAX_MEMBERS) : 0;
	const int leader = view.leader >= 0 && view.leader < count ? view.leader : 0;

	AcquireSRWLockExclusive(e.lock);
	Party& p = *e.party;
	memset(p.members, 0, sizeof(p.members));
	// The chat room's first slots are ours: in Revive mode no chat server ever fills the table.
	*e.userCount = 0;
	for (int i = 0; i < MAX_MEMBERS; i++)
	{
		memset(&e.users[i], 0, sizeof(ChatRoomUser));
		e.users[i].slot = i;
	}

	if (count == 0)
	{
		p.inParty = 0;
		p.leaderUid = 0;
		p.leaderName[0] = '\0';
		p.amLeader = 0;
		p.amListed = 0;
		p.slotsUsed = 0;
		*e.numSlots = 0;
		*e.searching = false;
		e.room[0] = '\0';
	}
	else
	{
		bool listed = false;
		for (int i = 0; i < count; i++)
		{
			const R2RPartyMember& from = view.members[i];
			PartyMember& m = p.members[i];
			m.present = 1;
			m.uid = from.uid;
			CopyString(m.name, 0x100, from.name.c_str()); // the engine's parser copies at most 0x100
			listed = listed || from.me;
		}
		p.inParty = 1;
		p.leaderUid = view.members[leader].uid;
		CopyString(p.leaderName, sizeof(p.leaderName), view.members[leader].name.c_str());
		p.amLeader = view.members[leader].me ? 1 : 0;
		p.amListed = listed ? 1 : 0;
		p.wasListed = 0; // set, the engine would report "leader quit" when the party goes
		p.slotsUsed = count;
		p.chatServer[0] = '\0'; // no chat server: the engine opens no connection for this party
		p.chatServerPort = 0;
		*e.numSlots = std::max(view.numSlots, count);
		*e.change = 1;
		*e.searching = false;
		CopyString(e.room, 0x40, "revive");

		const std::vector<int> order = RowOrder(view, count);
		for (int row = 0; row < count; row++)
		{
			const R2RPartyMember& from = view.members[order[row]];
			ChatRoomUser& u = e.users[row];
			u.present = 1;
			u.away = from.away ? 1 : 0;
			CopyString(u.name, sizeof(u.name), from.name.c_str());
			const std::wstring wide = Wide(from.name);
			wcsncpy_s(u.wideName, std::size(u.wideName), wide.c_str(), _TRUNCATE);
			u.hardware = HARDWARE_PC;
			CopyString(u.uidText, sizeof(u.uidText), std::to_string(from.uid).c_str());
			u.isMe = from.me ? 1 : 0;
			// The stock row's colours (panels/chatroom.res): friendColor (blue) for Revive friends, defaultColor (light grey) for
			// other members, meColor (orange) for you, awayColor (grey) for members not in multiplayer, over the rest.
			u.isFriend = from.isFriend && !from.me && !from.away ? 1 : 0;
			u.role = 2;
			u.uid = from.uid;
			e.sortedUsers[row] = &u;
		}
		*e.userCount = count;
	}
	ReleaseSRWLockExclusive(e.lock);
}

bool R2R_EnginePartyMatches(const R2RPartyView& view)
{
	const Globals& e = Get();
	const int count = view.IsParty() ? std::min<int>(static_cast<int>(view.members.size()), MAX_MEMBERS) : 0;
	const int leader = view.leader >= 0 && view.leader < count ? view.leader : 0;

	bool same = true;
	AcquireSRWLockShared(e.lock);
	const Party& p = *e.party;
	if (count == 0)
		same = p.inParty == 0 && p.slotsUsed == 0 && *e.userCount == 0;
	else
	{
		bool listed = false;
		for (int i = 0; i < count; i++)
			listed = listed || view.members[i].me;
		same = p.inParty == 1 && p.slotsUsed == count && *e.userCount == count && p.amListed == (listed ? 1 : 0) &&
			   p.amLeader == (view.members[leader].me ? 1 : 0) && p.leaderUid == view.members[leader].uid &&
			   !strncmp(p.leaderName, view.members[leader].name.c_str(), sizeof(p.leaderName) - 1) &&
			   *e.numSlots == std::max(view.numSlots, count);
		const std::vector<int> order = RowOrder(view, count);
		for (int i = 0; same && i < count; i++)
		{
			const PartyMember& m = p.members[i];
			const ChatRoomUser& u = e.users[i];
			const R2RPartyMember& inRow = view.members[order[i]];
			same = m.present == 1 && m.uid == view.members[i].uid && !strncmp(m.name, view.members[i].name.c_str(), 0xff) &&
				   e.sortedUsers[i] == &u && u.present == 1 && u.uid == inRow.uid && u.away == (inRow.away ? 1u : 0u) &&
				   u.isMe == (inRow.me ? 1 : 0) && u.isFriend == (inRow.isFriend && !inRow.me && !inRow.away ? 1 : 0) &&
				   !strncmp(u.name, inRow.name.c_str(), sizeof(u.name) - 1);
		}
	}
	ReleaseSRWLockShared(e.lock);
	return same;
}

bool R2R_EnginePartyNotify(bool partyMode)
{
	CSquirrelVM* vm = g_pSquirrel[ScriptContext::UI]->m_pSQVM;
	if (!vm || !vm->sqvm)
		return false;
	void* ui = *Get().chatroomUi;
	if (!ui)
		return false;
	// What the engine does when a party's chat room replaces a Network's (engine 0x186230): the menus get
	// UICodeCallback_SetChatroomMode, which redraws the panel's header from GetPartyLeaderName.
	using SetModeFn = void(__fastcall*)(void* self, const char* mode);
	SetModeFn setMode = *reinterpret_cast<SetModeFn*>(*reinterpret_cast<uintptr_t*>(ui) + 0x440);
	setMode(ui, partyMode ? "party" : "chatroom");
	if (g_clientPartyUpdated)
		g_clientPartyUpdated();
	return true;
}

void R2R_PartyFeedHold(bool hold)
{
	g_feed.hold = hold;
}

void R2R_PartyFrame()
{
	if (!g_ready || !ReviveMode())
		return;
	Feed& feed = g_feed;
	const bool second = feed.frame++ % 60 == 0;
	if (second)
	{
		TakeCommands();
		EmptyHosts();
	}

	R2RGameLinkResult result;
	while (R2R_GameLinkNextResult(result))
	{
		auto confirmation = feed.confirmations.find(result.id);
		if (feed.actions.erase(result.id) > 0)
		{
			if (!result.ok)
				Notice(result.error.empty() ? "That did not work. Try again." : result.error);
			else if (confirmation != feed.confirmations.end())
				Notice(confirmation->second);
		}
		if (confirmation != feed.confirmations.end())
			feed.confirmations.erase(confirmation);
	}

	if (R2R_GameLinkSocialVersion() != feed.socialVersion)
	{
		const std::string json = R2R_GameLinkSocial(feed.socialVersion);
		ReadSocial(json);
	}

	// Without the launcher there is no party to show; a short gap (the launcher restarting) changes nothing.
	const ULONGLONG now = GetTickCount64();
	if (R2R_GameLinkConnected())
		feed.lastConnected = now;
	const bool linked = feed.lastConnected != 0 && now - feed.lastConnected < LINK_GRACE_MS;
	feed.linked = linked;

	// The invite prompt: the launcher's invitations while it is there; a completed hold becomes an action.
	if (feed.frame % 15 == 0)
		R2R_InvitePromptSetInvites(linked ? feed.invites : std::vector<R2RInvite>());
	const std::string inviteAction = R2R_InvitePromptFrame();
	if (!inviteAction.empty() && Send(inviteAction) == 0)
		Notice("Answering an invitation needs the Revive launcher. Start Titanfall 2 from it.");

	if (!feed.hold)
	{
		static const R2RPartyView none;
		const R2RPartyView& want = linked ? feed.wanted : none;

		// Checked all the time, not only when the launcher sends something: stock code can still empty the structure.
		if (feed.frame % 15 == 0 && !R2R_EnginePartyMatches(want))
		{
			R2R_EnginePartyWrite(want);
			feed.notifyPending = true;
			spdlog::info("[R2Revive] party: {}", want.IsParty() ? fmt::format("{} members", want.members.size()) : "none");
		}

		// New menus (a script reset) start without the panel's mode.
		void* vm = g_pSquirrel[ScriptContext::UI]->m_pSQVM;
		if (vm != feed.uiVm)
		{
			feed.uiVm = vm;
			if (want.IsParty())
				feed.notifyPending = true;
		}
		if (feed.notifyPending)
		{
			// A lobby that never showed a party keeps the header it has.
			if (!want.IsParty() && !feed.shownParty)
				feed.notifyPending = false;
			else if (R2R_EnginePartyNotify(want.IsParty()))
			{
				feed.shownParty = want.IsParty();
				feed.notifyPending = false;
			}
		}
	}

	// Only with a level loaded (the lobby or a match), as Northstar's own chat writing: the writer reads client game
	// settings that are not there on the title screen.
	CSquirrelVM* clientVm = g_pSquirrel[ScriptContext::CLIENT]->m_pSQVM;
	if (!feed.lines.empty() && clientVm && clientVm->sqvm && LobbyChatBoxExists())
	{
		for (const ChatLine& line : feed.lines)
			WriteLine(line);
		feed.lines.clear();
	}
	while (feed.lines.size() > 100) // no chat box to write to for a long time
		feed.lines.pop_front();
}

// void function R2R_PartyLeave()
ADD_SQFUNC(
	"void",
	R2R_PartyLeave,
	"",
	"Leaves the Revive party through the launcher (the lobby's Leave Party). The party the menus show follows when the "
	"launcher confirms; a refusal is written into the lobby's chat box.",
	ScriptContext::UI)
{
	NOTE_UNUSED(sqvm);
	if (ReviveMode() && Send("{\"kind\":\"leave-party\"}") == 0)
		Notice("Leaving the party needs the Revive launcher. Start Titanfall 2 from it.");
	return SQRESULT_NULL;
}

// string function R2R_PartyTakeFriendClick()
ADD_SQFUNC(
	"string",
	R2R_PartyTakeFriendClick,
	"",
	"The party member just clicked in the lobby's party row who is not a friend yet, as JSON ({id, name, relation: "
	"\"none\" | \"outgoing\" | \"incoming\"}), once; an empty string when there is none",
	ScriptContext::UI)
{
	ClickTarget clicked;
	{
		std::lock_guard<std::mutex> lock(g_clickMutex);
		clicked = std::move(g_clicked);
		g_clicked = ClickTarget();
	}
	std::string json;
	if (!clicked.id.empty())
	{
		rapidjson::StringBuffer buffer;
		rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
		writer.StartObject();
		writer.Key("id");
		writer.String(clicked.id.c_str());
		writer.Key("name");
		writer.String(clicked.name.c_str());
		writer.Key("relation");
		writer.String(clicked.relation == Relation::Outgoing ? "outgoing" : clicked.relation == Relation::Incoming ? "incoming" : "none");
		writer.EndObject();
		json = buffer.GetString();
	}
	g_pSquirrel[context]->pushstring(sqvm, json.c_str(), static_cast<int>(json.size()));
	return SQRESULT_NOTNULL;
}

// void function R2R_PartyAddFriend( string playerId, string name, bool accepting )
ADD_SQFUNC(
	"void",
	R2R_PartyAddFriend,
	"string playerId, string name, bool accepting",
	"Sends a party member a friend request (or accepts theirs) through the launcher; the result is written into the "
	"lobby's chat box.",
	ScriptContext::UI)
{
	const std::string playerId = g_pSquirrel[context]->getstring(sqvm, 1);
	const std::string name = g_pSquirrel[context]->getstring(sqvm, 2);
	const bool accepting = g_pSquirrel[context]->getbool(sqvm, 3);
	if (!ReviveMode() || playerId.empty())
		return SQRESULT_NULL;
	rapidjson::StringBuffer buffer;
	rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
	writer.StartObject();
	writer.Key("kind");
	writer.String("add-friend");
	writer.Key("playerId");
	writer.String(playerId.c_str());
	writer.EndObject();
	const int id = Send(buffer.GetString());
	if (id == 0)
		Notice("Adding friends needs the Revive launcher. Start Titanfall 2 from it.");
	else
		g_feed.confirmations[id] =
			accepting ? fmt::format("You and {} are now friends.", name) : fmt::format("Friend request sent to {}.", name);
	return SQRESULT_NULL;
}

// string function R2R_PartySceneMembers()
ADD_SQFUNC(
	"string",
	R2R_PartySceneMembers,
	"",
	"The other party members the lobby line-up stands beside you, as JSON ({\"members\": [{id, name, look?}]}): only "
	"those in multiplayer (the ones the party row does not grey), in the order they joined. look is their pilot and "
	"titan as their own game described it (R2R_PartySetMyLook), missing until the launcher sends it. No party (or no "
	"launcher, or EA mode): an empty list.",
	ScriptContext::UI | ScriptContext::CLIENT)
{
	rapidjson::StringBuffer buffer;
	rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
	writer.StartObject();
	writer.Key("members");
	writer.StartArray();
	const R2RPartyView& view = g_feed.wanted;
	if (ReviveMode() && g_feed.linked && !g_feed.hold && view.IsParty())
	{
		for (const R2RPartyMember& member : view.members)
		{
			if (member.me || member.away || member.id.empty())
				continue;
			writer.StartObject();
			writer.Key("id");
			writer.String(member.id.c_str());
			writer.Key("name");
			writer.String(member.name.c_str());
			const auto look = g_feed.looks.find(member.id);
			if (look != g_feed.looks.end())
			{
				writer.Key("look");
				writer.RawValue(look->second.c_str(), look->second.size(), rapidjson::kObjectType);
			}
			writer.EndObject();
		}
	}
	writer.EndArray();
	writer.EndObject();
	g_pSquirrel[context]->pushstring(sqvm, buffer.GetString(), static_cast<int>(buffer.GetSize()));
	return SQRESULT_NOTNULL;
}

// void function R2R_PartySetMyLook( string json )
ADD_SQFUNC(
	"void",
	R2R_PartySetMyLook,
	"string json",
	"Our own look for the other members' lobby line-up (the selected pilot and titan loadouts, as JSON), built by "
	"client/revive_party_scene.gnut whenever it changes. Kept for the launcher; not sent yet.",
	ScriptContext::CLIENT)
{
	const std::string json = g_pSquirrel[context]->getstring(sqvm, 1);
	if (json.size() <= MAX_LOOK_BYTES && json != g_feed.myLook)
	{
		g_feed.myLook = json;
		spdlog::info("[R2Revive] party: own look {}", json);
	}
	return SQRESULT_NULL;
}

ON_DLL_LOAD_CLIENT_RELIESON("engine.dll", R2ReviveParty, ConCommand, (CModule module))
{
	o_PartyFrame = module.Offset(RVA_PARTY_FRAME).RCast<decltype(o_PartyFrame)>();
	HookAttach(&(PVOID&)o_PartyFrame, (PVOID)h_PartyFrame);

	o_NetworkChatSend = module.Offset(RVA_NETWORK_CHAT_SEND).RCast<decltype(o_NetworkChatSend)>();
	HookAttach(&(PVOID&)o_NetworkChatSend, (PVOID)h_NetworkChatSend);

	// engine.dll imports OriginSDK.dll, so it is loaded by now.
	if (HMODULE origin = GetModuleHandleA("OriginSDK.dll"))
		o_OriginShowFriendsProfileUISync =
			reinterpret_cast<decltype(o_OriginShowFriendsProfileUISync)>(GetProcAddress(origin, "OriginShowFriendsProfileUISync"));
	if (o_OriginShowFriendsProfileUISync)
		HookAttach(&(PVOID&)o_OriginShowFriendsProfileUISync, (PVOID)h_OriginShowFriendsProfileUISync);
	else
		spdlog::warn("[R2Revive] party: OriginShowFriendsProfileUISync not found, a clicked name opens the EA profile");

	g_ready = true;
}

ON_DLL_LOAD_CLIENT("client.dll", R2RevivePartyClient, (CModule module))
{
	g_clientPartyUpdated = module.Offset(RVA_CLIENT_PARTY_UPDATED).RCast<decltype(g_clientPartyUpdated)>();

	o_ShowUserInfo = module.Offset(RVA_CLIENT_SHOW_USER_INFO).RCast<decltype(o_ShowUserInfo)>();
	HookAttach(&(PVOID&)o_ShowUserInfo, (PVOID)h_ShowUserInfo);
}
