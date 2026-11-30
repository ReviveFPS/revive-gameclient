// R2Revive.Gameplay: the Pilot Hunter kit (Kit 1): a second primary weapon instead of the anti-titan weapon, in
// SECONDARY (slot 2) or BACKUP (slot 3), with the pistol in the other.
//
// This file adds the item. The loadout rules (PilotHunter_* functions) are in this mod's copy of sh_loadouts.nut,
// because that file also compiles in single player; the menus are in its ui/ copies; the engine passive is in its
// sh_passives.gnut; the persistence enum value is mod.pdiff; the icon is paks/r2revive_gameplay.rpak
// (r2revive/rpak/build-rpak.ps1).
global function PilotHunter_Init

void function PilotHunter_Init()
{
	// InitItems() runs on every map load (UI: every level init) and calls these after the stock items.
	AddCallback_OnRegisterCustomItems( PilotHunter_RegisterItem )
}

void function PilotHunter_RegisterItem()
{
	// persistenceId 9: the stock pilot kits are rows 0-8 of pilot_passives; the id is a bit in the 32-bit
	// newPilotPassives / unlockedPilotPassives fields. Cost as Titan Hunter's (merits, only with progression on).
	CreatePassiveData( 9, eItemTypes.PILOT_PASSIVE1, false, "pas_pilot_hunter", "#GEAR_PILOT_HUNTER", "#GEAR_PILOT_HUNTER_DESC",
		"#GEAR_PILOT_HUNTER_DESC", $"rui/r2revive/kits/pilot_hunter", 225 )

	// Custom items are added after InitUnlocks(), and IsItemLocked() fails on an item without an unlock entry when
	// progression is on. Level 30 sorts it last in Kit 1 (Phase Embark unlocks at 29).
	InitUnlock( "pas_pilot_hunter", "", eUnlockType.PLAYER_LEVEL, 30 )
}
