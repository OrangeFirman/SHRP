"""Release archive test (Phase 8).

    python tools/package_native.py --zip
    python tests/release.py [--quick]

Checks the zip in dist/native: the launcher, README and recomplauncher.json at the root with one
folder beside them; no ROM, patch, patched ROM, generated C, compiled game or
save inside; the toolchain and licences present. Then unpacks it into
build/qa/release, scans every file for game bytes (tests/shipped_scan.py) and,
unless --quick, runs the launcher tests against the unpacked copy, which
builds and starts the game from the release alone. Without a ROM in the
project folder (CI), only the archive checks run.
"""
import argparse
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--quick", action="store_true", help="skip the build from the unpacked release")
args = parser.parse_args()
VERSION = (ROOT / "VERSION").read_text().strip()
archive = ROOT / f"dist/native/SweetHomeRecomp-{VERSION}-win64.zip"
if not archive.exists():
    sys.exit(f"Missing {archive}. Run tools/package_native.py --zip first.")
checks = failures = 0


def check(cond, what):
    global checks, failures
    checks += 1
    if not cond:
        failures += 1
        print("FAIL", what)


with zipfile.ZipFile(archive) as z:
    names = z.namelist()
    bad = [n for n in names if n.startswith(("/", "\\")) or ".." in PurePosixPath(n).parts]
check(not bad, f"no absolute or escaping paths: {bad[:5]}")
top = {PurePosixPath(n).parts[0] for n in names}
check(top == {"SweetHomeLauncher.exe", "README.txt", "recomplauncher.json", "files"},
      f"archive root is the launcher, README, recomplauncher.json and files: {sorted(top)}")
lower = [n.lower() for n in names]
forbidden = [n for n in lower if n.endswith((".nes", ".ips", ".sav", ".state", ".fds", ".unf"))
             or "sweet_home_cyc" in n or n.endswith("sweet-home.exe") or "/generated/" in n or "/builds/" in n]
check(not forbidden, f"no ROM, patch, save, generated C or compiled game: {forbidden[:5]}")
for need in ["files/runtime/sh_runtime.a", "files/runtime/main.o", "files/runtime/SDL2.dll", "files/runtime/game.rc",
             "files/recompiler/NESRecomp.exe", "files/toolchain/zig/zig.exe", "files/licenses/NESRecomp-LICENSE.md",
             "files/licenses/NESRecomp-PERMISSIONS.md", "files/licenses/SweetHomeRecomp-LICENSE.txt", "files/VERSION"]:
    check(need in names, f"contains {need}")
with zipfile.ZipFile(archive) as z:
    shipped = z.read("recomplauncher.json") if "recomplauncher.json" in names else b""
check(shipped == (ROOT / "recomplauncher.json").read_bytes(), "recomplauncher.json is the repository's")
print(f"{archive.name}: {len(names)} files, {archive.stat().st_size / 1e6:.1f} MB")

if not any(p.suffix.lower() == ".nes" for p in ROOT.iterdir()):
    # CI has no game files: the byte scan and the build from the release need them.
    print("No ROM here: skipped the byte scan and the build from the unpacked release.")
    print(f"{checks - failures} of {checks} release checks passed.")
    sys.exit(1 if failures else 0)
unpacked = ROOT / "build/qa/release"
if unpacked.exists():
    shutil.rmtree(unpacked)
with zipfile.ZipFile(archive) as z:
    z.extractall(unpacked)
scan = subprocess.run([sys.executable, str(ROOT / "tests/shipped_scan.py"), "--package", str(unpacked)],
                      capture_output=True, text=True)
print(scan.stdout.strip().splitlines()[-1] if scan.stdout.strip() else scan.stderr)
check(scan.returncode == 0, "no game bytes in the unpacked release")
if not args.quick:
    test = subprocess.run([sys.executable, str(ROOT / "tests/launcher.py")], env=dict(os.environ, SH_PACKAGE=str(unpacked)),
                          capture_output=True, text=True, encoding="utf-8")
    print(test.stdout.strip())
    check(test.returncode == 0, "launcher tests pass on the unpacked release")
print(f"{checks - failures} of {checks} release checks passed.")
sys.exit(1 if failures else 0)
