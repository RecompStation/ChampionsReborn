"""Original SCR gates and dialogue in a disposable native travel slot."""
import math
import re
import struct

import con_entry_assets as stage
from con_story import Room, Progress, dialogue_keys
from rta_campaigns import require


def redirect(raw,script,edge,slot):
    # Append a word-aligned literal so short names and shared literals can
    # stay intact. Only change the operand at the selected newWorld call.
    code,data,end,total=struct.unpack_from("<4I",raw,96+12)
    require(end==len(script.strings)+data and total==len(raw)-96,"Bad SCR bounds")
    pc=script.exports[edge.action]
    # Some exits set both an entrance and a quest variable before travel.
    # Stop at the end of this function, never borrow the next door's call.
    limit=min((addr for addr in script.exports.values() if addr>pc),default=data-code)
    while pc<limit and pc in script.ops:
        op,arg,after=script.ops[pc]
        if op==48 or (op==46 and pc!=script.exports[edge.action]):break
        if op==123 and script.imports[arg] in ("newWorld","simpleNewWorld"):
            require(script.ops[pc-8][:2]==(39,4) and script.ops[pc-16][0]==39 and
                    script.string(script.ops[pc-16][1])==edge.target,"Unexpected world argument")
            require(slot in ("inmine1","fay1"),"Unknown quest slot")
            literal=slot.encode().ljust(8,b"\0")
            raw[96+end:96+end]=literal[:4][::-1]+literal[4:][::-1]
            for field in (0,20,24):
                struct.pack_into("<I",raw,96+field,stage.word(raw,96+field)+8)
            struct.pack_into("<I",raw,96+code+pc-12,end-data)
            return raw
        pc=after
    raise ValueError("No direct newWorld binding for "+edge.action)


def isolate(raw,script):
    table=struct.unpack_from("<I",raw,96+36)[0]
    for i,name in enumerate(script.exports):
        if name in ("start","preStart"):
            struct.pack_into("<I",raw,96+table+i*24,script.exports["dummyEntryPoint"])


def bind(source,edge,rows,actors,offset,slot,folder,include_speakers):
    require(edge.method in ("push","portal") and edge.gate,"Choose a gated exit")
    room=Room(source,edge.source,Progress())
    script=room.script
    raw=bytearray(room.read("script.scr"))
    # The borrowed slot lacks story scene actors. Suppress the automatic
    # scene setup only. Keep the original gate, NPC and action code intact.
    isolate(raw,script)
    require(edge.gate in script.exports,"Missing gate export")
    props=actors[-1][3]
    if edge.method=="portal":
        require(actors[-1][0]=="PortalHurt","Expected portal")
        props["script"]=edge.gate
    else:
        require(edge.action in script.exports,"Missing action export")
        original=next(v for k,p,_,v in rows if k=="PushTrigger" and tuple(p)==edge.position
                      and v.get("action")==edge.action and v.get("key")==edge.gate)
        props.pop("level",None)
        props.update({k:v for k,v in original.items() if k in ("action","message","lockmessage","key","iconscript")})
        raw=redirect(raw,script,edge,slot)
    files={"script.scr":raw}
    labels={v.encode() for k,v in props.items() if k in ("message","lockmessage")}
    if include_speakers:
        for kind,pos,angle,v in rows:
            if kind!="NPC" or "dialogscript" not in v or v.get("wait")=="1":continue
            name=v["name"].lower()+".dbin"
            if name not in room.entries:
                print("Missing conversation",edge.source,name,flush=True)
                continue
            require(v["dialogscript"] in script.exports,"Missing dialogue entry "+v["dialogscript"])
            # Match the Faydark aliases required by the sorted host LMP.
            alias={"duirnas":"guirnas","elgoain":"glgoain"}.get(v["name"])
            if alias:
                data=stage.word(raw,112)+96
                end=stage.word(raw,116)+96
                strings=b"".join(raw[i:i+4][::-1] for i in range(data,end,4))
                strings=b"\0".join(alias.encode() if word==v["name"].encode() else word
                                    for word in strings.split(b"\0"))
                raw[data:end]=b"".join(strings[i:i+4][::-1] for i in range(0,len(strings),4))
                v=dict(v,name=alias)
            data=room.read(name)
            files[alias+".dbin" if alias else name]=data
            labels.update(dialogue_keys(data))
            labels.add(v["showname"].encode())
            actors.append((kind,tuple(a+b for a,b in zip(pos,offset)),angle,v))
    add_text(source,folder,labels,script)
    return files


def add_text(source,folder,labels,script):
    bank=bytearray((folder/"gtext.lmp").read_bytes())
    start,size=struct.unpack_from("<II",bank,8)
    old=list(stage.vocabulary(bytes(bank[start:start+size])))
    pool=dict(stage.vocabulary(source.read(*source.entries("bg/data/gtext.lmp")["gtext.uni"])))
    import con_items
    labels.update(name.encode()+b"_name" for name in con_items.QUEST if name.encode()+b"_name" in pool)
    labels.update(k for k in script.strings.split(b"\0") if k in pool)
    extra=b"".join(pool[key] for key in sorted(labels-set(dict(old))) if key)
    pos=start+sum(len(row) for _,row in old)
    require(pos+len(extra)<start+size,"Quest text exceeds travel bank")
    bank[pos:pos+len(extra)]=extra
    (folder/"gtext.lmp").write_bytes(bank)


def balance(members):
    # PAL can miss the player marker when adding DBINs to the borrowed
    # forest directory. Keep objects.ob at the original midpoint.
    left=sum(k<"objects.ob" for k in members)
    right=len(members)-left-1
    prefix="layout" if left<right else "spare"
    for i in range(abs(left-right)):
        members[f"{prefix}{i}.bin"]=bytes(128)


def verify(log,expected,delay,mode):
    opened=mode=="quest"
    visits=re.findall(r"\[travel\] visiting (\w+) pages=",log)
    want=[name for name,_ in expected if name!="hub"] if opened else [expected[0][0]]
    if opened:require(log.count("retaining quest flags")>=3,"Missing native quest continuity hook")
    require(visits==want,f"Unexpected quest travel {visits} (expected {want})")
    speech=re.findall(r"\[campaign\] speech (\w+)",log)
    require(speech==(["oeth01_005","oeth01_006"] if opened else []),f"Unexpected speech {speech}")
    require(f"stopped after {7800+delay} frames" in log,"Interrupted replay")
    def check(tick,pos):
        row=re.search(rf"\[campaign\] frame={tick+delay} player=(\S+)",log)
        require(row,f"Missing hero at {tick}")
        point=tuple(map(float,row[1].split(",")))
        require(math.dist(point,pos)<85 and abs(point[2]-pos[2])<24,str((tick,pos,point)))
    check(4150,(0,0,0))
    check(5350,(135,0,0))
    if opened:
        for tick,(_,pos) in zip((5750,6250,7250,7700),expected[1:],strict=True):
            check(tick,pos)
    else:
        check(7700,(135,0,0))
    print(mode,"passed",visits,speech)
