"""Fixed native campaign slots. Only original SCR events choose destinations."""
import json
import struct

import con_entry_assets as stage
import con_events
import con_layout
import con_quests
import con_routes
from con_slots import SLOTS, DESTINATIONS
from con_story import Progress, Room, Script
from rta_campaigns import require


def host_world(host,slot):
    key=f"bg/data/{slot}.gob"
    start,size=host.archives[key+"/"+slot+".lmp"]
    require(start==host.files[key][0]+2048,"Unexpected native slot "+slot)
    data=host.read(start,size)
    table=data[4:4+12*stage.word(data,0)]
    offset,length=next((p,n) for name,p,n in struct.iter_unpack("<III",table)
                       if data[name:].startswith(slot.encode()+b".world\0"))
    raw=bytearray(data[offset:offset+length])
    count=stage.word(raw,0)
    records=stage.word(raw,36)
    strips=stage.word(raw,records)
    end=stage.word(raw,100)
    require(0<strips<end<records and records+60*count<=len(raw),"Bad host geometry "+slot)
    return size,offset,raw,(length,count,records,strips,end)


def bind_transfers(raw,script):
    # Some rooms reuse a string for two doors, and several host names are
    # longer than the donor key. Redirect call operands, never shared names.
    raw=bytearray(raw)
    code,data,end,total=struct.unpack_from("<4I",raw,108)
    require(end==len(script.strings)+data and total==len(raw)-96,"Bad transfer table")
    extra=bytearray()
    offsets={}
    for pc,(op,arg,_) in script.ops.items():
        if op!=123 or script.imports[arg] not in ("newWorld","simpleNewWorld"):continue
        push,value,_=script.ops[pc-16]
        require(push==39,"Expected a literal transfer destination")
        target=script.string(value)
        if target not in DESTINATIONS:continue
        if target not in offsets:
            offsets[target]=end-data+len(extra)
            extra.extend(DESTINATIONS[target].encode("ascii")+bytes(1))
            extra.extend(bytes(-len(extra)%4))
        struct.pack_into("<I",raw,96+code+pc-12,offsets[target])
    for field in (96,116,120):
        struct.pack_into("<I",raw,field,stage.word(raw,field)+len(extra))
    raw[96+end:96+end]=b"".join(extra[i:i+4][::-1] for i in range(0,len(extra),4))
    return raw


def dynamic_markers(net,location):
    # The host cannot infer the donor's generated floor from a fixed slot.
    # Pair each return with the nearest marker on the authored reverse edge.
    result={}
    for edge in net.edges:
        if edge.target!=location or edge.source not in DESTINATIONS:continue
        marker=net.arrival(edge)
        if marker and marker.origin=="!!!closestdynamiclevel":
            slot=DESTINATIONS[edge.source]
            require(result.setdefault(marker.position,slot)==slot,"Ambiguous cave return")
    return result


def assemble(host,source,folder,net=None,*,progress=None,reuse=()):
    net=net or con_routes.Network(source)
    manifest=[]
    unresolved={}
    for location,slot in SLOTS.items():
        if progress:progress(25+60*len(manifest)//len(SLOTS),f"Area {len(manifest)+1} of {len(SLOTS)}  /  {location}")
        world_id=net.areas[location].world
        room=Room(source,world_id,Progress())
        rows=net.rows[location]
        plan=net.plans[location]
        collision=plan.collision(source.world(world_id))
        size,offset,world,layout=host_world(host,slot)
        stage.transplant(world,collision,forest=True,layout=layout)
        actors=list((con_routes.lighting(net.rows["kelethin"])|con_routes.lighting(rows)).values())
        actors.extend(con_layout.barriers(plan,rows))
        markers=dynamic_markers(net,location)
        for kind,pos,angle,fields in rows:
            if kind=="Player1":
                origin=fields.get("from")
                if origin=="!!!closestdynamiclevel":
                    if tuple(pos) in markers:
                        actors.append((kind,pos,angle,dict(fields,**{"from":markers[tuple(pos)]})))
                    continue
                if origin and origin not in DESTINATIONS:continue
                if origin:fields=dict(fields,**{"from":DESTINATIONS[origin]})
                actors.append((kind,pos,angle,fields))
            elif kind=="Savepoint":
                actors.append((kind,pos,angle,fields))
        if location=="actintro":
            # The presentation room has a camera and no player marker.
            # Reuse the supported off-camera landing from the transfer tests.
            actors.append(("Player1",(-96,-48,-360),0,{"default":"1"}))
        require(any(k=="Player1" for k,*_ in actors),"No arrival for "+location)
        raw=room.read("script.scr")
        if location=="hate3":
            raw=con_events.victory(room,rows,"actintro")
            room.script=Script(raw)
        raw=bind_transfers(raw,room.script)
        issues=[]
        members=con_events.bind_room(host,net,location,actors,folder,collision,slot,room,
                                     raw,destinations=DESTINATIONS,issues=issues)
        if issues:
            unresolved[location]=issues
            for issue in issues:
                fields=issue["fields"]
                if "dropitem" in fields or "deathscript" in fields:
                    print("Unbound reward or callback",location,issue,flush=True)
        Script(members["script.scr"])
        members.update({"objects.ob":stage.encode_objects(actors),slot+".world":world,
                        "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)})
        con_quests.balance(members)
        stem="campaign-"+slot
        (folder/(stem+".bin")).write_bytes(stage.pack_lump(members,size,slot+".world",offset))
        pages=0
        walls=con_layout.closures(plan,rows)
        for _,write in source.terrain_pages(world_id,plan=plan.transforms,translation=(0,0,0),closures=walls):
            name=f"{stem}-{pages}.caq"
            if name not in reuse:
                with (folder/name).open("wb") as out:write(out)
            pages+=1
        require(1<=pages<=8,"Unexpected terrain page count")
        manifest.append(f"{slot} {location} {size} {offset} {len(world)} {pages}\n")
    if "speech.bin" not in reuse:
        pack_speech(net,folder,progress)
    (folder/"campaign-unresolved.json").write_text(json.dumps(unresolved,indent=2),encoding="ascii")
    (folder/"campaign.txt").write_text("".join(manifest),encoding="ascii")


def pack_speech(net,folder,progress):
    worlds=dict.fromkeys(net.areas[loc].world for loc in DESTINATIONS)
    if progress:progress(85,"Packing narration and dialogue")
    con_events.campaign_speech(net,folder,worlds,progress=progress)
