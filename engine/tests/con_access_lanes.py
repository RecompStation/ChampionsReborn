"""Measure short two-way floor approaches independently of script and actor tests."""
import argparse
from ast import literal_eval
from collections import defaultdict, Counter
from contextlib import closing, ExitStack
import csv
import math
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
import con_accessibility
import con_routes_test
import con_routes
import con_scene
import con_travel


def lanes(patches,sample,point):
    # Match the P2 24-unit clearance test. Try four cardinal approaches
    # ending directly on the marker, then allow a 16/32-unit landing offset.
    x,y,z=map(round,point)
    local=[p for p in patches if p[0]-128<=x<=p[2]+128 and p[1]-128<=y<=p[3]+128]
    for radius in (0,16,32):
        for dx,dy in ((1,0),(0,1),(-1,0),(0,-1)):
            trace=[]
            height=z
            for i in range(10):
                a,b=x+dx*(radius+i*8),y+dy*(radius+i*8)
                h=sample(local,a,b,height if i else z+80)
                if h is None or abs(h-height)>(12 if i else 92):
                    break
                if any((side:=sample(local,a-dy*s,b+dx*s,h)) is None or abs(side-h)>12 for s in (-12,12)):
                    break
                height=h
                trace.append((a,b,h))
            if len(trace)==10:
                yield trace


def audit(source,reader):
    net=con_routes.Network(source)
    for seed in range(4):
        edges=con_accessibility.layout(net,seed)
        checks=defaultdict(dict)
        counts=Counter()
        for e,marker in edges.values():
            pair=e.source,e.target
            counts[pair]+=1
            for loc,side,point in ((e.source,"exit",e.position),(e.target,"entry",marker and marker.position)):
                if point:
                    checks[loc][pair+(counts[pair],side)]=point
        for loc,points in checks.items():
            area=net.areas[loc]
            if seed and not net.plans[loc].groups:
                continue
            plan=area.resolve(seed=seed)
            world=plan.collision(source.world(area.world))
            patches,sample=con_travel.surfaces(world)
            options=[list(lanes(patches,sample,p)) for p in points.values()]
            paths=con_routes_test.native_paths(reader,world,options) if any(options) else [None]*len(options)
            for key,path in zip(points,paths,strict=True):
                yield (source.index["profile"],seed if plan.groups else "fixed",*key,
                       "clear" if path else "review",str(path[0]) if path else "",str(path[-1]) if path else "")


def return_checks(source,reader,items):
    # Both endpoints live in the destination's coordinate system. Match the
    # same seed, including when only one of the two areas is procedural.
    groups=defaultdict(list)
    for disc,seed,src,dst,n,side,result,near,_ in items:
        groups[seed,dst if side=="entry" else src].append(
            (src,dst,n,side,literal_eval(near) if near else None))
    net=con_routes.Network(source)
    for (seed,loc),rows in groups.items():
        area=net.areas[loc]
        world=area.resolve(seed=0 if seed=="fixed" else seed).collision(source.world(area.world))
        cases=[]
        for src,dst,n,side,entry in rows:
            if side!="entry":
                continue
            for a,b,number,kind,exit_point in rows:
                if kind=="exit" and (a,b)==(dst,src):
                    cases.append(((source.index["profile"],seed,src,dst,n,number),entry,exit_point))
        if not cases:
            continue
        pairs=[struct.pack("<6i",*a,*b) for _,a,b in cases if a and b]
        data=struct.pack("<I",len(world))+world+struct.pack("<I",len(pairs))+b"".join(pairs)
        bits=subprocess.run([reader,"--returns"],input=data,capture_output=True,check=True).stdout.strip()
        if len(bits)!=len(pairs) or set(bits)-set(b"01"):
            raise ValueError(f"Invalid native results at {loc}")
        outcomes=iter(bits)
        for key,a,b in cases:
            if not a or not b:
                yield (*key,"","endpoint review")
            else:
                yield (*key,round(math.dist(a,b)),"clear" if next(outcomes)==49 else "trace review")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reader",type=Path)
    parser.add_argument("roots",nargs="+",type=Path)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--returns",type=Path,help="Also trace arrivals to every placed reverse exit")
    args=parser.parse_args()
    if args.returns and args.returns.resolve()==args.out.resolve():
        parser.error("Choose separate paths for lanes and return traces")
    with ExitStack() as stack:
        f=stack.enter_context(args.out.open("w",newline=""))
        if args.returns:
            reverse=csv.writer(stack.enter_context(args.returns.open("w",newline="")),lineterminator="\n")
            reverse.writerow("disc seed source target exit_number reverse_number distance result".split())
        out=csv.writer(f)
        out.writerow("disc seed source target exit_number side result near far".split())
        for root in args.roots:
            with closing(con_scene.Donor(root)) as source:
                items=list(audit(source,args.reader.resolve()))
                out.writerows(items)
                print(root,len(items),Counter(x[-3] for x in items),flush=True)
                if args.returns:
                    checks=list(return_checks(source,args.reader.resolve(),items))
                    reverse.writerows(checks)
                    print(root,len(checks),Counter(x[-1] for x in checks),flush=True)
