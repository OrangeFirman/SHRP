"""Checks that nothing we ship contains a run of game bytes.

    python tests/shipped_scan.py                  the Zig build's shipped part (build/zig)
    python tests/shipped_scan.py --package DIR    every file of a release layout
                                                  (dist/native/SweetHomeRecomp), except the bundled Zig

Every 16-byte window of the source and patched PRG with at least six distinct
byte values and at least four distinct steps at strides 1 and 2 is indexed.
Low-variety windows (fills, zero runs, counting tables) are skipped because
unrelated code matches them. The generated game objects are scanned as a
positive control and must match. Replaces tests/shipped-scan.mjs.
"""
import argparse
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from cartridge import ROOT, patched_prg, source_prg  # noqa: E402

WINDOW, VARIETY = 16, 6


def varied(w):
    if len(set(w)) < VARIETY:
        return False
    for stride in (1, 2):
        if len({(w[j] - w[j - stride]) & 255 for j in range(stride, WINDOW)}) < 4:
            return False
    return True


index = set()
for prg in (source_prg(), patched_prg()):
    for i in range(len(prg) - WINDOW + 1):
        w = prg[i:i + WINDOW]
        if varied(w):
            index.add(w)


def scan(path):
    data = Path(path).read_bytes()
    hits = 0
    for i in range(len(data) - WINDOW + 1):
        w = data[i:i + WINDOW]
        if w in index and varied(w):
            hits += 1
    return len(data), hits


parser = argparse.ArgumentParser()
parser.add_argument("--build", default="build/zig")
parser.add_argument("--package")
args = parser.parse_args()
build = ROOT / args.build
control = sum(scan(p)[1] for p in sorted((build / "obj/game").glob("*.o")))
if not control:
    sys.exit("The control (generated game objects) matched nothing: the scan is not working.")
if args.package:
    root = ROOT / args.package
    files = []
    for folder, dirs, names in os.walk(root):
        if Path(folder) == root / "toolchain":
            dirs[:] = [d for d in dirs if d != "zig"]   # the bundled compiler (a junction or a copy)
        files += [Path(folder) / n for n in names]
    files.sort()
else:
    files = [build / "sh_runtime.a", build / "SDL2.dll"]
total, bad = 0, []
for f in files:
    size, hits = scan(f)
    total += size
    if hits:
        bad.append(f"{f.relative_to(ROOT)}: {hits} game windows")
for line in bad:
    print(line)
if bad:
    sys.exit("Shipped files contain game bytes.")
print(f"Scanned {len(files)} files ({total} bytes): no 16-byte run of game PRG. Control: {control} windows.")
