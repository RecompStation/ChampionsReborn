"""Bounded Snowblind SCR execution and local dialogue resources for the CON preview."""
import array
import json
import math
import os
import re
import struct
import sys
import wave
import con_items
from dataclasses import dataclass, field

from rta_campaigns import audit, require


def signed(value):
    return (value+2**31) % 2**32-2**31


def cstring(data):
    return data.split(b"\0", 1)[0].decode("ascii").strip('"')


class Script:
    # Byte addresses, 32-bit cells. LINE carries both source line and file.
    bare = {33,34,36,43,46,48,74,78,80,84,89,90,95}
    unary = {1,2,3,4,11,12,15,17,39,40,41,44,49,51,53,54,55,56,61,62,64,
             87,88,91,92,105,109,110,114,123}

    def __init__(self, raw):
        names,self.imports = audit.script(raw)
        b = raw[96:]
        code,data,end = struct.unpack_from("<III", b, 12)
        table = struct.unpack_from("<I", b, 36)[0]
        require(code<=data<=end<=len(b) and not (code|data|end)&3, "Invalid SCR sections")
        self.exports = {name:struct.unpack_from("<I",b,table+24*i)[0] for i,name in enumerate(names)}
        self.strings = b"".join(b[i:i+4][::-1] for i in range(data,end,4))
        self.ops = {}
        pc = 0
        while pc<data-code:
            op, = struct.unpack_from("<I",b,code+pc)
            require(op in self.bare or op in self.unary or op==125, f"Unknown SCR opcode {op}")
            after = pc+(12 if op==125 else 8 if op in self.unary else 4)
            require(after<=data-code, "Truncated SCR")
            arg = struct.unpack_from("<i",b,code+pc+4)[0] if op in self.unary else 0
            if op==123:
                require(0<=arg<len(self.imports), "Unknown native binding")
            self.ops[pc] = op,arg,after
            pc = after
        for target in list(self.exports.values())+[v for op,v,_ in self.ops.values() if 49<=op<=64]:
            require(target in self.ops, "Invalid SCR jump")

    def string(self, address):
        require(0<=address<len(self.strings) and b"\0" in self.strings[address:], "Bad SCR string")
        return cstring(self.strings[address:])

    def execute(self, name, memory, native, budget=None, depth=0):
        require(depth<24 and name in self.exports, f"Invalid SCR entry {name}")
        budget = [20000] if budget is None else budget
        stack,local = [],{}
        pri = alt = 0
        pc = self.exports[name]
        while budget[0]>0:
            budget[0] -= 1
            require(pc in self.ops and len(stack)<=512, "Invalid SCR frame")
            op,x,pc = self.ops[pc]
            if op in (46,125):continue
            if op==48:return pri
            if op==1:pri=memory.get(x,0)
            elif op==2:alt=memory.get(x,0)
            elif op==3:pri=local.get(x,0)
            elif op==4:alt=local.get(x,0)
            elif op==11:pri=x
            elif op==12:alt=x
            elif op==15:memory[x]=pri
            elif op==17:local[x]=pri
            elif op==33:pri=alt
            elif op==34:alt=pri
            elif op==36:stack.append(pri)
            elif op==39:stack.append(x)
            elif op==40:stack.append(memory.get(x,0))
            elif op==41:stack.append(local.get(x,0))
            elif op==43:
                require(stack,"SCR stack underflow")
                alt=stack.pop()
            elif op==44:
                require(x%4==0 and -2048<=x<=len(stack)*4,"Invalid SCR stack adjustment")
                if x>0:del stack[-(x//4):]
                if x<0:stack.extend([0]*(-x//4))
            elif op==49:
                require(stack and stack.pop()==0,"Unsupported local arguments")
                target=next(k for k,v in self.exports.items() if v==x)
                pri=self.execute(target,memory,native,budget,depth+1)
            elif 51<=op<=64:
                if {51:True,53:not pri,54:pri,55:pri==alt,56:pri!=alt,61:pri<alt,
                    62:pri<=alt,64:pri>=alt}[op]:pc=x
            elif op==74:
                require(pri,"SCR division by zero")
                pri,alt=divmod(alt,pri)
            elif op==78:pri+=alt
            elif op==80:pri=alt-pri
            elif op==84:pri=int(not pri)
            elif op==87:pri+=x
            elif op==88:pri*=x
            elif op==89:pri=0
            elif op==90:alt=0
            elif op==91:memory[x]=0
            elif op==92:local[x]=0
            elif op==95:pri=int(pri==alt)
            elif op==105:pri=int(pri==x)
            elif op==109:memory[x]=signed(memory.get(x,0)+1)
            elif op==110:local[x]=signed(local.get(x,0)+1)
            elif op==114:memory[x]=signed(memory.get(x,0)-1)
            elif op==123:
                require(stack and 0<=stack[-1]<=4*(len(stack)-1) and stack[-1]%4==0,
                        "Invalid native arguments")
                args=stack[-2::-1][:stack[-1]//4]
                pri=native(self.imports[x],args,budget,depth)
            pri=signed(pri)
        raise ValueError("SCR instruction limit reached")


@dataclass
class Progress:
    flags: dict = field(default_factory=dict)
    quests: dict = field(default_factory=dict)
    items: dict = field(default_factory=dict)
    gold: int = 30
    potions: int = 0
    market: dict | None = None
    rng: int = 1

    @classmethod
    def read(cls, data):
        state=cls(**json.loads(data))
        require(type(state.flags)==dict and type(state.quests)==dict and type(state.items)==dict and
                all(type(v)==int and v>=0 for v in state.items.values()) and
                all(isinstance(v,int) for v in state.flags.values()) and
                all(isinstance(v,str) for v in state.quests.values()) and
                type(state.gold)==int and 0<=state.gold<=2**31 and
                type(state.potions)==int and 0<=state.potions<=99 and 0<=state.rng<2**32,
                "Invalid exploration story state")
        return state


@dataclass(frozen=True)
class Destination:
    world:str
    suffix:str=""
    shift:int=0
    generation:int|None=None

    def resolve(self,floor=None,prefix="f",instance=0):
        if self.shift:
            require(floor is not None and floor+self.shift>=0,"Invalid floor shift")
            return f"{self.world}_{prefix}{floor+self.shift}"
        if self.generation is not None:
            # Disposable probes use the first numeric instance unless the
            # caller supplies an allocated base. Keep separate from _f0.
            require(instance>=0,"Invalid generated instance")
            return f"{self.world}_{instance}"
        return self.world+self.suffix


def destination(target,current,worlds):
    """Parse authored exits without collapsing named rooms or relative stairs."""
    raw=target.lower()
    dynamic=re.fullmatch(r"!!!dynamicnewworld[(]([a-z0-9]+)_,([0-9]+)[)]",raw)
    shift=re.fullmatch(r"!!!dynamicshift[(](-?1)[)]",raw)
    if dynamic:
        result=Destination(dynamic[1],generation=int(dynamic[2]))
    elif shift:
        result=Destination(current,shift=int(shift[1]))
    else:
        key,sep,suffix=raw.partition("_")
        result=Destination(key,sep+suffix)
    require(result.world in worlds,"Unknown destination "+target)
    return result


class Room:
    # Requests for host services remain observable until the host consumes
    # them. In particular a save request cannot complete itself.
    requests=set("""changeSwoop setInfo showBust addHelpMessage preloadResource startMusic
        endMusic showCompass startWithSwoopDone startAudio startNPCAnim particleMorph
        hornOmen planarSteel printVal givePlayerRandom hitPlayers reapEnemies saveCheckPoint
        loadCheckPoint saveEndConfig saveGame leaveGame setupPlayerSel startPlayerSel
        putPlayersInVehicle entityRideVehicle""".split())

    def __init__(self, donor, world, progress, variant=0):
        self.state=progress
        self.location=world
        world,_,suffix=world.partition("_")
        level=re.fullmatch(r"(f?)([0-9]+)",suffix)
        self.floor=int(level[2]) if level else None
        self.floor_prefix=level[1] if level else ""
        self.instance_base=0
        self.world=world
        self.donor=donor
        archive=donor.index["worlds"][world][variant][0]
        self.archive=archive
        self.entries=donor.entries(archive)
        self.script=Script(self.read("script.scr"))
        self.memory={}
        self.events=[]
        self.dialog=None
        self.store=False
        self.next_world=None
        self.next_destination=None
        self.pending=[]
        self.deferred=[]
        self.cut=None
        self.entities={}
        self.time=0
        self.saved=False
        self.inhibit=False
        self.entrance=None
        self.parameter=None
        self.players=1
        self.paused=False
        self.hidden=False

    def travel_manifest(self,objects):
        """Keep incoming spawn hints distinct from outbound transitions."""
        actors=list(objects)
        arrivals=[]
        portals=[]
        for kind,pos,_,props in actors:
            if kind=="Player1":
                origin=props.get("from")
                key=origin.lower().partition("_")[0] if origin else None
                arrivals.append(dict(origin=origin,position=pos,
                                     world=key if key in self.donor.index["worlds"] else None))
            elif kind=="PortalHurt":
                target=props["destination"]
                key=destination(target,self.world,self.donor.index["worlds"]).world
                portals.append(dict(target=target,world=key,position=pos))
        return dict(travel=list(self.travel_references(actors)),portals=portals,arrivals=arrivals)

    def travel_references(self,objects):
        """Enumerate authored dependencies without executing quest branches.

        Keep exact destination expressions alongside the common world key.
        A reference is not evidence that a player can unlock a route.
        """
        script=self.script
        parameters={}
        for kind,pos,_,props in objects:
            if kind=="PushTrigger" and "level" in props:
                parameters.setdefault(props["action"],[]).append((props["level"],pos))
        functions=sorted((pc,key) for key,pc in script.exports.items())
        entrance=None
        boundaries={pc for pc,_ in functions}|{x for op,x,_ in script.ops.values() if 49<=op<=64}
        for pc,(op,arg,_) in script.ops.items():
            # Carry literal entrance names only through straight-line setup.
            if pc in boundaries or op not in (39,44,123,125):entrance=None
            if op!=123:continue
            native=script.imports[arg]
            if native=="setEntrance":
                entrance=None
                if script.ops.get(pc-16,(None,))[0]==39 and script.ops.get(pc-8,())[:2]==(39,4):
                    entrance=script.string(script.ops[pc-16][1])
                continue
            if native=="setv":continue
            marker,entrance=entrance,None
            if native not in ("newWorld","simpleNewWorld","newWorldAlways","newWorldParameter"):
                continue
            callback=next((key for start,key in reversed(functions) if start<=pc),None)
            if native=="newWorldParameter":
                require(callback in parameters,"Missing level parameter for "+str(callback))
                targets=parameters.pop(callback)
            else:
                require(script.ops[pc-8][:2]==(39,4) and script.ops[pc-16][0]==39,
                        "Unexpected world call in "+self.world)
                targets=[(script.string(script.ops[pc-16][1]),None)]
            for target,pos in targets:
                route=destination(target,self.world,self.donor.index["worlds"])
                yield dict(callback=callback,operation=native,target=target,world=route.world,
                           position=pos,shift=route.shift,generation=route.generation,suffix=route.suffix,
                           entrance=marker)
        require(not parameters,"Unbound level parameter in "+self.world)

    def tick(self):
        if self.paused:return
        self.time+=1
        pending,self.deferred=self.deferred,[]
        budget=[20000]
        for name in pending:self.run(name,budget)

    def read(self, key):
        if self.world=="elfcut" and key=="hatedoor.cut" and key not in self.entries:
            archive=self.donor.index["worlds"]["elfhub"][0][0]
            return self.donor.read(*self.donor.entries(archive)[key])
        return self.donor.read(*self.entries[key])

    def run(self, entry, budget=None, depth=0):
        # Both elfcut scripts call the adjoining hub's missing local export.
        # Resolve this one shared callback with its own string and native tables.
        if self.world=="elfcut" and entry in ("hatedoor","byeShardTrig") and entry not in self.script.exports:
            archive=self.donor.index["worlds"]["elfhub"][0][0]
            script=Script(self.donor.read(*self.donor.entries(archive)["script.scr"]))
            original=self.script
            try:
                self.script=script
                return script.execute(entry,self.memory,self.native,budget,depth)
            finally:
                self.script=original
        return self.script.execute(entry,self.memory,self.native,budget,depth)

    def native(self, name, args, budget, depth):
        s=self.state
        string=self.script.string
        if name=="getRand":
            s.rng=(1664525*s.rng+1013904223)&0xffffffff
            return s.rng>>16
        if name=="dialogRunning":return int(self.dialog is not None)
        if name=="networkMode":return 0
        if name=="gamePaused":return int(self.paused)
        if name=="countPlayersAlive":return self.players
        if name=="getScaledTime":return args[0] if args else self.time
        if name=="saveDone":return int(self.saved)
        if name in ("playerHasItem","countQuestItems"):
            count=s.items.get(string(args[0]),0)
            return int(count>0) if name=="playerHasItem" else count
        if name=="getv":return s.flags.get(string(args[0]),0)
        if name in ("setv","addv"):
            key=string(args[0])
            s.flags[key]=signed(args[1]+(s.flags.get(key,0) if name=="addv" else 0))
        elif name=="addQuest":s.quests[string(args[0])]=string(args[1])
        elif name=="removeQuest":s.quests.pop(string(args[0]),None)
        elif name=="callScript":return self.run(string(args[0]),budget,depth+1)
        elif name=="postAction":self.pending.append(string(args[0]))
        elif name=="addDeferedCall":self.deferred.append(string(args[0]))
        elif name=="startDialog":self.dialog=string(args[0]).lower()
        elif name=="activateStore":self.store=True
        elif name in ("simpleNewWorld","newWorld","newWorldAlways","newWorldParameter"):
            target=self.parameter if name=="newWorldParameter" else string(args[0])
            require(target,"Missing world parameter")
            route=destination(target,self.world,self.donor.index["worlds"])
            self.next_world=route.resolve(self.floor,self.floor_prefix,self.instance_base)
            self.next_destination=route
        elif name=="cutScene":
            self.cut=string(args[0]).lower()
            self.timeline(self.cut)
        elif name=="setEntrance":self.entrance=string(args[0])
        elif name=="setSaveInhibit":self.inhibit=bool(args[0])
        elif name=="hidePlayers":self.hidden=bool(args[0])
        elif name=="givePlayerGold":s.gold+=args[0]
        elif name in ("givePlayerItem","removePlayerItem"):
            key=string(args[0] if name=="givePlayerItem" else args[1])
            change=args[1] if name=="givePlayerItem" else -1
            s.items[key]=max(0,s.items.get(key,0)+change)
        elif name in ("hideMonster","showMonster","deleteMonster","friendly","unFriendly",
                      "moveMonster","followPath","stopFollowingPath","followPlayer",
                      "stopFollowingPlayer","autoPropSetState","trigger","controlVehicle",
                      "holdVehicle","setHitPoints","getHitPoints","countLiveObjects",
                      "closestPlayerDist","objInPlayerTrig"):
            entity=self.entities.setdefault(string(args[0]),{})
            if name=="getHitPoints":return entity.get("hp",0)
            if name=="countLiveObjects":return entity.get("count",0)
            if name=="closestPlayerDist":return entity.get("distance",2**30)
            if name=="objInPlayerTrig":return int(entity.get("inside",False))
            if name=="setHitPoints":entity["hp"]=args[1]
            elif name=="deleteMonster":entity.update(count=0,hp=0,hidden=True)
            elif name in ("hideMonster","showMonster"):entity["hidden"]=name=="hideMonster"
            elif name in ("friendly","unFriendly"):entity["friendly"]=name=="friendly"
            elif name=="moveMonster":entity["marker"]=string(args[1])
            elif name in ("followPlayer","stopFollowingPlayer"):entity["followPlayer"]=name=="followPlayer"
            elif name in ("followPath","stopFollowingPath"):entity["followPath"]=name=="followPath"
            else:entity[name]=tuple(args[1:])
        elif name in self.requests:
            if name in ("saveGame","saveEndConfig"):self.saved=False
            if name in ("showBust","addHelpMessage","showCompass","entityRideVehicle"):
                args=[string(i) for i in args[:2]]+args[2:]
            elif name in ("setInfo","preloadResource","startAudio","startMusic","putPlayersInVehicle") and args:
                args=[string(args[0])]+args[1:]
            self.events.append((name,args))
        else:
            raise ValueError(f"Unbound preview native {name}")
        return 0

    def resume(self):
        require(self.pending and not self.dialog,"No ready action")
        self.cut=None
        self.run(self.pending.pop(0))

    def timeline(self,name):
        data=self.read(name+".cut")
        _,start,count,_=struct.unpack_from("<4I",data)
        require(start>=16 and start+20*count<=len(data),"Invalid CUT timeline")
        cues=list(struct.iter_unpack("<fhhiii",data[start:start+count*20]))
        require(all(math.isfinite(t) and 0<=t<3600 for t,*_ in cues),"Invalid CUT time")
        return cues


def speech(data):
    """Decode mono PS2 ADPCM. VAT/PAT clip boundaries come from the local dialogue index."""
    pcm=array.array("h")
    a=b=0
    for header,flags,block in struct.iter_unpack("<BB14s",data):
        if flags==7:break
        require(header>>4<5,"Invalid speech block")
        m,n=((0,0),(60,0),(115,-52),(98,-55),(122,-60))[header>>4]
        for pair in block:
            for value in (pair&15,pair>>4):
                sample=((value if value<8 else value-16)<<12)>>(header&15)
                b,a=a,max(-32768,min(32767,sample+((a*m+b*n+32)>>6)))
                pcm.append(a)
        if flags&1:break
    if sys.byteorder!="little":pcm.byteswap()
    return pcm


# Only presentation strings vary. IDs, script conditions and option order stay disc-native.
LANGUAGES={"en":"","fr":"_fr","de":"_ge","es":"_sp"}
UI={
    "fr":("Acheter","Vendre","Équipement","Inventaire","Retour","Quitter","Fermer","Quêtes","Aucune quête active.","Récompense","Continuer"),
    "de":("Kaufen","Verkaufen","Ausrüstung","Inventar","Zurück","Verlassen","Schließen","Quests","Keine aktiven Quests.","Belohnung","Weiter"),
    "es":("Comprar","Vender","Equipo","Inventario","Volver","Salir","Cerrar","Misiones","Sin misiones activas.","Recompensa","Continuar")
}
LABELS=("Buy","Sell","Equipment","Inventory","Back","Leave","Close","Quests","No active quests.","Quest reward","Continue")


SHOP_TEXT={
    "Loot":("Butin","Beute","Botín"),
    "I for inventory":("I pour inventaire","I für Inventar","I para inventario"),
    "Unique":("Unique","Einzigartig","Único"),
    "Restores 45 health":("Restaure 45 PV","Heilt 45 LP","Recupera 45 de salud"),
    "Attack":("Attaque","Angriff","Ataque"),
    "Armor":("Armure","Rüstung","Armadura"),
    "damage":("dégâts","Schaden","daño"),
    "gold":("or","Gold","oro"),
    "Already carrying the maximum.":("Limite atteinte.","Maximum erreicht.","Límite alcanzado."),
    "Not enough gold.":("Or insuffisant.","Zu wenig Gold.","Oro insuficiente."),
    "Purchased {}":("Achat de {}","Gekauft - {}","Compra de {}"),
    "Unequip this item first.":("Retirez cet objet.","Zuerst ablegen.","Desequipa el objeto primero."),
    "Gold limit reached.":("Limite d'or atteinte.","Goldlimit erreicht.","Límite de oro alcanzado."),
    "Sold {} for {} gold":("Vente de {} pour {} or","{} für {} Gold verkauft","Venta de {} por {} de oro"),
    "Press H to drink when injured.":("H pour se soigner.","H zum Heilen drücken.","Pulsa H para curarte."),
    "Equipped":("Équipé","Angelegt","Equipado"),
    "Unequipped":("Retiré","Abgelegt","Desequipado"),
}


@dataclass(frozen=True)
class DialogueRow:
    condition:str
    subtitle:str
    clip:str
    choices:tuple


def dialogue_rows(data):
    """Read DBIN fields without running quest conditions or choice actions."""
    require(data and len(data)==1096*data[0],"Invalid conversation")
    for offset in range(0,len(data),1096):
        row=data[offset:offset+1096]
        count,=struct.unpack_from("<I",row,84)
        require(count<=12,"Invalid dialogue choices")
        options=[]
        for pos in range(88,88+84*count,84):
            label,condition,action,link=struct.unpack_from("<16s32s32si",row,pos)
            require(-1<=link<data[0],"Invalid dialogue link")
            options.append((cstring(label),cstring(condition),cstring(action),link))
        yield DialogueRow(cstring(row[1:33]),cstring(row[33:49]),cstring(row[49:65]),tuple(options))


def dialogue_keys(data):
    for row in dialogue_rows(data):
        yield row.subtitle.encode("ascii")
        for label,_,_,_ in row.choices:
            yield label.encode("ascii")


class Dialogue:
    def __init__(self,room):
        self.room=room
        d=room.donor
        eu=d.index["profile"]=="con-eu"
        language=os.environ.get("RTA_CON_LANGUAGE",getattr(d,"language","en")).lower()
        self.ui=dict(zip(LABELS,UI.get(language,LABELS)))
        self.text=d.read(*d.entries("bg/data/gtext.lmp")["gtext.uni"])
        if language in UI:
            column=("fr","de","es").index(language)
            self.ui.update({k:v[column] for k,v in SHOP_TEXT.items()})
        suffix=LANGUAGES.get(language,"")
        self.local=d.read(*d.entries("bg/data/gtext"+suffix+".lmp")["gtext.uni"]) if suffix else None
        # The EU disc splits acts across bg/data and data. Use the
        # containing GOB, not the inner WORLD or LMP filename.
        self.bank=d.files[room.archive.split(".gob/")[0]+(".pat" if eu else ".vat")]
        index=room.read(("pal" if eu else "ntsc")+"_dialog.bin")
        self.tracks={0:{},3:{},4:{}}
        self.ranges=[]
        require(len(index)%80==0,"Invalid voice index")
        for i in range(0,len(index)-80,80):
            name=cstring(index[i:i+64]).lower()
            start,rate,flags=struct.unpack_from("<III",index,i+64)
            end,=struct.unpack_from("<I",index,i+144)
            # The low word marks non-dialogue streams. PAL repeats the
            # same clip name with a language ID in the high word.
            if flags&65535 or not name.endswith(".vag") or not rate:continue
            track=flags>>16
            require(track in self.tracks and start<end<=self.bank[1] and
                    (end-start)%16==0,"Invalid voice range")
            self.ranges.append((name[:-4],track,start,end,rate))
            self.tracks[track][name[:-4]]=start,end,rate
        self.clips=dict(self.tracks[0])
        self.clips.update(self.tracks[{"fr":3,"de":4}.get(language,0)])

    def label(self,key):
        if self.local:
            translated=self.lookup(self.local,key)
            if translated:return re.sub(r"_(?:[mf][sp]?|n|p)$","",translated)
        value=self.lookup(self.text,key)
        require(value is not None,"Missing subtitle "+key)
        return value

    @staticmethod
    def lookup(bank,key):
        raw=key.encode("ascii")+b"\0"
        # Keys follow a UTF-16 terminator. A suffix match can turn "axe"
        # into another weapon or resolve the wrong dialogue line.
        pos=0
        if not bank.startswith(raw):
            boundary=bank.find(b"\0\0"+raw)
            if boundary<0:return None
            pos=boundary+2
        start=(pos+len(raw)+1)&~1
        for end in range(start,min(start+8192,len(bank)-1),2):
            if bank[end:end+2]==b"\0\0":
                return bank[start:end].decode("utf-16-le").strip()
        raise ValueError("Incomplete subtitle "+key)

    def voice_samples(self,key):
        if key not in self.clips:return None
        start,end,rate=self.clips[key]
        require(8000<=rate<=48000 and end-start<=4*1024*1024,"Unsupported speech clip")
        samples=speech(self.room.donor.read(self.bank[0]+start,end-start))
        return rate,samples

    def voice(self,key,path):
        decoded=self.voice_samples(key)
        if decoded is None:return False
        rate,samples=decoded
        with wave.open(str(path),"wb") as out:
            out.setparams((1,2,rate,0,"NONE",""))
            out.writeframes(samples.tobytes())
        return True

    def line(self,index):
        rows=list(dialogue_rows(self.room.read(self.room.dialog+".dbin")))
        require(0<=index<len(rows) and rows[index].choices,"Invalid interactive dialogue")
        row=rows[index]
        options=[(self.label(label),action,link) for label,condition,action,link in row.choices
                 if not condition or self.room.run(condition)]
        return self.label(row.subtitle),row.clip,options

    def first(self):
        rows=list(dialogue_rows(self.room.read(self.room.dialog+".dbin")))
        for i in reversed(range(len(rows))):
            if rows[i].condition and self.room.run(rows[i].condition):return i
        return 0


class Story:
    def __init__(self,donor,rows,state):
        self.state=state
        self.room=Room(donor,"kelethin",state)
        self.words=Dialogue(self.room)
        self.market=con_items.Market(state,con_items.catalogue(donor,self.words.label))
        self.market.ui=self.words.ui
        self.npcs={v["name"]:v for k,p,a,v in rows if k=="NPC"}
        self.spawn=next(v for k,p,a,v in rows if k=="MSpawn" and v.get("deathscript") and
                        "goblinrecruit" in v.get("type",""))
        self.lift=next(v["action"] for k,p,a,v in rows if k=="PushTrigger" and v.get("icon")=="ladddown")
        self.options=[]
        self.room.run("preStart")
        if self.active():self.room.run(self.spawn["initscript"])
        self.room.run("start")

    def active(self):
        return "vanquish9a8e" in self.state.quests

    def page(self,index):
        self.index=index
        text,voice,self.options=self.words.line(index)
        return self.speaker,text,voice,[o[0] for o in self.options]

    def handle(self,request):
        room,s=self.room,self.state
        if request.startswith(("stage ","pickup ")):
            stage=int(request.split()[1])
            require(0<=stage<=2,"Unknown patrol stage")
            received=[]
            for event in ("recruit","soldier")[:stage]:received.extend(self.market.grant(event))
            if s.flags.get("ke_goblinQuestDone"):self.market.grant("guard")
            if request.startswith("pickup ") and received:
                return "Loot",", ".join(received)+"  |  "+self.market.tr("I for inventory"),"",["Continue"]
        if request=="inventory":return self.market.menu("inventory")
        if request.isdigit() and self.market.page:
            result=self.market.choose(int(request))
            if not self.market.page:room.store=False
            return result
        if request in self.npcs:
            npc=self.npcs[request]
            self.speaker=self.words.label(npc["showname"])
            room.run(npc["dialogscript"])
            require(room.dialog==request,"Unexpected NPC callback")
            return self.page(self.words.first())
        if request=="journal":
            text="\n".join(self.words.label(k)+" - "+self.words.label(v) for k,v in s.quests.items())
            return "Quests",text or "No active quests.","",["Close"]
        if request=="lift":
            room.run(self.lift)
            require(room.next_world=="faydark1","Unexpected lift route")
        elif request=="defeat" and self.active():
            room.run(self.spawn["deathscript"])
            if s.flags.get("ke_goblinQuestDone"):
                reward=self.market.grant("guard")
                if reward:return "Quest reward",reward[0]+"  |  "+self.market.tr("I for inventory"),"",["Continue"]
        elif request=="drink":
            require(self.market.drink(),"No healing tonic")
        elif request=="cancel":
            room.dialog=None
            room.store=False
            self.market.page=""
        elif request.isdigit() and room.dialog:
            _,action,link=self.options[int(request)]
            if action:
                before=self.active()
                room.run(action)
                if not before and self.active():room.run(self.spawn["initscript"])
            if link>=0:return self.page(link)
            room.dialog=None
            if room.store:return self.market.menu("shop")
        return "","","",[]

    def serve(self,viewer,path,online=None):
        # Fixed request vocabulary and plain text only. No resource paths from input.
        for request in viewer.stdout:
            if online and request.startswith("party "):
                print(online(request.split()),file=viewer.stdin,flush=True)
                continue
            party=getattr(self,"party",None)
            command=request.strip()
            result=party.handle(command) if party else None
            title,text,clip,options=result or self.handle(command)
            if party:party.sync()
            ui=self.words.ui
            title=ui.get(title,title)
            text=ui.get(text,text)
            options=[ui.get(o,o) for o in options]
            voiced=bool(clip and self.words.voice(clip,path/"speech.wav"))
            fields=[int(self.active()),self.market.bag.get(con_items.TONIC,0),
                    *(party.bonuses() if party else self.market.bonuses()),int(voiced),title,text,*options]
            def encode(value):
                clean=" ".join(str(value).split()).translate(str.maketrans({"’":"'","“":'"',"”":'"',
                    "œ":"oe","Œ":"OE","…":"...","–":"-","—":"-","¿":"?","¡":"!"}))
                return clean.encode("latin1","replace").hex() or "-"
            print(*(encode(f) for f in fields),file=viewer.stdin,flush=True)
