"""Regenerate core/generated/ from the verified, patched cartridge.

    python tools/generate.py            into core/generated, or SH_GENERATED

Writes the patched image to a new temporary folder under build/, runs the
NESRecomp generator on it (build/zig/recompiler/NESRecomp.exe, or
SH_RECOMPILER), installs only the expected files into core/generated, and
deletes the temporary folder whether or not generation succeeded. The source
ROM and IPS are only read. Replaces the browser-era tools/generate.mjs.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cartridge import ROOT, patched_image  # noqa: E402

OWNED = re.compile(r"^sweet_home_cyc(?:_b[0-9A-Fa-f]+)?\.c$|^sweet_home_cyc_views\.txt$")
generator = Path(os.environ.get("SH_RECOMPILER", ROOT / "build/zig/recompiler/NESRecomp.exe"))
if not generator.exists():
    sys.exit(f"Missing {generator}. Run python tools/build_zig.py first, or set SH_RECOMPILER.")
image = patched_image()
(ROOT / "build").mkdir(exist_ok=True)
scratch = Path(tempfile.mkdtemp(prefix="input-", dir=ROOT / "build"))
try:
    cartridge = scratch / "sweet_home.nes"
    with open(cartridge, "xb") as f:
        f.write(image)
    run = subprocess.run([str(generator), str(cartridge), "--game", str(ROOT / "core/game.toml"), "--cycle-accurate"], cwd=scratch)
    cartridge.unlink()
    if run.returncode:
        sys.exit("NESRecomp failed.")
    generated = scratch / "generated"
    names = sorted(p.name for p in generated.iterdir())
    if "sweet_home_cyc.c" not in names or any(not OWNED.match(n) for n in names):
        sys.exit(f"Unexpected generator output: {names}")
    installed = Path(os.environ.get("SH_GENERATED", ROOT / "core/generated"))
    installed.mkdir(parents=True, exist_ok=True)
    changed = 0
    for name in names:
        new, target = (generated / name).read_bytes(), installed / name
        if not target.exists() or target.read_bytes() != new:
            target.write_bytes(new)
            changed += 1
    for old in installed.iterdir():
        if OWNED.match(old.name) and old.name not in names:
            old.unlink()
    print(f"Generated {len(names)} files into {installed} ({changed} changed).")
finally:
    shutil.rmtree(scratch, ignore_errors=True)
