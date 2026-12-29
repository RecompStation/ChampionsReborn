"""Offline Kelethin bridge. Work on detached records until the journey commits."""
from io import BytesIO
import struct
import rta_motion
import rta_pack_art as art
import os

import rta_assets as assets
import rta_equipment as eq
import rta_library as lib
import rta_skill_trees as trees
from rta_motion import WEAPONS
from rta_campaigns import require

SLOTS={2:"weapon",0:"weapon",1:"offhand",3:"shield",4:"chest",9:"gloves",10:"boots",
       11:"helmet",12:"leggings",5:"ring",6:"second ring",7:"neck",14:"earring"}
# Class ability table indices shared by the US and PAL executables.
ABILITIES=({131072:2,64:3,16:4,262144:5},{64:4},{64:3,16:4},{262144:3,64:4},
           {16:2,64:5,512:6},{262144:0,64:1,16:2},{512:3,16:2,64:1})
CLASSES=("Warrior","Cleric","Shadow Knight","Ranger","Wizard","Berserker","Shaman")
XP={"guard":550,"recruit":300,"soldier":400}
PASSIVE={2,9,33,48,53,60,61,63,74,79,81,82,83}
HEAL={19,50,55,68,86}
WARD={51,5,10,12,13,14,15,26,54,62,65,76,78,94,96,97,98,99}
SUMMON={11,90,91}
CREATURES="amphian ant antqueen archer1 beetle bubonian cthulu cyclops cyclops2 dozekar drachnid droid froglock ghoul goblin g_spawn hag innoruuk kobold ldemon minotaur ogre orc raloszek rat rondo samurai sant scorpion sickcyc snobeast spider udk ulthork warboar wraith".split()

def creature(disc,index,skin=None):
    if index==11:
        archive,mesh,bank,clips="skelnorm","skeleton","skelcom",("1_idlea","1_run","1_ataka")
    elif index==90:
        archive,mesh,bank,clips="gooddog","gooddog","gooddog",("idle1","charge","atak_front")
    else:
        require(101<=index<=136,"Unknown summon model")
        archive=mesh=bank=CREATURES[index-101]
        names=[k[:-4] for k in disc.entries(bank+".lmp") if k.endswith(".anm")]
        idle=next(k for k in names if k.startswith("idle"))
        clips=(idle,next((k for k in names if k.startswith(("run","walk"))),idle),
               next((k for k in names if k.startswith(("atak","attack","bite"))),idle))
    model,tex=disc.pair(archive+".lmp/"+mesh)
    anim=disc.entries(bank+".lmp")
    out=BytesIO()
    out.write(b"CAR1")
    assets.blob(out,disc.read(*anim[clips[0]+".anm"]))
    assets.put(out,1)
    skin=skin or {}
    mesh,image,w,h=art.material(skin.get("companion"),skin.get("texture"),tex)
    assets.blob(out,image)
    assets.put(out,1,0)
    for strip in art.strips(mesh,image,tex,w,h,assets.model(model)):
        assets.write_strip(out,strip,1)
    assets.put(out,0)
    for clip in clips[1:]:assets.blob(out,disc.read(*anim[clip+".anm"]))
    return out.getvalue()

CONTROL={39,40,52,23,31,32,36,44,56,58,64,85,88,20,34,49}
DRAIN={59,42}
DOT={4,6,45,80,87,89}
RANGED={1,4,7,8,18,20,21,22,23,31,32,36,37,43,44,45,46,47,56,57,58,66,70,80,85,87,88,89,93,95}
LABELS={4:"Disease Bolt",23:"Shock of Frost",59:"Life Tap",60:"Blunt Weapons",61:"Slashing",
        11:"Summon Skeleton",42:"Harm Touch",89:"Poison Bolt",38:"Ground Pound",53:"Critical Hit",
        48:"Archery",16:"Holy Strike",64:"Stunning Strike",55:"Healing",86:"Shaman Healing"}

def word(h,pos):
    return struct.unpack_from("<I",h,pos)[0]

def affixes(h,gear,overrides=()):
    # Packed equipment has four signed effect records. The spare words in
    # custom items can contain identifiers, never treat those as magnitudes.
    modifiers={}
    for index,slot in SLOTS.items():
        if slot in overrides or slot not in gear or slot in modifiers:continue
        ref=word(h,0x43f0+4*index)
        if ref==0xffffffff:continue
        group,row=divmod(ref,1000)
        start=0x130+group*0x1208
        require(group<3 and row<word(h,start+0x1200) and row<64,"Invalid modifier reference")
        effects={}
        for i in range(start+72*row+36,start+72*row+68,8):
            key,value,high=struct.unpack_from("<HhH",h,i)
            if key==65535:break
            if 21<=key<=24:value=(value+high)//2
            effects[key]=effects.get(key,0)+value
        modifiers[slot]=effects
    return modifiers

def equipment(h,library=None,values=None,appearances=None,skins=None):
    result={}
    for index,slot in SLOTS.items():
        ref=word(h,0x43f0+4*index)
        if ref==0xffffffff:continue
        group,row=divmod(ref,1000)
        start=0x130+group*0x1208
        require(group<3 and row<word(h,start+0x1200),"Invalid equipped item")
        base=struct.unpack_from("<i",h,start+72*row)[0]
        if base<0:
            if not library or base not in library.tables["named"]:continue
            base,stats=library.tables["named"][base]
            if values is not None and slot not in result:values[slot]=stats
        if base<len(eq.content.BASES) and eq.content.BASES[base]:
            if skins is not None and slot not in result:
                at=start+72*row+36
                size=32 if struct.unpack_from("<H",h,at+6)[0]==0x5243 else 16
                skins[slot]=getattr(library,"skins",{}).get((base,bytes(h[at:at+size])),{})
            if appearances is not None and slot not in result:
                # The instance stores a zero-based variation in bits 11..15.
                appearances[slot]=(word(h,start+72*row+8)>>11)&31
            result.setdefault(slot,base)
    return result

ACTIONS={12:"cast",16:"slam",17:"slam",34:"shldbash",38:"quake",41:"cyclone1",
         43:"atakseq1",44:"atakseq1",45:"atakseq1",46:"atakseq1",47:"atakseq1",
         49:"bash",51:"warcry",64:"slam",71:"roar",72:"throw",76:"roar",
         77:"battlecry",78:"bloodlust",84:"cyclone2",93:"atakseq1"}

def outfit(library,h,gear,action="cast",overrides=()):
    """Bake the item sockets into bind space. Preserve the race skeleton for every clip."""
    disc=library.disc
    race=word(h,84)
    prefix=eq.PREFIXES[race]
    archive=eq.MODELS[race]+".lmp"
    motions=disc.entries(archive)
    options=disc.entries("select.lmp")
    def appearance(part,fallback):
        key=prefix+"_"+part
        if key+".vif" not in options:key=prefix+"_"+fallback
        return disc.pair("select.lmp/"+key) if key+".vif" in options else None
    body=appearance("bodyv"+str(h[32]+1),"bodyv1")
    parts=[]
    hidden=0
    appearances={}
    skins={}
    custom={}
    equipped=equipment(h,library,appearances=appearances,skins=skins)
    stance="nw"
    for slot,base in gear.items():
        name=eq.content.BASES[base]
        family=eq.content.family(base)
        if family not in ("armor","weapon","shield","throwing weapon"):continue
        key,variants=library.choices(name).get(prefix,("",[]))
        if not variants:continue
        armor=family=="armor"
        index=appearances[slot] if slot not in overrides and equipped.get(slot)==base else 0
        variant=variants[index] if index<len(variants) else variants[0]
        model,tex=disc.pair(("eqcache" if armor else "wcache")+"/"+key+"/"+str(variant))
        grip=None
        if armor:
            hidden|=word(model,0)
        else:
            socket=model[19]
            if slot=="offhand":socket=1
            grip=library.grip(body[0],prefix,socket)
            if slot=="weapon":stance=WEAPONS.get(library.stances[name],"ohw")
        skin=skins.get(slot) if slot not in overrides and equipped.get(slot)==base else None
        if skin:
            def asset(kind):return skin.get(kind+str(race),skin.get(kind))
            original=tex
            replacement,tex,w,height=art.material(asset("model"),asset("texture"),tex)
            if replacement or tex is not original:
                custom[len(parts)+1]=replacement,tex,original,w,height
        parts.append((model,tex,grip,0))
    if "helmet" not in gear or prefix=="im" or eq.content.BASES[gear["helmet"]].startswith("circlet"):
        for part,style in (("hair",h[33]),("beard",h[34])):
            if style==255:continue
            item=appearance(part+str(style+1)+chr(97+h[35]%3),part+"1a")
            if item:
                hidden|=word(item[0],0)
                parts.append((*item,None,0))
    parts.append((*body,None,hidden))
    def clip(action):
        keys=(stance+"_"+action,"nw_"+action,"ohw_"+action,action)
        def find(entries):
            for key in keys:
                if key+".anm" in entries:
                    data=disc.read(*entries[key+".anm"])
                    if rta_motion.decode(data)[1]:return data
        local=find(motions)
        if local:return local
        # Use the same role donors and target bind pose as the Reborn motion bank.
        female=race in (1,3,5,7,9)
        donor=10 if action in ("battlecry","bloodlust","roar") else (8 if action=="cast" else 0)+int(female)
        source=find(disc.entries(eq.MODELS[donor]+".lmp"))
        if source:
            return rta_motion.transfer(donor,source,race,library.idle(prefix,"ohw"))
        if action not in ("idlea","jog","cast"):return clip("cast")
        raise ValueError("Missing motion "+action)
    out=BytesIO()
    out.write(b"CAR1")
    assets.blob(out,clip("idlea"))
    assets.put(out,len(parts))
    for _,texture,_,_ in parts:
        assets.blob(out,texture)
        assets.put(out,1,0)
    for i,(mesh,_,grip,mask) in enumerate(parts,1):
        strips=eq.visible(mesh,mask) if mask else assets.model(mesh)
        if i in custom:strips=art.strips(*custom[i],strips)
        for strip in strips:
            if grip:eq.attach(strip,grip)
            assets.write_strip(out,strip,i)
    assets.put(out,0)
    for motion in ("jog","atakseq1",action):assets.blob(out,clip(motion))
    return out.getvalue()

class Hero:
    def __init__(self,entry):
        self.h=h=bytearray(lib.decode(entry["record"],lib.HERO))
        self.job=word(h,80)
        require(self.job<7 and word(h,84)<12,"Unknown character class or race")
        self.name=h[:32].split(b"\0")[0].decode("cp1252","replace")
        self.class_id=trees.CLASS_IDS[self.job]
        self.nodes=trees.TREES[self.class_id]
        self.label=CLASSES[self.job]
        self.levels=trees.LEVELS[self.class_id]
        self.extra_points=self.damage_percent=self.critical=0
        self.animations={}
        self.custom={}
        self.text={}
        self.parents={}
        self.sources=list(range(len(self.nodes)))
        self.tag=word(h,19500)
        self.saved=entry.get("con_skill")
        self.gear=equipment(h)
        self.named={}
        self.spells={}
        for i in range(48):
            p=0x4b08+4*i
            sid,rank=struct.unpack_from("<HH",h,p)
            if sid==65535:
                self.end=p
                break
            if rank:self.spells[sid]=p
        else:self.end=None
        self.unspent=entry.get("con_attributes",0)
        require(type(self.unspent)==int and 0<=self.unspent<=240,"Invalid pending points")
        self.selected=entry.get("con_skill")
        if type(self.selected)!=int or self.selected not in self.active():
            self.selected=next(iter(self.active()),None)

    def configure(self,path):
        # Read the installed runner's resolved registry, including imported nodes.
        tag=self.tag
        job=tag&255 if tag>>8==0x434c53 or tag>>16==0x5350 else self.job
        branch=[]
        for line in path.read_text(encoding="utf8").splitlines():
            if line.startswith("class "):
                _,index,base,label=line.split(" ",3)
                if int(index)==job and int(base)==self.job:self.label=label
            elif line.startswith("traits "):
                index,extra,damage,critical=map(int,line.split()[1:])
                if index==job:self.extra_points,self.damage_percent,self.critical=extra,damage,critical
            elif line.startswith("motion "):
                slot,animation=map(int,line.split()[1:])
                self.animations[slot]=("cast","cast","slam","atakseq1","block","evade")[animation]
            elif line.startswith("skill "):
                _,slot,level,cap,passive,title=line.split(" ",5)
                self.custom[int(slot)]=(int(level),int(cap),int(passive),title)
            elif line.startswith("node "):
                index,source,parent,*pairs=map(int,line.split()[1:])
                if index==job:branch.append((source,parent,pairs))
        require(job==self.job or branch,"The saved custom class is unavailable with this installation.")
        legacy=not branch and job==4 and self.custom and not any(
            row.startswith("node ") for row in path.read_text(encoding="utf8").splitlines())
        if legacy:
            branch=[(i,0,[]) for i in range(len(self.nodes))] if self.custom else []
            branch.extend((slot,0,[]) for slot in self.custom)
        if not branch:return
        self.sources=[]
        self.nodes=[]
        self.levels=[]
        for source,parent,pairs in branch:
            if source in self.custom:
                level,_,_,title=self.custom[source]
                node=(source,1,0,0,"",title)
            else:
                donor,index=divmod(source-230,20) if source>=230 else (self.job,source)
                key=trees.CLASS_IDS[donor]
                node=trees.TREES[key][index]
                level=trees.LEVELS[key][index]
            self.sources.append(source)
            self.nodes.append(node)
            self.levels.append(level)
            if not (legacy and source<102):
                self.parents[source]=(parent,list(zip(pairs[::2],pairs[1::2])))
        # Tree order can change between installs. The source slot identifies the action.
        active=self.active()
        self.selected=next((i for i in active if type(self.saved)==int and self.sources[i]==self.saved),
                           next(iter(active),None))

    def eligible(self,i):
        source=self.sources[i]
        if source not in self.parents:
            parent=self.nodes[i][4]
            if parent!="either":return not parent or self.rank(int(parent[1:]))
        else:
            parent,pairs=self.parents[source]
            known={s for j,s in enumerate(self.sources) if self.rank(j)}
            if parent==0:return True
            if parent==372:return any(s in known for s,g in pairs)
            if parent==373:return all(s in known for s,g in pairs)
            if parent==374:
                return all(s in known for s,g in pairs if not g) and all(
                    any(s in known for s,g in pairs if g==group) for group in {g for s,g in pairs if g})
            if parent!=1:return parent-2 in known
        return any(self.rank(j) for j,n in enumerate(self.nodes) if n[0] in (60,61))

    def ability(self,sid):
        return 239+ABILITIES[self.job].get(sid,40+(16,64,512,131072,262144).index(sid))

    def rank(self,index):
        sid,spell,*_=self.nodes[index]
        if spell:
            return word(self.h,self.spells[sid])>>16 if sid in self.spells else 0
        return self.h[self.ability(sid)]

    def active(self):
        return [i for i,(sid,spell,*_) in enumerate(self.nodes)
                if self.rank(i) and ((spell and sid not in PASSIVE and not self.custom.get(sid,(0,0,0))[2]) or (not spell and sid in (16,131072)))]

    def title(self,i):
        sid,spell,_,_,_,key=self.nodes[i]
        if spell and sid in self.custom:return key
        return self.text.get(key.lower()+"_name") or (LABELS.get(sid,key.capitalize()) if spell else key)

    def learn(self,i):
        sid,spell,_,_,parent,_=self.nodes[i]
        h=self.h
        points=word(h,232)
        rank=self.rank(i)
        if not points:return "No skill points remaining."
        if h[88]<self.levels[i]:return "Level requirement not met."
        if not self.eligible(i):return "Learn the prerequisite skills first."
        cap=20 if spell or self.job==0 and sid!=16 else 1 if sid==262144 else 5
        if rank>=self.custom.get(sid,(0,cap))[1]:return "Maximum rank."
        if spell:
            if sid not in self.spells:
                if self.end is None or self.end>=0x4b08+47*4:return "Skill list full."
                self.spells[sid]=self.end
                self.end+=4
                struct.pack_into("<I",h,self.end,0xffffffff)
            struct.pack_into("<HH",h,self.spells[sid],sid,rank+1)
        else:h[self.ability(sid)]=rank+1
        struct.pack_into("<I",h,232,points-1)
        if i in self.active():self.selected=i
        return self.title(i)+" upgraded."

    def reward(self,amount,thresholds):
        h=self.h
        if h[88]>=len(thresholds):return
        total=min(thresholds[-1],word(h,92)+amount)
        struct.pack_into("<I",h,92,total)
        while h[88]<len(thresholds) and total>=thresholds[h[88]]:
            h[88]+=1
            if h[88]>h[89]:
                h[89]=h[88]
                struct.pack_into("<I",h,232,word(h,232)+1+self.extra_points)
                # Preserve the player's allocation decision across visits.
                self.unspent+=3


    def build(self,library,gear,overrides=()):
        strength,intelligence,dexterity,stamina=struct.unpack_from("<4I",self.h,144)
        weapon=gear.get("weapon")
        stats=library.tables["stats"]
        def stats_for(slot,base):
            if slot in self.named and self.gear.get(slot)==base:return self.named[slot]
            return stats[base]
        mods=affixes(self.h,self.gear,overrides)
        def total(key):
            return sum(e.get(key,0) for e in mods.values())
        # Effective attributes at 144 already include stat and set bonuses.
        armor=sum(stats_for(slot,i)[7]*max(0,100+mods.get(slot,{}).get(13,0))//100 for slot,i in gear.items())
        ranged=weapon is not None and stats[weapon][-1]==2 and library.stances[eq.content.BASES[weapon]]==4
        damage=(sum(stats_for("weapon",weapon)[2:4])//2 if weapon is not None else 4)
        damage=damage*max(0,100+total(35)+self.damage_percent)//100
        damage+=sum(total(i) for i in range(21,25))
        damage+=min(20,(dexterity if ranged else strength)//8)
        learned={r[0]:self.rank(i) for i,r in enumerate(self.nodes) if r[1]}
        damage+=learned.get(48,0) if ranged else max(learned.get(60,0),learned.get(61,0))
        armor+=sum(learned.get(i,0) for i in (2,9,63,82,83))
        crit=sum(learned.get(i,0) for i in (33,53,81))
        kind=power=cost=delay=reach=0
        name="Unassigned"
        slot=rank=0
        if self.selected is not None:
            i=self.selected
            sid,spell,*_=self.nodes[i]
            rank=self.rank(i)
            slot=sid if spell else 0
            name=self.title(i)+" "+str(rank)
            if not spell:
                sid=55 if sid==16 else 49
            kind=(2 if sid in HEAL else 3 if sid in WARD else 4 if sid in CONTROL else
                  5 if sid in DRAIN else 6 if sid in DOT else 7 if sid in SUMMON else
                  8 if sid in (35,67) else 1)
            power=9+rank*4+min(intelligence//5,40)
            if sid in (38,41,49,64,84,35,46,93):power+=damage//2
            cost=min(42,4+rank+(6 if kind==7 else 0))
            delay=120 if kind in (2,3,7) else 48
            reach=24 if sid in RANGED or kind==8 else 9
            # Native column meanings vary by action. Only map known quantities.
            columns={v["index"]:v["base"]+int((rank-1)*v["growth100"]/100)
                     for v in library.spells.get(str(sid),())}
            if 4 in columns:cost=max(0,min(90,columns[4]))
            if sid in (1,4,7,16,18,23,34,35,38,43,44,45,47,49,50,55,56,57,58,70,86,95):
                index=1 if sid==95 else 0
                if index in columns:power=max(1,min(7700,columns[index]))
            if sid in (41,46,84) and 0 in columns:
                power=max(1,damage*columns[0]//100)
            if sid in (38,70,95):
                reach=max(1,min(30,columns.get(0 if sid==95 else 1,reach)))
        return (max(1,min(90,damage)),min(18,(armor+stamina//4)//6),max(0,min(30,intelligence//3+total(6))),
                int(ranged),max(0,min(100,crit*2+self.critical+total(29))),kind,power,cost,delay,reach,slot,rank,self.h[88]),name

class Party:
    def __init__(self,session,library,market,path):
        self.session,self.library,self.market,self.path=session,library,market,path
        self.bindings=art.bindings(session.root.parent/"Reborn.assets")
        library.skins=eq.item_art(os.environ.get("RTA_CONTENT_V1","1|"),self.bindings)
        self.lead=Hero(session.entry)
        self.lead.gear=equipment(self.lead.h,library,self.lead.named)
        self.lead.text=eq.skill_text(library.disc)
        library.spells=eq.spell_columns(library.tables["game"])
        self.configured=False
        self.claims=set(market.claimed)
        self.page=""
        self.offset=0
        self.actions=[]
        self.revision=0
        self.last=None
        book=session.book
        self.members={}
        # Only saved teammates, never unrelated imports or another copy of the leader.
        seen={session.entry.get("lineage",session.hero)}
        for run in book["runs"].values():
            if session.hero not in run["party"]:continue
            for key in filter(None,run["party"]):
                entry=book["heroes"][key]
                lineage=entry.get("lineage",key)
                if lineage not in seen:
                    seen.add(lineage)
                    self.members[key]=entry
        self.followers={}
        for key in book.get("con_runs",{}).get(session.key,{}).get("companions",[]):
            if key in self.members and len(self.followers)<3:self.followers[key]=Hero(self.members[key])

    def worn(self):
        gear=self.lead.gear.copy()
        for slot,key in self.market.gear.items():
            item=self.market.catalog[key]
            if item.host is not None:gear[slot]=item.host
            elif key=="conunique.gatorsmashmaul":gear[slot]=eq.content.BASES.index("maul")
        return gear

    def bonuses(self):
        # build() already counts base weapon and armor stats from the worn meshes.
        return 0,0,self.market.bonuses()[2]

    def sync(self):
        if not self.configured:
            self.lead.configure(self.path/"trees.txt")
            for row in (self.path/"trees.txt").read_text(encoding="utf8").splitlines():
                if row.startswith("pet "):
                    _,index,*source=row.split()
                    index=int(index)
                    slot,key=source if source else (0,"")
                    target=self.path/f"summon{int(slot)*1000+index}.bin"
                    if not target.exists():
                        target.write_bytes(creature(self.library.disc,index,self.bindings.get(key)))
            self.configured=True
        h=self.lead.h
        for event in self.market.claimed:
            if event not in self.claims:
                self.lead.reward(XP[event]*self.session.difficulty,self.library.tables["xp"])
                self.claims.add(event)
        self.session.level=h[88]
        self.session.bind(self.market)
        gear=self.worn()
        selected=self.lead.selected
        sid=self.lead.nodes[selected][0] if selected is not None else 0
        action=self.lead.animations.get(sid,ACTIONS.get(sid,"cast"))
        signature=gear.copy(),self.market.gear.copy(),tuple(self.followers),action
        if signature!=self.last:
            (self.path/"avatar.bin").write_bytes(outfit(self.library,h,gear,action,self.market.gear))
            for i,ally in enumerate(self.followers.values()):
                ally.configure(self.path/"trees.txt")
                ally.gear=equipment(ally.h,self.library,ally.named)
                (self.path/f"ally{i}.bin").write_bytes(outfit(self.library,ally.h,ally.gear))
            self.last=signature
            self.revision+=1
        stats,skill=self.lead.build(self.library,gear,self.market.gear)
        support=[(key,*ally.build(self.library,ally.gear)[0][:2]) for key,ally in self.followers.items()]
        caption=f"{self.lead.name}   L{h[88]} {self.lead.label}   |   {skill}"
        learned=[(node[0],self.lead.rank(i)) for i,node in enumerate(self.lead.nodes)
                 if node[1] and self.lead.rank(i)]
        fields=[self.revision,*stats,len(support),len(learned),
                *(value for row in learned+support for value in row)]
        (self.path/"build.txt").write_bytes((" ".join(map(str,fields))+"\n"+caption).encode("cp1252","replace"))

    def save(self):
        s=self.session
        selected=self.lead.selected
        s.entry.update(con_attributes=self.lead.unspent,
                       con_skill=self.lead.sources[selected] if selected is not None else None)
        s.book["con_runs"][s.key]["companions"]=list(self.followers)
        return self.lead.h

    def menu(self,where,notice=""):
        self.page=where
        a=self.lead
        h=a.h
        rows=[]
        level=h[88]
        xp=self.library.tables["xp"]
        target=xp[level] if level<len(xp) else "Max"
        title=f"{a.name}   |   {a.label}   |   Level {level}"
        summary=f"XP {word(h,92)} / {target}     Skill points {word(h,232)}     Attributes {a.unspent}"
        if where=="hero":
            rows=[("Attributes","attributes"),("Equipment","equipment"),("Skills","skills"),
                  ("Party","party"),("Close","close")]
        elif where=="skills":
            for i,node in enumerate(a.nodes):
                label=("* " if i==a.selected else "")+a.title(i)
                rows.append((f"{label}    Rank {a.rank(i)}    Level {a.levels[i]}",("inspect",i)))
        elif where=="inspect":
            i=self.index
            summary=f"{a.title(i)}   Rank {a.rank(i)}   |   Available points {word(h,232)}"
            key=a.nodes[i][-1].lower()
            summary+="   "+a.text.get(key+"_desc",a.text.get(key+"desc",""))[:240]
            if i in a.active():rows.append(("Assign to cast",("select",i)))
            elif a.rank(i):summary+="   |   Passive"
            rows.extend([("Spend one skill point",("learn",i)),("Back","skills")])
        elif where=="attributes":
            for i,label in enumerate(("Strength","Intelligence","Dexterity","Stamina")):
                rows.append((f"{label}    {word(h,144+4*i)}"+("    +" if a.unspent else ""),("raise",i)))
        elif where=="equipment":
            for slot,base in self.worn().items():
                label=self.market.catalog[self.market.gear[slot]].title if slot in self.market.gear else eq.content.BASES[base]
                rows.append((slot.title()+"   "+label,"equipment"))
            rows.append(("Manage campaign gear","bag"))
        elif where=="party":
            summary="Choose up to three saved teammates to follow you. Only the leader earns rewards."
            for key,entry in self.members.items():
                ally=Hero(entry)
                ally.configure(self.path/"trees.txt")
                rows.append((("* " if key in self.followers else "")+f"{ally.name}   L{ally.h[88]} {ally.label}",("toggle",key)))
            if not rows:summary="Solo. Save a local RTA party with this character to unlock companions."
        if where not in ("hero","inspect"):rows.append(("Back","hero"))
        if where in ("skills","party","equipment"):
            rows=rows[self.offset:self.offset+9]+([("Next","next")] if len(rows)>self.offset+9 else [])+([("Previous","prev")] if self.offset else [])
        self.actions=[action for _,action in rows]
        return title,notice or summary,"",[label for label,_ in rows]

    def handle(self,command):
        if command=="hero":
            self.offset=0
            return self.menu("hero")
        if not self.page:return None
        if command=="cancel":
            self.page=""
            return "","","",[]
        require(command.isdigit() and int(command)<len(self.actions),"Invalid character menu action")
        action=self.actions[int(command)]
        if action=="close":
            self.page=""
            return "","","",[]
        if action=="bag":
            self.page=""
            return self.market.menu("inventory")
        if action in ("prev","next"):
            self.offset+=9 if action=="next" else -9
            return self.menu(self.page)
        if isinstance(action,str):
            if self.page!="inspect":self.offset=0
            return self.menu(action)
        op,i=action
        a=self.lead
        if op=="inspect":
            self.index=i
            return self.menu("inspect")
        if op=="select":
            a.selected=i
            return self.menu("skills","Assigned "+a.title(i))
        if op=="learn":return self.menu("inspect",a.learn(i))
        if op=="toggle":
            if i in self.followers:del self.followers[i]
            elif len(self.followers)<3:self.followers[i]=Hero(self.members[i])
            else:return self.menu("party","Party full.")
        if op=="raise" and a.unspent:
            for start in (120,144):
                p=start+4*i
                struct.pack_into("<I",a.h,p,word(a.h,p)+1)
            a.unspent-=1
        return self.menu(self.page)

