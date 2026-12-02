"""Write event-format input files for the routine tracer (Phase 2). Not shipped.

Each file plays the opening route to the foyer (frame 6590, tests/fixtures/
the opening route), then one scenario. Prints the frame range worth tracing.

    python tools/trace_inputs.py <scenario> <out-file>
Scenarios: party, party-long, party-direct (probe), items, look, team, party-menu, items-menu, look-menu
"""
import sys

PARTY, ITEM, TEAM, LOOK = 1, 2, 3, 4


def opening(f):
    if 360 <= f < 373: return 16
    if 540 <= f < 550: return 1
    if 575 <= f <= 6500 and f % 36 < 7: return 128
    if 6500 < f < 6507: return 64
    if 6600 <= f < 6640: return 8
    if 6680 <= f < 6710: return 2
    if 6740 <= f < 6746: return 128
    if 6800 <= f < 6806: return 4
    return 0


records = [(opening(f), []) for f in range(1, 6591)]


def step(n, mask=0):
    for _ in range(n):
        records.append((mask, []))


def event(code):
    records.append((0, [code]))  # the event applies before this frame


def tap(mask):
    step(3, mask)
    step(32)


scenario, path = sys.argv[1], sys.argv[2]
if scenario == "party":
    start = len(records) + 1
    event(PARTY); step(70)
elif scenario == "party-direct":
    # Probe event 16+row: enter the Party command's final step from the field.
    start = len(records) + 1
    event(16 + 1); step(260)
elif scenario == "party-direct-aligned":
    # Same probe, 21 field frames later, so the switch lands on frame 6612
    # like the menu route's (party-long).
    start = len(records) + 1
    step(21); event(16 + 1); step(239)
elif scenario in ("items-direct", "look-direct"):
    # Probe events 24 (Item) and 25 (Look): enter the command's first step.
    start = len(records) + 1
    event(24 if scenario == "items-direct" else 25); step(130)
    tap(64); tap(128); step(60)  # Back closes Items; Confirm dismisses Look
elif scenario == "party-long":
    start = len(records) + 1
    event(PARTY); step(260)
elif scenario == "items":
    start = len(records) + 1
    event(ITEM); step(90)
elif scenario == "look":
    start = len(records) + 1
    event(LOOK); step(130)
elif scenario == "team":
    for _ in range(5):
        event(PARTY); step(65)
    tap(1); tap(1); step(40)
    start = len(records) + 1
    event(TEAM); step(100)
elif scenario == "party-menu":
    # Confirm opens the command list, Party is row 0, Confirm again opens
    # the Party list, Down selects the next character, Confirm switches.
    start = len(records) + 1
    tap(128); tap(128); tap(4); tap(128); step(60)
elif scenario in ("items-menu", "look-menu"):
    # The original route: Confirm opens the command list, Down to the row, Confirm.
    start = len(records) + 1
    tap(128)
    for _ in range(1 if scenario == "items-menu" else 4):
        tap(4)
    tap(128); step(90)
else:
    sys.exit("unknown scenario")
data = bytearray()
for mask, events in records:
    data += bytes([mask, len(events), *events])
open(path, "wb").write(data)
print(f"{scenario}: {len(records)} frames, trace from {start} to {len(records)}")
