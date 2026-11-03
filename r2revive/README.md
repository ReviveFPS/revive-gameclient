# R2Revive tooling

R2Revive is a fork of NorthstarLauncher for playing on official Titanfall 2 servers (`-vanilla`).
Everything R2Revive-specific outside `primedev/` lives in this folder, to keep merges from upstream clean.

| Script | What it does |
|---|---|
| `build.cmd` | Builds `Northstar.dll` and `NorthstarLauncher.exe` into `build\game` (VS 2022, CMake, Ninja) |
| `install.cmd` | Copies the build into the game as the `R2Revive` profile plus `R2ReviveLauncher.exe` |
| `launch-diag.cmd` | Starts R2Revive on official servers with matchmaking/network logging turned on |

Typical loop: `build.cmd && install.cmd`, then `launch-diag.cmd`.

The game folder defaults to `C:\Program Files\EA Games\Titanfall2`; set `TF2_DIR` to override.

## What gets installed

```
Titanfall2\
    R2ReviveLauncher.exe     renamed NorthstarLauncher.exe
    R2Revive\
        Northstar.dll        (+ .pdb for crash symbols)
        mods\R2Revive.Stats\ the stats logging client mod (copied from mods\ here)
        logs\                created by Northstar on first launch
        stats\               the stats log, created on the first logged event
```

`bin\x64_retail\wsock32.dll` from the build is not installed on purpose: it would make plain `Titanfall2.exe` load Northstar.
To uninstall, delete `Titanfall2\R2Revive\` and `Titanfall2\R2ReviveLauncher.exe`.

## Stats log

Game events are appended, one JSON object per line, to `Titanfall2\R2Revive\stats\r2revive_stats.jsonl`.
The `R2Revive.Stats` client mod (`mods\`) builds each event and calls the native `R2R_StatsAppend( EncodeJSON( {...} ) )`
(`primedev/r2revive/statslog.cpp`), which prefixes every line with `ts` (UTC, ms) and `session` (one id per launch of
the client). Lines after a `game_start` belong to that game until the next `game_start` of the same session.

| `event` | Fields |
|---|---|
| `game_start` | `map`, `mode`, `local` (your name), `team`, `state`, `players` (name, team) |
| `game_state` | `state` (`Prematch`, `Playing`, `WinnerDetermined`, `Epilogue`, `Postmatch`, ...) |
| `game_end` | `result` (`win`/`loss`/`draw`), `score_us`, `score_them` (not in FFA), `scoreboard` (per player: name, team, score, assault, defense, kills, pilot_kills, titan_kills, npc_kills, assists, deaths) |
| `kill` | `attacker`, `attacker_type`, `victim`, `victim_type`, `weapon`, `headshot`, `local` |
| `titan_kill` | same fields as `kill`; a titan was doomed |
| `titanfall` | `player` (only your own titanfalls) |
| `player_join` / `player_leave` | `name`, `team` |

- `*_type`: `pilot` / `titan` for players on foot / in a titan, `auto_titan`, `grunt`, `spectre`, `stalker`, `reaper`,
  `drone`, `tick`, `turret`, `marvin`, `prowler`, `dropship`, `world`.
- Auto-titans are named after their owner. `local` is `attacker`, `pet` (your auto-titan), `victim` or empty.
- `weapon` is the damage source's internal name, e.g. `mp_weapon_sniper`, `damagedef_titan_fall`.
- The match ends at `WinnerDetermined`, or at `Epilogue`/`Postmatch` in round-based modes. Leaving early means no `game_end`.

Kills come from hooks added to the stock `client/cl_player.gnut`. The mod ships it as a file override (see git history
for the stock copy), with the hook lines marked `// R2Revive`. Game state, titanfalls and the roster are polled twice a
second.

`py -3 -I stats_summary.py` prints a line per game and lifetime totals: frags vs players and AI, titan kills, deaths,
K/D, kills as pilot / titan / by auto-titan, headshots, titanfalls, top weapons, plus the scoreboard's own
kills/deaths/assists to cross-check. `--last N` limits it to the last N games.
