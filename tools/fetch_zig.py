"""Download the pinned Zig (toolchain/zig.json), verify it, unpack it.

    python tools/fetch_zig.py

Unpacks into upstream/zig/<directory>. Refuses an archive whose SHA-256
differs from the manifest, and does nothing when the folder already exists.
Build machines only: players get Zig inside the release.
"""
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tempfile
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
spec = json.loads((ROOT / "toolchain/zig.json").read_text())
dest = ROOT / "upstream/zig"
target = dest / spec["directory"]
if (target / "zig.exe").exists():
    print("Already present:", target)
    sys.exit(0)
dest.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=dest) as tmp:
    archive = Path(tmp) / "zig.zip"
    print("Downloading", spec["url"])
    request = urllib.request.Request(spec["url"], headers={"User-Agent": "sweet-home-recomp-build"})
    digest = hashlib.sha256()
    with urllib.request.urlopen(request) as response, open(archive, "wb") as out:
        while chunk := response.read(1 << 20):
            digest.update(chunk)
            out.write(chunk)
    if digest.hexdigest() != spec["sha256"]:
        sys.exit(f"Checksum mismatch: got {digest.hexdigest()}, expected {spec['sha256']}. Nothing was unpacked.")
    unpack = Path(tmp) / "unpacked"
    with zipfile.ZipFile(archive) as z:
        for name in z.namelist():   # stay inside the folder
            if name.startswith(("/", "\\")) or ".." in Path(name).parts:
                sys.exit(f"Unsafe path in the archive: {name}")
        z.extractall(unpack)
    shutil.move(str(unpack / spec["directory"]), str(target))
print("Zig", spec["version"], "ready in", target)
