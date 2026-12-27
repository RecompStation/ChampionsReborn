"""Preview the indexed Kelethin scene using a local RTA character rig."""
import argparse
import json
from contextlib import closing
import math
import secrets
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rta_assets as assets
import rta_campaigns as campaigns
import con_story
import con_items
from rta_campaigns import require


def banks(source, path):
    # The directory can span sectors. A payload can precede the last
    # payload in key order, so stop at the lowest payload boundary.
    origin, size = source.files[path]
    raw = source.read(origin, min(size, 1 << 20))
    limit = size
    result = {}
    for i in range(4, len(raw)-11, 12):
        if i+12 > limit:
            break
        key, start, length = struct.unpack_from("<III", raw, i)
        if key == 0xfffffffe or not length:
            break
        require(key not in result and i+12 <= start <= size-length and length >= 64,
                "Bad terrain bank directory")
        limit = min(limit, start)
        result[key] = (origin+start, length)
    return result


class Donor(assets.Disc):
    def __init__(self, root):
        resolver = campaigns.Resolver(root)
        self.gear_fallbacks={}
        self.language="en"
        try:
            self.language=(root/"language.txt").read_text(encoding="ascii").strip()
        except (OSError,UnicodeError):
            pass
        self.index = resolver.index
        self.files = {k: tuple(v[0][1:]) for k, v in self.index["files"].items()}
        self.archives = {k: (self.files[v[0]][0], v[1]) for k, v in self.index["archives"].items()}
        self.file = resolver.path.open("rb")

    def close(self):
        self.file.close()

    def entries(self, key):
        start, members = self.archives[key]
        return {k: (start+v[0][0], v[0][1]) for k, v in members.items()}

    def pair(self,key,texture=None):
        if ".lmp/" in key:
            return super().pair(key,texture)
        cache,family,variant=key.rsplit("/",2)
        folder,_,stem=cache.rpartition("/")
        mesh,image=super().pair(key,texture)
        # CON armour has two independent mesh/UV sets. Swap the whole pair
        # on malformed geometry, never the mesh alone or a different style.
        if stem in ("eqcache","eqcache2"):
            try:
                for _ in assets.model(mesh):pass
            except ValueError as error:
                other="eqcache2" if stem=="eqcache" else "eqcache"
                alternate="/".join((folder or "bg/data",other,family,variant))
                mesh,image=super().pair(alternate)
                for _ in assets.model(mesh):pass
                self.gear_fallbacks[key]=dict(alternate=alternate,reason=str(error))
        # DAT extents are sector-aligned. Bytes after the declared GIF
        # transfer can contain stale commands, even in the final sector.
        units,=struct.unpack_from("<H",image,6)
        start,=struct.unpack_from("<I",image,16)
        end=start+16*units
        require(start==128 and units and end<=len(image),"Bad equipment texture extent")
        return mesh,image[:end]

    def attachment_parent(self,archive,motion):
        """Resolve one omitted terminal joint only with a matching complete bind pose."""
        def skeleton(data):
            n,_,start,bind,tree=struct.unpack_from("<5I",data)
            require(0<n<=64 and bind+8*n<=start<=len(data) and tree+n<=start,
                    "Invalid animation bind pose")
            return [(data[tree+i],data[bind+8*i:bind+8*i+6]) for i in range(n)]
        short=skeleton(motion)
        parents=set()
        for name,extent in self.entries(archive).items():
            if not name.endswith(".anm"):continue
            if struct.unpack("<I",self.read(extent[0],4))[0]!=len(short)+1:continue
            full=skeleton(self.read(*extent))
            if full[:-1]!=short:continue
            depth=full[-1][0]
            parent=next((j for j in reversed(range(len(short))) if short[j][0]<depth),None)
            require(parent is not None and short[parent][0]==depth-1,"Missing attachment parent")
            parents.add(parent)
        require(len(parents)==1,"No unambiguous companion skeleton in "+archive)
        return parents.pop()

    def placement_assets(self,archive,actors):
        """Resolve explicit object resources in the containing regional disc tree."""
        folder=archive.rsplit("/",2)[0]
        members={}
        for kind,_,_,props in actors:
            if "lumpname" not in props:continue
            pack=folder+"/"+props["lumpname"].lower()+".lmp"
            if pack not in members:members[pack]=self.entries(pack)
            mesh=props.get("wakname",kind).lower()
            image=props.get("rawname",kind).lower()
            clips=tuple(props[k].lower() for k in ("idlename","talkname","movename","fleename","followname",
                                                   "attackname","deathname") if k in props)
            if not clips and mesh+".anm" in members[pack]:
                clips=(mesh,)
            for name in (mesh+".vif",image+".tex",*(clip+".anm" for clip in clips)):
                require(name in members[pack],"Missing placement resource "+pack+"/"+name)
            yield pack,mesh,image,clips

    def world(self, name):
        archive, member, _ = self.index["worlds"][name][0]
        return self.read(*self.entries(archive)[member])

    def terrain_pages(self,name,seed=0,*,plan=None,translation=None,closures=()):
        return terrain_pages(self,name,seed,plan=plan,translation=translation,closures=closures)

    def banks(self, name):
        _, _, path = self.index["worlds"][name][0]
        return banks(self, path)


def wall_material(source,banks,batch):
    # Prefer a broad solid surface. Mixed-alpha foliage, decals and fire
    # become cutouts in native-only mode. Uniform low alpha is opaque,
    # matching publishTerrain in rta_terrain.hpp.
    from collections import Counter
    sizes=Counter()
    for start,end,pair,_,_ in batch:
        sizes[pair]+=end-start
    for pair,_ in sizes.most_common():
        bank,entry=pair
        origin,length=banks[bank]
        def pointer(at):
            require(at+4<=length,"Invalid terrain palette pointer")
            return struct.unpack("<I",source.read(origin+at,4))[0]
        base=pointer(pointer(entry+16))
        colors=pointer(base)&65535
        if not 1<=colors<=256 or base+4+4*colors>length:
            continue
        alpha=source.read(origin+base+4,4*colors)[3::4]
        if max(alpha)<32 or min(alpha)>=32:
            return pair
    return sizes.most_common(1)[0][0]


def write_closures(out,closures,material,w,h):
    from con_layout import masonry
    for closure in closures:
        for vertices,faces in masonry(closure):
            assets.put(out,4*len(faces),material,2*len(faces))
            for face in faces:
                a,b,c,d=(vertices[i] for i in face)
                u,v=([q-p for p,q in zip(a,end)] for end in (b,d))
                normal=[u[i-2]*v[i-1]-u[i-1]*v[i-2] for i in range(3)]
                length=math.hypot(*normal)
                normal=[n/length for n in normal]
                for point,s,t in ((a,0,h),(b,0,0),(c,w,0),(d,w,h)):
                    out.write(struct.pack("<8f8s",*point,*normal,s,t,bytes((0,255))))
            for i in range(0,4*len(faces),4):
                out.write(bytes((i,i+1,i+2,i,i+2,i+3)))


def terrain_pages(source,name,seed=0,*,plan=None,translation=None,closures=()):
    """Yield bounded CAQ writers for a complete donor sheet, one variant per sector.

    Pages share WORLD coordinates and have independent material tables.
    Call each writer before requesting the next page to bound peak memory.
    """
    world=source.world(name)
    if plan:
        from con_forest import terrain
        rows,banks=terrain(source,world,assets.records,plan,name)
    else:
        rows=[r for r in assets.records(world) if r[2][1]]
        banks=assets.terrain_banks(rows,source.banks(name),seed)
    if translation:
        dx,dy,dz=translation
        # Strip translations are in mesh space, before the local rotation.
        for i,(start,end,pair,(matrix,(x,y,z)),bounds) in enumerate(rows):
            a,b,c,d=matrix
            det=a*d-b*c
            pos=x+(d*dx-b*dy)/det,y+(a*dy-c*dx)/det,z+dz
            rows[i]=(start,end,pair,(matrix,pos),bounds)
    require(rows,"No textured placements in "+name)
    def writer(batch):
        nonlocal closures
        walls,closures=tuple(closures),()
        def write(out):
            out.write(b"CAQ1")
            assets.blob(out,b"")
            refs=assets.write_terrain(source,out,world,batch,banks)
            if walls:
                # Reuse the dominant surface from this sheet. No extra
                # textures, actors, script identities or terrain pages.
                pair=wall_material(source,banks,batch)
                dimensions=source.read(banks[pair[0]][0]+pair[1],4)
                write_closures(out,walls,refs[pair],*struct.unpack("<HH",dimensions))
            assets.put(out,0)
        return write
    batch=[]
    materials=set()
    sectors=set()
    pixels=0
    for row in rows:
        bank,offset=row[2]
        if row[2] not in materials:
            origin,size=banks[bank]
            require(64<=offset<=size-20 and offset%64==0,"Invalid terrain entry")
            w,h=struct.unpack("<HH",source.read(origin+offset,4))
            require(0<w<=2048 and 0<h<=2048,"Invalid terrain dimensions")
            if batch and (pixels+w*h>32*1024*1024 or len(sectors)>=512 or len(materials)>=4096):
                yield len(batch),writer(batch)
                batch=[]
                materials.clear()
                sectors.clear()
                pixels=0
            sectors.add(bank)
            materials.add(row[2])
            pixels+=w*h
        batch.append(row)
        if len(batch)>=3000:
            yield len(batch),writer(batch)
            batch=[]
            materials.clear()
            sectors.clear()
            pixels=0
    if batch:
        yield len(batch),writer(batch)


def objects(data,*,paths=False):
    campaigns.audit.objects(data)
    _, strings = struct.unpack_from("<II", data)

    def string(key):
        start = strings+key
        require(start < len(data), "Invalid object string")
        return data[start:data.index(b"\0", start)].decode("ascii")

    pos = 8
    while pos < strings:
        key, size, rotation, *xyz = struct.unpack_from("<IHH3f", data, pos)
        props = {}
        for (offset,) in struct.iter_unpack("<I", data[pos+20:pos+size]):
            if offset:
                field, _, value = string(offset).partition("=")
                if paths and field=="p" and string(key)=="Line":
                    props.setdefault(field,[]).append(value)
                    continue
                props[field] = value.strip('"')
        yield string(key), xyz, rotation*math.tau/65536, props
        pos += size


AREAS = ("kelethin", "faydark1", "faydark2")


def avatar(model):
    from rta_motion import MODELS
    prefixes = "bm bf wem wef hem hef em ef dem def vm im".split()
    require(0 <= model < len(prefixes), "Unsupported Reborn character model")
    family = "cloth1" if model in (6,7) else "leth"
    parts = [f"eqcache/{prefixes[model]}_{family}{part}/11"
             for part in ("body","boots","gloves","helmet","leggings")]
    return "bg/data/"+MODELS[model]+".lmp", "+".join(parts)


def encounter(source, host, rows, spawn, out, model=None):
    import rta_content
    # Project the closest mixed patrol toward the lift within the preview crop.
    patrols = [p for k,p,_,v in rows if k=="MSpawn" and
               {"goblinrecruit","goblinsoldier"} <=
               {entry.split("-")[0] for entry in v.get("type","").lower().split(",")}]
    require(patrols, "Missing Faydark patrol")
    marker = min(patrols, key=lambda p: math.dist(spawn,p))
    out.write(struct.pack("<3f", *marker))
    pack = json.loads((assets.ENGINE/"tests/fixtures/packs/nova/manifest.json").read_text())
    skill, = pack["skills"]
    rta_content.skill_row(skill, pack["id"])
    require(skill["id"]=="nova.flame_nova" and skill["template"]=="fireRing"
            and skill.get("shape","ring")=="ring", "Expected Flame Nova")
    assets.put(out, *(skill[key] for key in ("mana","cooldown","power","radius")))
    root = "bg/data/goblin.lmp"
    assets.build(source, root+"/goblin", out, root+"/idlea")
    for clip in ("run","attack1","attack2","hit1","death"):
        assets.blob(out,source.read(*source.entries(root)[clip+".anm"]))
    clips = host.entries(avatar(model or 0)[0])
    actions = ("b_attacka","cyclone1") if model is None else (
        "nw_atakseq1","nw_cast" if "nw_cast.anm" in clips else "cyclone1")
    for clip in actions:
        assets.blob(out,host.read(*clips[clip+".anm"]))


def build(source, host, out, area=0, seed=0, model=None):
    name = AREAS[area]
    archive, _, _ = source.index["worlds"][name][0]
    rows = list(objects(source.read(*source.entries(archive)["objects.ob"])))
    lighting, groups = {}, {}
    # US Faydark archives contain multiple room templates in a single WORLD.
    # Keep the arrival, exit, scenery and collision in the same template.
    starts = sorted(pos for k,pos,_,v in rows if k=="Player1" and
                    (v.get("default")=="1" if area==0 else v.get("from")=="kelethin"))
    if area==2:
        starts = sorted(pos for k,pos,_,_ in rows if k=="Portal")
    require(starts, "Missing arrival marker")
    spawn = starts[(seed >> (area*4))%len(starts)]
    if area==2:
        spawn = [spawn[0], spawn[1]-95, spawn[2]]
    region = (*spawn[:2], 1020, seed) if area else None
    markers = []
    for kind, pos, angle, props in rows:
        if "Light" in kind or kind == "clearColor":
            lighting[kind] = pos
            continue
        if region and max(abs(pos[i]-spawn[i]) for i in (0,1))>region[2]:
            continue
        if kind=="Player1" and not area and props.get("from") in ("gate","faydark1"):
            markers.append((2 if props["from"]=="gate" else 1,*pos,0))
        if kind=="PushTrigger" and props.get("icon") in ("laddup","ladddown") and (
                not area or (area==1 and props["icon"]=="laddup")):
            markers.append((3,*pos,90))
        if kind=="Blocker" and float(props.get("radius",25))>0:
            markers.append((4,*pos,float(props.get("radius",25))))
        if kind=="Trigger" and not area:
            markers.append((5,pos[0]+float(props["w"])/2,pos[1]+float(props["h"])/2,pos[2],90))
        light = 0
        role = 0
        if kind=="Portal" and area!=1:
            lump = mesh = props["lump"]
            clip, role = mesh+"_idle", 1
        elif kind=="faydoor":
            lump = mesh = clip = kind
            role = 2
        elif kind=="gobchest":
            lump = mesh = clip = kind
            role = 3
        elif kind == "NPC" and not area:
            lump = props.get("lumpname", props["name"])
            mesh = props.get("wakname", lump)
            clip = props.get("idlename", mesh+"_idle")
            light = 1
            role = 4
        elif kind == "Savepoint":
            lump, mesh, clip = "savepnt", "savepoint", "float"
            role = 5
        elif "autoprop" in props or "autocontainer" in props:
            lump, mesh = props["lumpname"].lower(), kind.lower()
            if "autocontainer" in props:
                role = 6
            elif kind=="faytree":
                role = 7
            clip = mesh if mesh+".anm" in source.entries("bg/data/"+lump+".lmp") else None
            if props.get("fullbright") == "1":
                light = 2
        else:
            continue
        prefix = "bg/data/"+lump+".lmp/"
        groups.setdefault((prefix+mesh, prefix+clip if clip else None, light,role), []).append((*pos, angle))
    out.write(b"KSN2")
    assets.put(out,area,seed)

    def vector(v):
        out.write(struct.pack("<3f", *v))

    vector(spawn)
    vector(lighting["clearColor"])
    for prefix in ("", "char"):
        for key in ("Ambient_Light", "Directional_Light", "Directional_LightD"):
            vector(lighting[prefix+key])
        for key in ("Directional_Light2", "Directional_LightD2"):
            vector(lighting.get(prefix+key, (0, 0, 0)))
    assets.build(source, "world/"+name, out, vq=True, region=region)
    if not area:
        assets.build(source, "+".join("bg/data/kelethin.gob/dome.lmp/skytop"+c for c in "abcde"), out)
    assets.put(out, len(groups)+1)
    for (key, clip, light, role), placements in groups.items():
        assets.put(out, light, role, len(placements))
        for placement in placements:
            out.write(struct.pack("<4f", *placement))
        assets.build(source, key, out, clip)
    rig, parts = avatar(model or 0)
    stance = "b_" if model is None else "nw_"
    assets.put(out, 1, 8, 1)
    out.write(struct.pack("<4f", *spawn, 0))
    assets.build(host, parts, out, rig+"/"+stance+"idlea")
    assets.blob(out,host.read(*host.entries(rig)[stance+"jog.anm"]))
    assets.put(out,len(markers))
    for marker in markers:
        out.write(struct.pack("<I4f",*marker))
    if area==1:
        encounter(source,host,rows,spawn,out,model)
    elif area==0:
        guard=next(p for k,p,_,v in rows if k=="NPC" and v["name"]=="we_guard")
        out.write(struct.pack("<3f",*guard))
        encounter(source,host,rows,guard,out,model)
        # Match grouped NPC instances to their authored script names.
        speakers={tuple(p):v["name"] for k,p,_,v in rows if k=="NPC"}
        for (_,_,_,role), placements in groups.items():
            if role==4:
                for placement in placements:
                    assets.blob(out,speakers[placement[:3]].encode("ascii"))
    return len(groups), sum(map(len, groups.values()))


def export(root, host_path, output):
    image = campaigns.audit.disc.Image(host_path)
    with closing(image.file), closing(Donor(root)) as source:
        host = campaigns.audit.Survey(image)
        profile = next((name for name, boot in (("rta","slus_209.73"), ("rta-eu-101","sles_530.39"))
                        if boot in host.files), None)
        require(profile, "Expected a US or EU Return to Arms host")
        with output.open("wb") as out:
            groups, instances = build(source, host, out)
        print(profile, source.index["profile"], groups, "model groups,", instances, "instances + host hero")
    return profile, groups, instances


def prepare_walk(root, host_path, path, seed, model=None):
    image = campaigns.audit.disc.Image(host_path)
    with closing(image.file), closing(Donor(root)) as source:
        host = campaigns.audit.Survey(image)
        require("slus_209.73" in host.files or "sles_530.39" in host.files,
                "Expected a US or EU Return to Arms host")
        for area, name in enumerate(AREAS):
            print("Preparing",name,flush=True)
            with (path/f"area{area}.bin").open("wb") as out:
                build(source,host,out,area,seed,model)
        return "rta" if "slus_209.73" in host.files else "rta-eu-101"


def explore(root, host, path, fresh=False, session=None, runner=None):
    profile = campaigns.Resolver(root).index["profile"]
    state = root/"Exploration"/(profile+"-v1.txt")
    previous = state.read_bytes() if not session and state.exists() else None
    story_data=b""
    if session:
        require(session.region==profile,"CON disc changed. Reopen the library.")
        seed=session.seed
        if session.resume:(path/"resume.txt").write_text(session.resume,encoding="ascii")
        (path/"hero.txt").write_text(f"{session.difficulty} {session.level}",encoding="ascii")
    elif fresh or previous is None:
        seed = secrets.randbits(32)
    else:
        header, _, body = previous.partition(b"\n")
        require(header.isdigit() and len(header)<=10 and int(header)<2**32 and body,
                "Invalid exploration record. Use con_scene.py --fresh to start over.")
        seed = int(header)
        walk,_,story_data=body.partition(b"story1 ")
        (path/"resume.txt").write_bytes(walk)
    if runner is not None:
        runner=Path(runner).resolve()
        require(runner.is_file(),"Build the selected Return to Arms edition first.")
        import mmap
        with runner.open("rb") as binary, mmap.mmap(binary.fileno(),0,access=mmap.ACCESS_READ) as image:
            require(image.find(b"avatar.bin")>=0 and image.find(b"trees.txt")>=0 and image.find(b"party-v3")>=0,
                    "Rebuild the selected Return to Arms edition for Kelethin character support.")
    game=prepare_walk(root,host,path,seed,getattr(session,"model",None))
    con_items.installed(assets.ENGINE.parent/"Content",game)
    command = [runner,"--con-play"] if runner else [assets.compile_viewer(path,True),"--explore"]
    progress=session.progress if session else (con_story.Progress.read(story_data) if story_data else con_story.Progress(rng=seed))
    from contextlib import ExitStack
    with ExitStack() as resources:
        donor=resources.enter_context(closing(Donor(root)))
        archive=donor.index["worlds"]["kelethin"][0][0]
        story=con_story.Story(donor,list(objects(donor.read(*donor.entries(archive)["objects.ob"]))),progress)
        if session:session.bind(story.market)
        if runner and hasattr(session,"entry"):
            import con_hero
            library=con_hero.eq.Library(host)
            resources.callback(library.disc.file.close)
            session.party=story.party=con_hero.Party(session,library,story.market,path)
        (path/"name.txt").write_bytes((story.market.character or "Preview").encode("cp1252","replace"))
        (path/"opening.txt").write_text("".join(
            f"{time} {track} {x} {y} {z}\n" for time,kind,track,x,y,z in story.room.timeline("opening")
            if kind==-100 and track in (0,1,2)),encoding="ascii")
        with subprocess.Popen(command,cwd=path,stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE,text=True,encoding="ascii") as process:
            try:
                story.serve(process,path)
            except BaseException:
                process.kill()
                raise
            require(process.wait()==0 and (path/"result.txt").is_file(),
                    "Kelethin stopped without saving. Rebuild the selected RTA edition and try again.")
    result = (path/"result.txt").read_bytes()
    if session:return session.finish(result)
    result+=b"story1 "+json.dumps(vars(progress),sort_keys=True).encode("ascii")+b"\n"
    require((state.read_bytes() if state.exists() else None)==previous,
            "Exploration changed in another window. The newer record was kept.")
    campaigns.atomic(state, str(seed).encode()+b"\n"+result)


def preview(root, host, output=None, frame=0, fresh=False, runner=None):
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp)
        if not output:
            return explore(root, host, path, fresh, runner=runner)
        data = path/"scene.bin"
        export(root, host, data)
        viewer = assets.compile_viewer(path, False)
        subprocess.run([viewer, data, str(frame), "0.2", "0.9", "1", path/"view.ppm"], check=True)
        with output.open("xb") as out:
            out.write((path/"view.ppm").read_bytes())


def universal(root,host,binary,key=None,version=None,build_hash=None):
    import con_saves
    import rta_content as content
    import rta_library as lib
    profile=campaigns.Resolver(root).index["profile"]
    image=campaigns.audit.disc.Image(host)
    with closing(image.file):
        files=campaigns.audit.Survey(image).files
        game=next((g for g,boot in (("rta","slus_209.73"),("rta-eu-101","sles_530.39")) if boot in files),None)
    require(game,"Select a supported Return to Arms ISO.")
    shared=root.parent/"Reborn"
    digest,payload,status=content.launch(assets.ENGINE.parent/"Content",game,shared/"Universal",binary,build_hash)
    con_items.check_packs(payload.encode("ascii"))
    if status=="modified":shared=shared/"Modified"/digest
    library=shared/"Universal"
    with lib.gameplay(digest,payload):
        if not key:
            with lib.locked(library):
                current=lib.pointer(library)
                book=lib.read(library,current)
                require(not current or book["gameplay"]==digest,"Start Return to Arms once to update the library.")
                return dict(version=current,runs=list(con_saves.choices(book)))
        session=con_saves.Session(library,version,key,profile)
        with tempfile.TemporaryDirectory() as folder:
            return explore(root,host,Path(folder),session=session,runner=binary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Launcher Campaigns directory")
    parser.add_argument("host", type=Path, help="Return to Arms ISO")
    parser.add_argument("--output", type=Path, help="Write a PPM instead of opening the viewer")
    parser.add_argument("--frame", type=int, default=0)
    parser.add_argument("--fresh", action="store_true", help="Start a new exploration with a new seed")
    parser.add_argument("--runner",type=Path,help="Installed RTA runner for standalone play")
    parser.add_argument("--binary",type=Path,help="Use the built RTA runner to list universal characters")
    parser.add_argument("--character",nargs=2,metavar=("KEY","VERSION"))
    parser.add_argument("--build-hash")
    args = parser.parse_args()
    if args.binary:
        result=universal(args.root,args.host,args.binary,*(args.character or ()),build_hash=args.build_hash)
        if not args.character:print(json.dumps(result))
        return
    if args.character:parser.error("--character requires --binary")
    preview(args.root, args.host, args.output, args.frame, args.fresh, args.runner)


if __name__ == "__main__":
    main()
