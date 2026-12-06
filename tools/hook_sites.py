"""Write core/game.toml's [[mod_function_hook]] sites from symbols/hook-sites.txt.

    python tools/hook_sites.py           check both versions, rewrite game.toml

Each line of symbols/hook-sites.txt is `BANK ADDR [internal]` (hex; bank 0F
is the fixed bank at $C000). Every site gets a content key so the generator knows
which bank's instruction it is (on MMC1 even $C000-$FFFF can be switched):
the key is the length and
CRC32 of the 16 bytes at the site, a hash like the manifest's PRG hashes,
which cannot be turned back into the bytes. The key must be the same in every
supported version (they differ only in bank-switch code). Developer tool.
"""
import re
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cartridge  # noqa: E402
from cartridge import ROOT  # noqa: E402

KEY = 16
BEGIN, END = "# ---- hook sites (tools/hook_sites.py) ----", "# ---- end of hook sites ----"


def sites():
    for line in (ROOT / "symbols/hook-sites.txt").read_text().splitlines():
        line = line.split("#")[0].split()
        if line:
            yield int(line[0], 16), int(line[1], 16), "internal" in line[2:]


def key(prg, bank, addr):
    off = bank * 0x4000 + (addr & 0x3FFF)
    return zlib.crc32(prg[off:off + KEY]) & 0xFFFFFFFF




def patched(rom):
    import hashlib
    version, kind, prg = cartridge.identify(rom)
    image = bytearray(bytes.fromhex(version["runtimeHeader"]) + prg)
    if kind == 1:
        cartridge.apply_ips(image, cartridge._pick("SH_IPS", ".ips").read_bytes())
    assert hashlib.sha256(bytes(image[16:])).hexdigest() == version["patchedPrgSha256"]
    return bytes(image[16:])


# Every supported version this machine has: the project folder's ROM (or
# SH_ROM) and roms/*.nes.
roms = {cartridge.rom_bytes()} | {p.read_bytes() for p in (ROOT / "roms").glob("*.nes")}
prgs = [patched(r) for r in roms]
if len({cartridge.identify(r)[0]["name"] for r in roms}) < 2:
    print("warning: only one version found; the keys are not checked against the other")
out = [BEGIN]
for bank, addr, internal in sites():
    keys = {key(p, bank, addr) for p in prgs}
    if len(keys) != 1:
        sys.exit(f"{bank:02X}:{addr:04X}: the versions differ there")
    out += ["[[mod_function_hook]]", f"addr = 0x{addr:04X}"]
    out += [f"length = {KEY}", f"crc32 = 0x{keys.pop():08X}"]
    if internal:
        out.append("include_internal = true")
out.append(END)
toml = ROOT / "core/game.toml"
text = toml.read_text()
block = "\n".join(out) + "\n"
if BEGIN in text:
    text = re.sub(re.escape(BEGIN) + ".*?" + re.escape(END) + "\n", lambda m: block, text, flags=re.S)
else:
    text = text.rstrip("\n") + "\n\n" + block
toml.write_text(text)
print(f"{sum(1 for _ in sites())} sites written to core/game.toml")
