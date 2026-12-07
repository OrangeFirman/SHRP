# SHRP: Sweet Home Recompilation Project

![SHRP: Sweet Home Recompilation Project](art/github-hero.jpg)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native Windows build of Capcom's *Sweet Home* (1989, Famicom), with the English fan translation, made by recompiling the game from **your own ROM** on **your own PC**. It adds a party of five, true widescreen with the whole room and a redesigned battle screen, new lighting, a new inventory, a connected map of the rooms you have explored, a modern pause menu that works fully with a gamepad, remappable controls, save states, shortcuts, and more.

The release ships no game code. The launcher verifies your files, recompiles the game locally with a bundled compiler, caches the result and starts it.

## What you need

- Your own dump of *Sweet Home (J)*: the original cartridge dump (MMC1) or the dump converted to mapper 2 (GoodNES tag `[hM02]`), whatever its header or file name. Each is recompiled from your own bytes ([docs/versions.md](docs/versions.md)).
- The English translation patch, unless your ROM already has it applied: [Sweet Home on Zophar's Domain](https://www.zophar.net/translations/nes/english/sweet-home.html). Choose **Patch 1.00** by Gaijin Productions, extract `SH100.IPS` and put it beside the `.nes` file. The launcher applies it in memory and never changes either file. A ROM that already carries Patch 1.00 needs no patch file.
- Or JMN and TheSiege's English translation 2.0 (2017), a newer and more faithful script: use its `.ips` in place of `SH100.IPS`. Its own page warns that the game crashes if you examine the statues before your first confrontation with Mamiya ([docs/versions.md](docs/versions.md)).

## Play

Unzip the release and open `SweetHomeLauncher.exe` (keep the `files` folder beside it). Click **Choose game folder**, pick the folder with the ROM and the IPS, then **Play**. The first launch builds the game on your PC (one to two minutes). Later launches start it straight away. Saves, settings and the build cache live in `%LOCALAPPDATA%\SweetHomeRecomp`. To show your own picture in the launcher, put `cover.png` or `cover.jpg` beside your ROM.

With [RecompLauncher](https://recomplauncher.com), install SHRP there, pick your ROM and `SH100.IPS` (or TheSiege's `.ips`) on its setup screen (skip the patch if your ROM is already in English) and press Play: it runs the same local build. Saves, settings and the build then live in the game's `recompdata` folder in RecompLauncher's library ([docs/recomplauncher.md](docs/recomplauncher.md)).

| | Keyboard (one hand) | Gamepad |
| --- | --- | --- |
| Move | WASD or arrows | D-pad or left stick |
| Confirm / Back | E / Q or Tab | A / B |
| Items / Look / Invite | R / F / C | X / Y / RB |
| Next character (hold: wheel) | X | LB |
| Pick character 1–5 | 1–5 | the wheel |
| Fast-forward (hold) | Left Shift | RT |
| Quick save / quick load | F2 / F3 | in the menu |
| Map (pauses the game) | T | View / Share / Minus |
| Menu | Esc | Start / Options / Plus |
| Fullscreen | F11 or Alt+Enter | in the menu |

At the title screen, Confirm also starts the game. During a room change, Confirm speeds it to the end. Everything is remappable in the menu (Settings, Controls), and the gamepad labels follow your controller. See [the front-end notes](docs/frontend.md) for details.

**Display:** Settings, Display, **Preset** picks **Modern** (the default: widescreen, panels, map, lighting and a clearer font) or **Classic** (the original 4:3 look); each feature can still be changed on its own. **Aspect ratio** is 4:3, Widescreen or Ultrawide. Widescreen fits any window shape, keeps the game's picture untouched in the middle, and adds Life, Tool and control-hint panels at the sides. In battles the corridor opens up across the whole screen, and the game's battle windows become one window under it with a battle log, the enemy's name and a row of command buttons ([wide display notes](docs/wide.md)). In rooms wider than the screen, Wide draws the rest of the room from your ROM and the view follows your character. In 4:3 the panels sit beside the picture where the window has room. **CRT** gives the picture scanlines, glow, a mask and a slight curve, and **Lighting** makes the house dark with a soft, cool light around the party (the fresco rooms stay warm and bright), adds soft shadows, and turns the candle's square patches in dark rooms into a warm glow. In Widescreen the Item command opens a new inventory panel with every group member's items at a glance (**Item menu**, Modern or Classic) ([front-end notes](docs/frontend.md)). Settings, Gameplay, **Cheats** shows a Cheats tab (infinite HP, no random battles, one-hit wins, full Pray, teleport to any room, give item, unlock all doors); save states made with cheats are marked.

**Party of five:** Invite joins groups of up to five, who walk and fight together. **Title menu:** Continue, New game, Load state, Options and Quit at the title screen; the pause menu also has Reset. **Music under effects** (Settings, Audio) keeps the music playing under sound effects.

**Smooth motion:** the game presents in step with your display (Settings, Display, **VSync**), so walking and scrolling no longer stutter. On 144 Hz and variable-refresh displays it keeps the game's own speed.

**Font:** the game's text uses a clearer font of our own by default. Settings, Access, **Font** switches between Clear, Thin and Original, the translation patch's own lettering.

## Build from source (developers)

Needs Python 3 and Git. Visual Studio is optional, for the MSVC development build. Clone with the NESRecomp submodule, then fetch the pinned Zig (`toolchain/zig.json`; the download is checked against its SHA-256):

```powershell
git clone --recurse-submodules <this repository>
```

```powershell
python tools/fetch_zig.py
```

```powershell
python tools/build_zig.py
```

```powershell
python tools/package_native.py
```

`build_zig.py --runtime-only` builds only what a release ships and needs no ROM; CI uses it. `package_native.py --zip` writes the release zip (`dist/native/SweetHomeRecomp-<VERSION>-win64.zip`): the launcher and a README at its root, everything else in `files\`. Without `--runtime-only`, `build_zig.py` builds the generator, generates `core/generated/` from your ROM and IPS when it is empty (local output, never committed), and compiles everything. Run `python tools/generate.py` to regenerate it after changing `core/game.toml` or the seeds. The package lands in `dist/native/SweetHomeRecomp/`. The icon and the launcher picture come from `tools/make_icon.py` ([art inventory](docs/art.md)). To run the game directly without the launcher:

```powershell
build\zig\sweet-home.exe --rom "Sweet Home (J) [p1][hM02].nes" --ips SH100.IPS
```

Tests are listed in [docs/verification.md](docs/verification.md).

## Licences and status

Downloads are on the [releases page](https://github.com/OrangeFirman/SHRP/releases).

This is an unofficial, free, non-commercial project, and it is still in development. NESRecomp is licensed under PolyForm Noncommercial 1.0.0; see [third-party notices](docs/third-party.md). The English patch belongs to its authors ([translation notes](docs/translation.md)). This project's own code is under the [MIT License](LICENSE); NESRecomp, the other bundled components and the SHRP artwork keep their own terms (see the scope note in the license). Version 0.1.0 was released without a legal review of the build-locally model (owner decision, December 3, 2026). Thanks to StarFighters76, whose *Sweet Home* maps on GameFAQs guided the first version of the explored-rooms map ([map notes](docs/map.md)).
