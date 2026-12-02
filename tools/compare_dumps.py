"""Compare two tracer dumps (CPU RAM, cartridge RAM, picture). Developer tool.

    python tools/compare_dumps.py <a.dump> <b.dump> [--ignore ADDR-ADDR ...]
"""
import sys

a, b = open(sys.argv[1], "rb").read(), open(sys.argv[2], "rb").read()
ignore = set()
for spec in sys.argv[3:]:
    if spec == "--ignore":
        continue
    lo, hi = (int(x, 16) for x in spec.split("-"))
    ignore.update(range(lo, hi + 1))


def regions(data):
    return data[:2048], data[2048:2048 + 8192], data[2048 + 8192:]


ra, ca, pa = regions(a)
rb, cb, pb = regions(b)
ram = [(i, ra[i], rb[i]) for i in range(2048) if ra[i] != rb[i] and i not in ignore]
cart = [(0x6000 + i, ca[i], cb[i]) for i in range(8192) if ca[i] != cb[i] and 0x6000 + i not in ignore]
pixels = sum(1 for i in range(0, len(pa), 4) if pa[i:i + 4] != pb[i:i + 4])
print(f"CPU RAM differences: {len(ram)}")
for addr, x, y in ram[:60]:
    print(f"  ${addr:04X}: {x:02X} vs {y:02X}")
print(f"Cartridge RAM differences: {len(cart)}")
for addr, x, y in cart[:60]:
    print(f"  ${addr:04X}: {x:02X} vs {y:02X}")
print(f"Picture: {pixels} of {256 * 240} pixels differ")
