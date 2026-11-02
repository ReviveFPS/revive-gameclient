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
        mods\                empty: the game runs its own stock scripts
        logs\                created by Northstar on first launch
```

`bin\x64_retail\wsock32.dll` from the build is not installed on purpose: it would make plain `Titanfall2.exe` load Northstar.
To uninstall, delete `Titanfall2\R2Revive\` and `Titanfall2\R2ReviveLauncher.exe`.
