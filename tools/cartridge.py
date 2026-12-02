"""Verified cartridge inputs for developer tools. Nothing is written.

The ROM and IPS come from the project folder (one .nes and one .ips) or from
SH_ROM / SH_IPS. The PRG is found under any header (16-byte iNES, 528 with a
trainer, or none), checked against roms/manifest.json, patched in memory and
checked again: the same rules as core/native/cartridge.c.
"""
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
manifest = json.loads((ROOT / "roms/manifest.json").read_text())


def _pick(env, suffix):
    if os.environ.get(env):
        return Path(os.environ[env])
    found = [p for p in ROOT.iterdir() if p.suffix.lower() == suffix]
    if len(found) != 1:
        sys.exit(f"Set {env}: found {len(found)} {suffix} files in {ROOT}.")
    return found[0]


def inputs():
    return _pick("SH_ROM", ".nes").read_bytes(), _pick("SH_IPS", ".ips").read_bytes()


def source_prg(rom=None):
    rom = rom if rom is not None else inputs()[0]
    n = manifest["prgBytes"]
    for offset in (16, 528, 0):
        prg = rom[offset:offset + n]
        if len(prg) == n and hashlib.sha256(prg).hexdigest() == manifest["sourcePrgSha256"]:
            return prg
    sys.exit("Unsupported source PRG.")


def patched_image():
    """The runtime header plus the patched PRG, as the generator reads it."""
    rom, ips = inputs()
    prg = source_prg(rom)
    if hashlib.sha256(ips).hexdigest() != manifest["patchSha256"]:
        sys.exit("Unsupported IPS.")
    image = bytearray(bytes.fromhex(manifest["runtimeHeader"]) + prg)
    pos = 5
    while True:
        offset = int.from_bytes(ips[pos:pos + 3], "big"); pos += 3
        if offset == 0x454F46:
            break
        count = int.from_bytes(ips[pos:pos + 2], "big"); pos += 2
        if count:
            image[offset:offset + count] = ips[pos:pos + count]; pos += count
        else:
            length = int.from_bytes(ips[pos:pos + 2], "big"); value = ips[pos + 2]; pos += 3
            image[offset:offset + length] = bytes([value]) * length
    if hashlib.sha256(bytes(image[16:])).hexdigest() != manifest["patchedPrgSha256"]:
        sys.exit("Patched PRG mismatch.")
    return bytes(image)


def patched_prg():
    return patched_image()[16:]
