"""Recheck only arrivals without a clear direct reverse in the P5 floor report."""
import argparse
from ast import literal_eval
from collections import Counter, defaultdict
from contextlib import closing
import csv
from pathlib import Path
import struct
import subprocess

import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import con_routes
import con_scene


def check(source, reader, lanes, traces):
    profile = source.index["profile"]
    points = {}
    for row in lanes:
        if row["disc"] == profile:
            key = tuple(row[k] for k in ("seed", "source", "target", "exit_number", "side"))
            points[key] = literal_eval(row["near"]) if row["near"] else None
    arrivals = defaultdict(list)
    for row in traces:
        if row["disc"] == profile:
            key = tuple(row[k] for k in ("seed", "source", "target", "exit_number"))
            arrivals[key].append(row)
    if not arrivals:
        raise ValueError(f"No reverse traces for {profile}")
    groups = defaultdict(list)
    for key, rows in arrivals.items():
        if not any(r["result"] == "clear" for r in rows):
            groups[key[0], key[2]].append((key, rows))
    net = con_routes.Network(source)
    for (seed, dst), group in groups.items():
        area = net.areas[dst]
        world = area.resolve(seed=0 if seed == "fixed" else int(seed)).collision(source.world(area.world))
        cases = {}
        for key, rows in group:
            start = points[key + ("entry",)]
            for row in rows:
                number = row["reverse_number"]
                end = points[seed, dst, key[1], number, "exit"]
                if start and end:
                    cases[key, number] = (start, end)
        pairs = dict.fromkeys(cases.values())
        if pairs:
            data = struct.pack("<I", len(world)) + world + struct.pack("<I", len(pairs))
            data += b"".join(struct.pack("<6i", *a, *b) for a, b in pairs)
            result = subprocess.run([reader, "--detours"], input=data, capture_output=True, check=True)
            lengths = dict(zip(pairs, map(int, result.stdout.split()), strict=True))
        for key, rows in group:
            tested = [(lengths[pair], n) for (k, n), pair in cases.items() if k == key]
            found = [(length, n) for length, n in tested if length]
            if found:
                length, number = min(found)
                yield (profile, *key, number, length, "floor detour")
            else:
                status = "search limit or obstruction" if tested else "no supported lane"
                yield (profile, *key, "", "", status)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reader", type=Path)
    parser.add_argument("roots", nargs="+", type=Path)
    parser.add_argument("--lanes", type=Path, required=True)
    parser.add_argument("--traces", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    with args.lanes.open() as f, args.traces.open() as g:
        lanes, traces = list(csv.DictReader(f)), list(csv.DictReader(g))
    results = []
    for root in args.roots:
        with closing(con_scene.Donor(root)) as donor:
            rows = list(check(donor, args.reader.resolve(), lanes, traces))
            print(root, Counter(r[-1] for r in rows), flush=True)
            results.extend(rows)
    with args.out.open("w", newline="") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow("disc seed source target exit_number reverse_number segments result".split())
        out.writerows(results)
