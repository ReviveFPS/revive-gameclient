#include "tier1/convar.h"
#include "tier1/cmd.h"
#include "client/r2client.h"

#include <cstddef>
#include <cstring>
#include <string>

// R2Revive party diagnostics for the 2F spike (docs/research/stock-party-findings.md in the workspace repo, section 9).
// Console commands only; nothing runs unless one is typed. They read and write the engine's party structure, the one
// every stock party function in client.dll reads (GetPartySize, AmIPartyLeader, GetPartyLeaderName, ...):
//   rv_party_dump                      prints the structure and the four party host convars
//   rv_party_fake [leader|member] [n]  writes a made-up party of n players (2 to 6, default 2) with you in it, then
//                                      switches the lobby panel to party mode; "nomode" as a third word skips that
//   rv_party_clear                     empties the structure and switches the panel back to chat-room mode
//   rv_party_mode <party|chatroom>     only the panel switch the engine makes (UICodeCallback_SetChatroomMode)
//   rv_partydiag_chat 0|1|2            the engine's party chat send (chat.php?qt=chat-send): 0 untouched, 1 logs each
//                                      message and lets it through, 2 logs and drops it
// Layout from engine.dll's partyData parser (0x13a240) and the panel switch in 0x186230; the writes copy what the
// parser does under the same lock. Offsets are for the current Titanfall 2 build only.

namespace
{
	constexpr uintptr_t RVA_PARTY = 0x13147ae0;
	constexpr uintptr_t RVA_PARTY_LOCK = 0x130e58c0; // SRWLOCK
	constexpr uintptr_t RVA_CHANGE = 0x1314adb4; // int, the party's change counter
	constexpr uintptr_t RVA_SEARCHING = 0x1314adb8; // bool
	constexpr uintptr_t RVA_NUM_SLOTS = 0x1314af7c; // int
	constexpr uintptr_t RVA_ROOM = 0x1314af80; // char[0x40]
	constexpr uintptr_t RVA_PLAYLIST = 0x1314afc0; // char[0x40]
	constexpr uintptr_t RVA_SERVER_ADDR = 0x1314b004; // char[0x40]
	constexpr uintptr_t RVA_CHATROOM_UI = 0xf849aa8; // object*, vtable slot 0x440 = set chat room mode
	constexpr uintptr_t RVA_CHAT_SEND = 0x13c7d0; // void(const char* text)

	constexpr int MAX_MEMBERS = 32;
	constexpr int MEMBER_SIZE = 0x170;

#pragma pack(push, 1)
	struct PartyMember
	{
		uint8_t present; // +0x000
		uint8_t unknown1[2]; // +0x001 (the parser computes a hardware value here; not seen stored)
		char name[0x101]; // +0x003
		float mu; // +0x104 skill
		uint64_t uid; // +0x108
		uint8_t unknown2[0x54]; // +0x110
		int32_t callsignIcon; // +0x164 patch index ("player%iicon")
		uint8_t unknown3[0x8]; // +0x168
	};
	static_assert(sizeof(PartyMember) == MEMBER_SIZE);

	struct Party
	{
		int32_t inParty; // +0x000
		uint8_t hardware; // +0x004
		uint8_t pad0[3];
		uint64_t leaderUid; // +0x008 ("creator")
		char leaderName[0x100]; // +0x010
		int32_t openInviteKind; // +0x110
		char openInviteType[0x20]; // +0x114
		uint8_t unknown0[0x44]; // +0x134
		int32_t slotsUsed; // +0x178
		char region[0x20]; // +0x17c
		char language[0x20]; // +0x19c
		char chatServer[0x40]; // +0x1bc
		uint16_t chatServerPort; // +0x1fc
		uint8_t amLeader; // +0x1fe
		uint8_t amListed; // +0x1ff
		uint8_t unknown1[0x8]; // +0x200
		PartyMember members[MAX_MEMBERS]; // +0x208
	};
	static_assert(offsetof(Party, slotsUsed) == 0x178);
	static_assert(offsetof(Party, chatServer) == 0x1bc);
	static_assert(offsetof(Party, amLeader) == 0x1fe);
	static_assert(offsetof(Party, members) == 0x208);
#pragma pack(pop)

	Party* g_party = nullptr;
	SRWLOCK* g_partyLock = nullptr;
	int32_t* g_change = nullptr;
	bool* g_searching = nullptr;
	int32_t* g_numSlots = nullptr;
	char* g_room = nullptr;
	char* g_playlist = nullptr;
	char* g_serverAddr = nullptr;
	void** g_chatroomUi = nullptr;

	ConVar* Cvar_rv_partydiag_chat = nullptr;

	void(__fastcall* o_ChatSend)(const char* text) = nullptr;
	void __fastcall h_ChatSend(const char* text)
	{
		const int mode = Cvar_rv_partydiag_chat ? Cvar_rv_partydiag_chat->GetInt() : 0;
		if (mode >= 1)
			spdlog::info("[R2Revive] partydiag: party chat send{}: \"{}\"", mode >= 2 ? " (dropped)" : "", text ? text : "(null)");
		if (mode >= 2)
			return;
		o_ChatSend(text);
	}

	void CopyString(char* dest, size_t size, const char* src)
	{
		strncpy_s(dest, size, src, _TRUNCATE);
	}

	std::string Bounded(const char* s, size_t size)
	{
		return std::string(s, strnlen(s, size));
	}

	void SetChatroomMode(const char* mode)
	{
		void* ui = *g_chatroomUi;
		if (!ui)
		{
			spdlog::warn("[R2Revive] partydiag: no chat room UI object yet (open the lobby first)");
			return;
		}
		using SetModeFn = void(__fastcall*)(void* self, const char* mode);
		SetModeFn setMode = *reinterpret_cast<SetModeFn*>(*reinterpret_cast<uintptr_t*>(ui) + 0x440);
		setMode(ui, mode);
		spdlog::info("[R2Revive] partydiag: chat room mode set to \"{}\"", mode);
	}

	void PrintHost(const char* name)
	{
		ConVar* var = g_pCVar->FindVar(name);
		spdlog::info("[R2Revive] partydiag:   {} = \"{}\"", name, var ? var->GetString() : "(no such convar)");
	}

	void ConCommand_rv_party_dump(const CCommand& args)
	{
		NOTE_UNUSED(args);
		AcquireSRWLockShared(g_partyLock);
		const Party& p = *g_party;
		spdlog::info(
			"[R2Revive] partydiag: inParty={} hardware={} leaderUid={} leaderName=\"{}\" amLeader={} amListed={}",
			p.inParty,
			p.hardware,
			p.leaderUid,
			Bounded(p.leaderName, sizeof(p.leaderName)),
			p.amLeader,
			p.amListed);
		spdlog::info(
			"[R2Revive] partydiag: slotsUsed={} numSlots={} change={} searching={} room=\"{}\" playlist=\"{}\" openInvite={} \"{}\"",
			p.slotsUsed,
			*g_numSlots,
			*g_change,
			*g_searching,
			Bounded(g_room, 0x40),
			Bounded(g_playlist, 0x40),
			p.openInviteKind,
			Bounded(p.openInviteType, sizeof(p.openInviteType)));
		spdlog::info(
			"[R2Revive] partydiag: chatServer=\"{}\":{} region=\"{}\" language=\"{}\" serverAddr=\"{}\"",
			Bounded(p.chatServer, sizeof(p.chatServer)),
			p.chatServerPort,
			Bounded(p.region, sizeof(p.region)),
			Bounded(p.language, sizeof(p.language)),
			Bounded(g_serverAddr, 0x40));
		for (int i = 0; i < MAX_MEMBERS; i++)
		{
			const PartyMember& m = p.members[i];
			if (!m.present && m.uid == 0 && m.name[0] == '\0')
				continue;
			spdlog::info(
				"[R2Revive] partydiag:   member {}: present={} name=\"{}\" uid={} mu={} icon={} bytes1-2={:02x}{:02x}",
				i,
				m.present,
				Bounded(m.name, sizeof(m.name)),
				m.uid,
				m.mu,
				m.callsignIcon,
				m.unknown1[0],
				m.unknown1[1]);
		}
		ReleaseSRWLockShared(g_partyLock);
		PrintHost("publication_hostname");
		PrintHost("party_hostname");
		PrintHost("subscription_hostname");
		PrintHost("communities_hostname");
	}

	void ConCommand_rv_party_fake(const CCommand& args)
	{
		const bool asLeader = !(args.ArgC() >= 2 && !_stricmp(args.Arg(1), "member"));
		int count = args.ArgC() >= 3 ? atoi(args.Arg(2)) : 2;
		if (count < 2 || count > 6)
			count = 2;
		const bool switchMode = !(args.ArgC() >= 4 && !_stricmp(args.Arg(3), "nomode"));

		const uint64_t myUid = g_pLocalPlayerUserID ? strtoull(g_pLocalPlayerUserID, nullptr, 10) : 0;
		ConVar* nameVar = g_pCVar->FindVar("name");
		std::string myName = nameVar && nameVar->GetString()[0] ? nameVar->GetString() : "Me";

		AcquireSRWLockExclusive(g_partyLock);
		Party& p = *g_party;
		memset(p.members, 0, sizeof(p.members));
		for (int i = 0; i < count; i++)
		{
			PartyMember& m = p.members[i];
			m.present = 1;
			if (i == 0)
			{
				m.uid = myUid;
				CopyString(m.name, 0x100, myName.c_str()); // the parser copies at most 0x100
			}
			else
			{
				m.uid = 1000000000ull + i;
				CopyString(m.name, 0x100, fmt::format("RvTest{}", static_cast<char>('A' + i - 1)).c_str());
			}
		}
		const PartyMember& leader = asLeader ? p.members[0] : p.members[1];
		p.inParty = 1;
		p.leaderUid = leader.uid;
		CopyString(p.leaderName, sizeof(p.leaderName), leader.name);
		p.amLeader = asLeader ? 1 : 0;
		p.amListed = 1;
		p.slotsUsed = count;
		*g_numSlots = 6;
		*g_change = *g_change + 1 > 0 ? *g_change + 1 : 1;
		*g_searching = false;
		CopyString(g_room, 0x40, "rvdiag");
		ReleaseSRWLockExclusive(g_partyLock);

		spdlog::info(
			"[R2Revive] partydiag: wrote a party of {} with you ({}, uid {}) as {}",
			count,
			myName,
			myUid,
			asLeader ? "leader" : "member");
		if (switchMode)
			SetChatroomMode("party");
	}

	void ConCommand_rv_party_clear(const CCommand& args)
	{
		NOTE_UNUSED(args);
		AcquireSRWLockExclusive(g_partyLock);
		Party& p = *g_party;
		p.inParty = 0;
		p.leaderUid = 0;
		p.leaderName[0] = '\0';
		p.amLeader = 0;
		p.amListed = 0;
		p.slotsUsed = 0;
		memset(p.members, 0, sizeof(p.members));
		*g_numSlots = 0;
		*g_searching = false;
		g_room[0] = '\0';
		ReleaseSRWLockExclusive(g_partyLock);
		spdlog::info("[R2Revive] partydiag: party cleared");
		SetChatroomMode("chatroom");
	}

	void ConCommand_rv_party_mode(const CCommand& args)
	{
		if (args.ArgC() < 2 || (_stricmp(args.Arg(1), "party") && _stricmp(args.Arg(1), "chatroom")))
		{
			spdlog::info("[R2Revive] partydiag: usage: rv_party_mode party|chatroom");
			return;
		}
		SetChatroomMode(_stricmp(args.Arg(1), "party") ? "chatroom" : "party");
	}
} // namespace

ON_DLL_LOAD_CLIENT_RELIESON("engine.dll", R2RevivePartyDiag, ConCommand, (CModule module))
{
	g_party = module.Offset(RVA_PARTY).RCast<Party*>();
	g_partyLock = module.Offset(RVA_PARTY_LOCK).RCast<SRWLOCK*>();
	g_change = module.Offset(RVA_CHANGE).RCast<int32_t*>();
	g_searching = module.Offset(RVA_SEARCHING).RCast<bool*>();
	g_numSlots = module.Offset(RVA_NUM_SLOTS).RCast<int32_t*>();
	g_room = module.Offset(RVA_ROOM).RCast<char*>();
	g_playlist = module.Offset(RVA_PLAYLIST).RCast<char*>();
	g_serverAddr = module.Offset(RVA_SERVER_ADDR).RCast<char*>();
	g_chatroomUi = module.Offset(RVA_CHATROOM_UI).RCast<void**>();

	o_ChatSend = module.Offset(RVA_CHAT_SEND).RCast<decltype(o_ChatSend)>();
	HookAttach(&(PVOID&)o_ChatSend, (PVOID)h_ChatSend);

	Cvar_rv_partydiag_chat = new ConVar(
		"rv_partydiag_chat", "0", FCVAR_NONE, "R2Revive: party chat send, 1 logs each message, 2 logs and drops it");
	RegisterConCommand("rv_party_dump", ConCommand_rv_party_dump, "R2Revive: print the engine's party structure", FCVAR_CLIENTDLL);
	RegisterConCommand(
		"rv_party_fake",
		ConCommand_rv_party_fake,
		"R2Revive: write a test party: rv_party_fake [leader|member] [2-6] [nomode]",
		FCVAR_CLIENTDLL);
	RegisterConCommand("rv_party_clear", ConCommand_rv_party_clear, "R2Revive: empty the engine's party structure", FCVAR_CLIENTDLL);
	RegisterConCommand("rv_party_mode", ConCommand_rv_party_mode, "R2Revive: set the lobby panel mode: party|chatroom", FCVAR_CLIENTDLL);
}
