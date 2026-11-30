#if SERVER
	untyped // player.GiveExtraWeaponMod is a CPlayer script class method
#endif

// R2Revive.Gameplay: the Pilot Hunter kit (Kit 1): a second primary weapon instead of the anti-titan weapon, in
// SECONDARY (slot 2) or BACKUP (slot 3), with the pistol in the other, and half the holster and draw time on every
// pilot weapon.
//
// This file adds the item and the faster swaps. The loadout rules (PilotHunter_* functions) are in this mod's copy of
// sh_loadouts.nut, because that file also compiles in single player; the menus are in its ui/ copies; the engine
// passive is in its sh_passives.gnut; the persistence enum value is mod.pdiff; the icon is paks/r2revive_gameplay.rpak
// (r2revive/rpak/build-rpak.ps1); the swap times are the weapon mod "pas_pilot_hunter" in keyvalues/scripts/weapons/.
global function PilotHunter_Init

void function PilotHunter_Init()
{
	// InitItems() runs on every map load (UI: every level init) and calls these after the stock items.
	AddCallback_OnRegisterCustomItems( PilotHunter_RegisterItem )

	#if SERVER
		AddCallback_OnPlayerGetsNewPilotLoadout( PilotHunter_OnPlayerGetsNewPilotLoadout )
	#endif
}

#if SERVER
// Faster swaps: the engine adds a player's extra weapon mods to every weapon they hold or pick up (weapons without the
// mod skip it) and drops them from a weapon that leaves the player, so the clients predict the new times from the
// weapon's mod bits. GivePilotLoadout() clears extra weapon mods (TakeAllPassives) before it runs this callback, and
// dying clears them, so this runs on every pilot loadout. Quick Swap's 0.25 holster scale multiplies on top.
void function PilotHunter_OnPlayerGetsNewPilotLoadout( entity player, PilotLoadoutDef loadout )
{
	if ( PilotHunter_IsKit( loadout.passive1 ) )
		player.GiveExtraWeaponMod( "pas_pilot_hunter" )
}
#endif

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
