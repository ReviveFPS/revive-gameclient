#include "party.h"
#include "core/vanilla.h"
#include "tier1/convar.h"
#include "tier1/cmd.h"
#include "client/r2client.h"

#include <cstring>
#include <string>

// R2Revive party diagnostics (docs/research/stock-party-findings.md in the workspace repo, section 9). Console commands
// only; nothing runs unless one is typed. They read and write the engine's party data that party.cpp fills from the
// Revive launcher (party.h): the party structure and the chat room users the lobby's member row draws.
//   rv_party_dump                      prints the structure, the chat room users and the four party host convars
//   rv_party_fake [leader|member] [n] [nomode]
//                                      Revive mode only: writes a made-up party of n players (2 to 6, default 2) with
//                                      you in it, then switches the lobby panel to party mode ("nomode" skips that).
//                                      The launcher's party is not shown until rv_party_clear.
//   rv_party_clear                     Revive mode only: ends the made-up party; the launcher's party comes back
//   rv_party_mode <party|chatroom>     only the panel switch the engine makes (UICodeCallback_SetChatroomMode)
//   rv_partydiag_chat 0|1|2            lines typed into the lobby's chat box: 0 untouched, 1 logs each and lets it
//                                      through, 2 logs and drops it. In Revive mode this is where party.cpp takes the
//                                      line for the Revive party chat; in EA mode it is the engine's own send
//                                      (chat.php?qt=chat-send), after the engine's check that a chat room is joined.

using namespace R2REngineParty;

namespace
{
	constexpr uintptr_t RVA_CHAT_SEND = 0x13c7d0; // void(const char* text)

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

	std::string Bounded(const char* s, size_t size)
	{
		return std::string(s, strnlen(s, size));
	}

	bool ReviveModeOnly()
	{
		if (!g_pVanillaCompatibility->GetVanillaCompatibility())
			return true;
		spdlog::info("[R2Revive] partydiag: Revive mode only (in EA mode the party belongs to Respawn's servers)");
		return false;
	}

	void SetChatroomMode(const char* mode)
	{
		void* ui = *Get().chatroomUi;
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
		const Globals& e = Get();
		AcquireSRWLockShared(e.lock);
		const Party& p = *e.party;
		spdlog::info(
			"[R2Revive] partydiag: inParty={} hardware={} leaderUid={} leaderName=\"{}\" amLeader={} amListed={} wasListed={}",
			p.inParty,
			p.hardware,
			p.leaderUid,
			Bounded(p.leaderName, sizeof(p.leaderName)),
			p.amLeader,
			p.amListed,
			p.wasListed);
		spdlog::info(
			"[R2Revive] partydiag: slotsUsed={} numSlots={} change={} searching={} room=\"{}\" playlist=\"{}\" openInvite={} \"{}\"",
			p.slotsUsed,
			*e.numSlots,
			*e.change,
			*e.searching,
			Bounded(e.room, 0x40),
			Bounded(e.playlist, 0x40),
			p.openInviteKind,
			Bounded(p.openInviteType, sizeof(p.openInviteType)));
		spdlog::info(
			"[R2Revive] partydiag: chatServer=\"{}\":{} region=\"{}\" language=\"{}\" serverAddr=\"{}\"",
			Bounded(p.chatServer, sizeof(p.chatServer)),
			p.chatServerPort,
			Bounded(p.region, sizeof(p.region)),
			Bounded(p.language, sizeof(p.language)),
			Bounded(e.serverAddr, 0x40));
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
		// The chat room users, in the order the lobby's member row draws them.
		const int users = *e.userCount;
		spdlog::info("[R2Revive] partydiag: chat room users={}", users);
		for (int i = 0; i < users && i < MAX_USERS; i++)
		{
			const ChatRoomUser* u = e.sortedUsers[i];
			if (!u)
				continue;
			spdlog::info(
				"[R2Revive] partydiag:   user {}: slot={} name=\"{}\" uid={} hardware={} role={} me={} friend={} away={} mic={} "
				"muted={} blocked={} streaming=\"{}\"",
				i,
				u->slot,
				Bounded(u->name, sizeof(u->name)),
				u->uid,
				u->hardware,
				u->role,
				u->isMe,
				u->isFriend,
				u->away,
				u->hasMic,
				u->muted,
				u->blocked,
				Bounded(u->streaming, sizeof(u->streaming)));
		}
		ReleaseSRWLockShared(e.lock);
		PrintHost("publication_hostname");
		PrintHost("party_hostname");
		PrintHost("subscription_hostname");
		PrintHost("communities_hostname");
	}

	void ConCommand_rv_party_fake(const CCommand& args)
	{
		if (!ReviveModeOnly())
			return;
		const bool asLeader = !(args.ArgC() >= 2 && !_stricmp(args.Arg(1), "member"));
		int count = args.ArgC() >= 3 ? atoi(args.Arg(2)) : 2;
		if (count < 2 || count > 6)
			count = 2;
		const bool switchMode = !(args.ArgC() >= 4 && !_stricmp(args.Arg(3), "nomode"));

		const uint64_t myUid = g_pLocalPlayerUserID ? strtoull(g_pLocalPlayerUserID, nullptr, 10) : 0;
		ConVar* nameVar = g_pCVar->FindVar("name");
		const std::string myName = nameVar && nameVar->GetString()[0] ? nameVar->GetString() : "Me";

		R2RPartyView view;
		view.numSlots = 6;
		view.leader = asLeader ? 0 : 1;
		for (int i = 0; i < count; i++)
		{
			R2RPartyMember member;
			member.me = i == 0;
			member.uid = i == 0 ? myUid : 1000000000ull + i;
			member.name = i == 0 ? myName : fmt::format("RvTest{}", static_cast<char>('A' + i - 1));
			member.away = i == 3; // the fourth shows the away color
			view.members.push_back(member);
		}
		R2R_PartyFeedHold(true);
		R2R_EnginePartyWrite(view);

		spdlog::info(
			"[R2Revive] partydiag: wrote a party of {} with you ({}, uid {}) as {}", count, myName, myUid, asLeader ? "leader" : "member");
		if (switchMode && !R2R_EnginePartyNotify(true))
			spdlog::warn("[R2Revive] partydiag: the menus are not there yet (open the lobby first)");
	}

	void ConCommand_rv_party_clear(const CCommand& args)
	{
		NOTE_UNUSED(args);
		if (!ReviveModeOnly())
			return;
		R2R_EnginePartyWrite(R2RPartyView {});
		R2R_EnginePartyNotify(false);
		R2R_PartyFeedHold(false);
		spdlog::info("[R2Revive] partydiag: party cleared (the launcher's party, if there is one, comes back)");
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
	o_ChatSend = module.Offset(RVA_CHAT_SEND).RCast<decltype(o_ChatSend)>();
	HookAttach(&(PVOID&)o_ChatSend, (PVOID)h_ChatSend);

	Cvar_rv_partydiag_chat = new ConVar(
		"rv_partydiag_chat", "0", FCVAR_NONE, "R2Revive: lines typed into the lobby's chat box, 1 logs each, 2 logs and drops it");
	RegisterConCommand("rv_party_dump", ConCommand_rv_party_dump, "R2Revive: print the engine's party data", FCVAR_CLIENTDLL);
	RegisterConCommand(
		"rv_party_fake",
		ConCommand_rv_party_fake,
		"R2Revive: write a test party: rv_party_fake [leader|member] [2-6] [nomode]",
		FCVAR_CLIENTDLL);
	RegisterConCommand("rv_party_clear", ConCommand_rv_party_clear, "R2Revive: end the test party", FCVAR_CLIENTDLL);
	RegisterConCommand("rv_party_mode", ConCommand_rv_party_mode, "R2Revive: set the lobby panel mode: party|chatroom", FCVAR_CLIENTDLL);
}
