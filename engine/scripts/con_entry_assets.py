"""Prepare native Kelethin assets for the Reborn campaign menu."""
import math
from pathlib import Path
import random
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import con_scene as con
import con_rooms


def goblin_leader(props, pos):
    # CON picks MBGoblin1..15 at miniboss initialization. Use a local
    # placement seed so reloads agree without changing the pack RNG.
    if props.get("miniboss")=="1" and not props.get("name"):
        rng=random.Random(struct.pack("<3f",*pos))
        props=dict(props,name=f"MBGoblin{rng.randint(1,15)}")
    return "goblinleader1",props


def word(data, at):
    return struct.unpack_from("<I", data, at)[0]


def transplant(world, donor, *, forest=False, layout=None):
    # Preserve the regional loader's header, spatial metadata and placement
    # count. Native rendering replaces the old VIF strips. Keep one valid
    # packet for compatibility while reusing the remaining space for heights.
    table = word(world, 36)
    expected = layout or ((1495588,1959,0x150700,0x79d00,0x137fa0) if forest else
                (454184,342,0x69e00,0x19b00,0x670a0))
    if (len(world), word(world, 0), table, word(world, table), word(world, 100)) != expected:
        raise ValueError("Unsupported host layout")
    for i in range(1, word(world, 0)):
        at = table + 60*i
        world[at:at+8] = world[table:table+8]
        # The guest dispatches on the packet flags (+36). In particular
        # 0x800 expects a named resource with a pointer at +160, not VIF
        # bytes. Keep the decoder paired with the packet even when the
        # first placement itself is a named resource (fire2, watbonus).
        world[at+36:at+40] = world[table+36:table+40]

    grid, count, records = struct.unpack_from("<III", donor, 24)
    lists = word(donor, 120)
    end = grid + 4*word(donor, 16)*word(donor, 20)
    if not (lists < grid < end <= records and records+36*count <= len(donor)):
        raise ValueError("Bad donor grid")
    patches = bytearray(donor[records:records+36*count])
    # Store the larger forest collision table inside the unused host
    # strip payload, past the preserved first packet.
    patch_base = expected[3]+0x1000 if layout else 0x7a300 if forest else 0x40d0
    if len(patches) > (expected[-1] if forest else 0x18b74)-patch_base:
        raise ValueError("Too many patches")
    cursor = ((patch_base+len(patches)+15)&~15) if forest else 0x19f00
    locations = {}

    def emit(data):
        nonlocal cursor
        base = cursor
        cursor = (cursor+len(data)+15) & ~15
        if cursor > expected[-1]:
            raise ValueError("Collision exceeds host allocation")
        world[base:base+len(data)] = data
        return base

    for at in range(0, len(patches), 36):
        src = word(patches, at+12)
        if src not in locations:
            size = 20+2*word(donor, src+8)*word(donor, src+12)
            if src+size > len(donor):
                raise ValueError("Invalid height patch")
            locations[src] = emit(donor[src:src+size])
        struct.pack_into("<I", patches, at+12, locations[src])
    world[patch_base:patch_base+len(patches)] = patches
    world[8:24] = donor[8:24]
    # Fixed WORLDs store the automap as a header and two-byte tiles at
    # +128, often sharing the beginning of the collision lists. The RTA
    # reader copies these into its own 216-wide exploration buffer.
    atlas,rooms=struct.unpack_from("<II",donor,108)
    tiles=word(donor,128)
    if atlas and tiles and not rooms:
        _,_,width,height=struct.unpack_from("<hhHH",donor,tiles)
        size=8+2*width*height
        tex_size=128+16*struct.unpack_from("<H",donor,atlas+6)[0]
        if max(width,height)>216 or tiles+size>len(donor) or atlas+tex_size>len(donor):
            raise ValueError("Invalid fixed automap")
        texture=bytearray(donor[atlas:atlas+tex_size])
        # The donor's 4-bit map uses a dim additive palette. Reborn
        # composites over the world with straight alpha.
        if (texture[4]==0x45 and len(texture)>=288 and word(texture,16)==128
                and word(texture,208)==0x8004 and max(texture[227:288:4])<=32):
            for at in range(227,288,4):
                texture[at]=min(128,texture[at]*5)
        struct.pack_into("<III",world,108,emit(texture),0,0)
        struct.pack_into("<I",world,128,emit(donor[tiles:tiles+size]))
    index = emit(donor[lists:end])
    struct.pack_into("<III", world, 24, index+grid-lists, count, patch_base)
    struct.pack_into("<I", world, 120, index)
    return count


def background_page(source,world,path):
    """Expand static background links into a native render-only page."""
    instances=[]
    models={}
    textures={}
    for i in range(word(world,0)):
        at=word(world,36)+60*i
        flags=word(world,at+36)
        if not flags&2048:continue
        ref=word(world,at)
        if not word(world,ref+172)&8:continue
        def name(p):
            return world[p:p+80].split(b"\0")[0].decode("ascii").lower()
        key=f"bg/data/{name(ref)}.lmp/{name(ref+80)}"
        if key not in models:
            mesh,texture=source.pair(key)
            material=textures.setdefault(texture,len(textures)+1)
            models[key]=material,list(con.assets.model(mesh))
        x,y,z,_,c,s=struct.unpack_from("<iiiHhh",world,at+40)
        if flags&1:
            u,v=(-1 if c&1 else 1),(-1 if c&2 else 1)
            matrix=(0,v,u,0) if c&4 else (u,0,0,v)
        else:
            sign=-1 if flags&64 else 1
            matrix=c/32767,-sign*s/32767,s/32767,sign*c/32767
        instances.append((key,matrix,(x/4,y/4,z/4)))
    if not instances:return
    with path.open("wb") as out:
        out.write(b"CAR1")
        con.assets.put(out,0,len(textures))
        for texture in textures:
            con.assets.blob(out,texture)
            con.assets.put(out,1,0)
        for key,(a,b,c,d),(x,y,z) in instances:
            material,strips=models[key]
            for strip in strips:
                points=[(a*u+b*v+x,c*u+d*v+y,h+z) for u,v,h in strip["positions"]]
                normals=[(a*u+b*v,c*u+d*v,h) for u,v,h in strip["normals"]]
                con.assets.write_strip(out,dict(strip,positions=points,normals=normals),material)
        con.assets.put(out,0)


def presentation_assets(host,source,folder,network,*,counters_only=False):
    """Bind the campaign presentation to authored world, script and NPC records."""
    from con_slots import SLOTS
    from con_story import Script
    path="bg/data/bust.lmp"
    controls={n:host.read(*v) for n,v in host.entries(path).items() if not n.startswith("bust_")}
    images=source.entries(path)
    talks={}
    for location,slot in {"kelethin":"hub",**SLOTS}.items():
        world=network.areas[location].world
        if not counters_only and not network.plans[location].transforms:
            background_page(source,source.world(world),folder/f"background-{slot}.car")
        key=source.index["worlds"][world][0][0]
        entries=source.entries(key)
        script=Script(source.read(*entries["script.scr"]))
        names={n.decode("ascii").lower() for n in re.findall(rb"bust_\w+\.tex",script.strings,re.I)}
        if names:
            files={n:source.read(*images[n]) for n in names}
            (folder/f"bust-{slot}.lmp").write_bytes(pack_lump(controls|files,host.archives[path][1]))
        if counters_only:continue
        for kind,_,_,props in con.objects(source.read(*entries["objects.ob"])):
            if kind!="NPC" or not props.get("name"):continue
            name=props["name"].lower()
            archive=props.get("lumpname",name).lower()+".lmp"
            bank="bg/data/"+archive
            if name+".dbin" not in entries or bank not in source.archives:continue
            clip=props.get("talkname","talk").lower()+".anm"
            resource=source.entries(bank).get(clip)
            if not resource:continue
            rows=source.read(*entries[name+".dbin"])
            for offset in range(0,len(rows)-1095,1096):
                keys=rows[offset+33:offset+65]
                if keys[16]:talks[name,archive,keys]=resource

    if counters_only:return
    with (folder/"talk.bin").open("wb") as out:
        for (name,archive,keys),resource in sorted(talks.items()):
            clip=source.read(*resource)
            out.write(struct.pack("<32s32s32sI",name.encode(),archive.encode(),keys,len(clip)))
            out.write(clip)


def native_torches(objects):
    """Keep decorative Torch positions for Reborn without guest actor creation."""
    count, pool = struct.unpack_from("<II", objects)
    records = bytearray()
    lights = bytearray()
    at = 8
    for _ in range(count):
        key, size = struct.unpack_from("<IH", objects, at)
        if size < 24 or at+size > pool or pool+key >= len(objects):
            raise ValueError("Invalid campaign object")
        if objects.startswith(b"Torch\0", pool+key):
            lights.extend(objects[at+8:at+20])
        else:
            records.extend(objects[at:at+size])
        at += size
    if at != pool:
        raise ValueError("Invalid campaign object pool")
    if not lights:
        return objects
    # Preserve all remaining record and string offsets relative to the pool.
    # rta_terrain.hpp reads the packed float triples and footer separately.
    n = len(lights)//12
    return (struct.pack("<II", count-n, 8+len(records)) + records +
            objects[pool:] + lights + struct.pack("<I4s", n, b"CTF1"))


def pack_lump(files, capacity, world_name="fay1.world", world_at=15616, *, guest_torches=False):
    """Build the host's sorted, 128-byte aligned LMP directory."""
    # The authored opening packs rely on the original actor creation order
    # for spawn scatter. Generated populations use native lights instead.
    if not guest_torches and "objects.ob" in files:
        files = {**files, "objects.ob": native_torches(files["objects.ob"])}
    names = sorted(files)
    data = bytearray(capacity)
    struct.pack_into("<I",data,0,len(names))
    pos = 16 + 12*len(names)  # include the empty directory terminator
    payload = pos + sum(len(name)+1 for name in names)
    limit = 117248 if "hub.world" in files else capacity
    # Give each dialogue its own storage in the retired VIF range between the
    # last transplanted grid cell and the preserved host metadata.
    forest = files.get(world_name)
    if forest is not None:
        if payload>world_at or world_at+len(forest)>capacity or (world_name=="fay1.world" and names[0]!=world_name):
            raise ValueError("Bad forest WORLD placement")
        payload = world_at+word(forest,24)+4*word(forest,16)*word(forest,20)
        limit = world_at+word(forest,100)
        data[world_at:world_at+len(forest)] = forest
    for i,name in enumerate(names):
        member = files[name]
        offset = (payload+127) & ~127
        if name==world_name:
            offset=world_at
        if name=="hub.world":
            offset = 117248
            if payload > offset or len(member)!=454184:
                raise ValueError("Bad WORLD placement")
        if name not in ("hub.world",world_name) and offset+len(member)>limit:
            raise ValueError("Level directory exceeds trial allocation")
        if offset+len(member)>capacity:
            raise ValueError("Lump exceeds trial allocation")
        struct.pack_into("<III",data,4+12*i,pos,offset,len(member))
        data[pos:pos+len(name)] = name.encode("ascii")
        pos += len(name)+1
        if name!=world_name:
            data[offset:offset+len(member)] = member
            if name!="hub.world":
                payload=offset+len(member)
    return data


# Exact actor identifiers from both CON discs. Only registered variants
# are emitted. Keep unresolved actors visible to the campaign audit.
FAMILIES={
    "goblin":"goblinrecruit goblinsoldier goblinleader goblinleader1 goblinarcher goblinshaman",
    "woodelf":"woodelfspear woodelfarcher woodelfsoldier",
    "orc":"orcrecruit orcsoldier orcarcher orcshaman",
    "mummy":"mummyeso mummyesh mummytso mummytsh mummydsh mummydesertsoldier",
    "skeleton":"skeletonred skeletonblue skeletonbow skeletonaxe skeletonsworddhw skeletonswordohw",
    "maledarkelf":"maledarkelfarcher maledarkelfassassin maledarkelfstar maledarkelfknight maledarkelfspear maledarkelfsoldier",
    "femaledarkelf":"femaledarkelfsoldier femaledarkelfnecro",
}
ACTORS={key:key for key in """cthulu ant ghoul skeleton snobadge maledarkelf scorpion femaledarkelf
    firebeetle badger ulthork barrel vampire cyclopsgrey demon froglock seamonster
    ghulblue bbeetle chest chestcav gold lavamonster lbeetle watskel orc powderkeg blackwidow""".split()}
ACTORS.update((key,base) for base,variants in FAMILIES.items() for key in variants.split())
ALIASES={"goblin":"goblinrecruit","cyclopsgreygrey":"cyclopsgrey","mummydso":"mummydesertsoldier"}
CONTAINERS={"gobchest":"gobchest","faychest":"faychest","coldbox":"coldbox",
            "dt_chest":"destprop","dt_pota":"destprop","dt_potb":"destprop",
            "boxafay":"boxafay","boxbfay":"boxbfay"}


CONTAINERS.update({name:name for name in """cavchest baskcold giachest weaprack gothpot1 gothpot2
    greenpot venchest lavakeg cauldron ocechest schest vaseweb deathweb""".split()})
SPAWNERS={"MSpawn","MSpawnMix","MSpawnBarrels","MSpawnTreasure"}


def actor_binding(entry):
    if entry.startswith("(") and entry.endswith(")"):
        name,*fields=entry[1:-1].split(";")
        props={}
        for field in fields:
            key,sep,value=field.partition("=")
            if not sep or key in props or key not in ("lumpname","autochest","autocontainer",
                    "breakable","immovable","radius","clearradius"):
                raise ValueError("Invalid generated container field "+field)
            props[key]=value
        if name not in CONTAINERS or props.get("lumpname")!=CONTAINERS[name]:
            raise ValueError("Unknown generated container "+name)
        return name,props
    name=entry.removesuffix("-ao").removesuffix("-o")
    name=ALIASES.get(name,name)
    if name in ("fish1","fish2","fish3"):
        return name,dict(critter="1",lumpname="fish",movename="swim1",fleename="swim2")
    if name=="bat":return name,{"critter":"1"}
    if name not in ACTORS:raise ValueError("Unmapped CON actor "+name)
    return name,{}


def spawn_spec(props):
    total,*types=props["type"].split(",")
    if not types or len(types)!=int(total):raise ValueError("Invalid spawn type count")
    chance=float(props.get("chance","1"))
    low,high=sorted((int(props["countmin"]),int(props["countmax"])))
    if not 0<=chance<=1 or not 1<=low<=high<=16:
        raise ValueError("Invalid spawn probability or group size")
    return types,chance,low,high


def generated_objects(props,xyz,angle,rng):
    types,chance,low,high=spawn_spec(props)
    bindings={entry:actor_binding(entry) for entry in types}
    if rng.random()>=chance:return
    count=rng.randint(low,high)
    primary=rng.choice(types)
    for i in range(count):
        entry=types[-1] if props.get("multitype")=="1" and i==0 else primary
        if i and entry.endswith("-ao"):entry=types[0]
        kind,fields=bindings[entry]
        radius=min(float(props["radius"]),24) if count>1 else 0
        a=angle+i*math.tau/count
        dx,dy=radius*math.cos(a),radius*math.sin(a)
        if "line" in props and count>1:
            distance=float(props["line"])*(i/(count-1)-.5)
            dx,dy=distance*math.cos(angle),distance*math.sin(angle)
        yield kind,(xyz[0]+dx,xyz[1]+dy,xyz[2]),angle,dict(fields)


def encounter(props,xyz,angle,rng):
    for name,pos,_,fields in generated_objects(props,xyz,angle,rng):
        if fields:raise ValueError("Generated object requires placement fields")
        yield name,pos


def redirect_lift(script, destination, alias):
    # Only translate the one destination string in the SCR data section.
    # The quest predicate and the original newWorld call remain native.
    from con_story import Script
    decoded = Script(script)
    original = destination.encode("ascii")+b"\0"
    at = decoded.strings.find(original)
    if (decoded.strings.count(original)!=1 or len(alias)>=len(original) or
            (at>0 and decoded.strings[at-1]!=0)):
        raise ValueError("Unexpected lift destination")
    data = decoded.strings.replace(original,alias.encode("ascii").ljust(len(original),b"\0"))
    start = 96+word(script,96+16)
    return script[:start]+b"".join(data[i:i+4][::-1] for i in range(0,len(data),4))+script[start+len(data):]


def guard_leader_scene(script):
    """Keep the native leader scene from retriggering on the hero's return."""
    from con_story import Script
    s = Script(script)
    gate = s.exports["if4cfb"]
    leader = s.exports["cutScene15b6"]
    start = min(gate,leader)
    end = s.exports["start"]
    if (end-start!=288 or s.string(s.ops[leader+28][1])!="we_scene1b" or
            s.string(s.ops[gate+28][1])!="we_firstcut"):
        raise ValueError("Unexpected forest trigger layout")
    # Recover 84 bytes of LINE metadata from the adjacent callbacks. Both
    # editions use the same instructions but the original order differs.
    result = bytearray(script)
    code = 96+word(script,108)
    cursor = start
    table = 96+word(script,132)
    for name,entry in (("if4cfb",gate),("cutScene15b6",leader)):
        struct.pack_into("<I",result,table+24*list(s.exports).index(name),cursor)
        body = []
        for pc,(op,arg,nxt) in s.ops.items():
            if pc<entry or op==125:
                continue
            body.extend(struct.unpack_from("<"+"I"*((nxt-pc)//4),script,code+pc))
            if op==48:
                break
        if entry==leader:
            key = s.ops[leader+28][1]
            body[1:1] = [39,key,39,4,123,s.imports.index("getv"),44,8,84,53,0,
                         39,1,39,key,39,8,123,s.imports.index("setv"),44,12]
        if body[9:11]!=[84,53] or body[-2:]!=[89,48]:
            raise ValueError("Unexpected forest branch")
        body[11] = cursor+4*(len(body)-2)
        struct.pack_into("<"+"I"*len(body),result,code+cursor,*body)
        cursor+=4*len(body)
    if cursor!=end:
        raise ValueError("Forest callback size changed")
    Script(result)
    return result


def encode_objects(placements):
    pool = bytearray(b"\0")
    offsets = {}
    def intern(value):
        if value not in offsets:
            offsets[value]=len(pool)
            pool.extend(value.encode("ascii")+b"\0")
        return offsets[value]
    records = bytearray()
    count = 0
    def place(kind,pos,angle,props):
        nonlocal count
        pairs=[(k,v) for k,value in props.items()
               for v in (value if kind=="Line" and k=="p" and isinstance(value,list) else [value])]
        records.extend(struct.pack("<IHH3f",intern(kind),24+4*len(pairs),
                                   round(angle*65536/math.tau)%65536,*pos))
        for name,value in pairs:
            records.extend(struct.pack("<I",intern(name+"="+value)))
        records.extend(bytes(4))
        count+=1

    for row in placements:place(*row)
    objects = struct.pack("<II",count,8+len(records))+records+pool
    list(con.objects(objects))
    return objects


def prepare_caves(host,source,folder,*,reuse=()):
    from functools import partial
    from con_caves import SLOTS, LAYOUTS, placements
    from con_forest import collision, terrain
    key=source.index['worlds']['goblin1'][0][0]
    entries=source.entries(key)
    rows=list(con.objects(source.read(*entries['objects.ob'])))
    script=redirect_lift(source.read(*entries['script.scr']),'faydark1','fay1')
    donor=source.world('goblin1')
    for i,slot in enumerate(SLOTS):
        area=con_rooms.Rooms(source,f"goblin1_f{i}",rows)
        rooms=area.resolve().transforms
        start,size=host.archives[f'bg/data/{slot}.gob/{slot}.lmp']
        capacity,offset,layout=LAYOUTS[i]
        if start%2048 or size!=capacity:raise ValueError('Unknown cave slot '+slot)
        world=bytearray(host.read(start+offset,layout[0]))
        grid=collision(donor,rooms,(-11,-20,35,49))
        transplant(world,grid,forest=True,layout=layout)
        actors=list(placements(area.placed(rooms),i,generated_objects))
        arrivals=list(con_rooms.entries(actors))
        con_rooms.select(arrivals,SLOTS[i-1] if i else 'fay1')
        if i<2:con_rooms.select(arrivals,SLOTS[i+1])
        if len(arrivals)!=(2 if i<2 else 1):
            raise ValueError('Missing cave arrival '+slot)
        name=slot+'.world'
        files={name:world,'objects.ob':encode_objects(actors),'script.scr':script,
               'ntsc_dialog.bin':bytes(68),'pal_en_dialog.bin':bytes(68)}
        (folder/(slot+'.bin')).write_bytes(struct.pack('<I',start//2048)+pack_lump(files,size,name,offset))
        if slot+'.caq' not in reuse:
            with (folder/(slot+'.caq')).open('wb') as out:
                con.assets.build(source,'world/goblin1',out,vq=True,
                                     assembly=partial(terrain,rooms=rooms,area='goblin1'))


def forest_area(host,source,folder,*,campaign=False,net=None,reuse=()):
    if campaign:
        import con_campaign
        # PAL names the caves explicitly. NTSC resolves dynamic stairs.
        # Use the same paired route for both the trigger and the return.
        markers={net.arrival(e).position:con_campaign.SLOTS[e.source] for e in net.edges
                 if e.target=="faydark1" and e.source.startswith("goblin1a_")}
        entrances={e.position:con_campaign.SLOTS[e.target] for e in net.edges
                   if e.source=="faydark1" and e.target.startswith("goblin1a_")}
        if len(markers)!=3 or set(markers.values())!=set(entrances.values()):
            raise ValueError("Incomplete Lesser Faydark tunnel routes")
    key = source.index["worlds"]["faydark1"][0][0]
    entries = source.entries(key)
    raw = source.read(*entries["objects.ob"])
    rows = list(con.objects(raw))
    import con_forest
    area=con_rooms.Rooms(source,"faydark1",rows)
    from functools import partial
    rooms=area.resolve().transforms
    rows=area.placed(rooms)
    rows.sort(key=lambda row:(row[0],*row[1]))
    rng = random.Random(1)
    lift, = [p for k,p,_,v in rows if k=="PushTrigger" and v.get("icon")=="laddup"]
    spawn=con_rooms.select(con_rooms.entries(rows),"kelethin").position
    if math.dist(lift,spawn)>180 or math.dist(spawn,(2232,1489,-120))>2:
        raise ValueError("Unexpected Faydark lift alignment")
    placements=[]
    def place(*row):placements.append(row)
    container_rng = random.Random(1)  # Do not perturb combat spawns.
    # Resolve guard IDs after the WORLD in the sorted forest directory.
    aliases = {"duirnas":"guirnas","elgoain":"glgoain"}
    for kind,pos,angle,props in rows:
        if kind in SPAWNERS and "type" in props:
            stream=container_rng if "(" in props["type"] else rng
            placements.extend(generated_objects(props,pos,angle,stream))
        elif kind=="NPC":
            place(kind,pos,angle,dict(props,name=aliases.get(props["name"],props["name"])))
        elif kind=="GoblinLeader1":
            kind,props=goblin_leader(props,pos)
            place(kind,pos,angle,props)
        elif (kind=="Trigger" and props.get("t") in ("if4cfb","cutScene15b6") or
              kind=="TriggerParams" and props.get("ononly")=="1" or
              kind=="Badger" and props.get("wait")=="1" or
              kind=="Blocker" and props.get("name") in ("fay2block","we_scene1.cut","we_scene1b.cut") or
              kind=="WoodElfArcher" and props.get("name")=="cutarch" or
              kind=="GoblinRecruit" and props.get("wait")=="1" and pos[1]<0):
            place(kind,pos,angle,props)
        elif kind=="PushTrigger" and props.get("action")=="newWorldffe4":
            if props.get("key")!="returnebd7":
                raise ValueError("Missing goblin leader gate")
            props=dict(props,radius="86")
            props.pop("orientation",None)
            place(kind,pos,angle,props)
        elif campaign and kind=="PushTrigger" and tuple(pos) in entrances:
            place(kind,pos,angle,dict(props,level=entrances[tuple(pos)]))
        elif campaign and kind=="Player1" and tuple(pos) in markers:
            place(kind,pos,angle,{"from":markers[tuple(pos)]})
        elif campaign and kind=="Player1" and props.get("from")=="faydark2":
            place(kind,pos,angle,{"from":"fay2"})
        elif campaign and (props.get("action")=="newWorld7ada" or props.get("t")=="newWorld7ada"):
            place(kind,pos,angle,props)
        elif kind=="Player1" and props.get("from")=="goblin1_f0":
            place(kind,pos,angle,{"from":"inmine1"})
        elif kind=="PushTrigger" and pos==lift:
            props=dict(props,radius="86")
            props.pop("orientation",None)
            place(kind,pos,angle,props)
        elif kind=="Player1" and tuple(pos)==spawn:
            place(kind,pos,angle,{"from":"hub","default":"1"})
        elif "Light" in kind or kind in {"clearColor","Torch","faytree","Savepoint","Portal","gobchest"}:
            place(kind,pos,angle,props)
    objects=encode_objects(placements)
    start,size = host.archives["bg/data/fay1.gob/fay1.lmp"]
    if start%2048 or size!=1543668:
        raise ValueError("Unknown forest host archive")
    archive = host.read(start,size)
    world = bytearray(archive[15616:15616+1495588])
    donor = source.world("faydark1")
    transplant(world,con_forest.collision(donor,rooms) if rooms else donor,forest=True)
    files = {"fay1.world":world,"objects.ob":objects,
             "script.scr":redirect_lift(source.read(*entries["script.scr"]),"kelethin","hub"),
             "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)}
    for kind,_,_,props in rows:
        if kind=="NPC":
            name=props["name"]+".dbin"
            files[aliases.get(props["name"],props["name"])+".dbin"]=source.read(*entries[name])
    for name in ("we_scene1.cut","we_scene1.dbin","we_scene1b.cut"):
        files[name]=source.read(*entries[name])
    from con_story import Script
    script = redirect_lift(files["script.scr"],"goblin1_f0","inmine1")
    if campaign:script=redirect_lift(script,"faydark2","fay2")
    strings = Script(script).strings
    for old,new in aliases.items():
        if old.encode() not in strings.split(b"\0") or len(old)!=len(new):
            raise ValueError("Unexpected guard dialogue reference")
        strings=strings.replace(old.encode()+b"\0",new.encode()+b"\0")
        files["we_scene1.dbin"]=files["we_scene1.dbin"].replace(old.encode()+b"\0",new.encode()+b"\0")
    start_data = 96+word(script,112)
    files["script.scr"] = (script[:start_data]+b"".join(strings[i:i+4][::-1] for i in range(0,len(strings),4))
                           +script[start_data+len(strings):])
    files["script.scr"] = guard_leader_scene(files["script.scr"])
    (folder/"faydark.bin").write_bytes(struct.pack("<I",start//2048)+pack_lump(files,size,guest_torches=True))
    if "faydark.caq" not in reuse:
        with (folder/"faydark.caq").open("wb") as out:
            con.assets.build(source,"world/faydark1",out,vq=True,assembly=partial(con_forest.terrain,rooms=rooms) if rooms else None)


def village_objects(raw, arrival="village", *, spawn_group=encounter):
    # Keep all property offsets relative to the original pool. The game owns
    # AI, health, attacks, drops and the original init/death script callbacks.
    pool = bytearray(raw[word(raw,4):])
    pool = pool.replace(b"from=faydark1\0",b"from=fay1\0".ljust(14,b"\0"))
    rng = random.Random(1)
    types = {}
    starts = {}
    records = bytearray()
    count = 0
    at = 8
    for kind,pos,angle,props in con.objects(raw):
        size = struct.unpack_from("<H",raw,at+4)[0]
        if kind=="MSpawn":
            if props["type"]=="2,goblinrecruit,goblinsoldier" and "patrol" not in starts:
                # Enter between the patrol and the allied soldiers so a
                # level-one test character is not surrounded on load.
                starts["patrol"]=(pos[0],pos[1]+165,pos[2]+1)
            fields = [word(raw,i) for i in range(at+20,at+size,4)]
            callbacks = [f for f in fields if f and pool.startswith((b"initscript=",b"deathscript="),f)]
            for name,xyz in spawn_group(props,pos,angle,rng):
                if name not in types:
                    types[name]=len(pool)
                    pool.extend(name.encode("ascii")+b"\0")
                records.extend(struct.pack("<IHH3f",types[name],24+4*len(callbacks),
                                           round(angle*65536/math.tau),*xyz))
                for f in callbacks:
                    records.extend(struct.pack("<I",f))
                records.extend(bytes(4))
                count+=1
        if kind=="Savepoint" and 600<pos[1]<700:
            starts["checkpoint"]=(round(pos[0]),round(pos[1])-41,round(pos[2])+1)
        if kind=="Portal" and props.get("lump")=="jumpgate":
            starts["portal"]=(pos[0],pos[1]-66,pos[2]+1)
        if arrival=="baskets" and kind=="kelbask2" and "baskets" not in starts:
            # Stand on the platform between the first two fruit baskets.
            starts["baskets"]=(round(pos[0])+21,round(pos[1])+43,round(pos[2])+1)
        if kind=="NPC" and props["name"]=="we_shopk":
            starts["shop"]=(pos[0],pos[1]-60,pos[2])
        if kind=="Player1" and props.get("from")=="faydark1":
            starts["guard"]=pos
        if kind=="PushTrigger" and props.get("icon")=="ladddown":
            # Match the native RTA lift interaction range on the approach.
            record=bytearray(raw[at:at+size-4])
            record.extend(struct.pack("<II",len(pool),0))
            pool.extend(b"radius=86\0")
            struct.pack_into("<H",record,4,len(record))
            records.extend(record)
            count+=1
        if (kind in {"Player1","NPC","Savepoint","Blocker","clearColor","customVars",
                     "Torch","Lantern","Trigger","Portal"} or "Light" in kind or
                "autoprop" in props or "autocontainer" in props):
            records.extend(raw[at:at+size])
            count += 1
        at += size
    # New games enter from the host's intro. Alias that arrival to the
    # authored default, retaining the original gate and forest arrivals.
    default=con_rooms.select(con_rooms.entries(con.objects(raw)))
    xyz,angle=default.position,default.angle
    starts["village"]=xyz
    xyz=starts[arrival]
    records.extend(struct.pack("<IHH3fII",pool.index(b"Player1\0"),28,
                               round(angle*65536/math.tau),*xyz,len(pool),0))
    result = struct.pack("<II",count+1,8+len(records))+records+pool+b"from=intro\0"
    rows = list(con.objects(result))
    if sum(kind=="NPC" for kind,*_ in rows)!=8 or sum(kind=="Savepoint" for kind,*_ in rows)!=2:
        raise ValueError("Incomplete Kelethin village")
    return result


def village(source, key, world, arrival):
    files = {name:source.read(*extent) for name,extent in source.entries(key).items()
             if name in {"objects.ob","script.scr"} or name.endswith(".dbin")}
    files["objects.ob"] = village_objects(files["objects.ob"],arrival)
    exports,_ = con.campaigns.audit.script(files["script.scr"])
    for kind,_,_,props in con.objects(files["objects.ob"]):
        for field in ("initscript","deathscript"):
            if field in props and props[field] not in exports:
                raise ValueError(f"Missing {kind} callback {props[field]}")
        if kind=="NPC" and (props["dialogscript"] not in exports or props["name"]+".dbin" not in files):
            raise ValueError("Missing NPC dialogue binding")
    files["script.scr"] = redirect_lift(files["script.scr"],"faydark1","fay1")
    files["hub.world"] = world
    # Never address the host's voice bank with donor clip offsets.
    # Keep the native text dialogue and an empty audio index for each host.
    files["pal_en_dialog.bin"] = bytes(68)
    files["ntsc_dialog.bin"] = files["pal_en_dialog.bin"]
    sky = {name:source.read(*extent) for name,extent in
           source.entries(key.rsplit("/",1)[0]+"/dome.lmp").items()}
    spawn=list(con_rooms.select(con_rooms.entries(con.objects(files["objects.ob"])),"intro").position)
    initial = pack_lump(files,0x95800-2048,guest_torches=True) + pack_lump(sky,965248)
    # The host restores defeated actors but resets the CON quest variable.
    # On arrival the guard trigger should restore the flag, not repeat the
    # initial warning. Reuse the donor's setv("ke_goblinQuestDone",1) call.
    from con_story import Script
    script = bytearray(files["script.scr"])
    decoded = Script(script)
    warning = decoded.exports["startDia5b20"]
    setter, = [pc for pc,(op,arg,_) in decoded.ops.items()
               if op==123 and decoded.imports[arg]=="setv" and
               decoded.string(decoded.ops[pc-16][1])=="ke_goblinQuestDone"]
    code = 96+word(script,108)
    if (decoded.ops[warning+60][:2]!=(123,decoded.imports.index("startDialog")) or
            decoded.ops[setter-24][:2]!=(39,1) or decoded.ops[setter+8][:2]!=(44,12)):
        raise ValueError("Unexpected guard warning script")
    # Replace the four pushes, native call and stack cleanup with the
    # three pushes, setv, cleanup and two zero-primary operations.
    script[code+warning+28:code+warning+76] = script[code+setter-24:code+setter+16]+struct.pack("<II",89,89)
    files["script.scr"] = script
    return initial,spawn,pack_lump(files,0x95800-2048,guest_torches=True)


def vocabulary(blob):
    # ASCII keys followed by aligned, nul-terminated UTF-16 values.
    offset = 0
    while offset<len(blob) and blob[offset]:
        end = blob.index(0,offset)
        cursor = (end+2)&~1
        while cursor+2<=len(blob) and blob[cursor:cursor+2]!=b"\0\0":
            cursor += 2
        if cursor+2>len(blob):
            raise ValueError("Truncated game text")
        yield blob[offset:end],blob[offset:cursor+2]
        offset = cursor+2
    if any(blob[offset:]):
        raise ValueError("Unsupported game text layout")


def village_text(host,source,key,*,campaign_bank=None):
    files = source.entries(key)
    from con_story import Script, dialogue_keys
    script = Script(source.read(*files["script.scr"]))
    keys = {props["showname"].encode("ascii") for kind,_,_,props in
            con.objects(source.read(*files["objects.ob"])) if kind=="NPC"}
    for name,extent in files.items():
        if name.endswith(".dbin"):
            keys.update(dialogue_keys(source.read(*extent)))
    bank = host.read(*host.files["bg/data/gtext.lmp"])
    offset,size = struct.unpack_from("<II",bank,8)
    pool = dict(vocabulary(source.read(*source.entries("bg/data/gtext.lmp")["gtext.uni"])))
    keys.update(key for key in script.strings.split(b"\0") if key in pool)
    forest = source.entries(source.index["worlds"]["faydark1"][0][0])
    for name in ("we_scene1.dbin","hathnul.dbin","we_sldr2.dbin"):
        keys.update(dialogue_keys(source.read(*forest[name])))
    keys.update(p["showname"].encode("ascii") for k,_,_,p in
                con.objects(source.read(*forest["objects.ob"])) if k=="NPC")
    keys.update(k for k in Script(source.read(*forest["script.scr"])).strings.split(b"\0") if k in pool)
    caves=source.entries(source.index["worlds"]["goblin1"][0][0])
    keys.update(k for k in Script(source.read(*caves["script.scr"])).strings.split(b"\0") if k in pool)
    keys.update(p[field].encode("ascii") for area in (forest,caves)
                for k,_,_,p in con.objects(source.read(*area["objects.ob"]))
                if k=="PushTrigger" and p.get("action") in ("newWorldffe4","newWorld4471","newWorldae20")
                for field in ("message","lockmessage") if field in p)
    # Only reuse space from exact duplicate rows. Keep conflicting variants
    # in their original order and never override existing Reborn labels.
    rows = list(vocabulary(bank[offset:offset+size]))
    keys.update(f"MBGoblin{i}".encode("ascii") for i in range(1,16))
    keys.update((b"takeele9814",b"itisfa371c",b"rideelecf5f"))
    additions = [pool[k] for k in sorted(keys-set(dict(rows)))]
    # Keep the native hub key for save compatibility. The lookup hook can
    # return the adjacent label without changing the RTA string in memory.
    if b"klt" in dict(rows) or b"hub" not in dict(rows):
        raise ValueError("Unexpected campaign location vocabulary")
    alias = b"klt\0"+"Kelethin\0".encode("utf-16-le")
    values = b"".join(row+(alias if row.startswith(b"hub\0") else b"")
                      for row in dict.fromkeys(row for _,row in rows))+b"".join(additions)
    if campaign_bank is not None:
        # The room packer appends quest labels after the same village entries
        # on both hosts. Keep the new host's base bank and its own offsets.
        previous=campaign_bank.read_bytes()
        start,length=struct.unpack_from("<II",previous,8)
        original=previous[start:start+length]
        boundary=b"".join(additions)
        if not boundary or original.count(boundary)!=1:
            raise ValueError("Cannot locate the shared CON vocabulary")
        labels=list(vocabulary(original.partition(boundary)[2]))
        present=dict(vocabulary(values))
        if not labels or any(pool.get(k)!=row or k in present for k,row in labels):
            raise ValueError("Incompatible CON quest vocabulary")
        values+=b"".join(row for _,row in labels)
    if len(values)+4>size:
        raise ValueError("Kelethin labels exceed shared text allocation")
    print("Added",len(additions),"Kelethin text entries",flush=True)
    return bank[:offset]+values.ljust(size,b"\0")+bank[offset+size:]


def prepare_speech(source, folder, worlds=("kelethin","faydark1"),progress=None):
    """Keep donor voice offsets out of the host disc's stream tables."""
    from con_story import Dialogue, Progress, Room, dialogue_rows
    seen=set()
    with (folder/"speech.bin").open("wb") as out:
        out.write(b"CSP1"+bytes(4))
        for i,world in enumerate(worlds):
            if progress:progress(89+9*i//len(worlds),f"Dialogue {i+1} of {len(worlds)}  /  {world}")
            room=Room(source,world,Progress())
            voices=Dialogue(room)
            for name in sorted(room.entries):
                if not name.endswith(".dbin"):continue
                data=room.read(name)
                for i,row in enumerate(dialogue_rows(data)):
                    # Match the two original fixed fields, including DBIN quotes.
                    pair=data[i*1096+33:i*1096+65]
                    if pair in seen:continue
                    decoded=voices.voice_samples(row.clip.lower())
                    if decoded is None:continue
                    rate,samples=decoded
                    out.write(struct.pack("<32sII",pair,rate,len(samples)))
                    out.write(samples.tobytes())
                    seen.add(pair)
        out.seek(4)
        out.write(struct.pack("<I",len(seen)))


def prepare_music(source, folder):
    """Keep the selected disc's stereo streams compressed and share repeated tracks."""
    import hashlib
    from con_slots import LOCATIONS
    eu=source.index["profile"]=="con-eu"
    rows=[]
    offsets={}
    with (folder/"music.bin").open("wb") as out:
        out.seek(8+16*len(LOCATIONS)*2)
        for location,slot in LOCATIONS.items():
            archive=source.index["worlds"][location.split("_")[0]][0][0]
            index=source.read(*source.entries(archive)[("pal" if eu else "ntsc")+"_dialog.bin"])
            if len(index)%80:raise ValueError("Bad CON audio index")
            names={i:index[i:i+64].split(b"\0")[0].lower() for i in range(0,len(index)-80,80)}
            # Do not start battle or cinematic cues as background music.
            tracks=[i for i,n in names.items() if n.startswith(b"mx_env_")]
            if not tracks:tracks=[i for i,n in names.items() if n.startswith(b"mx_theme_")]
            if len(tracks)>2:raise ValueError("Unexpected CON music playlist")
            for i in tracks:
                bank,size=source.files[archive.split(".gob/")[0]+(".pat" if eu else ".vat")]
                start,rate,flags=struct.unpack_from("<III",index,i+64)
                end=word(index,i+144)
                if not (rate==48000 and flags==1 and start<end<=size and
                        (end-start)%2048==0 and end-start<=8*1024*1024):
                    raise ValueError("Invalid CON music range in "+location)
                data=source.read(bank+start,end-start)
                digest=hashlib.sha256(data).digest()
                if digest not in offsets:
                    offsets[digest]=out.tell()
                    out.write(data)
                rows.append((slot.encode("ascii"),offsets[digest],len(data)))
        if not rows:raise ValueError("Missing CON level music")
        out.seek(0)
        out.write(struct.pack("<4sI",b"CMX1",len(rows)))
        for row in rows:out.write(struct.pack("<8sII",*row))


def prepare(iso, root, folder, arrival="village", *, campaign=False, progress=None, reuse=(), audio_only=False, host_source=None):
    host = con.assets.Disc(iso)
    source = con.Donor(root)
    try:
        net=None
        if campaign:
            if "music.bin" not in reuse:
                if progress:progress(14,"Preparing level music")
                prepare_music(source,folder)
            if audio_only and "speech.bin" in reuse:return
            import con_routes
            net=con_routes.Network(source)
            if audio_only:
                import con_campaign
                con_campaign.pack_speech(net,folder,progress)
                return
        else:prepare_speech(source,folder)
        if progress:progress(15,"Building Goblin Caves and Lesser Faydark")
        prepare_caves(host,source,folder,reuse=reuse)
        forest_area(host,source,folder,campaign=campaign,net=net,reuse=reuse)
        if progress:progress(20,"Building Kelethin and game text")
        start, size = host.archives["bg/data/hub.gob/hub.lmp"]
        if start % 2048 or size != 608592:
            raise ValueError("Unknown host entry")
        archive = bytearray(host.read(start, size))
        world = memoryview(archive)[117248:571432]
        count = transplant(world, source.world("kelethin"))
        key = source.index["worlds"]["kelethin"][0][0]
        archive,spawn,cleared = village(source,key,world,arrival)
        if host_source is None:(folder/"return.bin").write_bytes(cleared)
        bank=host_source/"gtext.lmp" if host_source is not None else None
        (folder/"gtext.lmp").write_bytes(village_text(host,source,key,campaign_bank=bank))
        if "kelethin.caq" not in reuse:
            with (folder/"kelethin.caq").open("wb") as out:
                con.assets.build(source,"world/kelethin",out,vq=True)
        (folder/"entry.bin").write_bytes(struct.pack("<I",start//2048)+archive)
        if host_source is not None:
            import con_cthulu, con_superorc
            if progress:progress(75,"Binding actors to this Return to Arms edition")
            (folder/"cthulu.bin").write_bytes(con_cthulu.generate(source,host))
            (folder/"superorc.bin").write_bytes(con_superorc.generate(source,host))
            presentation_assets(host,source,folder,net,counters_only=True)
        elif campaign:
            import con_campaign
            con_campaign.assemble(host,source,folder,net,progress=progress,reuse=reuse)
            presentation_assets(host,source,folder,net)
        print(source.index["profile"], spawn, count, flush=True)
    finally:
        host.file.close()
        source.close()
    return spawn


if __name__ == "__main__":
    root, iso, folder = map(Path,sys.argv[1:])
    if not folder.is_dir() or any(folder.iterdir()):
        sys.exit("Expected an empty Kelethin session directory.")
    prepare(iso,root,folder,campaign=True)
