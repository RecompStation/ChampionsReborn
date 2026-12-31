"""Compare cross-seat stall offsets in local RTA hub test logs. No network activity."""
import argparse
from pathlib import Path
import re


def offsets(folder, players):
    gaps, waits, seats = set(), set(), set()
    launch = re.compile(rf"disc campaign launch hub difficulty 1 players {players}\b")
    for path in folder.glob("client-*.log"):
        log = path.read_text(errors="replace")
        match = launch.search(log)
        if not match:
            continue
        body = log[match.end():].partition("resumed area")[2].partition("requesting area")[0]
        events = re.findall(r"P(\d+) input (\d+) local gap (\d+) ms exchange (\d+) ms", body)
        for event in events:
            seat, tick, gap, wait = map(int, event)
            seats.add(seat)
            if tick < 220:
                continue
            if gap >= 80:
                gaps.add((seat, tick))
            if wait >= 80:
                waits.add((seat, tick))
    if seats != set(range(1, players+1)):
        return None
    matches = [sum(any((peer, t+d) in waits for peer in seats if peer != seat)
                   for seat, t in gaps) for d in range(1, 6)]
    return [len(gaps), len(waits), *matches]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--players", type=int, choices=[2, 3, 4], default=3)
    args = parser.parse_args()
    rows = [row for folder in args.root.glob("lobby-*")
            if (row := offsets(folder, args.players)) is not None]
    if not rows:
        parser.error("no matching lobby with log events from every seat")
    print("gaps waits +1 +2 +3 +4 +5")
    for row in sorted(rows):
        print(*row)
    print("total", *map(sum, zip(*rows)))
