"""Trace remaining P5 arrivals toward physical interaction areas on each layout."""
import argparse
import csv
import math
import struct
import subprocess
import sys
from ast import literal_eval
from collections import Counter, defaultdict
from contextlib import closing
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import con_accessibility
import con_routes
import con_scene


def audit(donor, reader, lanes, pending):
    disc = donor.index["profile"]
    net = con_routes.Network(donor)
    starts = {(r["source"], r["target"], r["exit_number"], r["seed"]): literal_eval(r["near"])
              for r in lanes if r["disc"] == disc and r["side"] == "entry" and r["near"]}
    batches = defaultdict(list)
    for r in pending:
        if r["disc"] == disc and not r["segments"]:
            batches[r["seed"], r["target"]].append((r["source"], r["exit_number"]))
    for seed in range(4):
        edges = con_accessibility.layout(net, seed)
        for (layout, dst), cases in batches.items():
            if (0 if layout == "fixed" else int(layout)) != seed:
                continue
            area = net.areas[dst]
            plan = area.resolve(seed=seed)
            world = plan.collision(donor.world(area.world))
            triggers = {tuple(p): v for k, p, _, v in area.placed(plan.transforms) if k == "Trigger"}
            probes = {}
            for src, n in cases:
                start = starts[src, dst, n, layout]
                reverse = [e for e, _ in edges.values() if e.source == dst and e.target == src]
                for number, edge in enumerate(reverse, 1):
                    if edge.position is None:
                        continue
                    # Match con_events.scene_start's corner convention. For
                    # pushes the distance is a tolerance, not a gate test.
                    x,y,z=edge.position
                    if edge.method == "zone":
                        props = triggers[tuple(edge.position)]
                        w,h=int(props["w"]),int(props["h"])
                        x,y=x+w/2,y-h/2
                        radius = min(w,h)//2-1
                    else:
                        radius = 48
                    probes[src, n, number, edge.method] = (*start, *map(round, (x,y,z)), radius)
            unique = dict.fromkeys(probes.values())
            data = struct.pack("<I", len(world)) + world + struct.pack("<I", len(unique))
            data += b"".join(struct.pack("<7i", *p) for p in unique)
            raw = subprocess.run([reader, "--approach"], input=data, capture_output=True, check=True)
            lines = raw.stdout.strip().splitlines()
            results = dict(zip(unique, lines, strict=True))
            for src, n in cases:
                options = []
                for (s, i, number, method), query in probes.items():
                    if (s, i) != (src, n):
                        continue
                    steps, x, y, z = map(int, results[query].split())
                    if steps:
                        dx = math.hypot(x-query[3], y-query[4])
                        dz = z-query[5]
                        if dx > query[6] or abs(dz) > 48:
                            raise ValueError("Unexpected endpoint")
                        options.append((steps, number, method, query[6], x, y, z, round(dx, 1), dz))
                yield (disc, layout, src, dst, n, *(min(options) if options else [""]*9),
                       "near trigger" if options else "review")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reader", type=Path)
    parser.add_argument("roots", type=Path, nargs="+")
    parser.add_argument("--lanes", type=Path, required=True)
    parser.add_argument("--pending", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    with args.lanes.open() as f, args.pending.open() as g:
        lanes, pending = list(csv.DictReader(f)), list(csv.DictReader(g))
    results = []
    for root in args.roots:
        with closing(con_scene.Donor(root)) as donor:
            rows = list(audit(donor, args.reader.resolve(), lanes, pending))
            print(root, Counter(row[-1] for row in rows), flush=True)
            results.extend(rows)
    with args.out.open("w", newline="") as f:
        out = csv.writer(f, lineterminator="\n")
        out.writerow("disc seed source target exit_number steps reverse_number method radius x y z horizontal vertical result".split())
        out.writerows(results)
