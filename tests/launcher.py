"""Launcher tests (Phase 3), through its command-line mode.

Uses dist/native/SweetHomeRecomp (tools/package_native.py), or the folder
in SH_PACKAGE (tests/release.py points it at the unpacked zip), and a fresh
data folder with a non-ASCII name. Takes about two minutes: the first build also
builds Zig's C runtime into that folder's cache.

    python tests/launcher.py
"""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = Path(os.environ.get("SH_PACKAGE", ROOT / "dist/native/SweetHomeRecomp"))
LAUNCHER = PACKAGE / "SweetHomeLauncher.exe"
FILES = PACKAGE / "files"
DATA = ROOT / "build/qa" / "launcher-tëst データ"
import json
digest = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
PATCHES = {p["id"]: p["sha256"] for p in json.loads((ROOT / "roms/manifest.json").read_text())["patches"]}
rom = next(p for p in ROOT.iterdir() if p.suffix.lower() == ".nes")
# Patch 1.00 (SH100.IPS), and JMN and TheSiege's translation when it is there.
ips = next(p for p in ROOT.iterdir() if p.suffix.lower() == ".ips" and digest(p) == PATCHES["gaijin"])
siege = next((p for p in ROOT.iterdir() if p.suffix.lower() == ".ips" and digest(p) == PATCHES["siege"]), None)
before = (digest(rom), digest(ips))
checks = failures = 0


def check(cond, what):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print("FAIL", what)


def run(*args, timeout=600, env=None):
    start = time.perf_counter()
    p = subprocess.run([str(LAUNCHER), "--cli", "--data-dir", str(DATA), *args], capture_output=True, timeout=timeout, env=env)
    return p.returncode, p.stdout.decode("utf-8", "replace"), time.perf_counter() - start


def builds():
    return sorted(p.name for p in (DATA / "builds").iterdir() if p.is_dir())


def leftovers():
    return [p for p in DATA.rglob("input.nes")]


if DATA.exists():
    shutil.rmtree(DATA)

# First build from the project folder, in a fresh data folder. Another
# toolchain's include path in the environment (here CPATH, with headers that
# break both the C runtime build in winsock.h and the game code, as a player
# reported for 0.3.0) is ignored.
POISON = ROOT / "build/qa/poisoned-include"
shutil.rmtree(POISON, ignore_errors=True)
(POISON / "psdk_inc").mkdir(parents=True)
for name in ("_socket_types.h", "_fd_types.h", "_ip_types.h"):
    (POISON / "psdk_inc" / name).write_text("")
(POISON / "stdint.h").write_text("#error a foreign stdint.h was used\n")
poisoned = dict(os.environ, CPATH=str(POISON), C_INCLUDE_PATH=str(POISON), LIBRARY_PATH=str(POISON))
code, out, seconds = run("--folder", str(ROOT), "--no-launch", env=poisoned)
check(code == 0 and "The game is built." in out, "first build: " + out)
check("Preparing the compiler (first time only" in out, "first build prepares Zig's C runtime")
first = builds()
log = (DATA / "builds" / first[0] / "build.log").read_text("utf-8", "replace") if first else ""
check("Ignoring CPATH from the environment." in log and "Ignoring LIBRARY_PATH from the environment." in log,
      "the build ignores compiler variables and logs them")
first = builds()
check(len(first) == 1 and len(first[0]) == 16, f"one installed build: {first}")
print(f"First build: {seconds:.1f} s")

# Cached launch: remembered files, no rebuild.
code, out, seconds = run("--no-launch")
check(code == 0 and "Using the existing build." in out, "cached launch: " + out)
check(seconds < 5, f"cached launch took {seconds:.1f} s")
print(f"Cached launch: {seconds * 1000:.0f} ms")

# Wrong inputs are refused before any build work.
code, out, _ = run("--rom", str(ips), "--ips", str(ips), "--no-launch")
check(code == 1 and "Unsupported ROM" in out, "wrong ROM: " + out)
code, out, _ = run("--rom", str(rom), "--ips", str(rom), "--no-launch")
check(code == 1 and "Unsupported IPS" in out and "Zophar" in out, "wrong IPS: " + out)
code, out, _ = run("--folder", str(ROOT / "docs"), "--no-launch")
check(code == 1 and "No supported Sweet Home ROM" in out, "folder without files: " + out)
check(builds() == first, "refusals left the build alone")
code, out, _ = run("--rom", str(rom), "--ips", str(ips), "--no-launch")
check(code == 0 and "Using the existing build." in out, "valid files again: " + out)

# A ROM that already carries Patch 1.00 needs no IPS and uses the same build.
# It is made here from the project's files, in build/qa (never committed).
QA = ROOT / "build/qa"
ENGLISH = QA / "english-rom"
shutil.rmtree(ENGLISH, ignore_errors=True)
ENGLISH.mkdir(parents=True)
sys.path.insert(0, str(ROOT / "tools"))
os.environ["SH_ROM"], os.environ["SH_IPS"] = str(rom), str(ips)
import cartridge  # noqa: E402
english = ENGLISH / "Sweet Home (English).nes"
english.write_bytes(rom.read_bytes()[:16] + cartridge.patched_prg())
code, out, _ = run("--rom", str(english), "--ips", "", "--no-launch")
check(code == 0 and "Your English ROM is verified" in out and "Using the existing build." in out, "English ROM, no IPS: " + out)
code, out, _ = run("--folder", str(ENGLISH), "--no-launch")
check(code == 0 and "Using the existing build." in out, "folder with only an English ROM: " + out)
code, out, _ = run("--rom", str(rom), "--ips", "", "--no-launch")
check(code == 1 and "choose the English patch" in out, "untranslated ROM without the IPS: " + out)
code, out, _ = run("--rom=" + str(rom), "--ips=" + str(ips), "--no-launch")
check(code == 0 and "Using the existing build." in out, "options as --name=value: " + out)
check(builds() == first, "English ROMs reused the build")

# The original cartridge (MMC1) is a second version with its own build. Uses
# a dump in roms/ when there is one (none is committed).
originals = [p for p in sorted((ROOT / "roms").glob("*.nes")) if cartridge.identify(p.read_bytes())[0]["id"] == "original"]
if originals:
    code, out, seconds = run("--rom", str(originals[0]), "--ips", str(ips), "--no-launch")
    check(code == 0 and "original cartridge" in out and "The game is built." in out, "original cartridge build: " + out)
    check(len(builds()) == 1 and builds() != first, f"the original cartridge has its own key: {builds()}")
    print(f"Original cartridge build: {seconds:.1f} s")
    code, out, _ = run()
    check(code == 0 and "Starting Sweet Home." in out, "original cartridge launch: " + out)
    time.sleep(3)
    games = subprocess.run(["tasklist", "/FI", "IMAGENAME eq sweet-home.exe"], capture_output=True, text=True).stdout
    check("sweet-home.exe" in games, "the original cartridge's game is running")
    subprocess.run(["taskkill", "/IM", "sweet-home.exe", "/F"], capture_output=True)
    code, out, _ = run("--rom", str(rom), "--ips", str(ips), "--no-launch")
    check(code == 0 and "The game is built." in out and builds() == first, "back to the first version: " + out)
else:
    print("No original cartridge dump in roms/: its checks were skipped.")

# JMN and TheSiege's translation: the same dump with its IPS is another
# version, with its own build; a ROM that already carries it needs no IPS.
if siege:
    code, out, seconds = run("--rom", str(rom), "--ips", str(siege), "--no-launch")
    check(code == 0 and "TheSiege" in out and "The game is built." in out, "TheSiege's translation build: " + out)
    check(len(builds()) == 1 and builds() != first, f"TheSiege's translation has its own key: {builds()}")
    print(f"TheSiege's translation build: {seconds:.1f} s")
    os.environ["SH_IPS"] = str(siege)
    english_siege = ENGLISH / "Sweet Home (TheSiege).nes"
    english_siege.write_bytes(rom.read_bytes()[:16] + cartridge.patched_prg())
    os.environ["SH_IPS"] = str(ips)
    code, out, _ = run("--rom", str(english_siege), "--ips", "", "--no-launch")
    check(code == 0 and "Your English ROM is verified" in out and "TheSiege" in out and "Using the existing build." in out,
          "a ROM with TheSiege's translation, no IPS: " + out)
    english_siege.unlink()
    code, out, _ = run("--rom", str(rom), "--ips", str(ips), "--no-launch")
    check(code == 0 and "The game is built." in out and builds() == first, "back to Patch 1.00: " + out)
else:
    print("No .ips of JMN and TheSiege's translation in the project folder: its checks were skipped.")

# Any change to what a build is made from changes the key and rebuilds.
toml = FILES / "recompiler/game.toml"
original = toml.read_bytes()
try:
    toml.write_bytes(original + b"\n# cache key test\n")
    code, out, seconds = run("--no-launch")
    check(code == 0 and "The game is built." in out and "Preparing the compiler" not in out, "key change rebuild: " + out)
    second = builds()
    check(len(second) == 1 and second != first, f"stale build removed: {second}")
    print(f"Rebuild after a key change (warm compiler): {seconds:.1f} s")
finally:
    toml.write_bytes(original)
code, out, _ = run("--no-launch")
check(code == 0 and "The game is built." in out and builds() == first, "restoring the file restores the original key")

# A build killed mid-compile leaves the installed build usable.
proc = subprocess.Popen([str(LAUNCHER), "--cli", "--data-dir", str(DATA), "--rebuild", "--no-launch"],
                        stdout=subprocess.PIPE)
seen = b""
while b"Compiling the game" not in seen:
    line = proc.stdout.readline()
    if not line:
        break
    seen += line
proc.kill()
proc.wait()
time.sleep(1)
zigs = subprocess.run(["tasklist", "/FI", "IMAGENAME eq zig.exe"], capture_output=True, text=True).stdout
check("zig.exe" not in zigs, "compiler processes ended with the launcher")
staging = [p for p in (DATA / "builds").iterdir() if p.name.startswith("staging-")]
check(len(staging) == 1, f"the interrupted build left its staging folder: {staging}")
check(builds().count(first[0]) == 1, "installed build survived the interruption")
(DATA / "builds" / "staging-1-2" / "gen").mkdir(parents=True)
(DATA / "builds" / "staging-1-2" / "gen" / "input.nes").write_bytes(b"leftover")
code, out, _ = run("--no-launch")
check(code == 0 and "Using the existing build." in out, "after interruption: " + out)
check(not [p for p in (DATA / "builds").iterdir() if p.name.startswith("staging-")], "leftovers removed at start")
check(not leftovers(), f"no temporary cartridge remains: {leftovers()}")

# Launch the game, then end it.
code, out, _ = run()
check(code == 0 and "Starting Sweet Home." in out, "launch: " + out)
time.sleep(3)
games = subprocess.run(["tasklist", "/FI", "IMAGENAME eq sweet-home.exe"], capture_output=True, text=True).stdout
check("sweet-home.exe" in games, "the game process is running")
subprocess.run(["taskkill", "/IM", "sweet-home.exe", "/F"], capture_output=True)

# Under RecompLauncher (recomplauncher.json): its {data} folder arrives as
# RECOMPLAUNCHER_DATA, progress is "progress 0.40 Text", a current build says
# "progress 1 Already built", a wrong file "wrong-input <id> <reason>", and
# builds\ready.txt (prepare.done) names the installed build.
rl_env = dict(os.environ, RECOMPLAUNCHER="1", RECOMPLAUNCHER_DATA=str(DATA))


def run_rl(*args, timeout=600):
    p = subprocess.run([str(LAUNCHER), "--cli", *args], capture_output=True, timeout=timeout, env=rl_env)
    return p.returncode, p.stdout.decode("utf-8", "replace")


ready = DATA / "builds" / "ready.txt"
code, out = run_rl("--no-launch", "--rom", str(rom), "--ips=" + str(ips))
check(code == 0 and out.strip().splitlines()[-1] == "progress 1 Already built", "RecompLauncher setup, already built: " + out)
code, out = run_rl("--no-launch", "--rom", str(english))   # the optional patch skipped: no --ips at all
check(code == 0 and out.strip().splitlines()[-1] == "progress 1 Already built", "RecompLauncher, English ROM: " + out)
check(ready.exists() and ready.read_text().startswith(first[0]), "ready.txt names the installed build")
code, out = run_rl("--no-launch", "--rom", str(ips), "--ips", str(ips))
check(code == 1 and out.startswith("wrong-input game "), "RecompLauncher wrong ROM: " + out)
code, out = run_rl("--no-launch", "--rom", str(rom), "--ips", str(rom))
check(code == 1 and out.startswith("wrong-input patch "), "RecompLauncher wrong patch: " + out)
ready.unlink()
code, out = run_rl("--rebuild", "--no-launch", "--rom", str(rom), "--ips", str(ips))
steps = [l for l in out.splitlines() if l.startswith("progress ")]
check(code == 0 and steps and all(0 <= float(l.split()[1]) <= 1 for l in steps) and "%]" not in out,
      "RecompLauncher progress lines: " + out)
check(ready.exists() and builds() == first, "rebuild under RecompLauncher writes ready.txt")
code, out = run_rl("--rom", str(rom), "--ips", str(ips))
check(code == 0 and "Starting Sweet Home." in out, "RecompLauncher Play: " + out)
time.sleep(3)
cmdline = subprocess.run(["powershell", "-NoProfile", "-Command",
                          "[Console]::OutputEncoding = [Text.Encoding]::UTF8; (Get-CimInstance Win32_Process -Filter \"Name='sweet-home.exe'\").CommandLine"],
                         capture_output=True, text=True, encoding="utf-8").stdout
check("--data-dir" in cmdline and str(DATA) in cmdline and "--launcher" not in cmdline,
      "the game gets RecompLauncher's data folder and no Quit to launcher: " + cmdline)
subprocess.run(["taskkill", "/IM", "sweet-home.exe", "/F"], capture_output=True)

# Refusals: a damaged patch, an unusable data folder, a missing compiler.
bad_ips = QA / "damaged.ips"
bad_ips.write_bytes(ips.read_bytes()[:-200])
code, out, _ = run("--rom", str(rom), "--ips", str(bad_ips), "--no-launch")
check(code == 1 and "patch" in out.lower(), "damaged patch refused: " + out)
code, out, _ = run("--folder", str(ROOT), "--no-launch")   # remember the good files again
check(code == 0, "good files again: " + out)
blocker = QA / "not-a-folder.txt"
blocker.write_text("x")
p = subprocess.run([str(LAUNCHER), "--cli", "--data-dir", str(blocker / "data"), "--no-launch"], capture_output=True, timeout=60)
check(p.returncode == 1 and b"Cannot create" in p.stdout, "unusable data folder: " + p.stdout.decode("utf-8", "replace"))
zig = FILES / "toolchain/zig"
hidden = FILES / "toolchain/zig-hidden"
os.rename(zig, hidden)   # renames the folder, or the junction itself in a development package
try:
    code, out, _ = run("--rebuild", "--no-launch")
    check(code == 3 and "bundled compiler is missing" in out, "missing compiler: " + out)
finally:
    os.rename(hidden, zig)
check(builds() == first, "the refused rebuild kept the installed build")

# Clear cache and forget files keep the saves.
(DATA / "battery" / "keep.sav").write_bytes(b"x" * 8192)
(DATA / "states" / "keep.state").write_bytes(b"state")
code, out, _ = run("--clear-cache", "--forget")
check(code == 0 and not builds() and not any((DATA / "zig-cache").iterdir()), "cache cleared")
check(not (DATA / "launcher.ini").exists(), "files forgotten")
check((DATA / "battery" / "keep.sav").exists() and (DATA / "states" / "keep.state").exists(), "saves kept")
code, out, _ = run("--no-launch")
check(code == 1 and "Choose your Sweet Home ROM" in out, "nothing remembered: " + out)

check((digest(rom), digest(ips)) == before, "source files unchanged")
print(f"{checks - failures} of {checks} launcher checks passed.")
sys.exit(1 if failures else 0)
