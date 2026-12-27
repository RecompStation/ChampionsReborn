"""P5 disposable placement checks. Use only the normal native game executable."""
import argparse
from collections import Counter
from contextlib import closing
import csv
from pathlib import Path
import math
import re
import sys
import tempfile
from unittest.mock import patch

ENGINE = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ENGINE/"scripts"), str(ENGINE/"tests")]
import con_rooms
import con_routes
import con_scene
import con_travel
import native_scene
import rta_profile


def select(net, rows):
    counts = Counter()
    lookup = {}
    for edge in net.edges:
        pair = edge.source,edge.target
        counts[pair] += 1
        lookup[pair+(counts[pair],)] = edge
    edges = []
    for row in rows:
        e = lookup[row["source"],row["target"],int(row["exit_number"])]
        if (e.method,e.action,e.gate)!=(row["method"],row["action"],row["gate"]):
            raise ValueError(f"Placement changed for {e.source} to {e.target}")
        edges.append(e)
    return edges


def closed_gate(iso,root,folder,row):
    # The manual route keeps its real predicate and trigger. Start the hero
    # one short stick movement west of the authored interaction.
    original = con_travel.inspection_point
    start = None
    def approach(world,markers):
        nonlocal start
        if len(markers)==1 and math.dist(markers[0].position,point)<0.02:
            start = con_routes.landing(world,con_rooms.Entry(
                (point[0]-135,point[1],point[2]),0,"","",True,None),48)
            return start
        return original(world,markers)
    point = tuple(map(float,row["exit_xyz"].split("|")[0].split()))
    route = ["locked",row["source"],row["target"],row["gate_number"]]
    with patch.object(con_travel,"inspection_point",approach):
        expected = con_routes.prepare(iso,root,folder,route,False)
    if not start or math.dist(start,point)>170:
        raise ValueError(f"No supported west approach to {point} from {start}")
    print("Walk from",start,"to",point,flush=True)
    return expected


def return_marker(net,edge):
    """Use only an explicit reverse arrival, never a default or another gate."""
    markers={m.position:m for e in net.edges
             if (e.source,e.target)==(edge.target,edge.source)
             and (m:=net.arrival(e)) and m.origin==edge.target}
    if len(markers)!=1:
        raise ValueError(f"Expected one explicit arrival from {edge.target} in {edge.source}")
    marker=next(iter(markers.values()))
    siblings=[e for e in net.edges if e.method=="push" and
              (e.source,e.target,e.action,e.gate)==(edge.source,edge.target,edge.action,edge.gate)]
    closest=min(siblings,key=lambda e:math.dist(e.position,marker.position))
    if closest.position!=edge.position:
        raise ValueError(f"Approach from {marker.position} reaches sibling {closest.position} first")
    return marker


def arrival_start(world,marker):
    # The disposable world offset is integral. Do not search for a different
    # floor if the authored pad is covered or depends on a moving platform.
    x,y,z=map(round,marker.position)
    patches,sample=con_travel.surfaces(world)
    top=sample(patches,x,y,32000)
    if top is None or abs(top-z)>24:
        raise ValueError(f"Arrival at {(x,y,z)} has top surface {top}")
    return x,y,z


def scatter_heights(world,position):
    """Check the upper surface as well as the floor below a narrow prompt."""
    x,y,_=map(round,position)
    patches,sample=con_travel.surfaces(world)
    local=[p for p in patches if p[0]-32<=x<=p[2]+32 and p[1]-32<=y<=p[3]+32]
    return [sample(local,x+i,y+j,32000) for i in range(-32,33,8) for j in range(-32,33,8)]


def stationary_start(world,marker):
    # A height-limited footprint can sit below a roof. Prefer the shared
    # scatter-safe landing when it remains within the same interaction.
    pos=nearby(world,[marker])
    heights=scatter_heights(world,pos)
    if all(h is not None and abs(h-pos[2])<=17 for h in heights):
        return pos
    try:
        safe=con_routes.landing(world,marker,80)
    except ValueError:
        safe=None
    if safe and math.dist(safe,marker.position)<=80:
        print("Scatter-safe start",safe,"instead of",pos,flush=True)
        return safe
    top=max((h for h in heights if h is not None),default=None)
    print("Narrow start",pos,"upper surface",top,"check actual spawn or walk from arrival",flush=True)
    return pos


def nearby(world,markers,vertical_weight=1):
    # The general inspection camera asks for a flat 64x64 square. A narrow
    # ladder can fail that and silently spawn at the far end of the level.
    if len(markers)!=1 or markers[0].room is not None:
        return inspection(world,markers)
    x,y,z=map(round,markers[0].position)
    patches,sample=con_travel.surfaces(world)
    local=[p for p in patches if p[0]-140<=x<=p[2]+140 and p[1]-140<=y<=p[3]+140]
    candidates=[]
    for dx,dy in ((i,j) for i in range(-96,97,8) for j in range(-96,97,8)):
        a,b=x+dx,y+dy
        h=sample(local,a,b,32000)
        if h is None or abs(h-z)>128:continue
        if all((v:=sample(local,a+i,b+j,h)) is not None and abs(v-h)<=12
               for i in (-12,0,12) for j in (-12,0,12)):
            candidates.append((dx*dx+dy*dy+vertical_weight*(h-z)**2,(a,b,h)))
    if candidates:
        return min(candidates)[1]
    raise RuntimeError(f"No nearby footing at {x},{y},{z}")


inspection=con_travel.inspection_point


def check_auto(log, expected, game):
    # A zone can transfer in under one roster sample. Check the visit
    # sequence and require a live hero at each destination and hub return.
    visits = re.split(r"\[travel\] visiting (\w+) pages=",log)
    names = [name for name,_ in expected if name!="hub"]
    if visits[1::2] != names or len(names) != 2*(len(expected)//3):
        raise ValueError((visits[1::2],names))
    for i,segment in enumerate(visits[4::4]):
        dest,home = expected[3*i+1:3*i+3]
        samples = [tuple(map(float,p.split(","))) for p in
                   re.findall(r"\[campaign\] frame=\d+ player=(\S+)",segment)]
        if "[roster] players=1 attachments=" not in segment or not samples or min(p[2] for p in samples)<-32000:
            raise ValueError(f"Missing or fallen hero at {dest[0]}")
        if not any(math.dist(p,dest[1])<85 and abs(p[2]-dest[1][2])<24 for p in samples[:-1]):
            raise ValueError(f"No arrival at {dest[0]}")
        if math.dist(samples[-1],home[1])>=85 or abs(samples[-1][2]-home[1][2])>=24:
            raise ValueError(f"No scratch return after {dest[0]}")
        print(game,dest[0],"automatic arrival and scratch return passed")
    stop=native_scene.trip_tick(len(expected),len(expected)//3,0 if game=="rta" else 1000,True)
    if f"stopped after {stop} frames" not in log:
        raise ValueError("Incomplete automatic replay")


def run(iso,profile,root,rows,output,mode,walk,side,frames,in_place,distance,early_return=False,from_arrival=False):
    game = profile["game"]
    output.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        folder = Path(tmp).resolve()
        zones = {}
        arrival=None
        def choose(net,names):
            nonlocal arrival
            edges = select(net,rows)
            if from_arrival:
                arrival=return_marker(net,edges[0])
            if in_place and mode=="zones":
                for edge in edges:
                    fields=next(v for k,p,_,v in net.rows[edge.source] if k=="Trigger"
                                and tuple(p)==edge.position and v["t"]==edge.action)
                    zones[edge.position]=(int(fields["w"]),int(fields["h"]))
            return edges
        # Reuse the normal P2/P3 route packer and native input replay. Change
        # only which authored placements it selects, including alternate exits.
        if mode=="locked":
            expected = closed_gate(iso,root,folder,rows[0])
        else:
            delta = None
            def approach(world,markers):
                nonlocal delta
                if zones and len(markers)==1 and markers[0].position in zones:
                    # Match con_events.scene_start. The marker is the corner.
                    point=markers[0].position
                    w,h=zones[point]
                    patches,sample=con_travel.surfaces(world)
                    fractions=(.5,.25,.75,.375,.625,.125,.875)
                    for u in fractions:
                        for v in fractions:
                            x,y=round(point[0]+w*u),round(point[1]-h*v)
                            z=sample(patches,x,y,32000)
                            if z is not None and point[2]-128<=z<=point[2]+16:
                                return x,y,z
                    raise RuntimeError(f"No supported zone interior at {point}")
                if walk and len(markers)==1 and markers[0].room is None:
                    x,y,z = markers[0].position
                    dx,dy = {"west":(1,0),"east":(-1,0),"north":(0,1),"south":(0,-1)}[side]
                    if from_arrival:
                        start=arrival_start(world,arrival)
                    else:
                        start = nearby(world,[con_rooms.Entry((x-distance*dx,y-distance*dy,z),0,"","",True,None)],vertical_weight=0.1)
                    delta = tuple(a-b for a,b in zip((x,y,z),start))
                    forward=delta[0]*dx+delta[1]*dy
                    lateral=delta[1]*dx-delta[0]*dy
                    # A descending ladder can start a full floor above the
                    # trigger. Keep the stricter post-walk elevation check.
                    if not 70 <= forward <= 256 or abs(lateral)>40 or abs(delta[2])>128:
                        raise RuntimeError(f"No supported approach on side {side} to {markers[0].position} from {start}")
                    lx=255 if dx+dy>0 else 0
                    ly=255 if dx-dy>0 else 0
                    (folder/"walk-exit.txt").write_text(f"{lx} {ly} {frames}")
                    return start
                if mode=="approaches" and len(markers)==1 and markers[0].room is None:
                    return stationary_start(world,markers[0])
                return nearby(world,markers)
            with patch.object(con_routes,"choose",choose), patch.object(
                    con_travel,"inspection_point",approach if mode=="approaches" or in_place else inspection):
                expected = con_routes.prepare(iso,root,folder,["populated",mode],not in_place)
            if walk and delta is None:
                raise RuntimeError("No approach was staged")
        try:
            if early_return:
                (folder/"early-return.txt").touch()
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="links")
            log = (folder/"run.log").read_text(errors="replace")
            if walk:
                positions = {int(t):tuple(map(float,p.split(","))) for t,p in
                             re.findall(r"\[campaign\] frame=(\d+) player=(\S+)",log)}
                tick = 4000 if game=="rta" else 5000
                before,after = positions[tick],positions[tick+(50 if frames<=44 else 100)]
                print("Walk",before,after,"toward",delta)
                if math.dist(before,(0,0,0))>=85 or abs(before[2])>=48:
                    raise ValueError("Unexpected source spawn")
                # The normal route verifier samples the source after the stick
                # movement. Check the spawn above and the approach below.
                expected[0]=(expected[0][0],(delta[0],delta[1],after[2]))
                if abs(after[2]-delta[2])>88:
                    raise ValueError('Approach ended on a different elevation')
                if math.dist(before,delta)-math.dist(after,delta)<20:
                    raise ValueError("Insufficient progress toward exit")
            if mode=="zones":
                check_auto(log,expected,game)
            else:
                con_routes.verify(folder,game,expected,native_scene)
            if "unmapped" in log:
                raise ValueError("Unmapped guest access")
        finally:
            if (folder/"run.log").exists():
                (folder/"run.log").replace(output/"native.log")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host",choices=["US","EU"])
    parser.add_argument("disc",choices=["US","EU"])
    parser.add_argument("group",choices=["oneway","alternate","uncovered","gates","all","locked","floor","returns"])
    parser.add_argument("method",choices=["push","zone","portal","script"])
    parser.add_argument("--start",type=int,default=0)
    parser.add_argument("--count",type=int,default=20)
    parser.add_argument("--early-return",action="store_true",
                        help="Make one scratch return press 200 frames after the outward interaction")
    parser.add_argument("--in-place",action="store_true",help="Keep the authored automatic zone or portal position and bounds")
    parser.add_argument("--walk",action="store_true",help="Approach one populated push trigger on foot")
    parser.add_argument("--from-arrival",action="store_true",help="Walk from the matching authored arrival")
    parser.add_argument("--distance",type=int,default=104,help="Requested approach distance in world units (70-256)")
    parser.add_argument("--side",choices=("west","east","north","south"),default="west")
    parser.add_argument("--frames",type=int,default=24,help="Stick hold time (1-94 frames)")
    parser.add_argument("--lanes",type=Path,help="Native lane CSV for the floor review group")
    parser.add_argument("--donor",type=Path)
    parser.add_argument("--output",type=Path,required=True)
    args = parser.parse_args()
    if args.from_arrival and (not args.walk or args.distance!=104):
        parser.error("--from-arrival requires --walk without a custom distance")
    if args.in_place and args.method not in ("zone","portal"):
        parser.error("--in-place requires a zone or portal")
    if args.early_return and (args.count!=1 or args.group!="uncovered" or args.method!="push"):
        parser.error("--early-return requires uncovered push --count 1")
    if not 70<=args.distance<=256 or (not args.walk and args.distance!=104):
        parser.error("Use --walk with a distance of 70-256 units")
    if not 1<=args.frames<=94 or (not args.walk and (args.side!="west" or args.frames!=24)):
        parser.error("Use --walk for directional approaches with 1-94 frames")
    if args.walk and (args.method!="push" or args.count!=1 or args.group=="locked"):
        parser.error("--walk needs a single populated push exit with --count 1")
    region = "USA" if args.host=="US" else "Europe"
    iso, = (ENGINE.parent/"isos").glob("*Arms*"+region+"*.iso")
    profile = rta_profile.identify(iso)
    donor = args.donor or ENGINE/"build"/("con-test-"+args.disc.lower())
    with closing(con_scene.Donor(donor)) as source:
        if source.index["profile"] != "con-"+args.disc.lower():
            parser.error("CON donor does not match the requested region")
    with (ENGINE/"docs/campaign-exits.csv").open(encoding="utf8") as src:
        rows = [r for r in csv.DictReader(src)
                if r["disc"]==args.disc and r["host"]==args.host and r["method"]==args.method
                and r["reverse"]!="presentation" and
                (args.group in ("all","floor","returns") or args.group=="oneway" and r["reverse"]=="one-way in graph"
                 or args.group in ("gates","locked") and r["gate"]
                 or args.group in ("alternate","uncovered") and not r["loader_log"])]
    if args.group=="uncovered":
        def identity(row):
            return tuple(row[k] for k in ("host","disc","source","target","exit_number"))
        with (ENGINE/"docs/campaign-gap-checks.csv").open(encoding="utf8") as src:
            tested={identity(r) for r in csv.DictReader(src)}
        rows=[r for r in rows if identity(r) not in tested]
    if args.group=="floor":
        if not args.lanes:
            parser.error("The floor group requires --lanes")
        with args.lanes.open() as stream:
            review={(p["source"],p["target"],p["exit_number"]) for p in csv.DictReader(stream)
                    if p["disc"]=="con-"+args.disc.lower() and p["result"]=="review" and p["side"]=="exit"}
        rows=[r for r in rows if (r["source"],r["target"],r["exit_number"]) in review]
    if args.group=="returns":
        rows=[r for r in rows if r["source"].startswith("goblin") or r["target"].startswith("goblin")
              or (r["source"]=="hate4" and r["target"]=="hate2" and r["exit_number"]=="1")]
    if args.group=="locked":
        if args.method!="push" or args.count!=1:
            parser.error("Use locked push with --count 1")
        numbers=Counter()
        for r in rows:
            numbers[r["source"],r["target"]]+=1
            r["gate_number"]=str(numbers[r["source"],r["target"]])
    selected = rows[args.start:args.start+args.count]
    if not selected:
        parser.error("Empty placement range")
    mode = dict(push="approaches",zone="zones",portal="portals",script="scripted")[args.method]
    if args.group=="locked":mode="locked"
    print(profile["game"],args.disc,mode,len(selected),"of",len(rows),flush=True)
    for i,r in enumerate(selected):
        print(i,r["source"],r["target"],r["exit_number"],flush=True)
    run(iso,profile,donor.resolve(),selected,args.output,mode,args.walk,args.side,args.frames,args.in_place,args.distance,args.early_return,args.from_arrival)


if __name__=="__main__":
    main()
