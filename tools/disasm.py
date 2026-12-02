"""Disassemble the verified, patched PRG without writing it to disk.

Reads the ROM and IPS (project folder by default, or SH_ROM / SH_IPS),
verifies both against roms/manifest.json, applies the patch in memory and
prints 6502 disassembly using NESRecomp's opcode table. Developer tool.

    python tools/disasm.py <bank> <addr> [count]     bank is the 16 KiB bank (0F = fixed, $C000)
    python tools/disasm.py find <hex bytes>...        list bank:addr of each match
    python tools/disasm.py words <bank> <addr> <n>    n little-endian words (jump tables)
"""
import hashlib
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
manifest = json.loads((ROOT / "roms/manifest.json").read_text())


def pick(env, suffix):
    if os.environ.get(env):
        return Path(os.environ[env])
    found = [p for p in ROOT.iterdir() if p.suffix.lower() == suffix]
    if len(found) != 1:
        sys.exit(f"Set {env}: found {len(found)} {suffix} files.")
    return found[0]


def patched_prg():
    rom, ips = pick("SH_ROM", ".nes").read_bytes(), pick("SH_IPS", ".ips").read_bytes()
    n = manifest["prgBytes"]
    for offset in (16, 528, 0):
        prg = rom[offset:offset + n]
        if len(prg) == n and hashlib.sha256(prg).hexdigest() == manifest["sourcePrgSha256"]:
            break
    else:
        sys.exit("Unsupported source PRG.")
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
    prg = bytes(image[16:])
    if hashlib.sha256(prg).hexdigest() != manifest["patchedPrgSha256"]:
        sys.exit("Patched PRG mismatch.")
    return prg


table = re.findall(r"0x([\dA-F]{2}) \*/ \{MN_(\w+)\s*,\s*AM_(\w+),\s*(\d+)",
                   (ROOT / "upstream/nesrecomp/recompiler/src/cpu6502_decoder.c").read_text(encoding="utf-8"))
FORMAT = {"IMM": "#${:02X}", "ZP": "${:02X}", "ZPX": "${:02X},X", "ZPY": "${:02X},Y", "ABS": "${:04X}",
          "ABSX": "${:04X},X", "ABSY": "${:04X},Y", "IND": "(${:04X})", "INDX": "(${:02X},X)", "INDY": "(${:02X}),Y",
          "REL": "${:04X}", "IMP": "", "ACC": "A"}
prg = patched_prg()


def offset_of(bank, addr):
    return bank * 0x4000 + (addr % 0x4000)


def dis(bank, addr, count):
    for _ in range(count):
        off = offset_of(bank, addr)
        op = prg[off]
        _, mn, mode, size = table[op]
        size = int(size)
        raw = prg[off:off + size]
        v = int.from_bytes(raw[1:], "little")
        if mode == "REL":
            v = (addr + size + ((v + 128) % 256 - 128)) & 0xFFFF
        fmt = FORMAT.get(mode, "?{:X}")
        operand = fmt.format(v) if "{" in fmt else fmt
        print(f"{bank:02X}:{addr:04X}  {raw.hex(' '):9s}  {mn} {operand}")
        addr += size


if sys.argv[1] == "find":
    for pattern in sys.argv[2:]:
        hits = [m.start() for m in re.finditer(re.escape(bytes.fromhex(pattern)), prg)]
        print(pattern, [f"{h // 0x4000:02X}:{(h % 0x4000) + (0xC000 if h // 0x4000 == 15 else 0x8000):04X}" for h in hits][:80])
elif sys.argv[1] == "words":
    bank, addr, n = int(sys.argv[2], 16), int(sys.argv[3], 16), int(sys.argv[4])
    words = [int.from_bytes(prg[offset_of(bank, addr) + 2 * i:offset_of(bank, addr) + 2 * i + 2], "little") for i in range(n)]
    print(" ".join(f"{w:04X}" for w in words))
else:
    dis(int(sys.argv[1], 16), int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 40)
