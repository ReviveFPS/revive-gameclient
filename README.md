# Revive game client

The game client of [Revive](https://revivefps.com), a fan-made service for Titanfall 2, built on Northstar. It is a
fork of [NorthstarLauncher](https://github.com/R2Northstar/NorthstarLauncher): Northstar's DLL and launcher with
Revive's changes, plus Revive's client mods in [`r2revive/mods`](r2revive/mods).

Revive is not affiliated with or endorsed by Electronic Arts, Respawn Entertainment or the Northstar project.

## Two modes

The Revive launcher starts the game in one of two modes:

- **EA mode** plays on EA's official servers, like the plain game.
- **Revive mode** plays on Revive's own servers. It adds Revive friends and parties in the game's lobby, Find Game,
  release notes in the main menu, and gameplay changes that exist only in Revive mode, such as the Pilot Hunter kit.

Both modes add a Max FPS setting and a field of view up to 120, and count your own shots and hits. In EA mode the client
also logs each match on your PC, and the Revive launcher sends the logged matches to your Revive account. In Revive mode
the servers record the match, and the client sends Revive your shots and hits.

## Getting it

Players don't install this repository by hand: the [Revive launcher](https://github.com/ReviveFPS/revive-launcher)
installs the client and keeps it up to date.

## Building

You need Windows and Visual Studio 2022 Community with the "Desktop development with C++" workload, which brings
CMake and Ninja.

```
git clone --recurse-submodules https://github.com/ReviveFPS/revive-gameclient.git
cd revive-gameclient
r2revive\build.cmd
```

The build lands in `build\game`. [r2revive/README.md](r2revive/README.md) explains how to install a build into the game
for testing, and how Revive's parts work. Northstar's own build guide is [BUILD.md](BUILD.md).

Revive's servers and online services are not part of this repository.

## License

The code is under the MIT License in [LICENSE](LICENSE): Northstar's code under the R2Northstar team's copyright, and
Revive's changes under the same terms.

The license does not cover:

- the Revive name and logo;
- Titanfall 2 itself, or anything copied from or based on it, such as the game's scripts, menu files and images in
  `r2revive/mods`. These belong to Respawn Entertainment and Electronic Arts.

Thank you to the R2Northstar team and everyone who built Northstar. Revive would not exist without it.

---

*Northstar's original README follows.*

# NorthstarLauncher
![Build Status](https://github.com/R2Northstar/NorthstarLauncher/actions/workflows/ci.yml/badge.svg)

Launcher used to modify Titanfall 2 to allow Northstar mods and custom content to be loaded.

## Build

Check [BUILD.md](BUILD.md) for instructions on how to compile, you can also download [binaries built by GitHub Actions](https://github.com/R2Northstar/NorthstarLauncher/actions).

## Format

For project coding standards check out [STANDARDS.md](STANDARDS.md).

This project uses [clang-format](https://clang.llvm.org/docs/ClangFormat.html), make sure you run `clang-format -i --style=file --exclude=primedev/include primedev/*.cpp primedev/*.h` when opening a Pull Request. Check the tool's website for instructions on how to integrate it with your IDE.
