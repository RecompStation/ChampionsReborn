"""Disposable native world visits. Never install these overlays in a save library."""
from contextlib import closing
import math
import struct
import con_forest
import con_layout
import con_population

import con_entry_assets as stage
import con_rooms
import con_scene


def surfaces(world):
    count,table=struct.unpack_from("<II",world,28)
    patches=[]
    for i in range(count):
        at=table+36*i
        l,b,r,t,_,src,flags,x,y,z,c,s=struct.unpack_from("<4hIIIiii2h",world,at)
        if flags&2:continue
        u,v,w,h=struct.unpack_from("<iiII",world,src)
        patches.append((l,b,r,t,x,y,z,c,s,u,v,w,h,flags,src))

    def sample(local,a,b,base):
        result=None
        for l,lo,r,t,x,y,z,c,s,u,v,w,h,flags,src in local:
            if not (l<=a<=r and lo<=b<=t):continue
            i=((a-x)*c+(b-y)*s)//(4*32767)-u
            j=(((b-y)*c-(a-x)*s)*(-1 if flags&1 else 1))//(4*32767)-v
            if 0<=i<w and 0<=j<h:
                height=z+(struct.unpack_from("<h",world,src+20+2*(j*w+i))[0]>>4)
                if height<=base+12 and (result is None or height>result):result=height
        return result

    return patches,sample


def crossings(world,joins,rows=(),*,alternatives=False):
    """Find a floor corridor across each join, including both sides of a hero footprint."""
    patches,sample=surfaces(world)
    for port in joins:
        width=int(port.kind[10])*360
        x,y=port.x*360,port.y*360
        dx,dy=((1,0),(0,1),(-1,0),(0,-1))[port.side]
        local=[p for p in patches if p[0]-width-80<=x<=p[2]+width+80 and p[1]-width-80<=y<=p[3]+width+80]
        def lane(u):
            trace=[]
            for v in range(-36,37,8):
                a,b=x+dx*v-dy*u,y+dy*v+dx*u
                z=sample(local,a,b,32000)
                if z is None or z<-1500 or (trace and abs(z-trace[-1][2])>12):return
                for delta in (-12,12):
                    side=sample(local,a-dy*delta,b+dx*delta,z)
                    if side is None or abs(side-z)>12:return
                trace.append((a,b,z))
            return trace
        hints=[p for kind,p,_,_ in rows if kind=="zzRoutepoint"]
        ground=min(hints,key=lambda p:math.hypot(p[0]-x,p[1]-y))[2] if hints else None
        def score(path):
            # Prefer the floor used by nearby navigation nodes over the
            # tops of the low walls framing the same opening.
            return (abs(path[0][2]-ground) if ground is not None else 0,
                    math.hypot(path[0][0]-x,path[0][1]-y))
        choices=[p for u in range(16-width,width-15,8) if (p:=lane(u))]
        yield sorted(choices,key=score) if alternatives else min(choices,key=score,default=None)


def inspection_point(world,markers):
    """Prefer an authored start with solid footing across the spawn scatter.

    Some authored starts depend on a moving prop or a cutscene. Probe the
    oriented WORLD samples near the marker before choosing a disposable pad.
    The guest still owns collision and the native replay checks the result.
    """
    patches,sample=surfaces(world)
    starts=sorted(markers,key=lambda m:(not m.default,m.origin,m.name,m.position))
    for radius in range(0,257,32):
        for marker in starts:
            x,y,z=map(round,marker.position)
            local=[p for p in patches if p[0]-300<=x<=p[2]+300 and p[1]-300<=y<=p[3]+300]
            for dx in range(-radius,radius+1,32):
                for dy in range(-radius,radius+1,32):
                    if max(abs(dx),abs(dy))!=radius:continue
                    a,b=x+dx,y+dy
                    floor=sample(local,a,b,z)
                    if floor is None or abs(floor-z)>24:continue
                    if all((h:=sample(local,a+i,b+j,floor)) is not None and abs(h-floor)<=8
                           for i in range(-32,33,16) for j in range(-32,33,16)):
                        return a,b,floor
    raise ValueError("No supported inspection point near a player marker")


def travel_text(host,source,key):
    # Add unique prompt keys so the host's ordinary stairs keep their labels.
    bank=stage.village_text(host,source,key)
    offset,size=struct.unpack_from("<II",bank,8)
    blob=bank[offset:offset+size]
    # The guest only knows the borrowed forest slot. Give it a neutral
    # title in this scratch vocabulary. The overlay shows the real sheet.
    rows=list(stage.vocabulary(blob))
    blob=b"".join(b"fay1\0\0"+"CON Travel\0".encode("utf-16-le") if k==b"fay1" else row
                  for k,row in rows).ljust(size,b"\0")
    rows=list(stage.vocabulary(blob))
    existing=dict(rows)
    at=sum(len(row) for _,row in rows)
    for name,label in ((b"devtrip","Visit destination"),(b"devback","Return to Kelethin")):
        if name in existing:raise ValueError("Unexpected travel key")
        row=name.ljust((len(name)+2)&~1,b"\0")+(label+"\0").encode("utf-16-le")
        if at+len(row)>size:raise ValueError("No space for travel label")
        blob=blob[:at]+row+blob[at+len(row):]
        at+=len(row)
    return bank[:offset]+blob+bank[offset+size:]


def prepare(iso,root,folder,selection):
    with closing(con_scene.Donor(root)) as source:
        host=con_scene.assets.Disc(iso)
        try:
            return assemble(host,source,folder,selection)
        finally:
            host.file.close()


def assemble(host,source,folder,selection,hub_only=False):
    worlds=source.index["worlds"]
    def archive(name):
        return source.entries(worlds[name][0][0])
    def objects(name):
        return list(con_scene.objects(source.read(*archive(name)["objects.ob"]),paths=True))

    # Only the generic newWorld action runs. Exclude story callbacks, hostile
    # actors and savepoints on both sides of this synthetic round trip.
    script=source.read(*archive("goblin1")["script.scr"])
    hub=objects("kelethin")
    start=con_rooms.select(con_rooms.entries(hub),"faydark1")
    def lighting(rows):
        return {k:(k,p,a,v) for k,p,a,v in rows if k.endswith("_Light") or
                k.endswith("_LightD") or k=="clearColor"}
    def files(rows,home=False,extra=()):
        target="fay1" if home else "hub"
        pos=start.position if home else (0,0,0)
        angle=start.angle if home else 0
        actors=list((lighting(hub)|lighting(rows)).values())
        actors.extend(extra)
        actors.append(("Player1",pos,angle,{"default":"1","from":target}))
        if home:actors.append(("Player1",pos,angle,{"from":"intro"}))
        trigger=(pos[0]+25,pos[1],pos[2])
        actors.append(("PushTrigger",trigger,0,
                       dict(action="newWorld4471",level=target,radius="120",
                            icon="ladddown" if home else "laddup",
                            message="devtrip" if home else "devback")))
        return {"objects.ob":stage.encode_objects(actors),"script.scr":script,
                "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)}

    allowed=set(worlds)-{"kelethin","actintro","kelsel","kelsel2"}
    encounter=selection[:1]==["encounter"]
    populated=encounter or selection[:1]==["populated"]
    if populated:selection=selection[1:]
    if encounter and len(selection)!=1:raise ValueError("Choose one encounter")
    walking=selection[:1]==["walk"]
    names=sorted(allowed) if selection==["all"] else selection[1:] if walking else selection
    walks=[]
    if not names or len(set(names))!=len(names) or not set(names)<=allowed:
        raise ValueError("Choose unique travel destinations from "+", ".join(sorted(allowed)))
    key=worlds["kelethin"][0][0]
    sector,size=host.archives["bg/data/hub.gob/hub.lmp"]
    if sector%2048 or size!=608592:raise ValueError("Unknown hub allocation")
    world=bytearray(host.read(sector+117248,454184))
    stage.transplant(world,source.world("kelethin"))
    hub_files=files(hub,True)
    hub_files["hub.world"]=world
    village=stage.pack_lump(hub_files,0x95800-2048)  # include padding up to the dome
    sky={name:source.read(*extent) for name,extent in
         source.entries(key.rsplit("/",1)[0]+"/dome.lmp").items()}
    (folder/"entry.bin").write_bytes(struct.pack("<I",sector//2048)+village+stage.pack_lump(sky,965248))
    (folder/"return.bin").write_bytes(village)
    (folder/"gtext.lmp").write_bytes(travel_text(host,source,key))
    with (folder/"kelethin.caq").open("wb") as out:
        con_scene.assets.build(source,"world/kelethin",out,vq=True)

    if hub_only:return start.position
    sector,size=host.archives["bg/data/fay1.gob/fay1.lmp"]
    if sector%2048 or size!=1543668:raise ValueError("Unknown travel allocation")
    template=host.read(sector+15616,1495588)
    manifest=[]
    arrivals={}
    for name in names:
        area=con_rooms.Rooms(source,name,objects(name))
        layout=area.resolve()
        if layout.missing:raise ValueError(f"{name} missing {layout.missing}")
        rows=area.placed(layout.transforms)
        # No previous campaign room exists. Pick a stable authored marker
        # for inspection, never use this policy for story transfers.
        donor=source.world(name)
        if encounter:
            from con_routes import landing
            grid=layout.collision(donor)
            placed,_=con_population.populate(host,rows,(0,0,0),world=grid)
            approaches=[]
            for kind,xyz,angle,props in placed:
                if kind.lower() not in stage.ACTORS or kind.lower() in con_population.LOOT:continue
                distance=45 if kind.lower()=="cthulu" else 85
                approach=(xyz[0]-distance,xyz[1],xyz[2])
                try:candidate=landing(grid,con_rooms.Entry(approach,angle,"","",True,None),32)
                except ValueError:continue
                error=math.dist(approach,candidate)
                if error<32:
                    approaches.append((error,candidate,kind,xyz))
                    if kind.lower()!="cthulu" or error<4:break
            if not approaches:raise ValueError("No supported enemy spawn in "+name)
            _,point,kind,xyz=min(approaches,key=lambda a:a[0])
            print("Encounter",name,kind,xyz,point,flush=True)
            (folder/"encounter.txt").write_text(name)
        elif walking:
            grid=layout.collision(donor)
            # Start on a clear approach on the parent side of the join.
            samples=surfaces(grid)
            paths=crossings(grid,layout.joins,rows)
            def approaches():
                for index,(port,path) in enumerate(zip(layout.joins,paths)):
                    if not path:continue
                    dx,dy=((1,0),(0,1),(-1,0),(0,-1))[port.side]
                    x,y,z=path[0]
                    local=[p for p in samples[0] if p[0]-180<=x<=p[2]+180 and p[1]-180<=y<=p[3]+180]
                    score=sum((v:=samples[1](local,x+a*dx-b*dy,y+a*dy+b*dx,32000)) is not None
                              and abs(v-z)<10 for a in range(-40,121,8) for b in range(-48,49,8))
                    heights=[p[2] for k,p,_,_ in rows if k=="zzRoutepoint"]
                    yield score-min((abs(z-h) for h in heights),default=0)*2,index,port.side,path[0]
            _,index,direction,point=max(approaches())
            walks.append(f"{name} {index} {direction}\n")
        else:
            point=inspection_point(layout.collision(donor),con_rooms.entries(rows))
        # Reborn retains slot arrivals between visits. Keep the inspection
        # point at local zero, including elevation, on every reused floor.
        offset=tuple(-x for x in point)
        arrivals[name]=(0,0,0)
        world=bytearray(template)
        plan=layout.transforms or (con_forest.Room(-50,-50,50,50,0,0,0),)
        collision=con_forest.collision(donor,plan,auto_bounds=True,offset=offset)
        stage.transplant(world,collision,forest=True)
        extra=list(con_layout.barriers(layout,rows,offset))
        if populated:
            if name=="lava2":
                from con_events import wizard_resources
                rows=wizard_resources(host,source,folder,rows,None)
            actors,counts=con_population.populate(host,rows,offset,world=layout.collision(donor))
            import con_cthulu
            con_cthulu.stage(host,source,folder,actors)
            extra.extend(actors)
            print("Population",name,dict(counts),flush=True)
        members=files(rows,extra=extra)
        members["fay1.world"]=world
        stem="trip-"+name
        (folder/(stem+".bin")).write_bytes(stage.pack_lump(members,size))
        pages=0
        walls=con_layout.closures(layout,rows,offset)
        for _,write in source.terrain_pages(name,plan=layout.transforms,translation=offset,closures=walls):
            with (folder/f"{stem}-{pages}.caq").open("wb") as out:write(out)
            pages+=1
        if not 1<=pages<=8:raise ValueError("Unexpected page count for "+name)
        manifest.append(f"{name} {pages}\n")
        print("Staged",name,point,pages,flush=True)
    (folder/"travel.txt").write_text("".join(manifest),encoding="ascii")
    if walking:(folder/"walks.txt").write_text("".join(walks))
    return start.position,arrivals
