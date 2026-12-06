# Supported versions of the game

Added December 5, 2026, after a player's report: most of their dumps were refused. Until then only the mapper 2 conversion was accepted.

The launcher accepts two versions of *Sweet Home (J)*. Each one is recompiled from the player's own bytes, so each has its own build in the cache. `roms/manifest.json` lists both under `versions`.

| Id | What it is | Source PRG SHA-256 | Patched PRG SHA-256 |
| --- | --- | --- | --- |
| `hm02` | The mapper 2 (UxROM) conversion, GoodNES tag `[hM02]`. Patch 1.00 was made for this one. | `2db74ca8…18c1` | `014339aa…f91a` |
| `original` | The original cartridge dump, MMC1 (No-Intro: CRC32 `40803BC5`) | `1dbd7844…ced4` | `f51c90fd…089c` |

The full hashes are in the manifest. For each version the launcher also accepts a ROM that already carries Patch 1.00: its PRG matches the version's patched hash, so it needs no IPS. Any header works: 16-byte iNES, a 512-byte trainer, or none.

## How the two differ

`SH100.IPS` applies to both PRGs. The source PRGs differ in 84 bytes:

- 21 bytes of text in bank 10. Patch 1.00 overwrites all of them, so they no longer differ after patching.
- 63 bytes in the fixed bank (bank 15, `$C000`), all bank-switch and reset code:
  - `$C024`: the original resets MMC1, writing `$80` to all four registers. The conversion instead copies a routine to `$0300` and sets its nametable registers.
  - `$C051`: the original sets MMC1 control `$0E` (PRG mode 3: `$8000` switched, `$C000` fixed).
  - `$F0F4`: a bank switch. The original does five serial writes to `$E000`; the conversion does one write.
  - `$F108`: the mirroring routine. The original writes the cached control byte `$FD` to `$9FFF`; the conversion writes `$42FE`/`$42FF` (`core/hooks/native_bus.c`).
  - `$FFE9`: three bytes beside the vectors.

The game logic, the text and the save code are byte-identical after patching. The `$42FE`/`$42FF` hook never fires on the original, because it never writes those registers.

## Timing

MMC1 bank switching takes more CPU cycles than the conversion's single write. The original therefore runs slightly differently:

- The same scripted input reaches the same places on the opening route. The position and menu checks at frames 6590 to 6830 pass on both versions.
- Animation phases and the frame a window opens drift by a few frames.

Picture references therefore differ between versions. The tests keep one set per version: `sh_version_file` (`core/native/cartridge.c`) maps `frames.json`, `menu-captures.txt` and `layout-captures.txt` to `frames-original.json`, `menu-captures-original.txt` and `layout-captures-original.txt` when the original is loaded.

The original's files were recorded with `--update-golden` and `--update-fixture` on a build that still interpreted part of the code. They matched again after the seeds below made the share fully compiled, so interpreted and compiled code agree.

## Seeds

NESRecomp gives MMC1 no fixed bank slots, so its static discovery misses much of the fixed bank's code. On the first MMC1 build only 16.6% of the opening's cycles ran compiled.

Every suite can log the ROM addresses the interpreter ran (`--miss-log`, `sh_machine_miss_start`/`sh_machine_miss_write`). Those addresses were merged into `symbols/opening-seeds.txt`, which grew from 5,288 to 7,866 addresses, insertions only.

Both versions now run 100% compiled in all four suites, with no interpreted addresses. The seeds apply to both versions, because their code sits at the same addresses.

## Saves

- **Battery saves** use one file name for both versions (`saveId` in the manifest). The save code and RAM layout are identical, so a save carries over when a player switches dumps.
- **Save states** record the patched PRG hash. A state from the other version is refused with "This state is from another version of the game."

## Checks

| Suite | `hm02` | `original` |
| --- | --- | --- |
| `sweet-home-test --golden tests/fixtures/frames.json` | 75 of 75, 14 golden frames | 75 of 75, 14 golden frames (`frames-original.json`) |
| `sweet-home-actions-test` | 420 | 420 |
| `sweet-home-frontend-test --fixture tests/fixtures/menu-captures.txt` | 674, 326 captures | 674, 326 captures |
| `sweet-home-layout-test --fixture tests/fixtures/layout-captures.txt` | 938, 116 captures | 938, 116 captures |

All of them pass with zero failures (December 6, 2026). The game executable checks at boot that it was compiled from the version it loads (`cyc_native_prg_hash`). The launcher tests build and start the original when a dump of it is in `roms/`, which is never committed.

To build the original for development, give it its own folders:

```
set SH_ROM=roms\Sweet Home (Japan).nes
python tools/build_zig.py --out build/zig-mmc1 --generated core/generated-mmc1
```

`build_zig.py` generates the C only when that folder is empty. After changing the seeds, regenerate with `set SH_GENERATED=core\generated-mmc1` and `python tools/generate.py`, then build again.

Not checked: a full playthrough on the original, or listening to it side by side with the conversion.
