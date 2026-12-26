"""Populate transformed CON rooms for disposable native gameplay."""
from collections import Counter
import random

import con_entry_assets as stage


# Direct placements appear in both host object sets or actor factories.
DIRECT={"Wraith","Skeletonspear","CloudGiant","AntTough","Cyclops","ArenaBeast","smallspider"}
SPEAKERS={"NPC","Soul","Natasla","GnomeNavigator"}
INTERACTIVE={"trap","DoorSwing","antmaker","BlkWidGenerator"}
EFFECTS={"Torch","Firepot","Campfire","Lantern"}

REGISTERED=DIRECT|SPEAKERS|INTERACTIVE|EFFECTS

# The travel script has no story exports or dialogue table. Never transplant
# callback references, quest rewards or localized string IDs into it.
LOOT={"gold","barrel","chest","chestcav","powderkeg"}
FIELDS=set("""name rawname wakname lumpname vifname idlename movename fleename
    critter autocontainer autochest breakable immovable radius clearradius
    light1 light2 miniboss alias aliasbias generator triggerable autoprop pcount continous p path turnspeed""".split())


def grounded(world):
    """Keep supported placements and repair group scatter at floor edges."""
    from con_travel import surfaces
    patches,sample=surfaces(world)
    def resolve(pos):
        x,y,z=pos
        local=[p for p in patches if p[0]-64<=x<=p[2]+64 and p[1]-64<=y<=p[3]+64]
        for radius in (0,4,8,12,16,24,32,40,48,56,64):
            for dx,dy in ((0,0),) if not radius else ((1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,1),(1,-1),(-1,-1)):
                a,b=round(x)+radius*dx,round(y)+radius*dy
                floor=sample(local,a,b,z+8)
                if floor is not None and abs(floor-z)<=20:
                    if not radius and abs(floor-z)<9:return pos
                    return a,b,floor
        # A few authored markers are one storey above a single open floor.
        floor=sample(local,round(x),round(y),32000)
        if floor is not None and 0<z-floor<=120:return x,y,floor
        # Underwater ledges can fall a little further below the surface.
        for dx,dy in ((32,0),(-32,0),(0,32),(0,-32)):
            a,b=round(x)+dx,round(y)+dy
            floor=sample(local,a,b,z)
            if floor is not None and 20<z-floor<=32:return a,b,floor
        return None
    return resolve


# Exact additional actor names in the host executable. Registration alone
# does not establish AI or model parity. Keep missing identities visible.
STORY_ACTORS=set("""AntQueen Catapult CloudGiantKing DT_Brazier Innoruuk ItemProp
    Lb_block Minion MummyKing Mummyeliteshaman Mummyelitesoldier OrcLeader1 Rondo
    SpiderQueen UndeadKnight VampireLord WoodElfScout""".split())
STORY_FIELDS=set("""wait deathscript initscript dialogscript script exclamation showname
    shop talkname invulnerable dead homerange pathname dialogoffset dropitem item wings key lockmessage launchvel stagger hide cuthold""".split())


def populate(host,rows,offset,seed=1,world=None,story=False,issues=None):
    def unavailable(reason,kind,pos,props):
        counts[reason]+=1
        if issues is not None:
            issues.append(dict(reason=reason,kind=kind,position=pos,fields=dict(props)))
    combat=random.Random(seed)
    loot=random.Random(seed)
    resolve=grounded(world) if world is not None else None
    actors=[]
    counts=Counter()

    def place(kind,pos,angle,props):
        # Wall-mounted pictures retain their authored height and orientation.
        if resolve and not kind.lower().startswith("gothpic") and (kind.lower() in stage.ACTORS or kind in DIRECT or kind=="NPC"
                        or "autocontainer" in props or "autochest" in props):
            supported=resolve(pos)
            if supported is None:counts["check-floor:"+kind]+=1
            elif supported!=pos:
                pos=supported
                counts["adjusted"]+=1
        point=tuple(x+y for x,y in zip(pos,offset))
        actors.append((kind,point,angle,props))
        if kind in {"boat","boatskeleton","dbridge","eggsac","DT_Brazier","desdoor","UWStair","gothdoor","fayswitch"}:category="interactive"
        elif kind=="Line":category="paths"
        elif kind in SPEAKERS:category="npc"
        elif kind in EFFECTS:category="effects"
        elif kind in INTERACTIVE:category="interactive"
        elif props.get("critter"):category="critters"
        elif "breakable" in props:category="breakables"
        elif "autochest" in props or "autocontainer" in props or kind.lower() in LOOT:category="loot"
        else:category="combat"
        counts[category]+=1

    paths={p["path"].lower() for _,_,_,p in rows if p.get("critter") and "path" in p}
    if story:paths.update(p["name"].lower() for k,_,_,p in rows if k=="Line" and "name" in p)
    bound=set()
    for kind,pos,angle,props in rows:
        if kind!="Line" or props.get("name","").lower() not in paths:continue
        points=props["p"]
        if not isinstance(points,list) or len(points)!=int(props["pcount"]):continue
        def translate(value):
            x,y,z=map(float,value.split(","))
            return f"{x+offset[0]:.6f},{y+offset[1]:.6f},{z+offset[2]:.6f}"
        fields={k:v for k,v in props.items() if k in FIELDS}
        fields["p"]=[translate(s) for s in points]
        place(kind,pos,angle,fields)
        bound.add(props["name"].lower())

    for kind,pos,angle,props in sorted(rows,key=lambda row:(row[0],*row[1])):
        if story and kind in ("boat","boatskeleton"):
            lump=props.get("lump",props.get("lumpname",kind)).lower()
            if "bg/data/"+lump+".lmp" in host.archives:
                place(kind,pos,angle,dict(props))
            else:unavailable("missing:"+lump,kind,pos,props)
            continue
        if story and kind in {"dbridge","eggsac","hateicon","DT_Brazier","desdoor","UWStair","gothdoor","fayswitch"}:
            lump=props.get("lumpname",kind).lower()
            if "bg/data/"+lump+".lmp" in host.archives:
                place(kind,pos,angle,dict(props))
            else:unavailable("missing:"+lump,kind,pos,props)
            continue
        if story and kind=="SuperOrc":
            place(kind,pos,angle,dict(props))
            continue
        if story and kind=="TestLocation" and props.get("deathscript"):
            unavailable("unbound:"+kind,kind,pos,props)
            continue
        if not story and props.get("wait")=="1":
            counts["deferred"]+=1
            continue
        if kind in stage.SPAWNERS:
            if not props:continue
            types,*_=stage.spawn_spec(props)
            missing={"npc","cthulu"}.intersection(types)
            if missing:
                unavailable("unbound:"+",".join(sorted(missing)),kind,pos,props)
                continue
            stream=loot if "(" in props["type"] else combat
            for actor,point,heading,fields in stage.generated_objects(props,pos,angle,stream):
                if story:
                    fields.update({k:v for k,v in props.items() if k in STORY_FIELDS or k in ("name","miniboss")})
                place(actor,point,heading,fields)
            continue
        # The registered leader variant is the same binding used in forest_area.
        if kind=="GoblinLeader1":kind,props=stage.goblin_leader(props,pos)
        if kind=="Goblin":kind="goblinrecruit"
        if props.get("critter") and "path" in props and props["path"].lower() not in bound:
            counts["path-dependent"]+=1
            continue
        if kind=="NPC" or props.get("critter") or props.keys() & {"autochest","autocontainer","breakable"}:
            lump=props.get("lumpname",props.get("name",kind)).lower()
            if "bg/data/"+lump+".lmp" not in host.archives:
                unavailable("missing:"+lump,kind,pos,props)
                continue
        elif kind.lower() not in stage.ACTORS and kind not in REGISTERED and not (story and kind in STORY_ACTORS):
            continue
        fields={k:v for k,v in props.items() if k in FIELDS}
        if story:fields.update({k:v for k,v in props.items() if k in STORY_FIELDS})
        if fields.get("generator") not in (None,"ant","blackwidowpit"):
            raise ValueError("Unverified generator "+fields["generator"])
        place(kind,pos,angle,fields)
    return actors,counts


def verify_encounter(log,name):
    import re
    from rta_campaigns import require
    visit=log.split("[travel] visiting "+name+" pages=")[-1]
    require("[roster] players=1 attachments=" in log and "[campaign] frame=" in visit,
            "Missing active hero")
    hits=set()
    health={}
    for actor,serial,hp,maximum in re.findall(
            r"campaign-actor\] frame=\d+ actor=(\w+) serial=(\d+) hp=([\d.-]+) max=([\d.]+)",visit):
        key=actor,serial,maximum
        if key in health and float(hp)<health[key]:hits.add(key)
        health[key]=float(hp)
    print(name,len(health),"actors",len(hits),"damaged",flush=True)
    require(hits,"No enemy health change in "+name)
