# R2Revive tooling

R2Revive is a fork of NorthstarLauncher for playing on official Titanfall 2 servers (`-vanilla`), and the game side of
Revive's own dedicated servers (see "Server capture" below).
Everything R2Revive-specific outside `primedev/` lives in this folder, to keep merges from upstream clean.

| Script | What it does |
|---|---|
| `build.cmd` | Builds `Northstar.dll` and `NorthstarLauncher.exe` into `build\game` (VS 2022, CMake, Ninja) |
| `install.cmd` | Copies the build into the game as the `R2Revive` profile (Revive mode's mods) plus `R2ReviveLauncher.exe` |
| `launch-diag.cmd` | Starts R2Revive on official servers with matchmaking/network logging turned on |

Typical loop: `build.cmd && install.cmd`, then `launch-diag.cmd`.

The game folder defaults to `C:\Program Files\EA Games\Titanfall2`; set `TF2_DIR` to override.

## Server capture (Revive dedicated servers)

On a Revive dedicated server (`-dedicated`, started by Revive's server wrapper) R2Revive records every match as trusted
telemetry. Two parts:

- The `R2Revive.Server` mod: `SERVER && MP` scripts hooking the server's callbacks and calling the native functions
  below. It is server only, so it lives with Revive's game server setup, not here, and never
  ships to players.
- `primedev/r2revive/serverevents.cpp`: the natives. `R2R_ServerMatchBegin( rulesetJson )` starts a match (a UUID v7
  match id) and returns its id; `R2R_ServerEvent( json )` adds the envelope (match id, server id, build, ruleset,
  `seq`, UTC time, server tick) and queues one line for `<profile>\matches\<match id>\events.jsonl`; `R2R_ServerFlush()` waits up
  to a quarter second for the queue to drain; `R2R_ServerDisconnectReason( uid )` returns the engine's reason for that
  player's last disconnect (noted by a one-line hook in `server/auth/serverauthentication.cpp`);
  `R2R_ServerPlaylistOverrides()` returns the playlist variables that differ from the playlist's own values, as JSON
  (names noted by a one-line hook in `shared/playlist.cpp`; the ruleset's `overrides_hash` is made from them). A background thread
  does the file writes; the queue holds at most 8 MB, and events dropped when it is full leave a gap in `seq`. The
  server id and the Northstar and game versions come from `<profile>\rv_server.json`, written by the wrapper.

Capture is off on listen servers and clients: `R2R_ServerMatchBegin` returns an empty id there and nothing is written.
The event list and fields follow Revive's telemetry contract, which is not part of this repository.

## Revive launch code (client)

The Revive launcher asks Revive's api for a one-time launch code before each game start and passes it in the
`RV_LINK_CODE` environment variable (not on the command line, which `logging.cpp` writes to the log).
`primedev/r2revive/launchcode.cpp` reads it once, removes it from the environment and never logs it (only "present" or
"none"); `masterserver/masterserver.cpp` adds it as `&link=` to the EA login request (`/client/origin_auth`).
Revive's gateway then links the EA account to the player's Revive account. A game started without the launcher sends no
code, and the gateway refuses it once Revive accounts are required.

The same request carries the Revive client release, `&client=<version>`: `r2revive/client-version.txt`, built into the
DLL (`primedev/Northstar.cmake` generates `r2r_client_version.h` and puts a copy of the version next to the DLL, which
the launcher's stage-client checks). Revive's gateway refuses clients older than `ATLAS_REVIVE_MIN_CLIENT_VERSION`.
Raise the version for every client release; the Revive launcher's `pnpm release-client` publishes it.

## Release notes and version numbers

The client and the server each have a version number, and every release of either has a note players can read in the
game: in Revive mode the main menu has one tile, **Release Notes**, where the three promo tiles were. It shows the
client version the player runs and the newest server version, and opens a screen with one button per release
("Client 0.3.7", "Server 0.1.0", newest first, the latest 20) and that release's notes beside it.

| File | What it holds |
|---|---|
| `r2revive/client-version.txt` | The client's version. Raising it on `main` releases the client. |
| `r2revive/server-version.txt` | The game server's version. The game server image build puts it at the end of the image tag (`...-v0.1.1`). |
| `r2revive/release-notes.json` | The notes: one entry per release, `kind` (`client` or `server`), `version`, `date`, `lines`. Newest at the top. |
| `r2revive/check-release-notes.ps1` | Checks the notes. Run it after editing them. |

For a release:

1. Raise the version file (client or server).
2. Add an entry at the top of `release-notes.json`: what changed, in a player's words, one line per change.
3. Run `powershell -File r2revive\check-release-notes.ps1`. To see the notes in the game before they are published,
   start a development build of the Revive launcher (`pnpm start`) with `REVIVE_LOCAL_NOTES=1`: the game
   then reads this file from your PC.
4. Commit and push. `.github/workflows/release-notes.yml` publishes the notes to
   `https://launcher.revivefps.com/client/release-notes.json` within a minute, and games show them a few minutes
   later, without a client release.

A release cannot go out without its note: `release-client.yml` runs the check before a client release, and
the game server image build before a server release (it also refuses a server version that another image already
carries). Server-side changes outside the game server image (Revive's api and gateway) that players notice get a
server version and a note the same way; only the image tag is missing then.

The rules the check enforces: newest first (dates never go up, each kind's versions go down); lines are plain ASCII,
at most 300 characters and 30 per release, without `%` or a backtick (the game's text boxes read both as formatting
codes); both current versions have an entry.

In the game: `R2Revive.Client` `ui/revive_release_notes.nut` downloads the published file with Northstar's script HTTP
when the main menu shows (again after 5 minutes; a failed refresh keeps the copy it has), `ui/panel_mainmenu.nut`
fills the tile (`panels/spotlight.res` keeps only the stock large tile; its picture is one of the game's own promo
pictures, `RELEASE_NOTES_IMAGE_INDEX`), and `ui/menu_revive_release_notes.nut` with
`resource/ui/menus/revive_release_notes.menu` is the screen: the stock FAQ screen's layout, which Respawn used for its
own patch notes. EA mode keeps EA's own tiles.

## Network diagnostics (`rv_netdiag 1`)

For finding the cause of ping spikes; off by default and never part of the match telemetry.
`primedev/r2revive/netdiag.cpp` times every engine frame (called from the host frame hook in
`engine/hoststate.cpp`, on servers and clients) and, while `rv_netdiag` is 1, writes one JSON line a second
(`frames`: frames run, gap between frames and frame work time, average and max) plus a `stall` line for every gap over
50 ms. A dedicated server writes `<profile>\netdiag\server-*.jsonl`, a client `<profile>\logs\netdiag-client-*.jsonl`.
Scripts add lines with `R2R_NetDiag( json )` (`R2R_NetDiagEnabled()` tells whether it is on): the `R2Revive.Server`
mod adds each player's latency (the scoreboard ping) and the NPC count once a second. Revive's game servers turn it on
for a test match and collect the files.

## Revive launcher link and R2Revive.Client (client)

The Revive launcher opens a named pipe for each game start and passes its name and a key in `RV_PIPE` and
`RV_PIPE_KEY` (environment, like `RV_LINK_CODE`). `primedev/r2revive/gamelink.cpp` reads both once, removes them from
the environment and never logs them, connects (again every 2 seconds while the launcher is away) and sends the key
first. The launcher then sends the friends and party state its Party page shows, and runs the actions the game asks
for (invite, accept, decline, leave, chat) through Revive's api, so the game never holds the Revive session. Scripts
use `R2R_LinkConnected()`, `R2R_LinkSocialVersion()`, `R2R_LinkSocial()` (JSON), `R2R_LinkAction( json )` (returns an
id) and `R2R_LinkNextResult()`; the protocol is described in the Revive launcher's `gamelink.ts`.
Native code uses the `R2R_GameLink` functions in `gamelink.h`; the answers to its actions go back to it, not to the
scripts.
The game also tells the launcher whether the player is in multiplayer (`R2R_LinkSetPlaying( bool )`, called by
`ui/revive_invite_prompt.nut` with `IsConnected()`, link version 2). The launcher reports "in game" to friends and
the party only then, and the lobby panel draws party members who are not in multiplayer greyed (party.cpp).
Party row colours in Revive mode are the stock ones (`panels/chatroom.res`): you orange, Revive friends blue
(friendColor), other members light grey (defaultColor), members not in multiplayer grey (awayColor, over the rest). A
single left click on a name (engine.dll calls OriginSDK.dll's `OriginShowFriendsProfileUISync`, hooked in party.cpp)
opens the EA app's profile in EA mode only; in Revive mode a member who is not a friend yet asks "Add <name> as a friend?"
(`ui/revive_party_friend.nut`, natives `R2R_PartyTakeFriendClick` and `R2R_PartyAddFriend`, sent as the launcher
action `add-friend`) and any other name does nothing. `R2R_GameLinkShowParty` (link version 3: the launcher comes
forward on its Party page) is kept but unused: it took the game out of fullscreen.

`mods\R2Revive.Client\` holds Revive's menus. For now it sits on top of Northstar.Client (load priority 1, so its
files win). It replaces these Northstar 1.31.14 files with copies whose changes are marked `// R2Revive`:

| File | Change |
| --- | --- |
| `ui/menu_lobby.nut` | Invite Friends shows in Revive mode and opens `ReviveInviteFriendsMenu`; a Leave Party footer next to Back (RB, shown only in a party, asks first); no Mod Settings button; the server browser button stays open to party members (until the queue they join the leader's server through it); no lobby announcement (Northstar's "Progression can now be enabled!", shown once to every new account); no Toggle Progression footer (Northstar's Y button), and `ns_progression_enabled` is switched off when the lobby loads (Revive has everything unlocked; switching it on locked items by the stock level and reset loadouts holding them) |
| `ui/menu_search.nut`, `resource/ui/menus/search.menu`, `resource/ui/menus/lobby.menu` (stock files) | the stats panel (below) in the lobby and the search screen; no Networks column on the search screen |
| `ui/panel_mainmenu.nut` | "Multiplayer on Revive"; no Mod Settings button |
| `ui/menu_main.nut` | no "+ NORTHSTAR" under the title; the EA token prompt in Revive's words, without Northstar's picture, asked at every start until the answer is Yes (Northstar's Mods menu, where a No could be changed, is gone) |
| `ui/menu_ingame.nut` | no Mod Settings button in the pause menus |
| `ui/menu_ns_setversionlabel.nut` | the title's version label reads "Revive <client version>" in the launcher's orange |
| `ui/menu_ns_modmenu.nut` | no mod list and no "Mods" footer button on the title screen (`ReloadMods` kept for the server browser) |
| `resource/ui/menus/video.menu` (stock file) | the FOV slider goes to 120 (`cl_fovScale` 1.6875) instead of 110 |
| `ui/menu_matchmaking_utility.nut` (stock file) | `LeaveParty()`, the "Yes, leave party" button, calls `R2R_PartyLeave()` instead of the `party_leave` command |
| `client/cl_player.gnut` | the hook for the accuracy script (below): each hit marker the server sends you |
| `ui/menu_dialog.nut` (stock file) | the Back dialog keeps the party where the stock one ended it: in a party, Back in the lobby goes to the main menu as it does alone (the stock dialog offered only "Leave party"), and Leave in a match offers "Leave match" beside "Leave match and party" |

`ReviveInviteFriendsMenu` is the game's own friends picker that Respawn built for Networks and never shipped, fed
from the Revive friends list, with a search box that filters as you type. `ui/revive_link.nut` has the script helpers
(`ReviveLink_Social`, `ReviveLink_Do`, safe JSON reads). Later it takes Northstar.Client's place.

The bottom panel of the lobby and the search screen (stock: the Networks row and chat) is the party's in a party.
Outside one it shows your recent stats: `ui/revive_stats_panel.nut` and `resource/ui/menus/panels/revive_stats.res`,
with tabs for the last 1, 10, 100 and 1000 games, a graph of pilot kills and deaths, and K/D, pilot kills, deaths, titan
kills, wins, losses and W/L %. Beside the K/D, smaller, is how far it is above (green) or below (red) your all-time K/D.
The mouse over the graph picks the nearest point, rings it on both series and opens a pop-up with that point's own
numbers (`panels/revive_stats_hover.res`): one game's map, result, mode and kills, a minute of the last game, or the
average of a group of games. The numbers are your matches on Revive, sent by the launcher (`stats`; the shape is
`GameStats` in the Revive launcher's `gamelink.ts`); every value reads `--` until it has them, or with no match played.
To see it filled without playing, start a development launcher with `REVIVE_FAKE_STATS=1`; its last tab stays empty on
purpose.

Files both modes have are kept as two identical copies, one in each mode's mods, so neither mode's mods depend on the
other's. A CI job fails when they differ.

The FOV setting goes to 120 in both modes: `mods\R2Revive.EA\` (EA mode's mod, stock menus otherwise) carries the same
`video.menu`, and `primedev/r2revive/fovrange.cpp` raises the limit on a typed number from 110 to 120 in client.dll.
The game itself allows `cl_fovScale` up to 1.7. Stim adds 15 degrees on top of the setting, so it still shows at 120.

In EA mode, `menu_revive_loadout_capture.nut` (`mods\R2Revive.EA\`) saves the player's loadouts, faction, calling card and
callsign icon to `R2ReviveEA\save_data\R2Revive.EA\ea_loadouts.json` in each lobby visit and after changes there. It only
reads them from the game; the Revive launcher copies the file to the player's Revive account.

Video settings also get a **Max FPS** row in both modes (under V-Sync): Auto (`fps_max -1`, the monitor's refresh rate),
60 to 480, or Unlimited (`fps_max 0`). It is bound to `fps_max` in the same `video.menu` and applies at once;
`ui/menu_revive_max_fps.nut` (in both mods) gives it its label and description. The stock engine clamps every frame-rate
target to 144, so `primedev/r2revive/fpscap.cpp` raises that clamp to 1000 (client only) and adds the profile archive
flag to `fps_max`, so the choice is saved in `profile.cfg`. Playing the game without R2Revive drops the line from
`profile.cfg` again (the stock `fps_max` is not saved), and R2Revive is back on Auto next time.

The game window and its taskbar button show Titanfall 2's own icon in both modes, so they are not mistaken for the
Revive launcher. `primedev/r2revive/windowicon.cpp` reads it from the player's `Titanfall2.exe` when the engine makes its
window (we ship no copy of EA's artwork); `R2ReviveLauncher.exe` itself keeps the Revive icon.

## Accuracy (client, both modes)

The client counts your own shots and hits per weapon while a match is in play: `r2revive_accuracy.nut`, the same file in
`R2Revive.Stats` (EA mode) and `R2Revive.Client` (Revive mode). Its header says what counts as a shot and a hit. It needs
the hit marker event, which the scripts do not offer, so both mods carry `client/cl_player.gnut` with one hook more.

- **EA mode**: the counts become the `accuracy` line of the stats log (below) at the end of the match. Until then they are
  in `stats\accuracy_pending.json`, and every shot and hit of the current match is a line in `stats\shots_current.jsonl`.
- **Revive mode**: the servers record everything else about a match, so only this comes from the client, and nothing of it is
  written to disk. `primedev/r2revive/accuracyupload.cpp` keeps the counts in memory and sends them to Revive's gateway
  (`/revive/accuracy`) with your Revive login: when the match is decided, when you leave it, and every two minutes until
  then. An upload that fails is tried again for about 20 minutes. Nothing is counted for a match hosted on this PC.
  `client/revive_accuracy.gnut` starts and ends it.

## The Revive party in the stock lobby (client, Revive mode)

`primedev/r2revive/party.cpp` shows the party the launcher sends in the game's own party UI, with no script changes for
it. The stock party lives in engine.dll: one structure that every script party function reads (`GetPartySize`,
`AmIPartyLeader`, `GetPartyLeaderName`, `GetParty`, and `IsPartyMember` in a match), and the table of chat room users
that the lobby's row of member names draws (`party.h` has both layouts). Respawn's servers filled them; every frame
`R2R_PartyFrame` (called from the host frame hook) keeps them equal to the launcher's party and tells the menus
(`UICodeCallback_SetChatroomMode`, `UICodeCallback_PartyUpdated`). So in a party of two or more the lobby's bottom
panel reads `PARTY | #<leader>` and lists the members (you first, in orange), the lobby's Leave Party footer leaves
it (Back keeps it), and party members' names are green in a match. Alone, the engine's data stays empty and the lobby is as before. When the
launcher has been gone for 15 seconds the party is taken down.

What talked to Respawn's servers is off in Revive mode, and untouched in EA mode (`-vanilla`):

- the engine's party frame (create, update, keep-alive with the EA tokens, long polls) never runs, and the four party
  host convars are emptied;
- `createparty` and `party_leave` do nothing (stock menus run `party_leave` on the way to the title screen too, and
  a Revive party outlives that); leaving is the script native `R2R_PartyLeave()`;
- a line typed into the lobby's chat box goes to the Revive party chat (the launcher's `chat` action), and the
  party's lines are written into the box; refusals show there too; party chat is not copied into the log;
- hovering a member's name opens no player card (the stock one asks Respawn's servers; Revive's comes later).
  Clicking a name still opens the EA app's profile overlay, as in the stock game; Revive's player card is meant to
  replace that too.

The party members' EA user ids come from Revive's api (`eaUid`); without them (an older api) the lobby still works, but
names in a match are not green. Offsets are for the current game build.

## The invite prompt (client, Revive mode)

A party invitation the launcher reports shows in the upper right: "<name> invited you to their party", "Hold Y to
accept, Hold N to dismiss", and a bar that fills in 2 seconds while the key is held (orange for Y, grey for N). N
declines the invitation. Left untouched for 20 seconds the prompt declines the invitation (a thin bar along its bottom edge
drains meanwhile); outside the game an invitation waits in the launcher until answered or expired (5 minutes, api). `primedev/r2revive/inviteprompt.cpp` picks the newest open invitation (party.cpp passes it the
launcher's `invites`), times the hold and returns the `accept-invite` or `decline-invite` action, which party.cpp sends;
a refusal is written into the lobby's chat box. While a prompt shows, the game window's key-down and key-up messages
for Y and N are taken before the game sees them (Y is a chat key for many players); typed characters
still reach an open chat box. Scripts draw it from `R2R_InvitePromptTitle()`, `R2R_InvitePromptKey()`,
`R2R_InvitePromptProgress()` and `R2R_InvitePromptTimeLeft()`: `ui/revive_invite_prompt.nut` with `resource/ui/menus/revive_invite_prompt.menu` in the
menus and the lobby (a panel outside the menu stack, like the stock notifications), `client/revive_invite_prompt.gnut`
on the HUD in a match. Keyboard only for now.

## Party diagnostics (console commands, client)

`primedev/r2revive/partydiag.cpp`; nothing runs unless a command is typed. `rv_party_dump` prints the engine's party
structure, the chat room users and the four party host convars. `rv_party_fake [leader|member] [2-6] [nomode]` (Revive
mode only) writes a made-up party with you in it through the same code as the real one and switches the lobby panel
to party mode; the launcher's party is not shown until `rv_party_clear`, which ends the made-up one.
`rv_party_mode party|chatroom` only switches the panel. `rv_partydiag_chat 1` logs each line typed into the lobby's
chat box, `2` also drops it. To test the real path alone, start a development launcher with `REVIVE_FAKE_PARTY=2`: the
game gets a party with two made-up members.

## Replay test (`sv_cheats 1` only)

The kill cam replays the last seconds of the match out of the snapshots the server keeps in memory
(`sv_max_snapshots_multiplayer`). `R2Revive.Server`'s `r2revive_replay_test.nut` replays any stretch of that history
on demand, with the calls the round-winning kill replay uses on players who are alive: in the game console,
`rv_replay <seconds back> [watch seconds] [me | part of a player's name | npc]`, `rv_replay_stop`, `rv_replay_info`.
It finds out how far back replays reach, on a local test server that keeps 12 minutes of history. Without
`sv_cheats` the commands do nothing.

The game's `SetKillReplayDelay` stops at 10 seconds back; `rv_replay` goes further through
`R2R_SetReplayDelayUncapped( player, seconds )` (`primedev/r2revive/replaydiag.cpp`, `sv_cheats` only), which sets the
engine's delay directly. The same file adds `rv_replaydiag` (off by default): 1 logs what the replay history holds to
`<profile>\netdiag\replaydiag-*.jsonl` once a second, 2 also writes every snapshot's changes to `replaydiag-*.bin` to
measure replay file sizes.

## Gameplay changes: R2Revive.Gameplay (Revive mode, clients and servers)

Changes to how the game plays or is balanced go in `mods\R2Revive.Gameplay`, never into EA mode (`R2Revive.EA`).
Revive clients get it like every other mod here (the launcher's Revive profile); Revive game servers get it beside
their own server mods. It is
`RequiredOnClient`: server and client must carry the same version, and a change to `mod.pdiff` must reach the game
servers before the client release (a client with a value the server's persistence layout lacks is reset and kicked).

**Pilot Hunter** (Kit 1, `pas_pilot_hunter`): a second primary weapon instead of the anti-titan weapon (any primary,
the same one as slot 1 included). SECONDARY (slot 2) and BACKUP (slot 3) then hold one primary and one pistol, either
way round, as stock holds one anti-titan weapon and one pistol: both slots list the primary categories and Pistol,
and picking the kind the other slot holds swaps the two. The second primary's mods and sight sit on its row (Mod1,
Mod2, Mod3 as the sight) plus a fourth button for the Pro Screen, which it shares with the primary (`primaryMod3`; the
loadout has no field of its own for it). Picking the kit puts a copy of the primary where the anti-titan weapon was;
leaving it puts an anti-titan weapon back in the second primary's slot. With the kit, every pilot weapon also holsters
and draws in half its time; Quick Swap's holster scale (`weaponFastHolsterScale`, 0.25) multiplies on top.

| File | Part |
|---|---|
| `mod.pdiff` | `pas_pilot_hunter` added to the persistence enum `pilotPassive` (LF line endings only, see `.gitattributes`) |
| `revive_pilot_hunter.nut` | registers the item (`AddCallback_OnRegisterCustomItems`, unlock at level 30 for progression); on the server, gives a player whose loadout has the kit the extra weapon mod `pas_pilot_hunter` (`AddCallback_OnPlayerGetsNewPilotLoadout`) |
| `keyvalues/scripts/weapons/mp_weapon_*.txt` | Northstar keyvalues patches for the 31 pilot weapons: the weapon mod `pas_pilot_hunter` with `holster_time` and `deploy_time` at `*0.5`. The EPG sets neither (its animations decide, 0.50 s and 0.83 s), so its patch sets 0.25 and 0.42 |
| `sh_passives.gnut` | stock copy with the engine passive `PAS_PILOT_HUNTER` (101 of 128) |
| `sh_loadouts.nut` | Northstar copy: slot rules (`PilotHunter_*`), server validation, the slot conversion on kit change |
| `ui/_loadout_shared.nut`, `ui/menu_edit_loadout_pilot.nut`, `ui/menu_pilot_loadouts_shared.nut` | menus: primaries and pistols for SECONDARY and BACKUP, the slot swap, primary mods and sights for the second primary |
| `resource/ui/menus/panels/pilotloadout.res` | stock copy with the second primary's Pro Screen buttons (`ButtonSecondaryProScreen`, `ButtonWeapon3ProScreen`) |
| `paks/r2revive_gameplay.rpak` | the kit icon (`rui/r2revive/kits/pilot_hunter`), built by `rpak\build-rpak.ps1`; `paks\` sits at the mod root beside `mod.json` (Northstar does not look in `mod\paks`); `rpak.json` loads it right after `ui.rpak`, like the stock UI atlases (as a Preload pak it loaded first and the image did not show) |

Copied files mark their changes with `R2Revive: Pilot Hunter`; when the pinned Northstar version moves, diff the
copies against the new Northstar files.

**Progression stays off** (`revive_progression_off.nut`, servers only): the server ignores the client command
`ns_progression`, so no player can switch Northstar's progression on. With it on, `everything_unlocked` stopped
counting for that player: items locked by the stock level, every loadout holding a locked item was reset (Pilot
Hunter unlocks at level 30), and level-ups handed out random unlocks. The handler replaces Northstar's entry in
`svGlobal.clientCommandCallbacks` from an `After` callback, so it needs no copy of `sh_progression.nut`. The client
side (no footer, the setting switched off) is in R2Revive.Client's `ui/menu_lobby.nut`.

### Kit icons (`rpak\`)

`rpak\build-rpak.ps1` builds the icons from our artwork in `rpak\icons\` (Pilot Hunter: `icons\pilot_hunter_art.png`)
and packs them into one UI image atlas in `paks\r2revive_gameplay.rpak`, 160x128. Image paths in it start with
`rui/r2revive/`. A stock kit icon is a 128x128 cell in the game's menu UI atlas: a translucent tile plate shared by
all kits, a pale glyph (light blue at the top to near white) with a soft halo, and salmon accents; the tile's shape,
cut corners and selection frame come from the loadout button, not the icon. `rpak\KitIcon.cs` (`FromArt`) therefore
drops the artwork's own plate and edge: it lifts the white figure and the salmon accents off the artwork, puts them on
the stock plate (taken from six stock kit icons) in the stock style, and fits the crosshair ring to Titan Hunter's.
For Pilot Hunter the helmet is also scaled to 80% towards the neck (the build script holds those art coordinates). Tools, in `%LOCALAPPDATA%\Programs`: `rsx\rsx_nogui.exe` (r-ex/rsx 2.4.1), `texconv\texconv.exe`
(microsoft/DirectXTex), `repak\RePak.exe` (r-ex/RePak 1.4.0). Check an rpak with
`rsx_nogui.exe -nogui -export --exporttypes uimg --exportdir <dir> <rpak>`.

The loadout buttons (`ui/loadout_button_medium.rpak`) draw each icon together with a second image, the white tile
mask `rui/borders/menu_border_button` from the stock menu atlas, and the engine draws such a pair only when both
images are on one atlas (engine `0xf72f0`). So the atlas also carries a copy of that mask's 27x27 cell, taken from
the stock atlas (extracted once to `<workspace>\gamefiles\extracted\rsx\menu.png`, gitignored), under the name
`rui/r2revive/pair/rui/borders/menu_border_button`, and Northstar.dll (`primedev/r2revive/uimgpairs.cpp`) pairs our
icon with that copy instead of the stock mask. Another stock image paired with an R2Revive image gets a copy the
same way (`rui/r2revive/pair/<its path>`); without one, the DLL draws our image alone and logs the pair once
("[R2Revive] image pairs: ...").

The atlas texture copies what the stock UI atlases use: BC7 sRGB (engine format 13) and texture array size 0, which
RePak cannot write (it takes the DDS's array size, 1), so the script patches that header byte after the build. It
also moves each image's name offset to where the engine expects it: RePak 1.4.0 writes it into the field the engine
reads as the image's draw flags (stock icons have 0 there). An
uncompressed RGBA texture with array size 1 loaded, and the engine found the image by name, but nothing was drawn.

In game, `rv_uimg_check [image path ...]` (R2Revive `primedev/r2revive/uimgdiag.cpp`) prints whether the engine's
image map holds an image, what its own lookup returns, the image's placement data, the start of its atlas's texture
header, its GPU objects, and the loaded atlases; by default it compares the Pilot Hunter and Titan Hunter kit icons.
`rv_uimg_poke <path> <slot> <image>` points an image name at another atlas image and `rv_uimg_retexture <slot> <from>`
draws an atlas with another atlas's texture (both until restart). The commands cost nothing until typed.

## What gets installed

```
Titanfall2\
    R2ReviveLauncher.exe     renamed NorthstarLauncher.exe
    R2Revive\
        Northstar.dll        (+ .pdb for crash symbols)
        mods\                 Revive mode's mods from mods\ here (not R2Revive.EA and R2Revive.Stats)
        logs\                 created by Northstar on first launch
```

EA mode has a profile of its own, `Titanfall2\R2ReviveEA\`, which only the Revive launcher installs. Its `stats\` folder
holds the stats log.

`bin\x64_retail\wsock32.dll` from the build is not installed on purpose: it would make plain `Titanfall2.exe` load Northstar.
To uninstall, delete `Titanfall2\R2Revive\` and `Titanfall2\R2ReviveLauncher.exe`.

## Stats log

In EA mode, game events are appended, one JSON object per line, to `Titanfall2\R2ReviveEA\stats\r2revive_stats.jsonl`.
Revive mode writes no log: the servers record its matches.

With the game closed, the Revive launcher moves the finished games out of this file into one packed file a month,
`r2revive_stats-<year>-<month>.jsonl.gz` beside it, and it uploads each finished game to the player's Revive account. In a
month's file every game is a gzip stream of its own, one after the other, with the SHA-256 of the game's lines in its header;
any gzip tool reads the whole file. The lines are the ones the game wrote, without the `lobby` lines between games.

The `R2Revive.Stats` client mod (`mods\`) builds each event and calls the native `R2R_StatsAppend( EncodeJSON( {...} ) )`
(`primedev/r2revive/statslog.cpp`), which prefixes every line with `ts` (UTC, ms) and `session` (one id per launch of
the client). Lines after a `game_start` belong to that game until the next `game_start` of the same session.

| `event` | Fields |
|---|---|
| `game_start` | `schema`, `source` (`client`), `map`, `mode`, `playlist` (`private_match` for a custom game; missing in older logs), `local` (your name), `local_id`, `team`, `state`, `players` (name, id, team) |
| `game_state` | `state` (`Prematch`, `Playing`, `WinnerDetermined`, `Epilogue`, `Postmatch`, ...) |
| `score` | `score_us`, `score_them`, `titans_us`, `titans_them`; the first when the match has synced, then at most every 5 s when any of them changed |
| `game_end` | `result` (`win`/`loss`/`draw`), `score_us`, `score_them` (not in FFA), `scoreboard` (per player: name, id, team, score, assault, defense, kills, pilot_kills, titan_kills, npc_kills, assists, deaths) |
| `kill` | `attacker`, `attacker_id`, `attacker_type`, `attacker_team`, `attacker_x`, `attacker_y`, `attacker_z`, `attacker_pitch`, `attacker_yaw`, `attacker_embarking`, the same ten for `victim`, `weapon`, `headshot`, `local`, `first_hit`, `goose` |
| `titan_kill` | same fields as `kill`, without `first_hit` and `goose`; a titan was destroyed |
| `eject` | `player`, `id`, `team`, `x`, `y`, `z`, `local` (`self` or empty); any player was launched out of their titan |
| `titan_call` | `x`, `y`, `z`; your titan is inbound |
| `titanfall` | `player`, `id`, `team`, `x`, `y`, `z`, `local` (`self` or empty); any player went from no titan to having one during play |
| `embark` / `disembark` | `x`, `y`, `z`; you got in or out of your titan. `disembark` includes ejecting and the titan dying. |
| `assist` | `name`, `id`, `team`, `total`, `local` (`self` or empty); that player's assist count went up |
| `player_join` / `player_leave` | `name`, `id`, `team` |
| `accuracy` | `schema`, `complete` (`false` when you left the match early), `weapons`: per weapon `shots`, `shots_hit`, `pilot`, `titan`, `auto_titan`, `ai`, `other` (each `hits`, and `head` or `crit`; kinds never hit are left out) and `ranges` (`short`, `medium`, `long`, `none`: `shots`, `shots_hit`, `head`) |
| `lobby` | none; you are back in the lobby, so the game before it is over |

- `*_type`: `pilot` / `titan` for players on foot / in a titan, `auto_titan`, `grunt`, `spectre`, `stalker`, `reaper`,
  `drone`, `tick`, `turret`, `marvin`, `prowler`, `dropship`, `world`.
- Auto-titans are named after their owner. `local` is `attacker`, `pet` (your auto-titan), `victim` or empty.
- `weapon` is the damage source's internal name, e.g. `mp_weapon_sniper`, `damagedef_titan_fall`.
- `id`, `local_id` and `*_id` are the player's account id; use these rather than names, which can change. Auto-titans carry their owner's. The field is missing when the client can't read the id, which may be the case for other players.
- Positions and angles are rounded to whole numbers; `z` is height. `*_pitch` and `*_yaw` are for players only. All of a side's team, position and angle fields are missing if the game no longer has that entity.
- `*_embarking` is `true` when that player was getting into their own titan, and missing otherwise.
- `first_hit` is on your own kills and deaths against another player: `me` or `them`, whoever landed the first hit of that fight. It's missing if neither of you hit the other in the last 8 s.
- `goose` is `true` when a player or titan killed a pilot who had ejected and hadn't landed yet, and missing otherwise. `local` shows whether you were the killer or the goose. The landing is sampled twice a second, so a kill just after landing can occasionally count.
- The match ends at `WinnerDetermined`, or at `Epilogue`/`Postmatch` in round-based modes. Leaving early means no `game_end`; the last `score` line is the score when you left, at most about 5 s old.
- `schema` is 2. Games with no `schema` on their `game_start` are schema 1 and have none of the `score`, `titan_call`, `embark`, `disembark` and `assist` events or the new `kill` fields, and their `titanfall` lines are your own only and overcounted.

Kills, titan dooms and your hits on others come from hooks added to the stock `client/cl_player.gnut`, and hits on you from
the stock `client/cl_damage_indicator.gnut`. The mod ships both as file overrides (stock copies: NorthstarMods commits `22a9dc50` and `c1649d1e`),
with the hook lines marked `// R2Revive`. Game state, scores, titans, assists and the roster are polled twice a second.

`py -3 -I stats_summary.py` prints a line per game and lifetime totals, over the monthly files and the current log: frags vs
players and AI, titan kills, deaths, K/D, kills as pilot / titan / by auto-titan, headshots, titanfalls, top weapons, plus
the scoreboard's own kills/deaths/assists to cross-check. `--last N` limits it to the last N games; a path as the argument
reads that log (with its months) or that one monthly file.
