"""In-game CON transfer probes using the original event callbacks and timelines."""
import math
import re
import struct

import con_entry_assets as stage
import con_quests
from con_story import Room, Progress, dialogue_keys
from rta_campaigns import require


def narration(room,clip,folder):
    from con_story import Dialogue, speech
    bank,size=Dialogue(room).bank
    index=room.read(("pal" if room.donor.index["profile"]=="con-eu" else "ntsc")+"_dialog.bin")
    for i in range(0,len(index)-80,80):
        name=index[i:i+64].split(b"\0")[0].decode().lower()
        if name!="cs_narr_"+clip+"_l.vag":continue
        start,rate,flags=struct.unpack_from("<III",index,i+64)
        end=stage.word(index,i+144)
        require(flags==1 and rate==48000 and start<end<=size and (end-start)%2048==0,"Bad narration")
        raw=room.donor.read(bank+start,end-start)
        left,right=(speech(b"".join(raw[j:j+1024] for j in range(k,len(raw),2048))) for k in (0,1024))
        require(len(left)==len(right) and any(left) and any(right),"Missing narration channel")
        pair=room.read(clip+".dbin")[33:65]
        with (folder/"speech.bin").open("wb") as out:
            out.write(struct.pack("<4sI32sII",b"CSP2",1,pair,rate,len(left)))
            out.write(left.tobytes())
            out.write(right.tobytes())
            cues=room.timeline(clip)
            out.write(struct.pack("<If",len(cues),cues[-1][0]))
        return
    raise ValueError("Missing narration "+clip)


PRESENTATIONS={"act1intro":1,"badend":-1,"goodend":-2}


# Entry fixture, expected scene and replay frame limit, including time
# for the original postAction chain and the subsequent act narration.
SEQUENCES={"2":("spiderqueen","spiderqueen",13800),
           "3":("alldone","alldone",11900),"4":(None,"truedave",17000),
           "5":("falldown","falldown",9600)}


def sequence(net,names,folder):
    require(len(names)==2 and names[1] in SEQUENCES,"Unknown story sequence")
    path=transfer(net,["transfer",names[1]],folder)
    world=path[0][0]
    if names[1]=="2":
        require("spiderboss.vif" in net.source.entries("bg/data/spidboss.lmp") and
                any(k=="SpiderQueen" and v.get("deathscript")=="callScrib2f4"
                    for k,_,_,v in net.rows[world]),"Missing Spider Queen binding")
    combine_speech(net,folder,(world,))
    (folder/"sequence.txt").write_text(names[1])
    return path


def campaign_speech(net,folder,worlds,progress=None):
    """Index all seven presentations and room dialogue without joining PCM in memory."""
    import shutil
    room=Room(net.source,"actintro",Progress())
    tracks=[f"act{i}intro" for i in range(1,6)]+["badend","goodend"]
    bank=folder/"speech.bin"
    temp=folder/"speech.tmp"
    signatures=set()
    with temp.open("wb") as out:
        out.write(struct.pack("<4sII",b"CSP4",0,len(tracks)))
        for i,clip in enumerate(tracks):
            if progress:progress(85+4*i//len(tracks),f"Narration {i+1} of {len(tracks)}")
            narration(room,clip,folder)
            with bank.open("rb") as src:
                src.seek(-8,2)
                signature=src.read(8)
                require(signature not in signatures,"Ambiguous narration "+clip)
                signatures.add(signature)
                out.write(signature)
                src.seek(8)
                shutil.copyfileobj(src,out)
                out.seek(-8,1)  # The signature was moved to the front.
        stage.prepare_speech(net.source,folder,[w for w in worlds if w!="actintro"],progress=progress)
        with bank.open("rb") as src:
            magic,count=struct.unpack("<4sI",src.read(8))
            require(magic==b"CSP1" and count,"Missing dialogue")
            shutil.copyfileobj(src,out)
        out.seek(4)
        out.write(struct.pack("<I",len(tracks)+count))
    temp.replace(bank)


def combine_speech(net,folder,worlds):
    bank=folder/"speech.bin"
    stereo=bank.read_bytes()
    stage.prepare_speech(net.source,folder,worlds)
    mono=bank.read_bytes()
    count=stage.word(mono,4)
    require(mono[:4]==b"CSP1" and stereo[:4]==b"CSP2","Missing scene voices")
    bank.write_bytes(struct.pack("<4sI",b"CSP3",1+count)+stereo[8:-8]+mono[8:]+stereo[-8:])


def transfer(net,names,folder):
    if len(names)==2 and names[1] in PRESENTATIONS:
        # Test the presentation independently of the host's boss controller.
        # Borrow the Act II handoff and change only its whichAct immediate.
        clip=names[1]
        leave,=[e for e in net.edges if e.source=="ruinint2" and e.target=="actintro"]
        intro=Room(net.source,"actintro",Progress(flags={"whichAct":PRESENTATIONS[clip]}))
        intro.run("start")
        intro.resume()
        require(intro.cut==clip,"Unexpected presentation")
        if clip=="goodend":
            from dataclasses import replace
            leave=replace(leave,source="hate3",action="callScrifa85")
        narration(intro,clip,folder)
        (folder/"transfer.txt").write_text(clip)
        return [(leave.source,None,leave),("actintro",None,None)]
    require(len(names)==2 and names[1] in ("2","3","4","5"),"Select transfer 2–5")
    act=int(names[1])
    leave,= [e for e in net.edges if e.target=="actintro" and
             e.source==("ruinint2","gnomehub","beachcut","garden")[act-2]]
    enter,= [e for e in net.edges if e.source=="actintro" and e.action=="toAct"+str(act)]
    state=Progress()
    origin=Room(net.source,leave.source,state)
    origin.run(leave.action)
    require(origin.next_world=="actintro" and state.flags["whichAct"]==act,"Invalid transfer")
    intro=Room(net.source,"actintro",state)
    intro.run("start")
    intro.resume()
    clip=intro.cut
    intro.resume()
    require(clip==f"act{act}intro" and intro.next_world==enter.target,"Unexpected act destination")
    (folder/"transfer.txt").write_text(clip)
    (folder/"chain.txt").write_text(f"{leave.source} actintro {enter.target}")
    narration(intro,clip,folder)
    return [(leave.source,None,leave),("actintro",None,enter),(enter.target,enter,None)]


def finale(net,folder):
    # The air hub owns the weapon flag. Let its native callback set it
    # before entering Hate, then keep the boss's own deathscript.
    battle,ending=transfer(net,["transfer","goodend"],folder)
    combine_speech(net,folder,("airhub","hate3"))
    leave,=[e for e in net.edges if e.source=="airhub" and e.action=="toInBattle"]
    (folder/"chain.txt").write_text("airhub hate3 actintro")
    cues=Room(net.source,"hate3",Progress()).timeline("final2")
    (folder/"finale.txt").write_text(signature(cues)+"\n"+signature(cues,True))
    return [("airhub",None,leave),battle,ending]


def victory(room,rows,slot="inmine1"):
    """Bridge the native CON win handoff at the final actor's empty SCR export."""
    from con_story import Script
    require(room.world=="hate3" and any(kind=="Innoruuk" and v.get("name")=="innoruukb"
            and v.get("deathscript")=="callScrifa85" for kind,_,_,v in rows),
            "Missing final encounter binding")
    script=room.script
    pc=script.exports["death"]
    require([script.ops[pc+i][0] for i in (0,4,16,20)]==[46,125,89,48],
            "Refusing to replace a nonempty death callback")
    # Both CON executables set whichAct=-2 then request actintro. Use the
    # host's normal setv/newWorld imports. Append code so existing branch
    # targets, data offsets and other exports keep their original values.
    raw=bytearray(room.read("script.scr"))
    code,data,end=struct.unpack_from("<III",raw,108)
    table=stage.word(raw,132)
    strings=b"whichAct"+bytes(4)+b"actintro"+bytes(4)
    body=[46,39,-2,39,end-data,39,8,123,script.imports.index("setv"),44,12,
          39,end-data+12,39,4,123,script.imports.index("newWorld"),44,8,89,48]
    extra=struct.pack("<"+"i"*len(body),*body)
    struct.pack_into("<I",raw,96+table+list(script.exports).index("death")*24,data-code)
    raw[96+end:96+end]=b"".join(strings[i:i+4][::-1] for i in range(0,len(strings),4))
    raw[96+data:96+data]=extra
    struct.pack_into("<I",raw,112,data+len(extra))
    for field in (96,116,120):
        struct.pack_into("<I",raw,field,stage.word(raw,field)+len(extra)+len(strings))
    check=Room(room.donor,"hate3",Progress())
    check.script=Script(raw)
    check.run("callScrifa85")
    require(check.next_world=="actintro" and check.state.flags["whichAct"]==-2,"Bad victory transfer")
    return bytearray(stage.redirect_lift(raw,"actintro",slot))


def bind(source,edge,actors,rows,folder):
    room=Room(source,edge.source if edge else 'actintro',Progress())
    raw=bytearray(room.read("script.scr"))
    clip=(folder/"transfer.txt").read_text()
    if edge and edge.source!="actintro":
        if (folder/"finale.txt").exists():
            require(edge.action=="toInBattle","Bad finale route")
            con_quests.isolate(raw,room.script)
            table=96+stage.word(raw,132)
            struct.pack_into("<I",raw,table+list(room.script.exports).index("start")*24,
                             room.script.exports["pickUpWeapon"])
            actors.pop()
            _,_,angle,fields=next(row for row in rows if row[0]=="NPC" and row[3]["name"]=="firiona")
            # Avoid the resident RTA conversation of the same name.
            data=96+stage.word(raw,112)
            strings=b"\0".join(b"ziriona" if word==b"firiona" else word
                               for word in room.script.strings.split(b"\0"))
            raw[data:data+len(strings)]=b"".join(strings[i:i+4][::-1] for i in range(0,len(strings),4))
            actors.append(("NPC",(65,0,0),angle,dict(fields,name="ziriona",lumpname="firiona")))
            dialogue=room.read("firiona.dbin")
            con_quests.add_text(source,folder,set(dialogue_keys(dialogue))|{fields["showname"].encode()},room.script)
            return {"script.scr":con_quests.redirect(bytearray(raw),room.script,edge,"inmine1"),"ziriona.dbin":dialogue}
        if clip=="goodend":
            raw=victory(room,rows)
            con_quests.isolate(raw,room.script)
            actors[-1][3].pop("level")
            actors[-1][3]["action"]=edge.action
            return {"script.scr":raw}
        if clip in PRESENTATIONS:
            script=room.script
            pc=script.exports[edge.action]
            for _ in range(3):pc=script.ops[pc][2]
            require(script.ops[pc][:2]==(39,2) and script.string(script.ops[pc+8][1])=="whichAct"
                    and script.imports[script.ops[pc+24][1]]=="setv","Unexpected selector")
            struct.pack_into("<i",raw,96+stage.word(raw,108)+pc+4,PRESENTATIONS[clip])
        con_quests.isolate(raw,room.script)
        actors[-1][3].pop("level")
        actors[-1][3]["action"]=edge.action
        return {"script.scr":con_quests.redirect(raw,room.script,edge,"inmine1")}
    # The camera uses absolute coordinates. Leave the presentation room untranslated.
    actors.pop()
    kind,_,angle,fields=actors[-1]
    actors[-1]=(kind,(-96,-48,-360),angle,fields)
    actors.extend(row for row in rows if row[0] in ("Blocker","Campfire"))
    alias="zshow"
    raw=stage.redirect_lift(raw,clip,alias)
    if edge:raw=stage.redirect_lift(raw,edge.target,"fay1")
    dialogue=room.read(clip+".dbin")
    con_quests.add_text(source,folder,set(dialogue_keys(dialogue)),room.script)
    return {"script.scr":raw,alias+".cut":room.read(clip+".cut"),alias+".dbin":dialogue}


def check_audio(folder):
    import wave
    data=(folder/"speech.bin").read_bytes()
    frames=stage.word(data,44)
    with wave.open(str(folder/"speech.wav"),"rb") as stream:
        require((stream.getframerate(),stream.getsampwidth(),stream.getnchannels())==(48000,2,2),
                "Expected stereo mixer capture")
        output=memoryview(stream.readframes(stream.getnframes())).cast("h")
    # Find one second with actual speech, then compare the same mixer batch
    # on both channels against the original independent VAT streams.
    samples=memoryview(data)[48:].cast("h")
    offset=max(range(0,min(8*48000,frames-48000),48000),
               key=lambda j:sum(abs(x) for x in samples[j:j+48000:120]))
    def score(start,channel,step):
        x=y=xy=0
        for i in range(0,48000,step):
            a=samples[channel*frames+offset+i]
            b=output[start+2*i+channel]
            x+=a*a
            y+=b*b
            xy+=a*b
        return xy/math.sqrt(max(1,x*y))
    start=max(range(0,len(output)-96000,64),key=lambda j:score(j,0,503))
    scores=[score(start,i,1) for i in range(2)]
    print("Narration stereo correlation",scores,flush=True)
    require(min(scores)>.8,"Narration mismatch")


def verify(log,expected,delay,folder):
    clip=(folder/"transfer.txt").read_text()
    visits=re.findall(r"\[travel\] visiting (\w+) pages=",log)
    if (folder/"finale.txt").exists():
        win=(folder/"victory.txt").exists()
        require(visits==[key for key,_ in expected[:3 if win else 2]],str(visits))
        require(any(cue in log for cue in (folder/"finale.txt").read_text().splitlines()),
                "Missing final battle scene")
        stop=15000 if win else 10000
        require("unmapped" not in log and f"stopped after {stop+delay} frames" in log,
                "Interrupted finale")
        require(re.search(r"campaign-actor.*mesh=innoruuk\.vif\b",log,re.I),"Missing Innoruuk actor")
        for line in ("firi05_018","firi05_019","inno05_005"):
            require("[campaign] speech "+line in log,"Missing "+line)
        if win:
            battle,ending=log.split("[travel] visiting "+expected[2][0])
            hits={}
            for actor,serial,hp in re.findall(
                    r"campaign-actor\] frame=\d+ actor=(\w+) serial=(\d+) hp=([\d.-]+) max=[\d.]+ mesh=innoruuk\.vif\b",
                    battle,re.I):
                hits.setdefault((actor,serial),[]).append(float(hp))
            require(any(values[0]>0 and min(values)<=0 for values in hits.values()),
                    "No lethal damage recorded on the final boss")
            require("[campaign] speech goodend" in ending,"No narration after boss death")
            check_audio(folder)
            print("Final battle to victory passed",visits)
        else:print("Final battle entry passed",visits)
        return
    # The Spider Queen gate needs combat and a player-operated exit.
    # Its automated entry check stops before the fight. Use transfer,2
    # to exercise the subsequent act narration and arrival independently.
    if (folder/"sequence.txt").exists() and (folder/"sequence.txt").read_text()=="2":
        require(visits==[expected[0][0]],"Unexpected travel before the Spider Queen fight")
        require(any(cue in log for cue in (folder/"scene.txt").read_text().splitlines()),
                "Missing Spider Queen cinematic")
        require(f"stopped after {SEQUENCES['2'][2]+delay} frames" in log and "unmapped" not in log,
                "Interrupted Spider Queen scene")
        require(re.search(r"campaign-actor.*mesh=spiderboss\.vif\b",log,re.I),"Missing Spider Queen actor")
        print("Spider Queen encounter entry passed")
        return
    require(visits==[key for key,_ in expected if key!="hub"],str(visits))
    require("[campaign] speech "+clip in log,"Missing narration "+clip)
    if clip in PRESENTATIONS:
        require(f"stopped after {10000+delay} frames" in log,"Interrupted presentation")
        check_audio(folder)
        print("Presentation passed",clip,visits)
        return
    stop=9000+delay
    if (folder/"sequence.txt").exists():
        stop=SEQUENCES[(folder/"sequence.txt").read_text()][2]+delay
        require(any(cue in log for cue in (folder/"scene.txt").read_text().splitlines()),
                "Missing outgoing cinematic")
        require("unmapped" not in log,"Invalid guest read during sequence")
    require(f"stopped after {stop} frames" in log,"Incomplete transfer")
    row=re.search(rf"\[campaign\] frame={stop-100} player=(\S+)",log)
    require(row and math.dist(tuple(map(float,row[1].split(","))),(0,0,0))<85,"Missing arrival")
    check_audio(folder)
    print("Transfer passed",clip,visits)


def signature(cues,camera_return=False):
    # The native player may append a two-second camera return (position,
    # heading and pitch). The authored cues remain in place.
    # A closing fade (camera command 10) ends on the authored timestamp.
    fade=cues[-1][1:3]==(-100,10)
    end,=struct.unpack("<I",struct.pack("<f",cues[-1][0]+(2 if camera_return and not fade else 0)))
    count=len(cues)+(3 if camera_return else 0)
    return f"timeline cues={count} end={end:08x}"


def scene_start(net,location,world,clip,folder):
    import con_travel
    room=Room(net.source,location,Progress())
    for kind,pos,angle,fields in net.rows[location]:
        if kind!="Trigger" or fields.get("t") not in room.script.exports:continue
        room=Room(net.source,location,Progress())
        room.run(fields["t"])
        if room.cut!=clip:continue
        patches,sample=con_travel.surfaces(world)
        for u in (.5,.25,.75):
            for v in (.5,.25,.75):
                x=round(pos[0]+int(fields["w"])*u)
                y=round(pos[1]-int(fields["h"])*v)
                z=sample(patches,x,y,round(pos[2])+16)
                if z is not None:
                    cues=room.timeline(clip)
                    (folder/"scene.txt").write_text(signature(cues)+"\n"+signature(cues,True))
                    return x,y,z
    raise ValueError("No active trigger for "+clip)


# Exercise actual SCR awards. Only the heart replay also follows the
# original trigger. The others isolate the callback from its prerequisite.
REWARDS={
    "gold":(("gnomehub","gothic1"),"givePlayb306",None),
    "ruby":(("gnomehub","gothic1"),"setvb2cc",597),
    "key":(("gothic2","gothic1"),"hereTheKey",590),
    "heart":(("des2","cloudt","mormazintro"),None,601),
}


def verify_reward(folder,delay):
    name=(folder/"reward.txt").read_text()
    index=REWARDS[name][2]
    def snapshot(t):
        data=(folder/f"frame_{t+delay:010}_004D8000.bin").read_bytes()
        player=0x23f0 if delay else 0xaf0
        bags=[]
        for bag in range(3):
            start=player+0x130+bag*0x1208
            count=stage.word(data,start+0x1200)
            require(count<=64,"Invalid native inventory")
            bags.append([struct.unpack_from("<IH",data,start+i*72) for i in range(count)])
        return stage.word(data,player+228),bags
    gold,bags=snapshot(3700)
    if index is None:gold+=2500
    else:bags[2].append(((0x3f8f50 if delay else 0x3f7650)+index*64,1))
    for t in (4300,6150):
        if name=="ruby" and t==6150:bags[2].pop()
        require(snapshot(t)==(gold,bags),"Unexpected native reward "+name+" at "+str(t))
    print("Native reward",name,"verified")


def populate(host,net,edge,actors,folder,world,slot="fay1"):
    """Bind the source event graph without starting unrelated world transfers."""
    room=Room(net.source,edge.source,Progress())
    raw=bytearray(room.read("script.scr"))
    exports=room.script.exports
    if (folder/"finale.txt").exists():
        from con_story import Script
        raw=victory(room,net.rows[edge.source],"fay1")
        # This isolated return trip skips the earlier visit. Its first-visit
        # scene would otherwise overwrite final2 in the postAction slot.
        # Treat possession of the weapon as evidence of the prior visit
        # for the replay's first-meeting check only.
        keys=room.script.strings
        reads=[pc for pc,(op,arg,_) in room.script.ops.items()
               if op==39 and keys[arg:arg+20].split(bytes(1))[0]==b"hp_talkedToFiriona"
               and room.script.ops.get(pc+8,())[:2]==(39,4)]
        require(len(reads)==2,"Unexpected first-meeting checks")
        struct.pack_into("<I",raw,96+stage.word(raw,108)+reads[-1]+4,keys.index(b"ap_gotWeapon\0"))
        room.script=Script(raw)
    elif edge.method=="push" or edge.target=="actintro":
        raw=con_quests.redirect(raw,room.script,edge,"inmine1" if slot=="fay1" else "fay1")
    else:
        require(edge.method=="portal","Select a portal or push interaction")
    # A scene can queue an act change via postAction without a physical
    # exit. In pair tests that destination is not mounted. Only the full
    # transfer route may run that handoff.
    if edge.target!="actintro":
        table=96+stage.word(raw,132)
        for e in net.edges:
            if e.source==edge.source and e.target=="actintro" and e.action in exports:
                index=list(exports).index(e.action)
                struct.pack_into("<I",raw,table+index*24,exports["dummyEntryPoint"])
    if (folder/"reward.txt").exists():
        callback=REWARDS[(folder/"reward.txt").read_text()][1]
        if callback:
            con_quests.isolate(raw,room.script)
            table=96+stage.word(raw,132)
            struct.pack_into("<I",raw,table+list(exports).index("start")*24,exports[callback])
    actors.pop()  # replace the synthetic prompt with authored objects
    if (folder/"reward.txt").exists() and (folder/"reward.txt").read_text()=="ruby":
        # Use the original HasItem predicate and consume callback.
        pos=next(pos for k,pos,_,_ in actors if k=="Player1")
        actors.append(("PushTrigger",(pos[0]+25,*pos[1:]),0,
                       dict(action="setv4e8f",key="return703a",icon="flatup",
                            message="devtrip",radius="120")))
    return bind_room(host,net,edge.source,actors,folder,world,slot,room,raw,edge=edge)


def wizard_resources(host,source,folder,rows,issues):
    """Use the unused generic gnome archive slot for the donor's cutscene NPC."""
    result=[]
    for kind,pos,angle,fields in rows:
        if kind=="NPC" and fields.get("name")=="g_wizard":
            raw=bytearray(source.read(*source.files["bg/data/g_wizard.lmp"]))
            size=host.archives["bg/data/g_gneric.lmp"][1]
            require(len(raw)==132892 and size==447920 and stage.word(raw,0)==7,
                    "Unexpected wizard or carrier archive")
            # Alias only the resource directory. Keep the object name for
            # show/deleteMonster and leave the actual mesh and clips intact.
            for i,ext in enumerate((b".tex",b".vif",b"_idle.anm")):
                at=stage.word(raw,4+i*12)
                require(raw.startswith(b"g_wizard"+ext+b"\0",at),"Unexpected wizard resource")
                raw[at:at+8]=b"g_gneric"
            (folder/"wizard.lmp").write_bytes(raw.ljust(size,b"\0"))
            if issues is not None:
                issues.append(dict(reason="missing-dialog:g_wizard",kind=kind,
                                   position=pos,fields=dict(fields)))
            # Both discs supply wizcut.dbin but no g_wizard.dbin.
            fields=dict(fields,lumpname="g_gneric")
            fields.pop("dialogscript",None)
            fields["showname"]=fields["showname"].rstrip(' "')
        result.append((kind,pos,angle,fields))
    return result


def bind_room(host,net,location,actors,folder,world,slot,room,raw,*,edge=None,destinations=None,issues=None):
    """Keep the whole event graph for gameplay, or one edge for a pair replay."""
    import con_population
    rows=net.rows[location]
    exports=room.script.exports
    exits={e.action for e in net.edges if e.source==location and e.action}
    instance_actions={e.action for e in net.edges if e.source.startswith(room.world+"_") and e.action}
    local_triggers={(e.action,e.position):e.target for e in net.edges
                    if e.source==location and e.position is not None}
    files={"script.scr":raw}
    labels=set()
    dialogue=set()
    aliases={}
    for key in sorted(room.entries):
        if not key.endswith((".dbin",".cut")) or key.startswith("autosave"):continue
        stem,ext=key.rsplit(".",1)
        name=stem
        # The host searches cinematic resources in the directory following
        # objects.ob. Move the CUT and its matching DBIN together.
        if key<slot+".world" or (key<"pal_en_dialog.bin" and stem+".cut" in room.entries):
            name="z"+stem[1:]
            require(name+"."+ext not in room.entries and name not in set(aliases.values())-{aliases.get(stem)},
                    "Conflicting resource alias "+key)
            aliases[stem]=name
        data=room.read(key)
        files[name+"."+ext]=data
        if ext=="dbin":dialogue.update(dialogue_keys(data))
    data=stage.word(raw,112)+96
    end=stage.word(raw,116)+96
    strings=b"".join(raw[i:i+4][::-1] for i in range(data,end,4))
    # Some CUT names are also callback names (notably mormazintro).
    # Keep those exports callable. Give just the cutScene operand a new
    # literal instead of renaming the shared callback string.
    # A cut can also share its stem with a combat actor. Keep the
    # showMonster/hideMonster/deleteMonster operands in the actor namespace.
    protected={key.lower() for key in exports}
    protected.update(v["name"].lower() for kind,_,_,v in rows
                     if kind!="NPC" and "name" in v and v["name"].lower()+".cut" in room.entries)
    rename={k.encode():v.encode() for k,v in aliases.items() if k not in protected}
    for pc,(op,arg,_) in room.script.ops.items():
        if op!=123 or room.script.imports[arg]!="cutScene":continue
        push,value,_=room.script.ops[pc-16]
        require(push==39,"Expected literal cut name")
        key=room.script.string(value).lower()
        if key not in protected or key not in aliases:continue
        literal=aliases[key].encode()+bytes(1)
        literal+=bytes(-len(literal)%4)
        struct.pack_into("<I",raw,96+stage.word(raw,108)+pc-12,len(strings))
        strings+=literal
        for at in (96,116,120):
            struct.pack_into("<I",raw,at,stage.word(raw,at)+len(literal))
    strings=b"\0".join(rename.get(word.lower(),word) for word in strings.split(b"\0"))
    raw[data:end]=b"".join(strings[i:i+4][::-1] for i in range(0,len(strings),4))
    if location=="lava2" and "g_wizard.dbin" not in room.entries:
        rows=wizard_resources(host,net.source,folder,rows,issues)
    active,counts=con_population.populate(host,rows,(0,0,0),world=world,story=True,issues=issues)
    import con_cthulu
    con_cthulu.stage(host,net.source,folder,active)
    if any(k=="SuperOrc" for k,*_ in active) and not (folder/"superorc.bin").exists():
        import con_superorc
        (folder/"superorc.bin").write_bytes(con_superorc.generate(net.source,host))
    for kind,pos,angle,fields in active:
        if kind=="NPC" and not fields.get("dialogscript") and fields.get("name","").lower() in aliases:
            fields.setdefault("lumpname",fields["name"])
            fields["name"]=aliases[fields["name"].lower()]
        if kind=="NPC" and fields.get("dialogscript"):
            name=fields["name"].lower()
            if name+".dbin" not in room.entries:
                counts["missing-dialog:"+name]+=1
                continue
            if name in aliases:
                fields.setdefault("lumpname",fields["name"])
                fields["name"]=aliases[name]
        actors.append((kind,pos,angle,fields))
    for kind,pos,angle,v in rows:
        if kind=="Blocker":
            fields=dict(v)
            name=v.get("name","").lower()
            if name.endswith(".cut") and name[:-4] in aliases:
                fields["name"]=aliases[name[:-4]]+".cut"
            actors.append((kind,pos,angle,fields))
            continue
        if kind not in ("Trigger","TriggerParams","PushTrigger","PortalHurt"):continue
        fields=dict(v)
        action=v.get("t",v.get("action"))
        if action=="<empty>":continue
        # PAL anthill ladders use a longer spelling than either text bank.
        if location=="anthill1" and fields.get("message")=="downtolodbd0":
            fields["message"]="downtodbd0"
        if destinations is not None:
            if kind=="PortalHurt":
                if fields["destination"] not in destinations:continue
                fields["destination"]=destinations[fields["destination"]]
            elif fields.get("level","").startswith("!!!dynamic"):
                target=local_triggers.get((action,tuple(pos)))
                if target not in destinations:continue
                fields["level"]=destinations[target]
            elif "_" in location and action in instance_actions:
                if (action,tuple(pos)) not in local_triggers:continue
            elif action in exits:
                targets={e.target for e in net.edges if e.source==location and e.action==action}
                if not targets.issubset(destinations):continue
                if "level" in fields:fields["level"]=destinations[fields["level"]]
        elif kind=="PortalHurt":
            if edge.method!="portal" or tuple(pos)!=edge.position:continue
            fields["destination"]="inmine1" if slot=="fay1" else "fay1"
        elif action in exits:
            if action!=edge.action:continue
            fields.pop("level",None)
        actors.append((kind,pos,angle,fields))
    for kind,_,_,fields in actors:
        for field in ("initscript","deathscript","dialogscript","script","exclamation","key","iconscript","action","t"):
            if field in fields:require(fields[field] in exports,f"Missing {kind} {field} {fields[field]}")
        for key,value in fields.items():
            if re.fullmatch(r"action[0-9]+",key):
                require(value in exports,f"Missing {kind} {key} {value}")
            if key in ("lockmessage","showname") or re.fullmatch(r"message[0-9]*",key):
                labels.add(value.encode())
    if destinations is not None and dialogue:
        # Keep speech captions in the room that owns their DBIN. The native
        # global vocabulary is loaded before selection and must also fit RTA.
        pool=dict(stage.vocabulary(net.source.read(*net.source.entries("bg/data/gtext.lmp")["gtext.uni"])))
        files["zone.uni"]=b"".join(pool[key] for key in sorted(dialogue) if key)
    else:
        labels.update(dialogue)
    con_quests.add_text(net.source,folder,labels,room.script)
    print("Story",location,dict(counts),flush=True)
    return files
