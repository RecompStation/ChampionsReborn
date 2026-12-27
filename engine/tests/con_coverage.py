"""Verify whole CON world sheets with Reborn's native asset reader. No GUI."""
from contextlib import closing
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_scene as scene


def check_collision(world):
    """Check all source sample ranges and cell links before assembling rooms."""
    _,_,cols,rows,grid,count,table=struct.unpack_from("<ii5I",world,8)
    lists,=struct.unpack_from("<I",world,120)
    if not (0<count<=65535 and 0<rows*cols<=65536 and lists<grid and
            grid+4*rows*cols<=len(world) and table+36*count<=len(world)):
        raise ValueError("Invalid collision directory")
    for i in range(count):
        src,=struct.unpack_from("<I",world,table+36*i+12)
        if src+20>len(world):raise ValueError("Missing height patch")
        w,h=struct.unpack_from("<II",world,src+8)
        if not w*h or src+20+2*w*h>len(world):raise ValueError("Invalid height samples")
    offsets=set(struct.unpack_from(f"<{rows*cols}I",world,grid))
    for offset in offsets:
        pos=lists+offset
        while pos+2<=grid:
            patch,=struct.unpack_from("<H",world,pos)
            if patch==65535:break
            if patch>=count:raise ValueError("Invalid collision cell link")
            pos+=2
        else:raise ValueError("Unterminated collision cell")
    return count


def check_joins(area,layout):
    # Replay the placement order independently. Each new group must consume
    # a matching socket on a previously reachable room, facing the other way.
    from con_layout import ports,Port
    from con_forest import Room
    if len(layout.joins)!=len(layout.groups)-1:
        raise ValueError("Disconnected assembly")
    reachable=set()
    front=[]
    for i,(key,turn,dx,dy) in enumerate(layout.groups):
        if key in reachable:raise ValueError("Repeated source group")
        reachable.add(key)
        pose=Room(0,0,1,1,turn,dx,dy,unit=2)
        added=[Port(p.kind,(p.side+turn)%4,*pose.point(p.x,p.y)) for p in ports(area,key)]
        if i:
            join=layout.joins[i-1]
            front.remove(join)
            added.remove(Port(join.kind,(join.side+2)%4,join.x,join.y))
        front.extend(added)
    if tuple(front)!=layout.openings:raise ValueError("Incorrect unmatched sockets")


def check_layout(donor,name,world,row,seed,closures=None):
    from con_rooms import Rooms,entries
    archive=donor.index["worlds"][name][0][0]
    area=Rooms(donor,name,scene.objects(donor.read(*donor.entries(archive)["objects.ob"])))
    layout=area.resolve(seed=seed)
    if not area.tiled:return None
    plan=layout.transforms
    if layout.missing:raise ValueError(f"Missing roles {layout.missing}")
    if layout.groups:check_joins(area,layout)
    occupied=set()
    for room in plan:
        for x in range(room.left,room.right):
            for y in range(room.bottom,room.top):
                center=room.point(x*720+360,y*720+360)
                if center in occupied:raise ValueError("Overlapping rooms")
                occupied.add(center)
    placed=layout.collision(world)
    row["layout_patches"]=check_collision(placed)
    count,offset=struct.unpack_from("<II",placed,28)
    patches=[struct.unpack_from("<4h",placed,offset+36*i) for i in range(count)]
    objects=list(area.placed(plan))
    starts=list(entries(objects))
    if closures is not None:
        import con_layout
        closures.extend(con_layout.closures(layout,objects))
    if not starts:raise ValueError("No placed player marker")
    for start in starts:
        x,y,_=start.position
        if not any(l<=x<=r and b<=y<=t for l,b,r,t in patches):
            raise ValueError("Arrival outside collision bounds")
    row.update(sectors=len(occupied),starts=len(starts),joins=len(layout.joins),
               openings=[vars(edge) for edge in layout.openings],fallbacks=layout.bank_fallbacks,
               groups=layout.groups,authored_plan=bool(area.transforms))
    return plan


def worlds(root,reader,folder,selection=None,seed=0,assembled=False):
    results={}
    with closing(scene.Donor(root)) as donor:
        profile=donor.index["profile"]
        path=folder/"sheet.caq"
        if selection and not set(selection)<=donor.index["worlds"].keys():
            raise ValueError("Unknown world selection")
        for name in sorted(set(selection or donor.index["worlds"])):
            try:
                row={"bytes":0,"placements":0,"pages":[]}
                world=donor.world(name)
                row["patches"]=check_collision(world)
                closures=[]
                plan=check_layout(donor,name,world,row,seed,closures) if assembled else None
                from con_forest import room_at
                expected=sum(1 for _,_,(bank,offset),_,_ in scene.assets.records(world)
                             if offset and (not plan or room_at((bank%100-50)*720,(bank//100-50)*720,plan)))
                del world
                for count,write in donor.terrain_pages(name,seed,plan=plan,closures=closures):
                    with path.open("wb") as out:
                        write(out)
                    run=subprocess.run([reader,path],capture_output=True,text=True,timeout=120)
                    if run.returncode or not run.stderr.strip():
                        raise ValueError(run.stderr.strip() or f"reader exit {run.returncode}")
                    row["pages"].append(run.stderr.strip())
                    row["placements"]+=count
                    row["bytes"]+=path.stat().st_size
                if row["placements"]!=expected:
                    raise ValueError("Dropped or duplicated placements")
            except (ValueError,IndexError,KeyError,subprocess.TimeoutExpired) as error:
                row={"error":str(error)}
            results[name]=row
            print(profile,name,row,flush=True)
    return profile,results


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--reader",type=Path)
    parser.add_argument("--assembled",action="store_true")
    parser.add_argument("--world",action="append",help="Repeat to check specific logical worlds")
    parser.add_argument("--variant",type=int,choices=range(4),default=0)
    parser.add_argument("--report",required=True,type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.report.parent) as work:
        folder=Path(work)
        profile,results=worlds(args.root,args.reader or scene.assets.compile_viewer(folder,False),folder,args.world,args.variant,args.assembled)
    args.report.write_text(json.dumps({"profile":profile,"variant":args.variant,"assembled":args.assembled,"sheets":results},indent=2)+"\n")
    sys.exit(any("error" in row for row in results.values()))
