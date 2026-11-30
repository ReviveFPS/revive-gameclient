#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// R2Revive: the Revive party in the stock lobby (Phase 2F; workspace docs/research/stock-party-findings.md).
// The stock party lives in engine.dll: one structure that every script party function reads (GetPartySize,
// AmIPartyLeader, GetPartyLeaderName, GetParty, and IsPartyMember in a match), and a table of chat room users that the
// lobby's row of member names draws. Respawn's servers filled both; in Revive mode party.cpp fills them from the party
// the Revive launcher sends over the game link, and keeps the engine's own party client off.
// Offsets are for the current Titanfall 2 build only (engine.dll and client.dll dated 2023-09-26).

namespace R2REngineParty
{
	constexpr uintptr_t RVA_PARTY = 0x13147ae0;
	constexpr uintptr_t RVA_PARTY_LOCK = 0x130e58c0; // SRWLOCK; also guards the chat room users
	constexpr uintptr_t RVA_CHANGE = 0x1314adb4; // int, the party's change counter as the server last sent it
	constexpr uintptr_t RVA_SEARCHING = 0x1314adb8; // bool
	constexpr uintptr_t RVA_NUM_SLOTS = 0x1314af7c; // int
	constexpr uintptr_t RVA_ROOM = 0x1314af80; // char[0x40]
	constexpr uintptr_t RVA_PLAYLIST = 0x1314afc0; // char[0x40]
	constexpr uintptr_t RVA_SERVER_ADDR = 0x1314b004; // char[0x40]
	constexpr uintptr_t RVA_CHATROOM_UI = 0xf849aa8; // object*, vtable slot 0x440 = set chat room mode
	constexpr uintptr_t RVA_USERS = 0x13f14530; // ChatRoomUser[0x800], indexed by the chat server's slot number
	constexpr uintptr_t RVA_SORTED_USERS = 0x13f805e8; // ChatRoomUser*[0x800], the present users in display order
	constexpr uintptr_t RVA_USER_COUNT = 0x13f805d8; // int, entries in the sorted list (what the row draws)

	constexpr int MAX_MEMBERS = 32;
	constexpr int MEMBER_SIZE = 0x170;
	constexpr int MAX_USERS = 0x800;
	constexpr uint8_t HARDWARE_PC = 2; // the engine's hardware names: X1, PS4, PC, IPHONE, ANDROID, SERVER

#pragma pack(push, 1)
	struct PartyMember
	{
		uint8_t present; // +0x000
		uint8_t unknown1[2]; // +0x001 (the parser computes a hardware value here; not seen stored)
		char name[0x101]; // +0x003
		float mu; // +0x104 skill
		uint64_t uid; // +0x108 (IsPartyMember compares a player's user id with these)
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
		uint8_t wasListed; // +0x200: the engine's party frame reports "leader quit" when this is set and amListed is not
		uint8_t unknown1[0x7]; // +0x201
		PartyMember members[MAX_MEMBERS]; // +0x208
	};
	static_assert(offsetof(Party, slotsUsed) == 0x178);
	static_assert(offsetof(Party, chatServer) == 0x1bc);
	static_assert(offsetof(Party, amLeader) == 0x1fe);
	static_assert(offsetof(Party, members) == 0x208);

	// One user of the chat room (the party's, or a Network's). The chat server sent these over UDP (engine 0x1f2ad0
	// reads one); the lobby's member row (client.dll CHorizontalCommunityChatRoomList, paint 0x4b8bc0) copies them out
	// through the engine interface (count 0x1f0d30, by position 0x1f0870) and draws each (0x4b6b20).
	struct ChatRoomUser
	{
		uint8_t present; // +0x00
		uint8_t pad0[3];
		uint32_t slot; // +0x04 its index in the table
		uint32_t away; // +0x08 1 draws the name in the row's awayColor
		char name[0x18]; // +0x0c UTF-8
		wchar_t wideName[0x18]; // +0x24 what the row draws
		uint8_t unknown0[0x18]; // +0x54
		uint8_t hardware; // +0x6c
		char uidText[0x24]; // +0x6d
		uint8_t hasMic; // +0x91 draws the speaker icon
		uint8_t isMe; // +0x92 meColor, and first in the row
		uint8_t blocked; // +0x93 on the EA block list
		uint8_t muted; // +0x94
		uint8_t isFriend; // +0x95 friendColor
		uint8_t pad1[2];
		uint32_t role; // +0x98 0 owner, 1 admin (Network chat rooms; they get an icon), 2 everyone else
		uint8_t pad2[4];
		uint64_t uid; // +0xa0 what hovering a name passes to UICodeCallback_ShowUserInfo
		int64_t lastTalkMs; // +0xa8
		uint8_t unknown1; // +0xb0
		char streaming[0x10]; // +0xb1 not empty draws the broadcasting icon
		uint8_t pad3[3];
		int32_t drawX, drawY, drawWide, drawTall; // +0xc4 written by the row while drawing its own copy
		uint8_t pad4[4];
	};
	static_assert(sizeof(ChatRoomUser) == 0xd8);
	static_assert(offsetof(ChatRoomUser, wideName) == 0x24);
	static_assert(offsetof(ChatRoomUser, hardware) == 0x6c);
	static_assert(offsetof(ChatRoomUser, hasMic) == 0x91);
	static_assert(offsetof(ChatRoomUser, role) == 0x98);
	static_assert(offsetof(ChatRoomUser, uid) == 0xa0);
	static_assert(offsetof(ChatRoomUser, streaming) == 0xb1);
	static_assert(offsetof(ChatRoomUser, drawX) == 0xc4);
#pragma pack(pop)

	struct Globals
	{
		Party* party;
		SRWLOCK* lock;
		int32_t* change;
		bool* searching;
		int32_t* numSlots;
		char* room;
		char* playlist;
		char* serverAddr;
		void** chatroomUi;
		ChatRoomUser* users;
		ChatRoomUser** sortedUsers;
		int32_t* userCount;
	};

	// The engine's party data; engine.dll must be loaded.
	const Globals& Get();
} // namespace R2REngineParty

struct R2RPartyMember
{
	std::string name;
	uint64_t uid = 0; // the EA user id
	bool me = false;
	bool away = false;
	std::string id; // the Revive player id
	bool isFriend = false; // a Revive friend: drawn in friendColor (the stock row's friend blue)

	bool operator==(const R2RPartyMember&) const = default;
};

// A party as the lobby shows it. Fewer than two members means no party: the stock lobby treats a player alone that way.
struct R2RPartyView
{
	std::vector<R2RPartyMember> members; // in the order they joined
	int leader = 0; // index into members
	int numSlots = 0;

	bool IsParty() const { return members.size() >= 2; }
	bool operator==(const R2RPartyView&) const = default;
};

// Writes the party into the engine (the structure and the chat room users), or empties both when it is no party.
void R2R_EnginePartyWrite(const R2RPartyView& view);
// Whether the engine holds exactly this party.
bool R2R_EnginePartyMatches(const R2RPartyView& view);
// Tells the menus what the engine would have told them: the lobby panel's mode, and that the party changed. Game thread
// only. False when the menus are not there yet.
bool R2R_EnginePartyNotify(bool partyMode);

// The diagnostic (partydiag.cpp) writes test parties; while it holds the feed, the launcher's party is not written.
void R2R_PartyFeedHold(bool hold);

// Called by the host frame hook (engine/hoststate.cpp) after every engine frame.
void R2R_PartyFrame();
