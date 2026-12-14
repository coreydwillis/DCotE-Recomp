# Contributing

Thank you for helping with DCoTE Recomp, the program that runs the game on macOS and Linux. This guide covers how to report a problem, suggest a feature, and submit a change.

## Choose the Right Repository

| Topic | Where to go |
|---|---|
| A problem while you play, or with the launcher on any system | [Launcher issues](https://github.com/coreydwillis/DCotE-Launcher/issues) |
| The code in this repository: the conversion, the runtime, graphics, sound, input, or the build | [Recomp issues](https://github.com/coreydwillis/DCotE-Recomp/issues) |
| Alyx-ML's own macOS app | [Alyx-ML's project](https://github.com/Alyx-ML/Call-of-Cthulhu-Dark-Corners-of-the-Earth-MacOS-Metal) |
| Making mods, DCoTE Mod Studio, or `dcotemod` | [Mod Studio issues](https://github.com/coreydwillis/DCoTE-mods/issues) |

## Report a Bug

Search the [open issues](https://github.com/coreydwillis/DCotE-Recomp/issues) first. If yours is there, add any new details to it. Otherwise, [open a bug report](https://github.com/coreydwillis/DCotE-Recomp/issues/new?template=bug_report.yml).

For a crash, attach `game.log` and `convert.log` from the data folder:

| System | Data folder |
|---|---|
| macOS | `~/Library/Application Support/DCoTE Recomp` |
| Linux | `~/.local/share/dcote-recomp` |
| SteamOS and Bazzite (Flatpak) | `~/.var/app/io.github.coreydwillis.DCoTELauncher/data/dcote-recomp` |

## Submit a Pull Request

For a large change, open an issue first so the approach can be agreed before you start.

1. Fork the repository and create a branch from `main`. Don't use `upstream`, which is Alyx-ML's `main` with no changes.
2. Make your change. Keep each pull request to one topic.
3. Open the pull request, fill in the template, and link the related issue.

GitHub builds the macOS and Linux versions for every pull request. The Linux build also converts and runs a small test program. These checks don't have the game, so try a change that affects the game with your own copy, and say what you tested.

The steps to build are in [build.yml](.github/workflows/build.yml) for macOS and [linux.yml](.github/workflows/linux.yml) for Linux.

`main` is protected. Every change goes through a pull request, and the maintainer reviews every contributed pull request before it's merged.

## Project Rules

- **No game content** - Don't submit game files, the converted game code, or extracts from them, in pull requests or issues. File names, addresses, and short byte patterns are fine.
- **Compatible licenses** - Only include code you wrote or code under a compatible license, and keep its notice. `Recomp-Framework` is MIT. `CoC-Recomp` and `MTSR` are Alyx-ML's work and have no license yet.
- **Both systems** - Keep macOS and Linux the same where you can. Put code for one system behind `__APPLE__` or `__linux__`.
- **Fixes for every system** - Check whether a fix for the game also applies to Windows, where it belongs in `src/asi` of the [launcher](https://github.com/coreydwillis/DCotE-Launcher). Fix them together and link the pull requests. If a fix is for one system only, say why in the pull request.
- **Same settings as Windows** - A setting has the same range and default as in the Windows launcher. Add it to the launcher in a linked pull request.
- **Documented patches** - In `CoC-Recomp/patches.txt`, say which instruction a patch replaces and why.
- **Clear documentation** - Write short, plain sentences. Don't use em or en dashes.
