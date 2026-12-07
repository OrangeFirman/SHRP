"""Verified cartridge inputs for developer tools. Nothing is written.

The ROM and IPS come from the project folder (one .nes; the IPS of the first
patch in roms/manifest.json found there, by hash) or from SH_ROM / SH_IPS.
A version is a dump with one translation: the IPS decides which. The PRG is found under any header (16-byte iNES, 528 with a
trainer, or none) and identified as one of the supported versions in
roms/manifest.json, untranslated or already translated. An untranslated PRG
is patched in memory and checked again: the same rules as
core/native/cartridge.c. A translated ROM needs no IPS.
"""
import hashlib
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
manifest = json.loads((ROOT / "roms/manifest.json").read_text())


def _pick(env, suffix, required=True):
    if os.environ.get(env):
        return Path(os.environ[env])
    found = [p for p in ROOT.iterdir() if p.suffix.lower() == suffix]
    if len(found) != 1:
        if not required:
            return None
        sys.exit(f"Set {env}: found {len(found)} {suffix} files in {ROOT}.")
    return found[0]


def ips_path():
    """SH_IPS, or the project folder's .ips of the first manifest patch present."""
    if os.environ.get("SH_IPS"):
        return Path(os.environ["SH_IPS"])
    found = {hashlib.sha256(p.read_bytes()).hexdigest(): p for p in ROOT.iterdir()
             if p.suffix.lower() == ".ips" and p.is_file()}
    for patch in manifest["patches"]:
        if patch["sha256"] in found:
            return found[patch["sha256"]]
    sys.exit(f"Set SH_IPS: no supported .ips file in {ROOT}.")


def rom_bytes():
    return _pick("SH_ROM", ".nes").read_bytes()


def identify(rom):
    """(version, kind, prg): kind 1 untranslated, 2 translated."""
    n = manifest["prgBytes"]
    for offset in (16, 528, 0):
        prg = rom[offset:offset + n]
        if len(prg) != n:
            continue
        digest = hashlib.sha256(prg).hexdigest()
        for version in manifest["versions"]:
            if digest == version["sourcePrgSha256"]:
                return version, 1, prg
            if digest == version["patchedPrgSha256"]:
                return version, 2, prg
    sys.exit("Unsupported source PRG.")


def source_prg(rom=None):
    """The untranslated PRG (refuses a translated ROM: there is none)."""
    version, kind, prg = identify(rom if rom is not None else rom_bytes())
    if kind != 1:
        sys.exit("This ROM is already translated: its untranslated PRG is not available.")
    return prg


def apply_ips(image, ips):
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


def version():
    """The manifest entry of the ROM in use (with the IPS in use, untranslated)."""
    version, kind, prg = identify(rom_bytes())
    return version if kind == 2 else _with_patch(version, ips_path().read_bytes())


def _with_patch(version, ips):
    """The version of this dump that the IPS translates."""
    digest = hashlib.sha256(ips).hexdigest()
    for v in manifest["versions"]:
        if v["sourcePrgSha256"] == version["sourcePrgSha256"] and v["patchSha256"] == digest:
            return v
    sys.exit("Unsupported IPS.")


def patched_image():
    """The runtime header plus the patched PRG, as the generator reads it."""
    version, kind, prg = identify(rom_bytes())
    ips = None
    if kind == 1:
        ips = ips_path().read_bytes()
        version = _with_patch(version, ips)
    image = bytearray(bytes.fromhex(version["runtimeHeader"]) + prg)
    if ips is not None:
        apply_ips(image, ips)
    if hashlib.sha256(bytes(image[16:])).hexdigest() != version["patchedPrgSha256"]:
        sys.exit("Patched PRG mismatch.")
    return bytes(image)


def patched_prg():
    return patched_image()[16:]
