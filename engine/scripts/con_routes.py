"""Authored CON travel. Keep inspection spawns and unlocks out of this graph."""
from collections import defaultdict
from contextlib import closing
from dataclasses import dataclass,asdict
import math
import re
import struct

import con_caves
import con_entry_assets as stage
import con_forest
import con_layout
import con_population
import con_rooms
import con_scene
import con_travel
from con_story import Room,Progress,destination
from rta_campaigns import require


@dataclass(frozen=True)
class Route:
    source:str
    target:str
    action:str
    method:str
    entrance:str
    position:tuple|None
    gate:str=""
    icon:str=""
    message:str=""
    radius:str=""
    angle:float=0

    @property
    def pair(self):
        return self.source.split("_")[0],self.target.split("_")[0]


def instances(world):
    if world=="goblin1":return [f"goblin1_f{i}" for i in range(3)]
    if world=="goblin1a":return [f"goblin1a_{i}" for i in (0,2,4)]
    if world=="goblin2":return [f"goblin2_{i}" for i in range(4)]
    if world=="islcaves":return ["islcaves_"+k for k in ("rondo","kerriel","decave1","decave2")]
    if world=="khathuun":return ["khathuun_"+k for k in ("katnn","katne","katone","kattwo")]
    return [world]


class Network:
    def __init__(self,source):
        self.source=source
        self.worlds=source.index["worlds"]
        self.areas={}
        self.plans={}
        self.rows={}
        self.starts={}
        self.edges=[]
        self.references=defaultdict(list)
        for w in sorted(self.worlds):
            room=Room(source,w,Progress())
            raw=list(con_scene.objects(room.read("objects.ob"),paths=True))
            inventory=room.travel_manifest(raw)
            for ref in inventory["travel"]+inventory["portals"]:
                self.references[w,ref["world"]].append(ref)
            for location in instances(w):
                area=con_rooms.Rooms(source,location,raw)
                plan=area.resolve()
                require(not plan.missing,f"Missing {plan.missing} in {location}")
                placed=area.placed(plan.transforms)
                self.areas[location]=area
                self.plans[location]=plan
                self.rows[location]=placed
                self.starts[location]=list(con_rooms.entries(placed))
                self.edges.extend(self.routes(location,inventory,placed))

    def routes(self,location,inventory,placed):
        world,_,suffix=location.partition("_")
        actions=defaultdict(set)
        for ref in inventory["travel"]:
            actions[ref["callback"]].add((ref["target"],ref["entrance"] or ""))
        bound=set()
        generated=defaultdict(int)
        for kind,pos,angle,v in placed:
            if kind=="PortalHurt":
                yield Route(location,v["destination"],"","portal","",tuple(pos),v.get("script",""))
                continue
            if kind not in ("PushTrigger","Trigger"):continue
            cb=v.get("action" if kind=="PushTrigger" else "t")
            if cb not in actions:continue
            if world=="khathuun" and v.get("name") and suffix!=v["name"]:continue
            if world=="islcaves" and v.get("name") in ("island2exit","beachhubexit"):
                if (suffix=="rondo")!=(v["name"]=="beachhubexit"):continue
            for raw,entrance in sorted(actions[cb]):
                if v.get("level",raw)!=raw:continue
                bound.add((cb,raw))
                dest=destination(raw,world,self.worlds)
                if dest.shift:
                    prefix="f" if suffix.startswith("f") else ""
                    floor=int(suffix.removeprefix("f"))
                    if floor+dest.shift<0:continue
                    target=dest.resolve(floor,prefix)
                    # The last floor has no following instance. Do not enter
                    # a different cave by overflowing the allocated group.
                    if target not in instances(world) or (not prefix and floor//2!=(floor+dest.shift)//2):continue
                elif dest.generation is not None:
                    target=dest.resolve(instance=generated[dest.world])
                    generated[dest.world]+=dest.generation
                else:target=dest.resolve()
                require(target in instances(dest.world),"Unknown floor "+target)
                yield Route(location,target,cb,"push" if kind=="PushTrigger" else "zone",
                            entrance,tuple(pos),v.get("key",""),v.get("icon",""),
                            v.get("message",""),v.get("radius",""),angle)
        for cb,refs in actions.items():
            for raw,entrance in sorted(refs):
                # Script-only calls include cutscene and boss completion.
                if (cb,raw) not in bound and not any(v.get("action")==cb or v.get("t")==cb
                                                     for _,_,_,v in self.areas[location].rows):
                    yield Route(location,raw,cb,"script",entrance,None)

    def arrival(self,edge):
        markers=self.starts[edge.target]
        if not markers:return None
        if edge.entrance:return con_rooms.select(markers,name=edge.entrance)
        pool=con_rooms.candidates(markers,edge.source)
        if pool:return con_rooms.select(pool,edge.source)
        # Relative stairs and generated returns use the nearest marker
        # to the matching reverse trigger, never the departing coordinates.
        reverse=[x for x in self.edges if x.source==edge.target and x.target==edge.source
                 and x.method=="push"]
        if len(reverse)==1 and any(m.origin=="!!!closestdynamiclevel" for m in markers):
            return con_rooms.select(markers,edge.source,near=reverse[0].position)
        if con_rooms.candidates(markers):return con_rooms.select(markers)
        # A sole differently labelled marker is provisional (hate4 -> hate2).
        return markers[0] if len(markers)==1 else None

    def report(self):
        pairs=[]
        for (src,dst),refs in sorted(self.references.items()):
            links=[]
            for edge in self.edges:
                if edge.pair!=(src,dst):continue
                marker=self.arrival(edge)
                links.append(dict(**asdict(edge),arrival=asdict(marker) if marker else None))
            pairs.append(dict(source=src,destination=dst,reverse=(dst,src) in self.references,
                              references=refs,links=links))
        return pairs


def choose(net,names):
    pairs={}
    for edge in net.edges:
        if not net.starts[edge.source] or not net.arrival(edge):continue
        if edge.method=="script":continue
        if edge.pair not in pairs or edge.method=="push" and pairs[edge.pair].method=="zone":
            pairs[edge.pair]=edge
    if names==["approaches"]:
        return [pairs[k] for k in (("kelethin","faydark1"),("faydark1","kelethin"),
                ("faydark1","faydark2"),("lava2","gnomehub"),("hate4","hate2"))]
    if names==["zones"]:
        return [pairs[k] for k in sorted(pairs) if pairs[k].method=="zone"]
    if names==["portals"]:
        return [e for e in net.edges if e.method=="portal"]
    if names==["scripted"]:
        return [e for e in net.edges if e.method=="script" and e.pair not in pairs
                and net.starts[e.source] and net.arrival(e)]
    if names[0]=="all":
        ordered=[pairs[key] for key in sorted(pairs)]
        return ordered[slice(*map(int,names[1:]))] if len(names)>1 else ordered
    result=[]
    for x,y in zip(names,names[1:]):
        choices=[e for e in net.edges if e.source==x and e.target==y and e.position]
        require(choices,f"No physical connection {x} -> {y}")
        result.append(next((e for e in choices if e.method=="push"),choices[0]))
    return result


def lighting(rows):
    return {k:(k,p,a,v) for k,p,a,v in rows if k.endswith(("_Light","_LightD")) or k=="clearColor"}


def landing(world,marker,radius=128,avoid=()):
    """Stay near the selected entrance, allowing for randomized hero scatter."""
    x,y,z=map(round,marker.position)
    patches,sample=con_travel.surfaces(world)
    r=radius+40
    local=[p for p in patches if p[0]-r<=x<=p[2]+r and p[1]-r<=y<=p[3]+r]
    offsets=sorted(((a,b) for a in range(-radius,radius+1,16) for b in range(-radius,radius+1,16)),
                   key=lambda p:p[0]**2+p[1]**2)
    # Only disposable automated tours need room to operate the exit
    # before nearby packs engage. Keep the original marker for manual play.
    if avoid:
        offsets.sort(key=lambda p:-min(480,min(math.dist((x+p[0],y+p[1],z),q) for q in avoid)))
    for dx,dy in offsets:
        a,b=x+dx,y+dy
        floor=sample(local,a,b,32000)
        if floor is None or abs(floor-z)>92:continue
        if all((v:=sample(local,a+i,b+j,32000)) is not None and abs(v-floor)<=17
               for i in range(-32,33,8) for j in range(-32,33,8)):
            return a,b,floor
    raise ValueError(f"No safe floor near {marker}")


# Only the disposable route bridges the markerless act presentation.
# Each side is still required to exist in that donor's script graph.
FIVE_ACTS="""kelethin faydark1 faydark2 faydark3 ruinint1 ruinint2 actintro
ruinint3 gnomehub actintro beachhub beachcut actintro elfcut elfhub garden
actintro hatecut hate4 hate3 airhub hate1""".split()


def chain(net,names):
    paths=[]
    for i,location in enumerate(names):
        if location=="actintro":
            require(i and i+1<len(names),"Incomplete act transfer")
            continue
        def connection(x,y):
            choices=[e for e in net.edges if e.source==x and e.target==y]
            require(choices,f"No connection {x} -> {y}")
            return next((e for e in choices if e.method=="push"),choices[0])
        incoming=connection(names[i-1],location) if i else None
        outgoing=connection(location,names[i+1]) if i+1<len(names) else None
        paths.append((location,incoming,outgoing))
    require(2<=len(paths)<=128 and len(paths)%2==0,"Use an even number of playable destinations")
    return paths


def prepare(iso,root,folder,names,probe):
    with closing(con_scene.Donor(root)) as source:
        host=con_scene.assets.Disc(iso)
        try:
            net=Network(source)
            if names==["victory"]:
                require(probe,"Victory replay requires automated input")
                (folder/"victory.txt").touch()
                names=["finale"]
            if names[:1]==["reward"]:
                import con_events
                require(probe and len(names)==2 and names[1] in con_events.REWARDS,
                        "Select an automated reward replay")
                (folder/"reward.txt").write_text(names[1])
                names=["story",*con_events.REWARDS[names[1]][0]]
            if names==["defeat","orcleader1"]:
                require(probe,"Orc Leader replay requires automated input")
                (folder/"leader.txt").touch()
                names=["story","ruinint1","ruinint2","orcleader1"]
            if names==["defeat","anthill2"]:
                import con_events
                cues=Room(source,"anthill2",Progress()).timeline("deflate")
                (folder/"defeat.txt").write_text(con_events.signature(cues))
                names=["boss","anthill2"]
            if names==["boss","anthill2"]:
                require(probe,"Boss replay requires automated input")
                (folder/"boss.txt").write_text("antqueen.vif")
                names=["story","anthill2","gnomehub","eggsack"]
            roundtrip=names[0]=="roundtrip"
            story=roundtrip or names[0]=="story"
            quest=story or names[0] in ("quest","locked")
            if quest:
                mode,*names=names
                scene=None
                if story and len(names)==3 and not names[-1].isdigit():
                    require(probe,"Scene entry requires automated mode")
                    scene=names.pop()
                placement=int(names.pop()) if len(names)==3 and names[-1].isdigit() else 1
                require(len(names)==2 and all(name in net.rows for name in names),
                        "Select one gated source and destination")
                gates=[e for e in net.edges if e.gate and [e.source,e.target]==names]
                # Preserve existing gated numbering. A two-way push pair can
                # also have no prerequisite on either side (e.g. ladders).
                if roundtrip and not gates:
                    gates=[e for e in net.edges if e.method=="push" and [e.source,e.target]==names]
                require(1<=placement<=len(gates),"Unknown round trip placement" if roundtrip else "Unknown gated placement")
                require(story or not probe or names==["ruinint1","ruinint2"],"No replay for this gate")
                if story:
                    require(bool(net.starts[names[0]]),"No player start in presentation room")
                    (folder/"story.txt").write_text(names[0])
                else:(folder/"quest.txt").write_text(mode)
                if roundtrip:
                    if probe:
                        require(not scene,"Choose either scene or return test")
                        (folder/"roundtrip.txt").write_text(names[0])
                    reverse=next((e for e in net.edges if [e.target,e.source]==names and e.method=="push"),None)
                    require(reverse is not None,"No authored return stairs or door")
                    stage.prepare_speech(source,folder,tuple(w.split("_")[0] for w in names))
                elif mode in ("quest","story"):
                    stage.prepare_speech(source,folder,(names[0].split("_")[0],))
            populated=names[:1]==["populated"]
            if populated:
                (folder/"population.txt").write_text("1")
                names=names[1:]
                require(names,"Missing population route")
            chained=names[0] in ("chain","acts")
            sequence=names[0]=="sequence"
            finale=names==["finale"]
            transfer=sequence or finale or names[0]=="transfer"
            if transfer:
                import con_events
                require(probe or names[-1] not in con_events.PRESENTATIONS,"Presentation requires automated mode")
                if finale:path=con_events.finale(net,folder)
                elif sequence:
                    require(probe or names==["sequence","2"],"Sequence requires automated mode")
                    path=con_events.sequence(net,names,folder)
                    scene=con_events.SEQUENCES[names[1]][0]
                else:path=con_events.transfer(net,names,folder)
            elif chained:
                path=chain(net,FIVE_ACTS if names==["acts"] else names[1:])
                (folder/"chain.txt").write_text(" ".join(n for n,_,_ in path))
            else:
                steps=[gates[placement-1]] if quest else choose(net,names)
                if quest and probe and mode=="quest":
                    steps*=2
                    (folder/"chain.txt").write_text(" ".join(names*2))
                require(1<=len(steps)<=64,"Choose 1-64 links")
                path=[item for e in steps for item in ((e.source,None,e),(e.target,e,None))]
            if roundtrip:
                path[1]=(names[1],gates[placement-1],reverse)
            home=con_travel.assemble(host,source,folder,["faydark1"],hub_only=True)
            script=source.read(*source.entries(net.worlds["goblin1"][0][0])["script.scr"])
            trips=[]
            links=[]
            expected=[]
            for index,(location,incoming,edge) in enumerate(path):
                i,side=divmod(index,2)
                marker=net.arrival(incoming) if incoming else None
                require(not incoming or marker,"No arrival "+location)
                w=location.split("_")[0]
                plan=net.plans[location]
                world=source.world(w)
                outgoing=(sequence and index==0) or (finale and index==1)
                if finale and outgoing:
                    pos=con_travel.inspection_point(plan.collision(world),net.starts[location])
                elif outgoing and not scene:
                    pos=con_travel.inspection_point(plan.collision(world),net.starts[location])
                    cues=Room(source,w,Progress()).timeline(con_events.SEQUENCES[names[1]][1])
                    (folder/"scene.txt").write_text(con_events.signature(cues))
                elif roundtrip and probe:
                    start=con_rooms.Entry(edge.position,edge.angle,"","",True,None)
                    pos=landing(plan.collision(world),start,256)
                elif roundtrip and incoming:
                    pos=landing(plan.collision(world),marker,128)
                elif (story or outgoing) and edge and scene:
                    import con_events
                    pos=con_events.scene_start(net,location,plan.collision(world),scene,folder)
                elif story and edge:
                    pos=con_travel.inspection_point(plan.collision(world),net.starts[location])
                elif transfer and (side or location=="actintro"):
                    pos=(0,0,0)
                elif incoming:
                    avoid=[]
                    if populated and probe:
                        placed,_=con_population.populate(host,net.rows[location],(0,0,0),world=plan.collision(world))
                        avoid=[p for k,p,_,_ in placed if k.lower() in stage.ACTORS
                               and math.dist(marker.position,p)<960]
                    pos=landing(plan.collision(world),marker,384 if avoid else 128,avoid)
                elif edge.position is None:
                    require(probe or populated or transfer,"Script-only transfers require automated mode")
                    pos=con_travel.inspection_point(plan.collision(world),net.starts[location])
                else:
                    start=con_rooms.Entry(edge.position,edge.angle,"","",True,None)
                    try:pos=con_travel.inspection_point(plan.collision(world),[start])
                    except ValueError:pos=con_travel.inspection_point(plan.collision(world),net.starts[location])
                    patches,sample=con_travel.surfaces(plan.collision(world))
                    if sample(patches,*pos[:2],32000)!=pos[2]:
                        pos=landing(plan.collision(world),start,384)
                offset=(0,0,0) if outgoing or (story and edge) else tuple(-v for v in pos)
                slot="inmine1" if side else "fay1"
                previous="fay1" if side else "inmine1" if incoming else "hub"
                actors=list((lighting(net.rows["kelethin"])|lighting(net.rows[location])).values())
                actors.extend(con_layout.barriers(plan,net.rows[location],offset))
                actors.append(("Player1",pos if outgoing or (story and edge) else (0,0,0),marker.angle if incoming else 0,{"default":"1","from":previous}))
                if roundtrip and not incoming and not probe:
                    back=net.arrival(reverse)
                    actors.append(("Player1",landing(plan.collision(world),back,128),back.angle,{"from":"inmine1"}))
                fixture=not edge or not edge.position or (probe and names!=["approaches"])
                point=(25,0,0) if fixture else tuple(a-b for a,b in zip(edge.position,pos))
                if quest and probe and edge:
                    point=(135 if i==0 else 58,0,0)
                target="hub" if not edge else "fay1" if side else "inmine1"
                if quest and probe and mode=="quest":
                    if side and i==0:target="fay1"
                    if not side and i==1:actors[-1][3]["from"]="inmine1"
                props=dict(action="newWorld4471",level=target,
                           icon="laddup" if not edge else edge.icon or "flatup",
                           message="devback" if not edge else "devtrip")
                if fixture:props["radius"]="120"
                elif edge.radius:props["radius"]=edge.radius
                callback=script
                if edge and edge.method=="zone" and (not probe or names==["zones"]):
                    callback=stage.redirect_lift(script,"faydark1",target)
                    zone=(-90,90,100)
                    bounds=dict(w="180",h="180")
                    if not probe:
                        zone=point
                        original=next(v for k,p,_,v in net.rows[location] if k=="Trigger"
                                      and tuple(p)==edge.position and v["t"]==edge.action)
                        bounds=dict(w=original["w"],h=original["h"])
                    actors.append(("Trigger",zone,edge.angle,dict(t="newWorldae20",**bounds)))
                elif edge and edge.method=="portal" and (not probe or names==["portals"]):
                    actors.append(("PortalHurt",point,edge.angle,{"hurt":"1","destination":target}))
                else:
                    actors.append(("PushTrigger",point,edge.angle if edge else 0,props))
                if populated:
                    rows=net.rows[location]
                    if location=="lava2":
                        from con_events import wizard_resources
                        rows=wizard_resources(host,source,folder,rows,None)
                    extra,counts=con_population.populate(host,rows,offset,world=plan.collision(world))
                    import con_cthulu
                    con_cthulu.stage(host,source,folder,extra)
                    actors.extend(extra)
                    print("Population",location,dict(counts),flush=True)
                start,size=host.archives[f"bg/data/{slot}.gob/{slot}.lmp"]
                capacity,o,layout=con_caves.LAYOUTS[0] if side else (1543668,15616,None)
                require(capacity==size,"Unknown host allocation")
                data=bytearray(host.read(start+o,layout[0] if side else 1495588))
                rooms=plan.transforms or (con_forest.Room(-50,-50,50,50,0,0,0),)
                collision=con_forest.collision(world,rooms,auto_bounds=True,offset=offset)
                stage.transplant(data,collision,forest=True,layout=layout)
                members={slot+".world":data,"script.scr":callback,"objects.ob":stage.encode_objects(actors),
                         "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)}
                if transfer and not outgoing and (edge or location=="actintro"):
                    import con_quests
                    members.update(con_events.bind(source,edge,actors,net.rows[location],folder))
                    members["objects.ob"]=stage.encode_objects(actors)
                    con_quests.balance(members)
                if outgoing or (story and edge):
                    import con_events,con_quests
                    members.update(con_events.populate(host,net,edge,actors,folder,plan.collision(world),slot))
                    members["objects.ob"]=stage.encode_objects(actors)
                    con_quests.balance(members)
                elif quest and edge:
                    import con_quests
                    speaker_start=len(actors)
                    members.update(con_quests.bind(source,edge,net.rows[location],actors,offset,
                                                   target,folder,mode=="quest" and i==0))
                    # Use the normal interaction button with the original speaker
                    # present for the camera. Only the replay moves the prompt.
                    for _,at,_,fields in actors[speaker_start:]:
                        actors.append(("PushTrigger",(0,0,0) if probe else at,0,dict(action=fields["dialogscript"],
                                      message=fields["showname"],radius="72")))
                    members["objects.ob"]=stage.encode_objects(actors)
                    con_quests.balance(members)
                key=f"r{i}_{location}"
                if (quest or transfer) and not side:key="quest_"+key
                stem=("link-" if side else "trip-")+key
                (folder/(stem+".bin")).write_bytes(stage.pack_lump(members,size,slot+".world",o))
                pages=0
                walls=con_layout.closures(plan,net.rows[location],offset)
                for _,write in source.terrain_pages(w,plan=plan.transforms,translation=offset,closures=walls):
                    with (folder/f"{stem}-{pages}.caq").open("wb") as out:write(out)
                    pages+=1
                require(1<=pages<=8,"Invalid page count")
                (links if side else trips).append(f"{key} {pages}\n")
                print("Staged",key,pos,flush=True)
                expected.append((key,pos if story and edge else (0,0,0)))
                if not transfer and not edge and target=="hub":expected.append(("hub",home))
            # Each forest slot needs a paired cave archive, even when the
            # last destination returns straight to the hub.
            if transfer and len(trips)>len(links):links.append(links[0])
            (folder/"travel.txt").write_text("".join(trips),encoding="ascii")
            (folder/"links.txt").write_text("".join(links),encoding="ascii")
            if names in (["portals"],["zones"]):
                (folder/"automatic.txt").write_text(names[0])
            return expected
        finally:
            host.file.close()


def verify_leader(folder,visit,usa):
    require("quest inventory=con" in (folder/"run.log").read_text(errors="replace"),
            "Missing CON item bindings")
    require("SuperOrc module installed" in visit and "cleever.vif" in visit,
            "Missing Orc Leader or cleaver")
    actors=defaultdict(list)
    for tick,key,hp in re.findall(
            r"campaign-actor\] frame=(\d+) actor=(\w+) serial=930816 hp=([\d.-]+) max=[\d.]+ mesh=superorc\.vif",visit):
        actors[key].append((int(tick),float(hp)))
    require(len(actors)==2,"Expected two distinct leaders and no room reset")
    kills=[tick for history in actors.values() if history[0][1]>0 for tick,hp in history if hp<=0]
    require(kills,"No Orc Leader defeat")
    # Look for the settled Pickup in the live object pool. A dead actor
    # or a descriptor reference in a discarded projectile is insufficient.
    item=(0x3f7650 if usa else 0x3f8f50)+599*64
    def dropped(tick):
        data=(folder/f"frame_{tick:010}_00620000.bin").read_bytes()
        for m in re.finditer(re.escape(struct.pack("<I",item)),data):
            p=m.start()-328
            if p>=0 and struct.unpack_from("<I",data,p+72)[0]==(0x511c38 if usa else 0x513e78):
                return True
        return False
    require(not dropped(7500) and any(t>=min(kills) and dropped(t) for t in (10000,10200,10500)),
            "Missing battle plans drop after Orc Leader defeat")
    print("Orc Leader defeat and battle plans pickup spawn passed")


def verify(folder,game,expected,native,party=False):
    log=(folder/"run.log").read_text(errors="replace")
    if party:
        native.check_party_inventory(log.encode())
    else:
        require("[roster] players=1 attachments=" in log,"No active solo hero")
    visits=iter(re.findall(r"\[travel\] visiting (\w+) pages=",log))
    count=sum(name!="hub" for name,_ in expected)//2
    delay=0 if game=="rta" else 1000
    if party:delay=10500+2*delay
    if (folder/"story.txt").exists():
        seen=list(visits)
        defeat=folder/"defeat.txt"
        leader=(folder/"leader.txt").exists()
        stop=10600 if leader else 6300+delay
        if (folder/"roundtrip.txt").exists():
            stop=native.roundtrip_stop(folder,delay)
        if defeat.exists():
            stop=11900+delay
            require(seen==[key for key,_ in expected[:2]],f"Boss gate did not open: {seen}")
            require("unmapped" not in log and "retaining quest flags" in log,"Invalid boss transfer")
            arrival=log.split("[travel] visiting ")[-1]
            first=re.search(r"\[campaign\] frame=\d+ player=(\S+)",arrival)
            require(first and math.dist(tuple(map(float,first[1].split(","))),expected[1][1])<160,
                    "Missing gnome hub arrival")
        elif (folder/"roundtrip.txt").exists():
            revisit=folder/"revisit.txt"
            order=(0,1,0,1,0) if revisit.exists() else (0,1,0)
            require(seen==[expected[i][0] for i in order],f"Unexpected round trip {seen}")
            require(log.count("retaining quest flags")>=len(order)-1,"Quest variables were cleared")
            require("unmapped" not in log,"Invalid access during return")
            segments=log.split("[travel] visiting ")[1:]
            if revisit.exists():
                for segment,anchor in zip(segments[1::2],(tuple(map(float,revisit.read_text().split())),expected[1][1]),strict=True):
                    samples=re.findall(r"\[campaign\] frame=\d+ player=(\S+)",segment)
                    require(samples and math.dist(tuple(map(float,samples[-1].split(","))),anchor)<180,
                            "Return did not use the expected interaction")
            for segment,idx in zip(segments,order,strict=True):
                first=re.search(r"\[campaign\] frame=\d+ player=(\S+)",segment)
                require(first and math.dist(tuple(map(float,first[1].split(","))),expected[idx][1])<160,
                        "Missing hero during return")
        else:require(seen==[expected[0][0]],f"Unexpected story visits {seen}")
        require(f"stopped after {stop} frames" in log,"Interrupted story")
        visit=log.split("[travel] visiting ")[1 if defeat.exists() else -1]
        require("[roster] players=1" in visit and "unmapped" not in visit,"Invalid story load")
        row=re.search(r"\[campaign\] frame=\d+ player=(\S+)",visit)
        require(row and math.dist(tuple(map(float,row[1].split(","))),expected[0][1])<160,"Missing story arrival")
        heights=[float(x) for x in re.findall(r"player=[^,\s]+,[^,\s]+,([^,\s]+)",visit)]
        require(heights and min(heights)>-32000,"Hero fell below the room")
        if (folder/"scene.txt").exists():
            cues=(folder/"scene.txt").read_text().splitlines()
            cue=next((value for value in cues if value in visit),None)
            require(cue,"Missing "+cues[0])
            print("Triggered",cue)
        if leader:
            verify_leader(folder,visit,game=="rta")
        if (folder/"boss.txt").exists():
            mesh=(folder/"boss.txt").read_text()
            health=defaultdict(list)
            for actor,serial,hp,maximum,name in re.findall(
                    r"campaign-actor\] frame=\d+ actor=(\w+) serial=(\d+) hp=([\d.-]+) max=([\d.]+) mesh=(\S+)",visit):
                if name.lower()==mesh:health[actor,serial,maximum].append(float(hp))
            require(any(min(values)<values[0] for values in health.values()),"No damage to "+mesh)
            if defeat.exists():
                outcome=defeat.read_text()
                require(outcome in visit,"Missing boss death scene")
                require(any(values[0]>0 and min(values)<=0 for values in health.values()),
                        "Missing boss defeat")
                print(mesh,"defeated, death scene and gated exit passed")
            else:print(mesh,"damage observed")
        if (folder/"reward.txt").exists():
            import con_events
            require("[campaign] quest inventory=con" in log,"Missing quest item bindings")
            con_events.verify_reward(folder,delay)
        print(game,expected[0][0],"story entry passed")
        return
    if (folder/"transfer.txt").exists():
        import con_events
        return con_events.verify(log,expected,delay,folder)
    if (folder/"quest.txt").exists():
        import con_quests
        return con_quests.verify(log,expected,delay,(folder/"quest.txt").read_text())
    populated=(folder/"population.txt").exists()
    if populated:
        roster=2 if party else 1
        for visit in log.split("[travel] visiting ")[1:]:
            require(f"[roster] players={roster} attachments=" in visit,"Missing roster in "+visit.split()[0])
        if (folder/"chain.txt").exists() and (folder/"chain.txt").read_text().split()==[
                n for n in FIVE_ACTS if n!="actintro"]:
            require(re.findall(r"placements=\d+ unsupported=(\d+)",log)==["0"]*(len(expected)+1),
                    "Missing or unsupported campaign placements")
            require("[campaign-actor]" in log,"No rendered enemies")
    for i,(name,pos) in enumerate(expected):
        if name!="hub":require(next(visits,None)==name,"Missing "+name)
        tick=native.trip_tick(i+1,count,delay,populated)-100
        if i%3==0 and (folder/"automatic.txt").exists():
            tick=native.trip_tick(i,count,delay,populated)+150
        row=re.search(rf"\[campaign\] frame={tick} player=(\S+)",log)
        require(row,f"Missing hero at {name}")
        point=tuple(map(float,row[1].split(",")))
        require(math.dist(point,pos)<85 and abs(point[2]-pos[2])<24,str((name,pos,point)))
        print(game,name,point,"passed")
    require(next(visits,None) is None,"Unexpected extra destination")
    require(f"stopped after {native.trip_tick(len(expected),count,delay,populated)} frames" in log,"Incomplete replay")
