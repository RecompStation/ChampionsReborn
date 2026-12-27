"""Reconcile the P2 native loader report with placed CON routes for P5."""
import argparse
from collections import Counter, defaultdict
from contextlib import closing
import csv
from dataclasses import asdict
import json
from pathlib import Path

import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
from con_quests_test import branches
import con_rooms
import con_routes
import con_scene
from con_slots import LOCATIONS

REGIONS = {"con-us": "US", "con-eu": "EU"}
HANDOFFS = {"ruinint2": "ruinint3", "gnomehub": "beachhub",
            "beachcut": "elfcut", "garden": "hatecut"}


def layout(net, seed):
    # Reuse the live resolver. Recompute all trigger and arrival positions
    # together before pairing reverse stairs across generated floors.
    if seed:
        net.edges = []
        for loc, area in net.areas.items():
            plan = area.resolve(seed=seed)
            assert not plan.missing, (loc, seed, plan.missing)
            placed = area.placed(plan.transforms)
            net.starts[loc] = list(con_rooms.entries(placed))
            room = con_routes.Room(net.source, area.world, con_routes.Progress())
            net.edges.extend(net.routes(loc, room.travel_manifest(area.rows), placed))
    counts = Counter()
    result = {}
    for e in net.edges:
        key = (e.source, e.target, e.method, e.action, e.gate, e.entrance)
        counts[key] += 1
        result[key + (counts[key],)] = e, net.arrival(e)
    return result


def point(p):
    return " ".join(f"{v:.2f}" for v in p) if p else "-"


def positions(values):
    return values[0] if len(set(values)) == 1 else " | ".join(values)


def gate_state(source, edge):
    if not edge.gate:
        return "no exit predicate"
    samples = {}
    outcomes = branches(source, edge, samples)
    if outcomes == {1}:
        return "open in Boolean probes"
    assert outcomes == {0, 1}
    return " / ".join(" + ".join(k if v else "!"+k for k,v in case)
                      for case, opened in samples.items() if opened)


def evidence(e, number, host, donor, probe):
    pair = e.source, e.target
    result = []
    if host == donor:
        if probe:
            result.append("loader")
        if (e.source == "actintro" and e.target in HANDOFFS.values()) or (
                e.target == "actintro" and e.source in HANDOFFS):
            result.append("handoff replay")
        if pair in (("des2","desert"), ("gothic1","gothic2")) and number == (2 if e.source=="gothic1" else 1):
            result.append("quest round trip")
    if pair == ("anthill2","gnomehub") and host == donor == "US":
        result.append("queen defeat replay")
    if pair == ("kelethin","faydark1"):
        result.append("normal lift")
    if pair == ("faydark1","kelethin") and host == donor == "US":
        result.append("normal return")
    if pair == ("ruinint1","ruinint2"):
        result.append("scout revisit replay")
    if pair == ("faydark1","goblin1_f0") and host == donor == "US":
        result.append("approach only")
    return ", ".join(result) or "pending"


def checks(row, host):
    proof = row[host+"_host"]
    walk = interaction = activation = back = "pending"
    if row["reverse"] == "presentation":
        walk = interaction = back = "n/a"
    elif row["method"] == "script":
        walk = interaction = "script"
    if "normal lift" in proof or "normal return" in proof:
        walk = interaction = activation = "normal"
        if host == row["disc"] == "US":
            back = "normal"
    elif "approach only" in proof:
        walk = "entrance fight"
    elif "handoff replay" in proof:
        activation = "script replay"
    elif "quest round trip" in proof or "scout revisit" in proof:
        interaction = activation = back = "fixture"
    elif "queen defeat replay" in proof:
        interaction = activation = "fixture"
    return dict(host=host,evidence=proof,walk=walk,interaction=interaction,activation=activation,
                return_check=back,loader_log=row["loader_log"] if row["disc"]==host else "")


def audit(source, report):
    net = con_routes.Network(source)
    region = REGIONS[source.index["profile"]]
    assert report["game"] == ("rta" if region == "US" else "rta-eu-101")
    assert len(net.areas) == 71 and set(LOCATIONS) <= net.areas.keys()
    pairs = json.loads(json.dumps(net.report()))
    assert len(pairs) == len(report["pairs"]) == 98
    probes = {e.pair:e for kind in ("all","scripted") for e in con_routes.choose(net,[kind])}
    assert len(probes) == 88
    logs = {}
    for pair, old in zip(pairs, report["pairs"]):
        key = pair["source"], pair["destination"]
        assert pair["links"] == old["links"], ("stale P2 placements", region, key)
        if key not in probes:
            assert old["status"] == "presentation"
            continue
        edge = probes[key]
        p = old["probe"]
        assert (edge.source,edge.target,edge.method,edge.gate) == tuple(p[k] for k in ("source","target","method","gate"))
        assert json.loads(json.dumps(asdict(net.arrival(edge)))) == p["marker"]
        assert old["status"] == "loader passed" and old["log"]
        logs[edge] = old["log"]
    variants = [layout(net,i) for i in range(4)]
    base = variants[0]
    assert len(base) == 186
    assert all(v.keys() == base.keys() for v in variants)
    assert len(logs) == 88 and set(logs) <= {e for e,_ in base.values()}
    links = {(e.source,e.target) for e,_ in base.values()}
    counts = Counter()
    rows = []
    for key,(e,entry) in base.items():
        pair = e.source,e.target
        counts[pair] += 1
        number = counts[pair]
        arrivals = [v[key][1] for v in variants]
        assert all(m or e.target in ("actintro","kelsel2") for m in arrivals), key
        reverse = (e.target,e.source) in links
        marker = (entry.name or entry.origin or ("default" if entry.default else "unnamed")) if entry else "presentation"
        if pair == ("hate4","hate2"):
            marker += " (provisional)"
        rows.append(dict(disc=region,source=e.source,exit_number=number,target=e.target,
                         method=e.method,action=e.action,entrance=e.entrance,arrival=marker,
                         exit_xyz=positions([point(v[key][0].position) for v in variants]),
                         entry_xyz=positions([point(m.position if m else None) for m in arrivals]),
                         gate=e.gate,state=gate_state(source,e),
                         reverse="direct" if reverse else "no direct reference",
                         US_host=evidence(e,number,"US",region,e in logs),
                         EU_host=evidence(e,number,"EU",region,e in logs),
                         loader_log=logs.get(e,"")))
    return rows, {k:bool(v.groups) for k,v in net.plans.items()}


def reachable(links, start):
    seen = {start}
    pending = [start]
    while pending:
        for target in links[pending.pop()]:
            if target not in seen and target != "actintro":
                seen.add(target)
                pending.append(target)
    return seen


def classify(rows, areas):
    outgoing = defaultdict(set)
    incoming = Counter()
    exits = Counter()
    for row in rows:
        outgoing[row["source"]].add(row["target"])
        incoming[row["target"]] += 1
        exits[row["source"]] += 1
    acts = {}
    for i, start in enumerate(["kelethin", *HANDOFFS.values()], 1):
        for name in reachable(outgoing, start):
            assert name not in acts, name
            acts[name] = str(i)
    assert set(acts) == set(LOCATIONS)-{"actintro"}
    acts["actintro"] = "handoff"
    for name in ("kelsel","kelsel2"):
        acts[name] = "selection"
    for row in rows:
        src, dst = row["source"], row["target"]
        row["act"] = acts[src]
        if row["reverse"] != "direct":
            row["reverse"] = ("indirect" if src in reachable(outgoing,dst)
                              else "one-way in graph")
        if "actintro" in (src,dst) or src == "kelsel":
            row["reverse"] = "presentation"
    return sorted((acts.get(k,"review"), k, LOCATIONS.get(k,"-"),
                   "generated" if areas[k] else "fixed", incoming[k], exits[k],
                   ", ".join(sorted(outgoing[k])) or "-") for k in areas)


def write(folder, rows, areas):
    folder.mkdir(parents=True,exist_ok=True)
    with (folder/"campaign-exits.csv").open("w",newline="",encoding="utf8") as f:
        fields = [k for k in rows[0] if k not in ("act","US_host","EU_host","loader_log")]
        outcomes = [k for k in checks(rows[0],"US") if k!="host"]
        writer = csv.DictWriter(f,fieldnames=["act","host",*fields,*outcomes],lineterminator="\n")
        writer.writeheader()
        for row in rows:
            for host in REGIONS.values():
                writer.writerow(dict(act=row["act"], **{k:row[k] for k in fields}, **checks(row,host)))
    lines = [
        "# P5 campaign accessibility map", "",
        "Use the [exit checklist](campaign-exits.csv) to pick an exact placement. Filter by CON disc, act, source, target and exit number. Host identifies the US or EU Return to Arms executable. Each exit has one row per host. The exit number counts placements for a specific source and target. The normal launcher remains the gameplay check. No save or travel settings are changed by this audit.", "",
        "## Coverage per CON disc", "",
        "| Act | Areas | Generated | Placed exits | With predicate | Matching host loader probes | No direct reverse |",
        "| --- | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for act in sorted({a[0] for a in areas}):
        group = [a for a in areas if a[0]==act]
        subset = [r for r in rows if r["act"]==act and r["disc"]=="US"]
        counts = [len(group),sum(a[3]=="generated" for a in group),len(subset),
                  sum(bool(r["gate"]) for r in subset),sum(bool(r["loader_log"]) for r in subset),
                  sum(r["reverse"]!="direct" for r in subset)]
        lines.append("| "+act+" | "+" | ".join(map(str,counts))+" |")
    sample = [r for r in rows if r["disc"]=="US"]
    returns = Counter(r["reverse"] for r in sample)
    one_way = Counter((r["act"],r["source"],r["target"]) for r in sample if r["reverse"]=="one-way in graph")
    lines += ["", "## One-way candidates", "",
        f'Of the {len(sample)} exits per disc, {returns["direct"]} have a direct reverse reference, {returns["indirect"]} have an indirect path, {returns["presentation"]} involve presentation and {returns["one-way in graph"]} have no path back within the act. Verify the following onward routes before treating a missing return as a defect.', "",
        "| Act | From | To | Placements |",
        "| --- | --- | --- | ---: |"]
    for (act,src,dst),count in sorted(one_way.items()):
        lines.append(f"| {act} | {src} | {dst} | {count} |")
    lines += ["", "## How to read the evidence", "",
        "- Each region has 98 directed world pairs. The [P2 report](campaign-routes.md) covers 88 with a selected loader probe on each matching host. Ten involve presentation. Alternate exits have independent rows even when they share a destination. A loader probe uses a nearby trigger and scratch return. It cannot establish an ordinary walk, quest unlock or trip back.",
        "- Coordinates are XYZ in placed world space. A single value applies to all four seeds. Otherwise the values run from seed 0 to 3, separated by vertical bars. Only the default layout receives P2 loader evidence. Seed checks resolve placements and arrivals without simulating the player. An absent coordinate indicates a scripted exit or presentation.",
        "- State lists successful Boolean probes of the original exit predicate. ! means clear, + means AND and / means OR. These are modeled inputs. Actions can have additional prerequisites even when there is no exit predicate. See [P4 replay conditions](campaign-quests.md).",
        "- Direct and indirect describe the placed graph within an act, ignoring locks. One-way means no return found in that graph. Check intended onward travel in game. Presentation covers the four act handoffs through actintro and the two selection links. The latter need separate review alongside Reborn character creation.",
        "- Walk, interaction, activation and return are independent checks for each host. Pending means there is no placement-specific proof here. Replays, modeled predicates and normal play are distinguished. The [normal runs](campaign-bridge.md#p8-normal-menu-playthrough-evidence-and-resume-point) reached Lesser Faydark on all four combinations. The US/US cave approach stopped before the gate opened.", "",
        "## Next in-game checks", "",
        "1. Start with gated and one-way routes. Check the locked and unlocked states, the approach from the arrival marker and the onward path after transfer. Retest the provisional hate4 to hate2 arrival and the generated floor returns.",
        "2. Exercise alternate exits, dynamic obstructions and seed-dependent approaches. Keep missing actors and the shop memory reads in the [shared defect list](campaign-bridge.md#p8-normal-menu-playthrough-evidence-and-resume-point). Preserve balance and exact identities.",
        "3. Classify the four review sheets. Each has a player marker but no incoming or outgoing authored route in this graph. Check script and presentation use before adding any connections.", "",
        "## Area inventory", "",
        "Counts include repeated placements. Slot is the native binding. A dash means there is no independent slot or no outgoing link.", "",
        "| Act | Area | Slot | Layout | In | Out | Destinations |",
        "| --- | --- | --- | --- | ---: | ---: | --- |"]
    lines.extend("| "+" | ".join(map(str,a))+" |" for a in areas)
    lines += ["", "## Reproduce", "",
        "Generate the input with the [P2 regional batches](campaign-bridge.md#p2-connected-travel-and-movement-evidence) and the two indexed CON directories. Run from the repository root.", "",
        "~~~text",
        "python engine/tests/con_routes_test.py US_ROOT EU_ROOT --logs P2_LOGS... --report engine/build/routes.json",
        "python engine/tests/con_accessibility.py US_ROOT EU_ROOT engine/build/routes.json --output engine/docs",
        "~~~"]
    (folder/"campaign-accessibility.md").write_text("\n".join(lines)+"\n",encoding="utf8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("us",type=Path)
    parser.add_argument("eu",type=Path)
    parser.add_argument("report",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args = parser.parse_args()
    reports = json.loads(args.report.read_bytes())
    all_rows = []
    inventories = []
    for path,region,report in zip((args.us,args.eu),REGIONS,reports,strict=True):
        with closing(con_scene.Donor(path)) as source:
            assert source.index["profile"] == region == report["donor"]
            rows,areas = audit(source,report)
            inventories.append(classify(rows,areas))
            all_rows.extend(sorted(rows,key=lambda r:(r["act"],r["source"],r["target"],r["exit_number"])))
            print(region,len(areas),"areas,",len(rows),"placed exits, four seeds")
    assert inventories[0] == inventories[1]
    shared = ("source","target","exit_number","method","gate","state","reverse","act")
    for us,eu in zip(all_rows[:186],all_rows[186:],strict=True):
        assert all(us[k] == eu[k] for k in shared), (us,eu)
    write(args.output,all_rows,inventories[0])
