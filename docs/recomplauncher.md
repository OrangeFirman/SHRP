# RecompLauncher support

[RecompLauncher](https://github.com/elripalda/RecompLauncher) installs recomps from their GitHub releases, asks the player for their copy of the game, runs the recomp's own setup step and starts the game. It reads one file from the release, `recomplauncher.json`, written to its guide (`docs/ADD-SUPPORT.md` and `docs/DEVELOPERS.md` in that repository, read at revision `8c496bc`, December 4, 2026).

Our `recomplauncher.json` is at the repository root. `tools/package_native.py` copies it to the top of the release, beside `SweetHomeLauncher.exe`, and `tests/release.py` checks that the zip carries the repository's copy. It passes RecompLauncher's JSON schema (`docs/recomplauncher.schema.json` there).

## How it fits the build-locally model

Nothing changes in what a release ships. RecompLauncher's own model for a recomp that must be built from the player's copy is ours: the program we ship builds the game and then runs it, and players only ever start that program.

| RecompLauncher | Here |
| --- | --- |
| Input `game` | The player's ROM (`.nes`): the original cartridge or the mapper 2 conversion, untranslated or already in English ([versions.md](versions.md)). No `dumps`: RecompLauncher checks NES copies only by whole-file CRC32 from No-Intro, and we identify the game by PRG hash under any header. Our launcher does the real check. |
| Input `patch` (role `update`, optional) | `SH100.IPS`, or the `.ips` of JMN and TheSiege's translation 2.0. No `sha256` since December 7, 2026: RecompLauncher's schema takes one known file per input, so our launcher checks the patch against `roms/manifest.json` and refuses another as `wrong-input patch`. No `into` or `destination`, so it is passed by path and never copied into the install. Optional since December 5, 2026, so a player with a ROM already in English can skip it. It is passed as one argument, `--ips={input:patch}`, because RecompLauncher drops every argument that names an optional input the player skipped. An untranslated ROM with no patch is refused as `wrong-input patch`. |
| `prepare` (Easy Setup's setup step) | `SweetHomeLauncher.exe --cli --no-launch --data-dir {data} --rom … --ips=…`: verify, build if needed, no window. |
| `prepare.done` | `{data}/builds/ready.txt`, written when a build is installed and removed when one starts. |
| `start` (Play) | `SweetHomeLauncher.exe --cli --data-dir {data} --rom … --ips=…`: verify, then start the cached game (building first if it is missing). |
| `saves` | `{data}/battery`, `{data}/states`, `{data}/settings.ini`. RecompLauncher backs these up after each session and, for players who sign in, can sync them to their account. |
| `config` and `settings` | A few of the game's own settings from `settings.ini` (window, aspect ratio, CRT, volume, button labels, text speed), with the in-game menu's labels and help text. Everything stays in the in-game menu too. |
| `folders`, `actions` | The logs folder, with an "Open Logs Folder" button. |
| `exit_codes` | The launcher's `--cli` codes 1 (files refused), 3 (build failed), 4 (could not start). |

RecompLauncher runs the setup step again after every new release. Our cache key already covers every shipped part, so it rebuilds when the release changed what a build is made from, and otherwise prints `progress 1 Already built`. A player who chooses Skip Easy Setup gets our launcher window, which uses the same data folder.

## The data folder (owner decision, December 4, 2026)

RecompLauncher allows a game to write only inside its install and `{data}` (`recompdata` in the install), and moves, backs up and uninstalls that folder with the game. It also keeps a session open while a program from the game's folder runs, which is how it tracks our game after our launcher exits. So, under RecompLauncher only, the launcher and the game keep everything in `{data}`: the build cache, Zig's cache, saves, settings and logs. Started any other way, they still use `%LOCALAPPDATA%\SweetHomeRecomp`.

The launcher takes the folder from `--data-dir` (as `recomplauncher.json` passes it) or, when that is absent, from `RECOMPLAUNCHER_DATA`, and passes it on to the game.

## What changes under RecompLauncher

Only when `RECOMPLAUNCHER=1` is set (RecompLauncher sets it for the setup step and the game):

- Progress is printed as `progress 0.40 Compiling the game (7 of 18)` instead of `[ 40%] …`.
- A current build prints `progress 1 Already built`.
- A refused file prints `wrong-input game <reason>` or `wrong-input patch <reason>`, so Easy Setup marks that row. A refusal that isn't one file's fault (the patched result, missing launcher files) prints the plain message.
- The game is started without `--launcher`, so the in-game menu offers Quit instead of Quit to launcher and returns to RecompLauncher.

Without the variable, the launcher behaves exactly as before. RecompLauncher's `RECOMPLAUNCHER_MODE` and `RECOMPLAUNCHER_PAD` are not used yet.

There is no self-updater to turn off: neither the launcher nor the game checks for updates or downloads anything.

## Release asset

`SweetHomeRecomp-<VERSION>-win64.zip` already matches RecompLauncher's asset rules (`win64` reads as Windows and x64). The zip's `.sha256` file is skipped by its name. The release root now holds four entries: the launcher, `README.txt`, `recomplauncher.json` and `files\`.

## Verification

- `recomplauncher.json` validated against RecompLauncher's schema with `jsonschema` (0 errors).
- `tests/launcher.py` runs the launcher as RecompLauncher would: `RECOMPLAUNCHER=1` and `RECOMPLAUNCHER_DATA`, with no `--data-dir`. It checks the already-built line, `ready.txt`, `wrong-input` for each file, progress lines during a rebuild, and that the game gets the data folder and no `--launcher`.
- `tests/release.py` checks the zip root and that the shipped file is the repository's.

Not verified:

- Installing and playing through RecompLauncher itself.
- Linux, Proton and the Steam Deck. RecompLauncher would run our Windows setup step through Proton, so Zig would compile under Wine there. There is no Linux or Mac build.
- How RecompLauncher's settings page shows our settings.

## Recomp Standards not met yet

- **Zipped ROMs** are not accepted, only `.nes` (small change).
- **No Linux or Mac build** (large).
- **[Recomp Achievements](https://github.com/elripalda/RecompAchievements)** is not integrated (medium).
- **Big Picture start:** fullscreen when `RECOMPLAUNCHER_MODE=bigpicture`, and button labels from `RECOMPLAUNCHER_PAD` (small).

## Listing

SHRP is not on recomplauncher.com yet (not in its catalog on December 4, 2026), so the README badge links to the site. Once it is listed, the badge should link to its game page. The owner can submit it and claim it with a free developer account there.
