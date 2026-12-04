# Third-party components

Components that a release would ship or download, with the license file each one carries. Read on December 1, 2026. This is a record, not legal advice. Review it before any public release.

| Component | Version | Shipped as | License (file read) | Notes |
| --- | --- | --- | --- | --- |
| NESRecomp | `92b034d4628f10bd157810bd98602e23b289e19e` | Machine sources compiled into `sh_runtime`, plus the recompiler executable | PolyForm Noncommercial 1.0.0 (`upstream/nesrecomp/LICENSE`), with additional permissions in `PERMISSIONS.md` | Noncommercial use only. The additional permissions allow donation and advertising support only while the software and games built with it are free to download, access and play. Distribution must include the license, its required notices, and the `PERMISSIONS.md` statement or its URL. |
| SDL2 | Vendored in NESRecomp (`runner/external/SDL2`) | `SDL2.dll` | zlib (`COPYING.txt`) | Copyright 1997-2020 Sam Lantinga. |
| emu2413 | Vendored in NESRecomp (`runner/cyc/vendor/emu2413`) | Compiled into `sh_runtime` | MIT (vendor license file) | |
| This project | `VERSION` | Launcher, hooks, front end, tools, docs | MIT (`LICENSE`), shipped as `files/licenses/SweetHomeRecomp-LICENSE.txt` | Excludes the components below and the SHRP artwork. |
| Zig | 0.17.1 | The bundled compiler (`toolchain/zig.json`) | MIT (Expat), `LICENSE` | Bundles clang and lld (LLVM: Apache 2.0 with LLVM exceptions; not yet read from the archive) and other libc sources. |
| MinGW-w64 runtime | Bundled with Zig | Compiled into the game executable on the player's machine | Zope Public License 2.1, with parts marked public domain, BSD or LGPL (`lib/libc/mingw/COPYING`) | The C runtime ends up in every executable a player builds. |
| Press Start 2P font | Browser player only | `player/press-start-2p.woff2` | SIL OFL (`player/press-start-2p-OFL.txt`) | Not used by the native build. |

RecompLauncher (GPL-3.0-or-later, `github.com/elripalda/RecompLauncher`) is not shipped or linked: a release only carries `recomplauncher.json`, our own file in its format (`docs/recomplauncher.md`).

Open:

- Confirm the LLVM license texts inside the Zig archive and list them here.
- Decide how the launcher shows these notices (an About screen plus a `licenses/` folder).
- The noncommercial terms rule out selling the release, paid access, and paid early access.
