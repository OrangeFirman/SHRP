"""Assemble the release in dist/native/SweetHomeRecomp, and optionally its zip.

Run tools/build_zig.py first (--runtime-only is enough: no ROM is needed).
Everything here is prebuilt and contains no game code: the launcher, the
runtime archive and host object, SDL2, the generator, the headers generated
code needs, and the bundled Zig. The game itself is built on the player's
machine by the launcher.

    python tools/package_native.py [--copy-toolchain] [--zip]

Layout (owner requirement: unzipping shows the launcher at once):

    SweetHomeLauncher.exe
    README.txt
    recomplauncher.json   RecompLauncher's setup file (docs/recomplauncher.md)
    files\\     runtime\\, recompiler\\, toolchain\\, licenses\\, VERSION

By default files\\toolchain\\zig is a directory junction to upstream/zig (fast,
for local testing). --copy-toolchain copies it, as a release must. --zip
copies it and writes dist/native/SweetHomeRecomp-<VERSION>-win64.zip with the
layout above at the archive root.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from native_flags import TARGET, CFLAGS  # noqa: E402

parser = argparse.ArgumentParser()
parser.add_argument("--copy-toolchain", action="store_true")
parser.add_argument("--zip", action="store_true", help="copy the toolchain and write the release zip")
args = parser.parse_args()
BUILD = ROOT / "build/zig"
OUT = ROOT / "dist/native/SweetHomeRecomp"
FILES = OUT / "files"
VERSION = (ROOT / "VERSION").read_text().strip()
toolchain = json.loads((ROOT / "toolchain/zig.json").read_text())
ZIG_DIR = ROOT / "upstream/zig" / toolchain["directory"]
ZIG = ZIG_DIR / "zig.exe"
env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(BUILD / "cache/global"), ZIG_LOCAL_CACHE_DIR=str(BUILD / "cache/local"))
engine = ROOT / "upstream/nesrecomp"
cyc = engine / "runner/cyc"
shared = engine / "external/shared-cores"
sdl = engine / "runner/external/SDL2"
manifest = json.loads((ROOT / "roms/manifest.json").read_text())
for need in [ZIG, BUILD / "sh_runtime.a", BUILD / "obj/runtime/main.o", BUILD / "recompiler/NESRecomp.exe"]:
    if not need.exists():
        sys.exit(f"Missing {need}. Run tools/fetch_zig.py and tools/build_zig.py first.")


def unlink_junction(folder):
    if folder.exists() and folder.is_junction():
        os.rmdir(folder)  # remove the link, never the linked folder


if OUT.exists():
    unlink_junction(FILES / "toolchain/zig")
    unlink_junction(OUT / "toolchain/zig")  # the layout before files\
    shutil.rmtree(OUT)
for sub in ["runtime/include", "recompiler", "toolchain", "licenses"]:
    (FILES / sub).mkdir(parents=True, exist_ok=True)

# Launcher.
identity = [f'-D{name}="{manifest[key]}"' for name, key in [
    ("SH_SOURCE_PRG_SHA256", "sourcePrgSha256"), ("SH_PATCH_SHA256", "patchSha256"),
    ("SH_PRG_SHA256", "patchedPrgSha256"), ("SH_RUNTIME_HEADER", "runtimeHeader"), ("SH_NESRECOMP_REV", "nesrecomp")]]
includes = [f"-I{p}" for p in [ROOT / "core/native", shared / "recomp-mod-core/include", shared / "recomp-persistence-core/include"]]
subprocess.run([str(ZIG), "cc", *TARGET, "-O2", "-std=c11", "-fno-sanitize=undefined", "-municode", "-Wl,--subsystem,windows",
                *identity, *includes, "-o", str(OUT / "SweetHomeLauncher.exe"),
                str(ROOT / "launcher/launcher_main.c"), str(ROOT / "launcher/launcher_core.c"),
                str(ROOT / "core/native/cartridge.c"), str(shared / "recomp-mod-core/src/rmod_sha256.c"),
                str(shared / "recomp-persistence-core/src/atomic_file.c"), str(ROOT / "launcher/launcher.rc"),
                "-lcomctl32", "-lcomdlg32", "-lshell32", "-lole32", "-lgdi32", "-lmsimg32", "-ldwmapi"],
               env=env, check=True, cwd=ROOT / "launcher")
for pdb in OUT.glob("*.pdb"):
    pdb.unlink()

# Runtime: everything the local build links against.
for src, dst in [(BUILD / "sh_runtime.a", "runtime/sh_runtime.a"), (BUILD / "obj/runtime/main.o", "runtime/main.o"),
                 (sdl / "lib/x64/SDL2.lib", "runtime/SDL2.lib"), (sdl / "lib/x64/SDL2.dll", "runtime/SDL2.dll"),
                 (ROOT / "launcher/game.rc", "runtime/game.rc"), (ROOT / "launcher/sweet-home.ico", "runtime/sweet-home.ico"),
                 (BUILD / "recompiler/NESRecomp.exe", "recompiler/NESRecomp.exe"),
                 (ROOT / "symbols/opening-seeds.txt", "recompiler/opening-seeds.txt"),
                 (ROOT / "toolchain/zig.json", "toolchain/zig.json")]:
    shutil.copyfile(src, FILES / dst)
(FILES / "runtime/cflags.txt").write_text("\n".join(CFLAGS) + "\n")
(FILES / "VERSION").write_text(VERSION + "\n")
toml = (ROOT / "core/game.toml").read_text()
toml = re.sub(r'cycle_seed_file\s*=\s*"[^"]*"', 'cycle_seed_file = "opening-seeds.txt"', toml)
(FILES / "recompiler/game.toml").write_text(toml)

# Headers: exactly what generated code includes, asked of the compiler. Every
# generated file includes only cyc_recomp.h, so no generated C is needed.
probe = BUILD / "obj/include-probe.c"
probe.write_text('#include "cyc_recomp.h"\n')
deps = subprocess.run([str(ZIG), "cc", *CFLAGS, f"-I{cyc}", f"-I{engine / 'runner/include'}", "-M", str(probe)],
                      env=env, capture_output=True, text=True, check=True).stdout.replace("\\\n", " ")
headers = sorted({Path(p) for p in deps.split() if p.endswith(".h") and "nesrecomp" in p.replace("\\", "/").lower()})
for h in headers:
    shutil.copyfile(h, FILES / "runtime/include" / h.name)

# Toolchain.
copy = args.copy_toolchain or args.zip
if copy:
    shutil.copytree(ZIG_DIR, FILES / "toolchain/zig")
else:
    subprocess.run(["cmd", "/c", "mklink", "/J", str(FILES / "toolchain/zig"), str(ZIG_DIR)], check=True,
                   capture_output=True)

# Licenses (docs/third-party.md).
for src, name in [(engine / "LICENSE", "NESRecomp-LICENSE.md"), (engine / "PERMISSIONS.md", "NESRecomp-PERMISSIONS.md"),
                  (sdl / "COPYING.txt", "SDL2-COPYING.txt"), (ZIG_DIR / "LICENSE", "Zig-LICENSE.txt"),
                  (ZIG_DIR / "lib/libc/mingw/COPYING", "MinGW-w64-COPYING.txt")]:
    shutil.copyfile(src, FILES / "licenses" / name)
for lic in (cyc / "vendor/emu2413").glob("LICENSE*"):
    shutil.copyfile(lic, FILES / "licenses" / ("emu2413-" + lic.name))
if (ROOT / "LICENSE").exists():
    shutil.copyfile(ROOT / "LICENSE", FILES / "licenses/SweetHomeRecomp-LICENSE.txt")

# RecompLauncher reads this beside the program it starts (docs/recomplauncher.md).
shutil.copyfile(ROOT / "recomplauncher.json", OUT / "recomplauncher.json")

(OUT / "README.txt").write_text(f"""Sweet Home Recompiled {VERSION}

1. Get the English patch: https://www.zophar.net/translations/nes/english/sweet-home.html
   Choose Patch 1.00 by Gaijin Productions and put SH100.IPS beside your Sweet Home (J) ROM.
2. Run SweetHomeLauncher.exe, click "Choose game folder" and pick that folder.
3. Click Play. The first time, the game is built on this computer from your files
   (a minute or two). Later launches start straight away.

Keep the "files" folder beside the launcher; it holds the bundled compiler and runtime.

This download contains no game code. The launcher verifies your ROM and patch, applies the
patch in memory (your files are never changed) and recompiles the game locally. The result,
your saves and settings live in %LOCALAPPDATA%\\SweetHomeRecomp (under RecompLauncher, in the
game's recompdata folder there). Only the supported dump and patch are accepted.

Optional: put a cover.png or cover.jpg beside your ROM to show it in the launcher.

In the game: Esc (or Start on a gamepad) opens the menu with settings, controls, save
states and display modes. T (or View/Share/Minus) shows a map of the rooms you have explored. Unofficial, free and non-commercial. Third-party licences are in
files\\licenses. NESRecomp is licensed for noncommercial use only.
""", newline="\r\n")
files = [p for p in OUT.rglob("*") if p.is_file() and "toolchain\\zig\\" not in str(p) and "toolchain/zig/" not in str(p)]
print(f"Packaged {OUT} ({len(files)} files outside the toolchain, {len(headers)} headers)")

if args.zip:
    archive = OUT.parent / f"SweetHomeRecomp-{VERSION}-win64.zip"
    archive.unlink(missing_ok=True)
    count = 0
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for path in sorted(OUT.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(OUT).as_posix())
                count += 1
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    (archive.parent / (archive.name + ".sha256")).write_text(f"{digest}  {archive.name}\n")
    print(f"Wrote {archive} ({count} files, {archive.stat().st_size / 1e6:.1f} MB, sha256 {digest})")
