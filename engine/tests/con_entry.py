"""Replay native campaign entry with disposable saves."""
import argparse
import math
import os
import re
import subprocess
import tempfile
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from trial_artifacts import trial_directory
import native_scene
from native_scene import ENGINE, rta_profile
from con_entry_assets import prepare


def check_speech(folder, audio, expected, skip=0):
    """Find each donor line in actual 48 kHz output, including other game sounds."""
    import wave
    starts=re.findall(r"\[campaign\] speech (\S+)",(folder/"run.log").read_text(errors="replace"))
    assert starts==expected, starts
    with wave.open(str(audio),"rb") as stream:
        assert (stream.getframerate(),stream.getnchannels(),stream.getsampwidth())==(48000,2,2)
        output=memoryview(stream.readframes(stream.getnframes())).cast("h")
    bank=memoryview((folder/"speech.bin").read_bytes())
    clips={}
    offset=8
    for _ in range(struct.unpack_from("<I",bank,4)[0]):
        name,rate,count=struct.unpack_from("<16sII",bank,offset+16)
        offset+=40
        clips[name.rstrip(b"\0").decode("ascii")]=(rate,bank[offset:offset+count*2])
        offset+=count*2
    last=0
    for key in expected[skip:]:
        rate,raw=clips[key]
        assert rate==24000
        pcm=raw[:48000].cast("h")
        # Search on SPU2 batch boundaries, then verify the full second on both channels.
        def correlation(start,step,channel):
            x=y=xy=0
            for i in range(0,len(pcm),step):
                a,b=pcm[i],output[start+4*i+channel]
                x+=a*a
                y+=b*b
                xy+=a*b
            return xy/math.sqrt(max(1,x*y))
        candidates=range(max(last,len(output)-48000*2*60),len(output)-4*len(pcm),64)
        _,start=max((correlation(n,241,0),n) for n in candidates)
        scores=[correlation(start,1,c) for c in (0,1)]
        print(key,"stereo correlation",scores)
        assert min(scores)>.8, (key,scores)
        if key=="thar01_001":
            # The replay dismisses the warning before its ninth second.
            tail=raw.cast("h")[8*rate:9*rate]
            energy=sum(x*x for x in tail)
            assert energy>0 and start+9*96000<=len(output)
            for c in (0,1):
                signal=output[start+8*96000+c:start+9*96000+c:4]
                assert abs(sum(x*y for x,y in zip(tail,signal)))<energy*.1
        last=start+4*len(pcm)


def check_forest_audio(folder,donor,delay):
    from con_scene import Donor
    from contextlib import closing
    expected=["thar01_001","thar01_006","iurd01_001"]
    if delay:expected.append("hath01_001")
    check_speech(folder,os.environ.get("PS2_DUMP_AUDIO",folder/"speech.wav"),expected,skip=2)
    log=(folder/"run.log").read_text(errors="replace")
    scene=log.split(f"[campaign] frame={6100+delay} player=")[1].split(
        f"[campaign] frame={6700+delay} player=")[0]
    sounds=set(re.findall(r"\[spu2\] sound ([0-9a-f]+) pitch=[1-9]",scene))
    with closing(Donor(donor)) as source:
        effects=source.entries("bg/data/fx.lmp")
        for name in ("mf_dart06.vag","hit_punch_mk23.vag","hit_whoosh_mk08.vag"):
            offset,size=effects[name]
            assert size>=320
            fingerprint=2166136261
            for byte in source.read(offset+64,256):
                fingerprint=((fingerprint^byte)*16777619)&0xffffffff
            assert f"{fingerprint:08x}" in sounds,name


def speaker_visible(folder,tick):
    image = (folder/f"frame_{tick:05}.ppm").read_bytes()
    _,dims,_,pixels = image.split(b"\n",3)
    width,height = map(int,dims.split())
    lower = pixels[3*width*(height*3//5):]
    return sum(b>170 and b>r+22 and abs(r-g)<20 for r,g,b in struct.iter_unpack("BBB",lower))>30


def gate_subtitles(folder,tick):
    # Sample the black letterbox below the scene, outside the 3D viewport.
    _,dims,_,pixels = (folder/f"frame_{tick:05}.ppm").read_bytes().split(b"\n",3)
    width,height = map(int,dims.split())
    assert len(pixels)==3*width*height
    strip = pixels[-3*width*(height//16):]
    return sum(min(rgb)>135 for rgb in struct.iter_unpack("BBB",strip))>100


def shop_readouts(folder,tick):
    # Regional replays render the same HUD at NTSC or PAL resolution.
    _,dims,_,pixels = (folder/f"frame_{tick:05}.ppm").read_bytes().split(b"\n",3)
    width,height = map(int,dims.split())
    def sample(left,top,right,bottom):
        return bytes(pixels[3*(y*width+x)]
                     for y in range(round(top*height/448),round(bottom*height/448))
                     for x in range(round(left*width/640),round(right*width/640)))
    return sample(62,21,88,38),sample(245,20,277,38),sample(173,253,188,272)


def verify(folder, game, arrival, spawn, party=False):
    log = (folder/"run.log").read_text(errors="replace")
    assert "[campaign] selected=con" in log
    assert re.search(r"\[campaign\] Kelethin meshes=[1-9]\d* textures=[1-9]\d* patches=1877",log)
    positions = {int(t):tuple(map(float,xyz.split(","))) for t,xyz in
                 re.findall(r"\[campaign\] frame=(\d+) player=([-\d.,]+)",log)}
    if arrival=="fall":
        delay = 0 if game=="rta" else 1000
        assert "[campaign] placements=95 unsupported=1" in log
        assert log.count("[campaign] Kelethin fall recovery slot=0")==1
        assert f"stopped after {4801+delay} frames" in log
        for t in (4450,4750):
            assert re.search(rf"\[support\] frame={t+delay} slot=0 root=[.0-9]+ hit=1",log)
        start,end = (positions[t+delay] for t in (4450,4750))
        assert math.dist(start,(-1352,-2900,120))<12 and math.dist(start,end)>20
        print(game,"Kelethin forced fall recovery passed")
        return
    assert "[campaign] placements=95 unsupported=0" in log, "Kelethin placement lost ground support"
    if party:
        native_scene.check_party_inventory(log.encode())
        stop = 14202 if game=="rta" else 16202
        assert f"stopped after {stop} frames" in log
        assert "[roster] players=2 attachments=10" in log
        print(game,"Kelethin local party and inventory passed")
        return
    assert "[roster] players=1 attachments=" in log
    frame = 8400 if game=="rta" else 9400
    assert math.dist(positions[min(positions)],spawn)<100, "Wrong Kelethin arrival"
    if arrival=="acceptance":
        delay = 0 if game=="rta" else 1000
        assert log.count("[campaign] village read")==1 and "fall recovery" not in log
        assert re.findall(r"\[input-replay\] prompts=(\w+)",log)==["keyboard","pad"]
        for setting in ("loot-beams","ground-details"):
            assert re.findall(rf"\[rta-{setting}\] (\d)",log)==["1","0"], setting
        # Inspect the rendered pause footer independently of the device log.
        def footer(t):
            _,dims,_,pixels = (folder/f"frame_{t+delay:05}.ppm").read_bytes().split(b"\n",3)
            w,h = map(int,dims.split())
            return pixels[(h*9//10)*w*3:]
        pad,keyboard,again = [footer(t) for t in (3850,3970,4070)]
        def delta(a,b):
            return sum(abs(x-y)>40 for x,y in zip(a,b))
        changes = delta(pad,keyboard),delta(keyboard,again),delta(pad,again)
        print("Pause footer changes",changes)
        assert min(changes[:2])>changes[2]+100, changes
        assert math.dist(positions[6200+delay],positions[6650+delay])>20
        assert f"stopped after {6701+delay} frames" in log
        print(game,"Kelethin settings, input prompts and movement passed")
        return
    if arrival!="village":
        delay = frame-8400
        if arrival=="thareil":
            check_speech(folder,os.environ.get("PS2_DUMP_AUDIO",folder/"speech.wav"),["thar01_001","thar01_003"])
            assert speaker_visible(folder,3450+delay)
            assert not speaker_visible(folder,4000+delay)
            assert speaker_visible(folder,4600+delay)
            assert math.dist(positions[4500+delay],(-1233,-1355,60))<50
            assert log.count("[campaign] village read cleared=0")==1
            assert "[campaign] Faydark meshes=" not in log
            print(game,"Thareil warning and mid-battle reply passed")
            return
        if arrival=="greetings":
            check_speech(folder,os.environ.get("PS2_DUMP_AUDIO",folder/"speech.wav"),["leth01_010"])
            # Compare amber dialogue glyphs, excluding the animated backdrop.
            # Allow antialiasing differences between repeated greetings.
            patterns = []
            def text_mask(t):
                assert speaker_visible(folder,t)
                _,dims,_,pixels = (folder/f"frame_{t:05}.ppm").read_bytes().split(b"\n",3)
                w,h = map(int,dims.split())
                body = pixels[3*w*(h*71//100):3*w*(h*84//100)]
                return {i for i,(r,g,b) in enumerate(struct.iter_unpack("BBB",body))
                        if w*.11<i%w<w*.89 and 155<r<225 and r>g+13 and g>b+15}
            for tick in native_scene.GREETING_TICKS:
                mask = text_mask(tick+85+delay)
                assert len(mask)>300
                if all(len(mask^prior)>150 for prior in patterns):
                    patterns.append(mask)
            assert len(patterns)==5,len(patterns)
            assert not speaker_visible(folder,6250+delay)
            king = text_mask(6430+delay)
            assert len(king)>max(map(len,patterns))
            assert math.dist(positions[6300+delay],(-1483,-2878,126))<65
            print(game,"Five guard greetings and Leithkorias passed")
            return
        if arrival=="baskets":
            assert f"stopped after {3801+delay} frames" in log
            intact = {}
            broken = {}
            for tick,slot,model,state,mesh in re.findall(
                    r"\[container-life\] frame=(\d+) slot=(\d+) model=(kelbask[12]) state=(\d+) mesh=([0-9a-f]+)",log):
                key = slot,model
                if int(tick)==3300+delay and int(mesh,16):
                    intact[key] = mesh
                if key in intact and int(tick)>=3310+delay and state=="4":
                    assert mesh=="0", "Intact mesh still present after break"
                    broken.setdefault(key,int(tick))
            debris = re.findall(r"\[container-debris\] frame=(\d+) model=(kelbask[12])_explode\.vif",log)
            assert len(intact)==37 and any(int(t)>=when and model==name
                for (_,name),when in broken.items() for t,model in debris), "No confirmed basket break"
            print(game,"Kelethin basket retirement and debris passed")
            return
        if arrival=="portal":
            assert f"stopped after {4401+delay} frames" in log
            assert math.dist(positions[3350+delay],positions[3600+delay])>25
            assert math.dist(positions[3600+delay],positions[4400+delay])<3
            assert log.count("[campaign] selected=")==1
            # The first portal displays a grey text strip above the HUD.
            def prompt(tick):
                image = (folder/f"frame_{tick+delay:05}.ppm").read_bytes()
                _,dims,_,pixels = image.split(b"\n",3)
                w,h = map(int,dims.split())
                return sum(r>100 and max(r,g,b)-min(r,g,b)<15
                           for y in range(h*85//100,h*90//100)
                           for r,g,b in struct.iter_unpack("BBB",pixels[3*(y*w+w//4):3*(y*w+3*w//4)]))
            assert min(prompt(3600),prompt(3800),prompt(4400))>prompt(3350)+300, "Missing first portal message"
            print(game,"Kelethin first portal passed")
            return
        if arrival=="edge":
            assert f"stopped after {3801+delay} frames" in log
            start,edge,held,back = (positions[t+delay] for t in (3300,3400,3500,3550))
            assert start[1]-edge[1]>20 and abs(held[1]-edge[1])<6, "Did not stop at platform edge"
            assert back[1]-held[1]>20, "Could not return from platform edge"
            assert all(abs(pos[2]-120)<8 for pos in positions.values()), "Fell off basket platform"
            print(game,"Kelethin platform edge passed")
            return
        stop = {"shop":8251,"patrol":4051,"guard":5051}[arrival]
        assert f"stopped after {stop+delay} frames" in log
        if arrival=="patrol":
            assert log.count("[campaign] village read")==1, "Village restarted during patrol"
            health = {}
            for actor,serial,hp,maximum in re.findall(
                    r"\[campaign-actor\] frame=\d+ actor=(\w+) serial=(\d+) hp=([-\d.]+) max=([\d.]+)",log):
                if float(maximum)>0:
                    health.setdefault((actor,serial),[]).append(float(hp))
            assert any(h[0]>0 and min(h)<=0 for h in health.values()), "No combat death"
        elif arrival=="guard":
            assert math.dist(positions[4300+delay],(-1265,-1265,39))<86, "Missed the lift"
            assert "[campaign] Faydark meshes=" not in log, "Lift opened before the clear"
            assert any(speaker_visible(folder,t+delay) for t in range(3350,3751,100)), "Missing guard dialogue"
        elif arrival=="shop":
            assert "unmapped" not in log, "Invalid guest access during merchant replay"
            assert speaker_visible(folder,4010+delay), "Missing merchant dialogue"
            # The Buy grid shades unaffordable slots red on the left.
            image = (folder/f"frame_{5050+delay:05}.ppm").read_bytes()
            _,dims,_,pixels = image.split(b"\n",3)
            width,height = map(int,dims.split())
            grid = b"".join(pixels[y*width*3:(y*width+width//2)*3] for y in range(height//4,height))
            assert sum(r>60 and r>2*g and r>2*b for r,g,b in struct.iter_unpack("BBB",grid))>1500, "Missing shop grid"
            before,paid,denied = [shop_readouts(folder,t+delay) for t in (5150,5260,5600)]
            for label,old,new in zip(("weight","gold","owned count"),before,paid):
                assert sum(abs(x-y)>30 for x,y in zip(old,new))>30, "Unchanged "+label
            assert paid==denied, "Unaffordable purchase changed merchant readouts"
            selling,sold = [shop_readouts(folder,t+delay) for t in (6470,6800)]
            assert selling[:2]==paid[:2], "Sell tab changed player totals"
            assert sold[0]==before[0] and sold[1] not in (before[1],paid[1]), "Sale totals did not update"
            club,cancelled,confirmed = [shop_readouts(folder,t+delay) for t in (7000,7500,8250)]
            assert club[:2]==sold[:2]==cancelled[:2], "Cancelled equipment sale changed totals"
            assert confirmed[0]!=club[0] and confirmed[1]!=club[1], "Equipped sale did not update totals"
        print(game,"Kelethin",arrival,"passed")
        return
    start, moved, resumed = (positions[frame+i] for i in (0,100,500))
    assert math.dist(start[:2],moved[:2])>40 and math.dist(moved,resumed)<2
    assert re.findall(r"\[inventory-pass\] reborn=(\d)",log)==["1","0"]
    assert f"[support] frame={frame+500} slot=0 root={resumed[2]:.3f} hit=1" in log
    assert f"stopped after {frame+515} frames" in log
    assert speaker_visible(folder,frame-4390), "Missing dialogue name plate"
    print(game, "Kelethin dialogue, movement and inventory passed")


def check_import_return(iso,game,folder,library):
    """Use a private copy of a populated Universal generation with writes enabled."""
    import shutil
    import uuid
    import rta_content
    version = (library/"current").read_text().strip()
    if not re.fullmatch(r"[0-9]{19}",version):
        raise ValueError("Expected a populated Universal library")
    digest,pack,_ = rta_content.distribution(ENGINE.parent/"Content")
    gameplay,names = rta_content.split_names(rta_content.decode_pack(pack))
    runner = ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    picker = 850 if game=="rta" else 1550
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)/"Universal"
        shutil.copytree(library/version,root/version)
        (root/"current").write_text(version)
        env = dict(os.environ,**native_scene.kelethin_environment(folder))
        env.update(RTA_LIBRARY_GAME=game,RTA_LIBRARY_BASE=version,RTA_SAVES=str(root),
                   RTA_LIBRARY_SESSION=uuid.uuid4().hex,RTA_READONLY="0",
                   RTA_CONTENT_HASH=digest,RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=names)
        args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",root/"session",
              "--quick-dir",folder,"--no-record","--frames",str(picker+8900),"--press","300:start",
              "--frames-dir",folder,"--frame-every","100000"]
        for start,end in [(600,picker+200),(picker+1500,picker+3000),
                          (picker+5700,picker+6150),(picker+7450,picker+8800)]:
            for tick in range(start,end,100):
                args.extend(["--press",f"{tick}:cross"])
        # Import, inspect inventory, quit to title, select RTA and import again.
        for tick,key in [(0,"up"),(350,"triangle"),(3100,"select"),(3350,"circle"),
                         (3690,"start"),(3800,"down"),(3830,"down"),(3860,"down"),
                         (3890,"down"),(3920,"down"),(4040,"cross"),(4170,"left"),
                         (4230,"cross"),(6350,"triangle")]:
            args.extend(["--press",f"{picker+tick}:{key}:5"])
        for tick in (3000,3250,4000,5600,8800):
            args.extend(["--frame-at",str(picker+tick)])
        with (folder/"run.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=600)
        assert (root/"current").read_text().strip()==version
    log = (folder/"run.log").read_text(errors="replace")
    assert re.findall(r"\[campaign\] selected=(\w+)",log)==["con","rta"]
    assert re.findall(r"\[campaign\] fay1 tier=(\d+)",log)==["2","31"]
    first,second = log.split("[campaign] selected=rta")
    assert "[campaign] Kelethin meshes=" in first and "[campaign] Kelethin meshes=" not in second
    assert "[inventory-pass] reborn=1" in first and "[inventory-pass] reborn=0" in first
    assert "[terrain] gameplay area=627568" in second
    def hero(trace):
        match=re.search(r"\[import-preview\] frame=\d+ race=(\d+) bones=([1-9]\d*) parts=([1-9]\d*)",trace)
        assert match and "[roster] players=1 attachments=" in trace
        return match.groups()
    assert hero(first)==hero(second)
    print(game,"Import, Kelethin inventory, return to title and RTA import passed")


def goblin_roster(scratch,tick,eu):
    pool = 0x1cec0 if eu else 0x1a4c0
    goblin = 5317792 if eu else 5309024
    data = (Path(scratch)/f"frame_{tick:010}_00630000.bin").read_bytes()
    roster = {}
    for p in range(pool%1280,len(data)-1280,1280):
        if struct.unpack_from("<I",data,p+72)[0]==goblin:
            roster[data[p+948:p+960]] = struct.unpack_from("<f",data,p+552)[0]
    return roster


def goblin_count(scratch,tick):
    data = (Path(scratch)/f"frame_{tick:010}_01000000.bin").read_bytes()
    # SCR packs strings in big-endian order within each EE word.
    marker = b"lbognInicSti"
    assert data.count(marker)==1, "Expected one Kelethin script"
    return struct.unpack_from("<i",data,data.index(marker)+212)[0]


def check_patrol(iso,profile,donor,folder):
    from unittest.mock import patch
    from con_entry_assets import village_objects
    from con_story import Room, Progress
    import con_scene
    source = con_scene.Donor(donor)
    try:
        room = Room(source,"kelethin",Progress())
        rows = list(con_scene.objects(village_objects(room.read("objects.ob"),"patrol")))
        enemies = [v for k,_,_,v in rows if k.startswith("goblin")]
        assert len(enemies)==32
        # Check the donor's actual callbacks separately from the native fight.
        room.run("setve316")
        assert room.state.quests["vanquish9a8e"]=="killall4453"
        for v in enemies:
            room.run(v["initscript"])
        for i,v in enumerate(enemies):
            assert room.memory[212]==32-i and not room.run("return2937")
            room.run(v["deathscript"])
        assert room.memory[212]==0 and room.run("return2937")==1
        assert room.state.flags["ke_goblinQuestDone"]==1 and not room.state.quests
        assert not room.state.items and room.state.gold==30
        assert ("addHelpMessage",["thegobl32dd","itisonf538"]) in room.events
        room.run(enemies[-1]["deathscript"])
        assert room.memory[212]==0 and sum(name=="addHelpMessage" for name,_ in room.events)==1
    finally:
        source.close()

    delay = 0 if profile["game"]=="rta" else 1000
    frames = [t+delay for t in (3320,3900,4050)]
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        with patch.dict(os.environ,PS2_CAPTURE_AOT_DIR=scratch,
                        PS2_CAPTURE_AOT_FRAMES=",".join(map(str,frames)),
                        PS2_CAPTURE_AOT_BASES="0x640000,0x1000000"):
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="patrol")
        data = (Path(scratch)/f"frame_{frames[0]:010}_00640000.bin").read_bytes()
        # Check the saved spawn coordinates at +948 in each live actor.
        # The pool base differs between games, but all slots stride 1280.
        slots = []
        for kind,pos,_,_ in rows:
            if kind=="NPC" or kind.startswith(("goblin","woodelf")):
                slot = data.rfind(struct.pack("<3f",*pos))-948
                assert slot>=0 and struct.unpack_from("<I",data,slot+72)[0], (kind,pos)
                slots.append(slot)
        assert len(set(slots))==52 and len({p%1280 for p in slots})==1
        before,after,last = [goblin_count(scratch,t) for t in frames]
        assert before==32 and 0<last<=after<before, (before,after,last)
        print("Native patrol goblin counts",before,after,last)


def inventory(scratch,t,party):
    data = (Path(scratch)/f"frame_{t:010}_004D8000.bin").read_bytes()[party-0x4d8000:]
    bags = []
    for start in (0x130,0x1338,0x2540):
        count, = struct.unpack_from("<I",data,start+0x1200)
        assert count<=64
        bags.append([struct.unpack_from("<IH",data,start+i*72) for i in range(count)])
    return data[89],struct.unpack_from("<I",data,228)[0],bags


def check_dialogue_routes(donor):
    # Supplement the rendered encounters with the donor predicates. A fixed
    # walk replay only sees a subset of the NPC conversations.
    import con_scene
    from con_story import Room, Progress, Dialogue
    source = con_scene.Donor(donor)
    try:
        room = Room(source,"kelethin",Progress())
        dialogue = Dialogue(room)
        bindings = {props["name"]:props["dialogscript"]
                    for k,_,_,props in con_scene.objects(room.read("objects.ob")) if k=="NPC"}
        def open_row(name):
            room.run(bindings[name])
            assert room.dialog==name
            index = dialogue.first()
            text,_,choices = dialogue.line(index)
            assert text and choices
            return index,choices

        assert open_row("we_king")[0]==0
        assert {open_row("we_sldr")[0] for _ in range(256)}==set(range(5))
        room.run("goblinInitScript")
        index,choices = open_row("we_guard")
        assert index==0
        room.run(choices[0][1])
        assert open_row("we_guard")[0]==1 and not room.run("return2937")
        room.run("goblinDeathScript")
        assert open_row("we_guard")[0]==2 and room.run("return2937")

        index,choices = open_row("we_shopk")
        assert index==0 and choices[0][2]==2
        room.run(choices[0][1])
        for expected in (2,3):
            index,choices = open_row("we_shopk")
            assert index==expected and len(choices)==2 and choices[1][1:]==("",-1)
            room.store = False
            room.run(choices[0][1])
            assert room.store
    finally:
        source.close()


def check_walk(iso,profile,donor,folder,arrival):
    from unittest.mock import patch
    check_dialogue_routes(donor)
    prepare(iso,donor,folder,"village")
    delay = 0 if profile["game"]=="rta" else 1000
    frames = [t+delay for t in (3350,5100,5700,6100,6350,6600,6800)]
    after = [t+delay for t in (8050,8450,8750)] if arrival=="respawn" else []
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        with patch.dict(os.environ,PS2_CAPTURE_AOT_DIR=scratch,
                        PS2_CAPTURE_AOT_FRAMES=",".join(map(str,frames+after)),
                        PS2_CAPTURE_AOT_BASES="0x630000,0x1000000"):
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin=arrival)
        counts = [goblin_count(scratch,t) for t in frames]
        print("Walking route",counts)
        # Track actual combatants at the far end of the bridge by spawn
        # identity. Check both teams move after coming into simulation range.
        pool = 0x1cec0 if delay else 0x1a4c0
        def actors(t):
            data = (Path(scratch)/f"frame_{t:010}_00630000.bin").read_bytes()
            result = {}
            for p in range(pool,pool+52*1280,1280):
                model, = struct.unpack_from("<I",data,p+72)
                spawn = struct.unpack_from("<3f",data,p+948)
                if 1000<spawn[1]<1250 and -1700<spawn[0]<-900:
                    result[model,spawn] = struct.unpack_from("<3f",data,p+16)
            return result
        initial = actors(frames[0])
        moved = set()
        for t in frames[3:]:
            for key,xyz in actors(t).items():
                if key in initial and math.dist(initial[key],xyz)>15:
                    moved.add(key[0])
        print("Bridge combatant models moving",moved)
        assert moved==({5317792,5315168} if delay else {5309024,5306400})

        assert counts[0]==32 and counts[-1]<32 and counts==sorted(counts,reverse=True)
        # Death rebuilds the actor pool in a different order. Count by
        # model and verified spawn instead of assuming stable actor indices.
        for tick in [frames[0],frames[-1],*after]:
            roster = goblin_roster(scratch,tick,bool(delay))
            if tick==frames[0]:
                spawns = set(roster)
                assert len(spawns)==32
            assert set(roster)==spawns
            alive = sum(hp>0 for hp in roster.values())
            assert alive==goblin_count(scratch,tick), (tick,alive)
        if after:
            print("Respawn counts",[goblin_count(scratch,t) for t in after])
    log = (folder/"run.log").read_text(errors="replace")
    assert log.count("[campaign] village read")==1+bool(after) and "fall recovery" not in log
    if after:
        assert log.count("[campaign] village read cleared=0")==2
        assert re.search(rf"\[support\] frame={after[-1]} slot=0 root=[.0-9]+ hit=1",log)
    assert speaker_visible(folder,4220+delay)
    for t,destination in ((3350,(-1352,-2900,120)),(4200,(-1235,-1445,60)),
                          (6100,(-1260,1128,120)),(6800,(-680,1120,120))):
        match = re.search(rf"\[campaign\] frame={t+delay} player=([^\s]+)",log)
        assert match and math.dist(tuple(map(float,match[1].split(","))),destination)<55, t
        assert re.search(rf"\[support\] frame={t+delay} slot=0 root=[.0-9]+ hit=1",log),t
    assert f"stopped after {(after or frames)[-1]+1} frames" in log


def check_campaign_assets(iso, folder, donor):
    import con_campaign
    import con_scene
    from con_entry_assets import vocabulary
    from con_story import Script
    def check_packets(world, room):
        count, = struct.unpack_from("<I", world)
        table, = struct.unpack_from("<I", world, 36)
        assert count and table+60*count <= len(world), room
        packet = world[table:table+8]
        flags = world[table+36:table+40]
        for at in range(table, table+60*count, 60):
            assert world[at:at+8] == packet and world[at+36:at+40] == flags, (room, at)

    for name, start, length in (("entry",4+117248,454184), ("return",117248,454184),
                                ("faydark",4+15616,1495588)):
        data = (folder/(name+".bin")).read_bytes()
        check_packets(data[start:start+length], name)
        if name in ("entry","return"):
            world=data[start:start+length]
            atlas,rooms,tiles=struct.unpack_from("<II12xI",world,108)
            assert not rooms and struct.unpack_from("<4h",world,tiles)==(25,28,32,61)
            assert max(world[atlas+227:atlas+288:4])>=100
    with (folder/"background-hub.car").open("rb") as bank:
        assert bank.read(4)==b"CAR1"
    talks=(folder/"talk.bin").read_bytes()
    assert b"thar01_001" in talks and b"nenm01_003" in talks
    assert b"bust_gob.tex" in (folder/"bust-hub.lmp").read_bytes()
    host = con_scene.assets.Disc(iso)
    try:
        def entries(bank):
            pos,size = struct.unpack_from("<II",bank,8)
            return {row for _,row in vocabulary(bank[pos:pos+size])}
        # RTA can still be selected after the title has read this file.
        assert entries(host.read(*host.files["bg/data/gtext.lmp"])) <= entries((folder/"gtext.lmp").read_bytes())
    finally:
        host.file.close()
    manifest = [row.split() for row in (folder/"campaign.txt").read_text().splitlines()]
    assert {row[1]:row[0] for row in manifest} == con_campaign.SLOTS
    assert len(manifest)==len(set(con_campaign.SLOTS.values()))==60
    assert (folder/"superorc.bin").stat().st_size==16384
    with (folder/"speech.bin").open("rb") as bank:
        magic,count,stereo=struct.unpack("<4sII",bank.read(12))
        assert magic==b"CSP4" and stereo==7 and count>stereo
    leaders=[]
    landings={}
    transfers={}
    for slot,room,size,offset,length,pages in manifest:
        data = (folder/f"campaign-{slot}.bin").read_bytes()
        assert len(data)==int(size)
        count, = struct.unpack_from("<I",data)
        files = {data[n:data.index(0,n)].decode():(p,l) for n,p,l in
                 struct.iter_unpack("<III",data[4:4+count*12])}
        assert files[slot+".world"]==(int(offset),int(length))
        def read(key):
            start,n = files[key]
            return data[start:start+n]
        check_packets(read(slot+".world"), room)
        script = Script(read("script.scr"))
        portraits=set(re.findall(rb"bust_\w+\.tex",script.strings,re.I))
        if portraits:
            bank=(folder/f"bust-{slot}.lmp").read_bytes()
            assert all(key.lower() in bank for key in portraits),room
        targets=transfers[slot]=set()
        for pc,(op,arg,_) in script.ops.items():
            if op==123 and script.imports[arg] in ("newWorld","simpleNewWorld"):
                targets.add(script.string(script.ops[pc-16][1]))
        objects=read("objects.ob")
        actors=list(con_scene.objects(objects))
        assert all(k!="Torch" for k,*_ in actors),room
        # Regression for the Faydark memory fault and the three rooms
        # that previously had their lights omitted during script binding.
        torches={"faydark2":13,"cloudt":34,"gothic1":56,"battle3":115}
        if room in torches:
            assert struct.unpack_from("<I4s",objects,len(objects)-8)==(torches[room],b"CTF1"),room
        landings[room]=[(p,v) for k,p,_,v in actors if k=="Player1"]
        starts = [v.get("from") for k,_,_,v in actors if k=="Player1"]
        leaders.extend((room,v["name"],v.get("dropitem")) for k,_,_,v in actors if k=="SuperOrc")
        for k,_,_,v in actors:
            if k=="PushTrigger" and "level" in v:
                targets.add(v["level"])
            if k=="PortalHurt":targets.add(v["destination"])
        assert targets<=set(con_campaign.DESTINATIONS.values()),(room,targets)
        if room=="actintro":
            assert sum(name.endswith(".cut") for name in files)==7
        assert starts and all(not src or src in con_campaign.DESTINATIONS.values() for src in starts),room
        for i in range(int(pages)):
            assert (folder/f"campaign-{slot}-{i}.caq").stat().st_size>0

    # The three Lesser Faydark branches use the original forest pack.
    forest=(folder/"faydark.bin").read_bytes()[4:]
    objects,=[forest[p:p+n] for key,p,n in struct.iter_unpack("<III",forest[4:4+12*struct.unpack_from("<I",forest)[0]])
              if forest[key:].startswith(b"objects.ob\0")]
    branches={v["level"] for k,_,_,v in con_scene.objects(objects) if k=="PushTrigger" and "level" in v}
    assert branches=={con_campaign.SLOTS[f"goblin1a_{i}"] for i in (0,2,4)}
    for slot in branches:
        stair,=[p for k,p,_,v in con_scene.objects(objects) if k=="PushTrigger" and v.get("level")==slot]
        arrival,=[p for k,p,_,v in con_scene.objects(objects) if k=="Player1" and v.get("from")==slot]
        assert sum((a-b)**2 for a,b in zip(stair[:2],arrival[:2]))<180**2,(slot,stair,arrival)
    # Compare the converter's actual packed arrivals with the donor routes.
    # Checking just reachability misses a missing stair inside a reachable area.
    landings["faydark1"]=[(p,v) for k,p,_,v in con_scene.objects(objects) if k=="Player1"]
    village=(folder/"return.bin").read_bytes()
    n=struct.unpack_from("<I",village)[0]
    hub,=[village[p:p+l] for key,p,l in struct.iter_unpack("<III",village[4:4+12*n])
          if village[key:].startswith(b"objects.ob\0")]
    landings["kelethin"]=[(p,v) for k,p,_,v in con_scene.objects(hub) if k=="Player1"]
    from contextlib import closing
    import con_routes
    with closing(con_scene.Donor(donor)) as source:
        net=con_routes.Network(source)
        for edge in net.edges:
            if edge.source not in landings or edge.target not in landings:continue
            marker=net.arrival(edge)
            options=landings[edge.target]
            if edge.target=="actintro":
                assert any(v.get("default") for _,v in options)
                continue
            assert marker,edge
            near=[v for p,v in options if math.dist(p,marker.position)<1]
            # The Halls have only one authored landing, labelled for hate1.
            if edge.pair==("hate4","hate2"):
                assert len(options)==1 and near and near[0].get("from")==con_campaign.DESTINATIONS["hate1"]
                continue
            assert any(v.get("from")==con_campaign.DESTINATIONS[edge.source] or
                       (edge.entrance and v.get("name")==edge.entrance) or
                       not v.get("from") or v.get("default") for v in near),edge
    reached={"fay1","hub",con_campaign.SLOTS["faydark2"],*branches}
    while True:
        more=set().union(*(transfers.get(key,set()) for key in reached))-reached
        if not more:break
        reached.update(more)
    assert reached==set(con_campaign.DESTINATIONS.values()),set(con_campaign.DESTINATIONS.values())-reached
    assert sorted(leaders)==[("gothic1","superorc",None),("ruinint1","orcleader1","battleplans"),
                             ("ruinint1","orcleader2",None),("ruinint2","superorc",None)]


def campaign_inputs(folder,game):
    """Build the ordinary menu, village and wood-elf controller replay."""
    usa=game=="rta"
    inputs=Path(__file__).with_name("kelethin-"+game+".pad")
    start = inputs.read_text().splitlines()[:-1]
    tail = inputs.with_name("kelethin-return-"+game+".pad").read_text().splitlines()
    assert int(tail[0].split()[1]) > int(start[-1].split()[1])
    inputs = folder/"campaign.pad"
    end = int(tail[-1].split()[1])
    # Continue from the lift on foot. Use the same approach to the
    # torch as the southern road regression, without a forest start.
    road=[]
    for tick,x,y,duration in ((100,0,255,375 if usa else 315),
                              (480,0,0,38 if usa else 32),
                              (540,0,255,360 if usa else 300)):
        road.extend([f"p1 {end+tick} 0000 128 128 {x} {y} 255 255 1",
                     f"p1 {end+tick+duration} 0000 128 128 128 128 255 255 1"])
    road_frames=[end,end+500,end+1250,end+1750]
    end+=1800
    inputs.write_bytes(("\n".join(start+tail[:-1]+road+[f"e {end}"])+"\n").encode("ascii"))
    return inputs,end,road_frames


def faydark_inputs(inputs):
    """Append the US field recording to the normal menu and village replay."""
    prefix=inputs.read_text().splitlines()
    extra=Path(__file__).with_name("faydark-rta.pad").read_text().splitlines()
    assert prefix[-1]=="e 32300" and extra[0].startswith("p1 32301 ")
    dest=inputs.with_name("faydark.pad")
    dest.write_bytes(("\n".join(prefix[:-1]+extra)+"\n").encode("ascii"))
    return dest,int(extra[-1].split()[1])


def check_faydark_route(log):
    assert log.index("[campaign] speech iurd01_001") < log.index("[campaign] village read cleared=1")
    assert log.index("[campaign] village read cleared=1") < log.index("[campaign] speech nenm01_003")
    # Pass both checkpoint areas and stop at the cave encounter trigger.
    for tick,target in ((129500,(3224,1983)),(133400,(4811,3262)),(135050,(4934,3770))):
        row=re.search(rf"\[campaign\] frame={tick} player=([^,]+),([^,]+),",log)
        assert row and math.dist(tuple(map(float,row.groups())),target)<4,tick
    assert len(re.findall(r"\[campaign-actor\] frame=140600 .* mesh=gobdog\.vif",log))==2
    print("Reached the forest leader encounter on foot after returning to Nenmar")


def check_actor_visibility(log):
    """Track live models across idle transitions on the Kelethin replay."""
    previous={}
    transitions=set()
    for frame,actor,hp,mesh,state in re.findall(
            r"\[campaign-actor\] frame=(\d+) actor=(\w+ serial=\d+) hp=([\d.]+) "
            r"max=[\d.]+ mesh=(\S+) state=(\d+)",log):
        if float(hp)<=0:continue
        # The renderer samples every ten frames. Match the same live instance.
        key=(actor,mesh)
        idle=state=="0"
        if previous.get(key)==(int(frame)-10,not idle):
            transitions.add(mesh)
        previous[key]=(int(frame),idle)
    # Archers are present at the lift even when no enemy enters view.
    assert "wes_low.vif" in transitions, "Lost the archer model across idle/active render samples"
    return transitions

def check_journey(iso,profile,donor,folder,*,campaign=False,faydark=False,prepared=None):
    """Play pad events from power-on on the normal runner, with disposable saves."""
    game = profile["game"]
    usa = game=="rta"
    assets=prepared or folder
    if not prepared:
        prepare(iso,donor,folder,"village",campaign=campaign)
    runner = ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    inputs = Path(__file__).with_name("kelethin-"+game+".pad")
    end = int(inputs.read_text().splitlines()[-1].split()[1])
    frames = ([3350,6800,8600,10500,13500,16500,19500,22500] if usa else
              [4350,7800,10500,13500,16000,19000])
    frames.append(end-100)
    if campaign:
        check_campaign_assets(iso,assets,donor)
        inputs,end,road_frames=campaign_inputs(folder,game)
        road_end=end
    if faydark:
        assert campaign and usa
        inputs,end=faydark_inputs(inputs)
        road_frames.extend([129521,133400,135090,140636])
    # Sample moving enemies during the east and west fights, separately
    # from settled counter checks (the death callback can lag lethal damage).
    fights = (9800,15500) if usa else (9400,18800)
    args = [runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
            "--no-record","--replay",inputs,"--frames",str(end+1),"--frames-dir",folder]
    args.extend(["--frame-every","100000"])
    for frame in frames+(road_frames if campaign else []):
        args.extend(["--frame-at",str(frame)])
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        env = dict(os.environ,**native_scene.kelethin_environment(assets),RTA_NATIVE_MESH="1",
                   PS2_CAPTURE_AOT_DIR=scratch,PS2_CAPTURE_AOT_FRAMES=",".join(map(str,[*frames,*fights])),
                   PS2_CAPTURE_AOT_BASES="0x630000,0x1000000,0x4d8000")
        if prepared:
            from con_checkpoint import checkpoint_environment
            env.update(checkpoint_environment(game,folder))
            env.update(RTA_CON_ASSETS=str(assets),RTA_CON_LIBRARY=env["RTA_SAVES"],
                       RTA_CON_ROUTE_CHECKPOINTS="1",RTA_CON_TRAVEL="")
        with (folder/"run.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=1800 if faydark else 600)
        counts = [goblin_count(scratch,t) for t in frames]
        print("Village on foot",list(zip(frames,counts)))
        assert counts[0]==32 and counts[-1]==0 and counts==sorted(counts,reverse=True)
        assert any(0<n<16 for n in counts)
        for t in frames:
            party = (Path(scratch)/f"frame_{t:010}_004D8000.bin").read_bytes()
            assert struct.unpack_from("<f",party,(0xaf0 if usa else 0x23f0)+172)[0]>0,t
        # The engine recycles defeated actors. Live spawn identities may
        # disappear, but cannot reappear without an encounter reset.
        pool = 0x1a4c0 if usa else 0x1cec0
        def goblins(t):
            data = (Path(scratch)/f"frame_{t:010}_00630000.bin").read_bytes()
            for p in range(pool,pool+52*1280,1280):
                if struct.unpack_from("<I",data,p+72)[0]==(5309024 if usa else 5317792):
                    if struct.unpack_from("<f",data,p+552)[0]>0:
                        yield struct.unpack_from("<3f",data,p+948),struct.unpack_from("<3f",data,p+16)
        for t,side in zip(fights,(1,-1)):
            assert any(y>2000 and x*side>100 and math.dist((x,y),pos[:2])>32
                       for (x,y,_),pos in goblins(t)),("No patrol movement",t)
        for t,n in zip(frames,counts):
            living = {spawn for spawn,_ in goblins(t)}
            assert len(living)==n,(t,len(living),n)
            if t!=frames[0]:
                assert living<=previous,t
            previous = living
    log = (folder/"run.log").read_text(errors="replace")
    assert "[campaign] selected=con" in log
    if prepared:
        assert "[campaign] card=kelethin" in log and "card switch failed" not in log
        assert "folder save failed" not in log
    assert log.count("[campaign] village read")==(2 if faydark else 1)
    assert "fall recovery" not in log
    if campaign:
        import con_campaign
        check_actor_visibility(log)
        assert f"[campaign] fixed rooms={len(con_campaign.SLOTS)}" in log
        assert log.index("[campaign] speech thar01_006") < log.index("[campaign] Faydark meshes=")
        assert re.search(rf"\[support\] frame={road_end} slot=0 root=-?[.0-9]+ hit=1",log)
        assert log.index("[campaign] Faydark meshes=")<log.index("[campaign] speech iurd01_001")
        assert "[travel] visiting" not in log
        print("Reached the wood-elf scene on foot at the Lesser Faydark roadblock")
        if faydark:check_faydark_route(log)
        assert "unmapped" not in log, "Inspect memory diagnostics in run.log"
    else:
        assert "[campaign] Faydark meshes=" not in log
    assert re.search(rf"\[support\] frame={frames[-1]} slot=0 root=[.0-9]+ hit=1",log)


def check_gear(iso,profile,donor,folder):
    from unittest.mock import patch
    prepare(iso,donor,folder,"shop")
    delay = 0 if profile["game"]=="rta" else 1000
    party = 0x4da3f0 if delay else 0x4d8af0
    frames = [t+delay for t in (3320,6700,6950,7100)]
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        with patch.dict(os.environ,PS2_CAPTURE_AOT_DIR=scratch,
                        PS2_CAPTURE_AOT_FRAMES=",".join(map(str,frames)),
                        PS2_CAPTURE_AOT_BASES="0x4d8000"):
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="gear")
        assert speaker_visible(folder,6000+delay), "Missing repeat merchant conversation"
        initial,before,after,last = [inventory(scratch,t,party) for t in frames]
        print("Weapon purchase",[(gold,list(map(len,bags))) for _,gold,bags in (initial,before,after,last)])
        assert initial[1]==500 and before[1]==5000 and initial[2]==before[2]
        # The seeded US shop offers a Cast Iron Axe and EU a Weighted Dirk.
        assert after==last and before[1]-after[1]==(2784 if delay else 3190)
        assert len(after[2][0])==len(before[2][0])+1 and after[2][1:]==before[2][1:]


def check_clear(iso,profile,donor,folder):
    from unittest.mock import patch
    prepare(iso,donor,folder,"guard")
    delay = 0 if profile["game"]=="rta" else 1000
    frames = [t+delay for t in (3320,4100,5000,6000,7000,7650,7900)]
    # Before Thareil, after dismissing his reply and back in the village.
    rewards = [t+delay for t in (7900,8500,9750)]
    party = 0x4da3f0 if delay else 0x4d8af0
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        with patch.dict(os.environ,PS2_CAPTURE_AOT_DIR=scratch,
                        PS2_CAPTURE_AOT_FRAMES=",".join(map(str,frames+rewards[1:])),
                        PS2_CAPTURE_AOT_BASES="0x1000000,0x4d8000"):
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="clear")
        counts = [goblin_count(scratch,t) for t in frames]
        print("Assisted clear",counts)
        assert counts[:2]==[32,32] and counts[-2:]==[0,0] and counts==sorted(counts,reverse=True)
        assert any(0<n<32 for n in counts)
        snapshots = [inventory(scratch,t,party) for t in rewards]
        print("Level, gold and bag sizes",[(lvl,gold,list(map(len,bags))) for lvl,gold,bags in snapshots])
        assert snapshots[0]==snapshots[1]==snapshots[2],snapshots
    log = (folder/"run.log").read_text(errors="replace")
    assert log.split("[campaign] Faydark meshes=")[0].count("[campaign] village read")==1
    assert "[sweep] finished" in log
    check_lift(folder,profile,delay,3650)


def staged_lump(path):
    data=path.read_bytes()[4:]
    members={}
    for i in range(struct.unpack_from("<I",data)[0]):
        name,offset,size=struct.unpack_from("<III",data,4+i*12)
        key=data[name:data.index(b"\0",name)].decode("ascii")
        assert key not in members and offset%128==0 and offset+size<=len(data)
        members[key]=data[offset:offset+size]
    return members


def check_cave_paths(world,actors):
    # Coarse static check for disconnected rooms after rotations. Sample
    # the signed WORLD heights near the floor, excluding overhead geometry.
    # Live movement still checks actor radius, blockers and stair prompts.
    def read(fmt,offset):
        return struct.unpack_from("<"+fmt,world,offset)
    count,table=read("II",28)
    field={}
    for i in range(count):
        base,flags,x,y,z,c,s=read("IIiiihh",table+36*i+12)
        u,v,w,h=read("iiII",base)
        for j in range(h):
            b=(v+j)*(-4 if flags&1 else 4)
            for k,sample in enumerate(read(str(w)+"h",base+20+j*w*2)):
                height=z+(sample>>4)
                if not -150<height<150:continue
                a=(u+k)*4
                cell=(round((x+(c*a-s*b)/32767)/8),round((y+(s*a+c*b)/32767)/8))
                field[cell]=max(field.get(cell,-150),height)
    origin,=[pos for kind,pos,_,props in actors if kind=="Player1" and props.get("default")]
    def distance(cell,pos):
        return math.dist((8*cell[0],8*cell[1],field[cell]),pos)
    stack=[min(field,key=lambda cell:distance(cell,origin))]
    reached=set(stack)
    while stack:
        x,y=stack.pop()
        for cell in ((x+1,y),(x-1,y),(x,y+1),(x,y-1)):
            if cell in reached or cell not in field or abs(field[cell]-field[x,y])>12:continue
            reached.add(cell)
            stack.append(cell)
    for kind,pos,_,props in actors:
        if kind in ("Player1","PushTrigger","Savepoint","Portal") or "deathscript" in props:
            assert any(distance(cell,pos)<16 for cell in reached),(kind,pos,"unreachable")


def check_leader_names(folder,actors):
    from con_entry_assets import vocabulary
    bank=(folder/"gtext.lmp").read_bytes()
    start,size=struct.unpack_from("<II",bank,8)
    names=dict(vocabulary(bank[start:start+size]))
    keys={f"MBGoblin{i}".encode("ascii") for i in range(1,16)}
    assert keys<=names.keys()
    for kind,_,_,props in actors:
        if kind=="goblinleader1" and props.get("miniboss")=="1":
            assert props["name"].encode("ascii") in keys


def check_caves(folder,source,room):
    import con_scene
    from con_caves import SLOTS
    from con_story import Room,Script
    assert not room.state.flags.get("we_gotArmor")
    for i,slot in enumerate(SLOTS):
        files=staged_lump(folder/(slot+".bin"))
        assert slot+".world" in files
        actors=list(con_scene.objects(files["objects.ob"]))
        assert {"barrel","chest","powderkeg"}<={k for k,_,_,_ in actors},slot
        check_cave_paths(files[slot+".world"],actors)
        targets=[SLOTS[i-1] if i else "fay1"]
        if i<2:targets.append(SLOTS[i+1])
        assert sorted(p["from"] for k,_,_,p in actors if k=="Player1")==sorted(targets)
        exits=[p for k,_,_,p in actors if k=="PushTrigger"]
        assert sorted(p.get("level","fay1") for p in exits)==sorted(targets)
        cave=Room(source,"goblin1",room.state)
        cave.script=Script(files["script.scr"])
        assert all(p["action"] in cave.script.exports for p in exits)
        if i==0:assert b"fay1" in cave.script.strings.split(b"\0")
        check_leader_names(folder,actors)
        bosses=[v["deathscript"] for k,_,_,v in actors if k=="goblinleader1" and "deathscript" in v]
        assert len(bosses)==int(i==2)
        if bosses:
            cave.run(bosses[0])
            for _ in range(300):
                if not cave.deferred:break
                cave.tick()
            assert not cave.deferred and room.state.flags["we_gotArmor"]==1


def check_forest_callbacks(folder,donor):
    # Exercise the actual staged SCR for both callback orders. This checks
    # predicates independently of whether a replay wins the boss fight.
    import con_scene
    from con_story import Progress, Room, Script
    source=con_scene.Donor(donor)
    try:
        room=Room(source,"faydark1",Progress())
        members=staged_lump(folder/"faydark.bin")
        room.script=Script(members["script.scr"])
        actors=list(con_scene.objects(members["objects.ob"]))
        for name in ("boxafay","boxbfay"):
            assert any(k==name and p.get("lumpname")==name and p.get("breakable")=="1"
                       for k,_,_,p in actors),name
        check_leader_names(folder,actors)
        leader,=[p for k,_,_,p in actors if k=="goblinleader1" and "deathscript" in p]
        assert leader["wait"]==leader["miniboss"]=="1"
        ladder,=[v for k,_,_,v in actors if k=="PushTrigger" and v.get("action")=="newWorldffe4"]
        assert b"inmine1" in room.script.strings.split(b"\0")
        assert ladder["key"]=="returnebd7" and room.run(ladder["key"])==0
        room.run("cutScene15b6")
        assert room.cut=="we_scene1b"
        room.cut=None
        room.run("cutScene15b6")
        assert room.cut is None
        room.run(leader["deathscript"])
        assert room.run("returnebd7")==1
        room.run("if4cfb")
        assert room.cut=="we_scene1" and room.state.quests["upgrade2502"]=="locatete3cf"
        check_caves(folder,source,room)
        for kind,_,_,props in actors:
            if kind=="NPC":
                room.run(props["dialogscript"])
                assert room.dialog==props["name"] and room.dialog+".dbin" in members
    finally:
        source.close()


def check_quest(iso,profile,donor,folder,route):
    # Shorten only the encounter for this replay. Use the actual NPC,
    # trigger, dialogue, battle AI and original spawn/death scripts.
    from unittest.mock import patch
    seen = set()
    def encounter(props,xyz,angle,rng):
        enemy = "deathscript" in props
        if enemy in seen:
            return
        seen.add(enemy)
        if enemy:
            yield "goblinrecruit",(-1300,-1430,60)
        else:
            for x in (-1380,-1340,-1260,-1220):
                yield "woodelfsoldier",(x,-1450,60)

    from con_entry_assets import village_objects, village, redirect_lift
    from functools import partial
    def stage_village(*args):
        if route!="caves":return village(*args)
        # Only the disposable village lift is redirected. Both inter-floor
        # trips use the same staged scripts and objects as normal play.
        with patch("con_entry_assets.redirect_lift",
                   lambda script,dest,alias:redirect_lift(script,dest,"nitdung2")):
            return village(*args)
    with patch("con_entry_assets.village_objects",partial(village_objects,spawn_group=encounter)), \
         patch("con_entry_assets.village",stage_village):
        prepare(iso,donor,folder,"guard")
    delay = 0 if profile["game"]=="rta" else 1000
    # Read only the guest SCR counter in disposable test captures. Both
    # supported builds load the level script in this EE memory range.
    with tempfile.TemporaryDirectory(dir=folder) as scratch:
        frames = [3550+delay,3940+delay]
        with patch.dict(os.environ,PS2_CAPTURE_AOT_DIR=scratch,
                        PS2_CAPTURE_AOT_FRAMES=",".join(map(str,frames)),PS2_CAPTURE_AOT_BASES="0x1000000"):
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin=route)
        assert [goblin_count(scratch,t) for t in frames]==[1,0], "Unexpected goblin count"
    if route=="caves":
        check_forest_callbacks(folder,donor)
        log=(folder/"run.log").read_text(errors="replace")
        assert re.findall(r"\[campaign\] (\w+) meshes=",log)==["Kelethin","nitdung2","inmine2","nitdung2"]
        assert re.findall(r"placements=\d+ unsupported=(\d+)",log)==["0"]*4
        assert f"stopped after {6701+delay} frames" in log
        for tick,target in ((5350,(421,347,-1)),(6000,(3349,1501,1)),(6650,(421,347,-1))):
            match=re.search(rf"\[campaign\] frame={tick+delay} player=([^\s]+)",log)
            assert match and math.dist(tuple(map(float,match[1].split(","))),target)<60,(tick,match)
        print(profile["game"],"Goblin cave lower stairs round trip passed")
        return
    if route=="forest":
        check_forest_callbacks(folder,donor)
        check_forest_audio(folder,donor,delay)
        if profile["game"]=="rta":
            assert gate_subtitles(folder,7100), "Missing wood-elf captions"
        log = (folder/"run.log").read_text(errors="replace")
        assert re.findall(r"\[campaign\] fay1 tier=(\d+)",log)==["2"]
        assert speaker_visible(folder,4740+delay)
        assert f"stopped after {8301+delay} frames" in log
        assert re.findall(r"\[campaign\] (\w+) meshes=",log)==["Kelethin","Faydark"]
        assert re.findall(r"placements=\d+ unsupported=(\d+)",log)==["0","0"]
        for tick,target in ((5350,(2232,1489,-120)),(5850,(2160,510,-120)),(6600,(2050,205,-120)),
                            (7500,(2050,26,-120)),(8200,(2040,-68,-120))):
            match = re.search(rf"\[campaign\] frame={tick+delay} player=([^\s]+)",log)
            assert match and math.dist(tuple(map(float,match[1].split(","))),target)<100,(tick,match)
        print(profile["game"],"Lesser Faydark southern road passed")
        return
    check_lift(folder,profile,delay,0)


def check_lift(folder,profile,delay,combat_frames):
    assert speaker_visible(folder,3520+delay)
    delay += combat_frames
    log = (folder/"run.log").read_text(errors="replace")
    assert log.count("[campaign] selected=con")==1 and f"stopped after {6701+delay} frames" in log
    assert speaker_visible(folder,4740+delay)
    assert not speaker_visible(folder,6100+delay), "Repeated lift warning"
    areas = re.findall(r"\[campaign\] (\w+) meshes=",log)
    assert areas==["Kelethin","Faydark","Kelethin","Faydark"],areas
    assert re.findall(r"village read cleared=(\d+)",log)==["0","1"]
    assert re.findall(r"placements=\d+ unsupported=(\d+)",log)==["0"]*4
    def position(tick):
        match = re.search(rf"\[campaign\] frame={tick+delay} player=([^\s]+)",log)
        return tuple(map(float,match[1].split(",")))
    forest = position(5350)
    assert abs(forest[0]-2240)<100 and abs(forest[2]+120)<10,forest
    assert math.dist(forest,position(5650))>30, "No movement at the landing"
    assert math.dist(position(6100),(-1300,-1365,60))<60, "Wrong return point"
    assert math.dist(position(6650),forest)<100, "Wrong second landing"
    print(profile["game"],"Kelethin quest, lift round trip and revisit passed")


def play(iso,game,folder,settings,title):
    exe = "ps2run.exe" if os.name=="nt" else "ps2run"
    runner = ENGINE/"build"/("native-"+game)/exe
    env = dict(os.environ,**settings)
    env["PS2_WINDOW_TITLE"] = f"Kelethin integration test ({title})"
    subprocess.run([runner,"--disc",iso,"--game-dir","games/"+game,
                    "--memcard",folder/"test.ps2","--quick-dir",folder,
                    "--window","--no-record","--frames","216000"],
                   cwd=ENGINE,env=env,check=True)


def verify_travel(folder,game,home,arrivals):
    log=(folder/"run.log").read_text(errors="replace")
    names=re.findall(r"\[travel\] visiting (\w+) pages=",log)
    assert names==list(arrivals),("Unexpected visit order",names)
    if (folder/"encounter.txt").exists():
        import con_population
        return con_population.verify_encounter(log,names[0])
    scenes=re.findall(r"\[campaign\] (\w+) meshes=",log)
    walking=(folder/"walks.txt").exists()
    expected=["Kelethin"]+["Faydark","Kelethin"]*len(arrivals)
    assert scenes==(expected[:-1] if walking else expected),scenes
    assert re.findall(r"placements=\d+ unsupported=(\d+)",log)==["0"]*len(scenes)
    assert "[roster] players=1 attachments=" in log
    delay=0 if game=="rta" else 1000
    for i,(name,point) in enumerate(arrivals.items()):
        for side,target in enumerate((point,home)):
            if walking and side and i==len(names)-1:continue
            tick=native_scene.trip_tick(2*i+side,len(names),delay)+native_scene.trip_interval(len(names))-100
            if walking and not side:tick=native_scene.trip_tick(2*i,len(names),delay)+200
            row=re.search(rf"\[campaign\] frame={tick} player=([^\s]+)",log)
            assert row,(name,tick,"missing player")
            xyz=tuple(map(float,row[1].split(",")))
            if not side and (folder/"walks.txt").exists():
                _,join,direction=(folder/"walks.txt").read_text().splitlines()[i].split()
                before=native_scene.trip_tick(2*i,len(names),delay)+150
                match=re.search(rf"\[campaign\] frame={before} player=([^\s]+)",log)
                assert match,(name,before)
                start=tuple(map(float,match[1].split(",")))
                dx,dy=((1,0),(0,1),(-1,0),(0,-1))[int(direction)]
                print(name,join,direction,start,xyz)
                assert start[0]*dx+start[1]*dy<36<xyz[0]*dx+xyz[1]*dy
                assert re.search(rf"\[support\] frame={tick} slot=0 .*hit=1",log)
            else:
                assert math.dist(xyz,target)<85 and abs(xyz[2]-target[2])<24,(name,tick,xyz,target)
    assert f"stopped after {native_scene.trip_tick(2*len(names)-int(walking),len(names),delay)} frames" in log
    print(game,len(names),"native crossings passed" if walking else "native CON round trips passed",flush=True)


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--keep-artifacts", action="store_true", help="Keep successful trial files")
    parser.add_argument("iso",type=Path)
    parser.add_argument("donor",type=Path)
    parser.add_argument("--prepared",type=lambda p:Path(p).resolve(),
                        help="Read a built campaign with an isolated permanent-mode library for the normal menu replay")
    parser.add_argument("--play",action="store_true",help="Run manually in the game window")
    parser.add_argument("--arrival", choices=("village","patrol","shop","guard","baskets","edge","fall","portal","quest","forest","caves","clear","gear","walk","respawn","journey","campaign","faydark","greetings","thareil","checkpoint","act-checkpoints","campaign-checkpoint","pending-checkpoint","cancel-checkpoint","acceptance"),default="village")
    parser.add_argument("--rta-control",action="store_true",help="Back out, reopen Campaign and enter RTA")
    parser.add_argument("--party",action="store_true",help="Replay Reborn's local two-player inventory test")
    parser.add_argument("--import-from",type=Path,help="Exercise a disposable copy of a populated Universal library")
    parser.add_argument("--checkpoints",action="store_true",help="Reuse the isolated Kelethin checkpoint library")
    parser.add_argument("--route",nargs="+",help="Prefix a route with populated to load native actors")
    parser.add_argument("--roundtrip-at",nargs=2,type=int,metavar=("OUT","BACK"),
                        help="Interaction frames before regional boot delay in an automated round trip")
    parser.add_argument("--near-exit",choices=("both","return","west"),
                        help="Probe local footing on both legs, only the return, or west of the triggers")
    parser.add_argument("--wait-for-cut",metavar="CLIP",
                        help="Allow the destination CUT timeline to finish before the return input")
    parser.add_argument("--revisit-from",nargs=3,type=float,metavar=("X","Y","Z"),
                        help="Copy the return prompt near a cinematic landing for setup, then test the original on revisit")
    parser.add_argument("--advance-return",action="store_true",
                        help="Press Cross during the return wait to test for blocking dialogue")
    parser.add_argument("--return-approach",choices=("west","east","north","south"),
                        help="Stage 104 units from the return trigger and walk toward it before pressing")
    parser.add_argument("--return-placement",type=int,default=1,
                        help="One-based return trigger for --near-exit return, sharing the same action")
    parser.add_argument("--return-walk",type=int,metavar="FRAMES",
                        help="Override the stick duration in local frames before the final return")
    parser.add_argument("--return-arrival",action="store_true",
                        help="Start the return walk at the authored reverse arrival")
    parser.add_argument("--local-outbound",action="store_true",
                        help="Use narrow footing for the outward prompt before a return walk")
    parser.add_argument("--travel",nargs="+",help="Disposable CON world names in visit order, or all")
    args = parser.parse_args()
    if args.prepared and (args.play or args.route or args.arrival not in
                          ("campaign","faydark","campaign-checkpoint","pending-checkpoint","cancel-checkpoint")):
        parser.error("--prepared requires an automated campaign or checkpoint replay")
    if args.local_outbound and not args.return_approach:
        parser.error("--local-outbound requires --return-approach")
    if args.return_arrival and (not args.return_approach or not args.route or len(args.route)!=3):
        parser.error("--return-arrival requires a two-room return approach")
    if args.return_walk is not None and (not args.return_approach or not 1<=args.return_walk<=75):
        parser.error("--return-walk requires --return-approach and 1 to 75 frames")
    if args.near_exit and (args.play or not args.route or args.route[0]!="roundtrip"):
        parser.error("--near-exit requires an automated roundtrip")
    if args.revisit_from and (not args.return_approach or
                              not all(map(math.isfinite,args.revisit_from))):
        parser.error("--revisit-from requires a return approach and finite coordinates")
    if args.revisit_from and not args.wait_for_cut:
        out,back=args.roundtrip_at or (4350,5050)
        if back-out<700:
            parser.error("Allow at least 700 frames for the destination load and Start input")
    if args.wait_for_cut or args.revisit_from:
        if args.play or not args.route or len(args.route)!=3 or args.route[0]!="roundtrip":
            parser.error("Cinematic probes require an automated two-room roundtrip")
        if args.advance_return and not args.revisit_from:
            parser.error("Use --wait-for-cut without dialogue inputs")
    if args.advance_return and not args.return_approach:
        parser.error("--advance-return requires --return-approach")
    if args.return_approach and (args.near_exit!="return" or
            (args.roundtrip_at and args.roundtrip_at[1]-args.roundtrip_at[0]<300)):
        parser.error("--return-approach requires --near-exit return and at least 300 frames between presses")
    if args.return_placement!=1 and (args.return_placement<1 or args.near_exit!="return"):
        parser.error("Choose a positive placement with --near-exit return")
    if args.roundtrip_at:
        first,second=args.roundtrip_at
        if args.play or not args.route or args.route[0]!="roundtrip" or not 4000<=first<second<=6000:
            parser.error("Choose two increasing frames from 4000 to 6000 for an automated roundtrip")
    populated=args.route and args.route[0]=="populated"
    boss=args.route in (["boss","anthill2"],["defeat","orcleader1"],["defeat","anthill2"],["finale"],["victory"])
    if args.route in (["defeat","orcleader1"],["defeat","anthill2"],["victory"]) and not args.import_from:
        parser.error("Defeat replay requires --import-from with an equipped melee hero")
    if (args.route or args.travel) and (args.route and args.travel or args.checkpoints or
            (args.party and not populated) or (args.import_from and not (populated or boss)) or
            args.rta_control or args.arrival!="village"):
        parser.error("Use populated routes for parties and populated or boss routes for imports. Travel cannot share a checkpoint session")
    if args.checkpoints and (not args.play or args.arrival!="village" or args.import_from):
        parser.error("--checkpoints requires manual village entry without --import-from")
    if args.import_from and (args.play or args.party or args.rta_control or args.arrival!="village"):
        parser.error("--import-from requires an automated solo village, populated route or boss run")
    if args.rta_control and (args.play or args.party or args.arrival!="village"):
        parser.error("--rta-control requires a single-player automated village run")
    if args.party and (args.play or args.arrival!="village"):
        parser.error("--party requires an automated village or populated route run")
    if args.arrival=="fall" and args.play:
        parser.error("The forced fall requires an automated disposable card")
    if args.arrival in ("clear","quest","forest","caves","gear","walk","respawn","journey","campaign","faydark","greetings","thareil","checkpoint","act-checkpoints","campaign-checkpoint","pending-checkpoint","cancel-checkpoint","acceptance") and args.play:
        parser.error("This test fixture requires -Automated via Tests/Test-Kelethin.ps1")
    iso = args.iso.resolve()
    profile = rta_profile.identify(iso)
    game = profile["game"]
    if args.checkpoints:
        from con_checkpoint import checkpoint_environment, lib
        folder = (ENGINE/"build").resolve()/"kelethin-playtest"
        folder.mkdir(exist_ok=True)
        env = checkpoint_environment(game,folder)
        with lib.locked(folder):
            prepare(iso,args.donor.resolve(),folder,"village")
            print("Checkpoint library",env["RTA_SAVES"],flush=True)
            return play(iso,game,folder,env,"isolated checkpoints")
    if args.route:
        import con_routes
        with trial_directory(ENGINE/"build", "routes-", args.keep_artifacts) as folder:
            if args.import_from:
                import shutil
                version=(args.import_from/"current").read_text().strip()
                if not re.fullmatch(r"[0-9]{19}",version):
                    raise ValueError("Expected a populated Universal library")
                folder=folder/"Universal"
                shutil.copytree(args.import_from/version,folder/version)
                (folder/"current").write_text(version)
            if args.near_exit:
                from unittest.mock import patch
                from con_gap_test import nearby,return_marker,arrival_start
                import con_rooms
                landing=con_routes.landing
                legs=iter(("out","return"))
                alternate=None
                if args.return_placement!=1 or args.return_arrival:
                    from contextlib import closing
                    import con_scene
                    with closing(con_scene.Donor(args.donor.resolve())) as source:
                        network=con_routes.Network(source)
                        reverse=[e for e in network.edges if e.method=="push"
                                 and (e.source,e.target)==(args.route[2],args.route[1])]
                        if args.return_placement>len(reverse):
                            parser.error("No such return placement")
                        alternate=reverse[args.return_placement-1]
                        if args.return_arrival:
                            arrival=return_marker(network,alternate)
                        if (alternate.action,alternate.gate)!=(reverse[0].action,reverse[0].gate):
                            parser.error("Alternate return must share the original action and predicate")
                def footing(world,marker,radius):
                    leg=next(legs)
                    if args.near_exit=="return" and leg=="out":
                        if args.local_outbound:
                            return nearby(world,[marker])
                        return landing(world,marker,radius)
                    if leg=="return" and alternate:
                        marker=con_rooms.Entry(alternate.position,alternate.angle,"","",True,None)
                    point=marker.position
                    if args.return_approach:
                        dx,dy={"west":(1,0),"east":(-1,0),"north":(0,1),"south":(0,-1)}[args.return_approach]
                        anchor=(point[0]-104*dx,point[1]-104*dy,point[2])
                        marker=con_rooms.Entry(anchor,0,"","",True,None)
                        lx=255 if dx+dy>0 else 0
                        ly=255 if dx-dy>0 else 0
                        if args.advance_return:
                            (folder/"advance-return.txt").touch()
                        (folder/"return-stick.txt").write_text(f"{lx} {ly}")
                        if args.return_walk:
                            (folder/"return-walk.txt").write_text(str(args.return_walk))
                    if args.near_exit=="west":
                        marker=con_rooms.Entry((point[0]-48,*point[1:]),0,"","",True,None)
                    pos=arrival_start(world,arrival) if args.return_arrival else nearby(world,[marker])
                    if args.return_approach and math.dist(anchor,pos)>48:
                        raise ValueError(f"Unsupported return approach at {anchor}")
                    print("Trigger",point,"from",pos,flush=True)
                    return pos
                from contextlib import ExitStack
                with ExitStack() as stack:
                    stack.enter_context(patch.object(con_routes,"landing",footing))
                    if args.revisit_from:
                        import con_events
                        populate=con_events.populate
                        def setup_return(host,net,edge,actors,*rest):
                            members=populate(host,net,edge,actors,*rest)
                            if edge.source==args.route[2]:
                                selected=alternate or edge
                                kind,_,angle,fields=next(row for row in actors if row[0]=="PushTrigger"
                                    and row[3].get("action")==selected.action and tuple(row[1])==selected.position)
                                if math.dist(args.revisit_from,selected.position)<512:
                                    raise ValueError("Setup prompt must be separate from the authored exit")
                                actors.append((kind,tuple(args.revisit_from),angle,fields.copy()))
                                (folder/"revisit.txt").write_text(" ".join(map(str,args.revisit_from)))
                            return members
                        stack.enter_context(patch.object(con_events,"populate",setup_return))
                    expected=con_routes.prepare(iso,args.donor.resolve(),folder,args.route,True)
                    if args.revisit_from and not (folder/"revisit.txt").exists():
                        raise ValueError("No return prompt for revisit")
            else:
                expected=con_routes.prepare(iso,args.donor.resolve(),folder,args.route,not args.play)
            if args.wait_for_cut:
                from contextlib import closing
                import con_scene,con_story
                with closing(con_scene.Donor(args.donor.resolve())) as donor:
                    room=con_story.Room(donor,args.route[2],con_story.Progress())
                    duration=max(row[0] for row in room.timeline(args.wait_for_cut))
                first,back=args.roundtrip_at or (4350,5050)
                # Preserve the normal load and approach allowance. Use the
                # longer NTSC frame budget on both builds to cover PAL too.
                args.roundtrip_at=(first,back+math.ceil(duration*60))
                (folder/"wait-for-cut.txt").touch()
                print("Waiting for",args.wait_for_cut,duration,"return frame",args.roundtrip_at[1],flush=True)
            if args.roundtrip_at:
                (folder/"interaction-frames.txt").write_text(" ".join(map(str,args.roundtrip_at)))
            if args.play:
                return play(iso,game,folder,dict(native_scene.kelethin_environment(folder),RTA_CON_TRAVEL="1"),"Temporary route")
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="links",party=args.party,ranger=args.party)
            con_routes.verify(folder,game,expected,native_scene,party=args.party)
            if args.return_arrival:
                segment=(folder/"run.log").read_text(errors="replace").split("[travel] visiting ")[-2]
                points=[tuple(map(float,p.split(","))) for p in
                        re.findall(r"\[campaign\] frame=\d+ player=(\S+)",segment)]
                if not points or math.dist(points[0],arrival.position)>64 or abs(points[0][2]-arrival.position[2])>24:
                    raise ValueError("Unexpected return landing")
                distance=math.dist(points[-1],alternate.position)
                if distance>85 or distance>math.dist(points[0],alternate.position)-20:
                    raise ValueError("Return walk did not reach the requested exit")
                print("Return approach",points[0],points[-1],"distance",distance)
            if args.import_from:
                assert (folder/"current").read_text()==version
                assert "[import-preview]" in (folder/"run.log").read_text(errors="replace")
            return
    if args.travel:
        import con_travel
        # A full trip set is several GB. Discard it with the scratch card.
        with trial_directory(ENGINE/"build", "travel-", args.keep_artifacts) as folder:
            home,arrivals=con_travel.prepare(iso,args.donor.resolve(),folder,args.travel)
            if args.play:
                return play(iso,game,folder,dict(native_scene.kelethin_environment(folder),RTA_CON_TRAVEL="1"),
                            "Temporary travel - PgUp/PgDn")
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="travel")
            return verify_travel(folder,game,home,arrivals)
    with trial_directory(ENGINE/"build", "kelethin-", args.keep_artifacts) as folder:
        return run_trial(args, parser, iso, profile, game, folder)


def run_trial(args, parser, iso, profile, game, folder):
    print("Isolated test directory", folder, flush=True)
    if args.arrival in ("clear","gear"):
        test_runner = ENGINE/"build"/("native-"+game)/("kelethin_clear.exe" if os.name=="nt" else "kelethin_clear")
        if not test_runner.is_file():
            parser.error("Build the kelethin_clear test target first. See engine/docs/campaign-bridge.md")
    if args.arrival=="act-checkpoints":
        from con_checkpoint import check_checkpoint, lib
        for room in ("hub",*lib.CON_HUBS):
            trial=folder/room
            trial.mkdir()
            check_checkpoint(iso,game,args.donor.resolve(),trial,room)
        return
    if args.arrival in ("checkpoint","campaign-checkpoint","pending-checkpoint","cancel-checkpoint"):
        from con_checkpoint import check_checkpoint
        return check_checkpoint(iso,game,args.donor.resolve(),folder,campaign=args.arrival!="checkpoint",
                                pending=args.arrival in ("pending-checkpoint","cancel-checkpoint"),
                                cancel=args.arrival=="cancel-checkpoint",prepared=args.prepared)
    if args.arrival=="faydark":
        import json
        if game!="rta" or json.loads((args.donor/"con.json").read_text())["profile"]!="con-us":
            parser.error("Faydark inputs require US host and US donor")
        return check_journey(iso,profile,args.donor.resolve(),folder,campaign=True,faydark=True,prepared=args.prepared)
    if args.arrival in ("journey","campaign"):
        return check_journey(iso,profile,args.donor.resolve(),folder,campaign=args.arrival=="campaign",prepared=args.prepared)
    if args.arrival in ("walk","respawn"):
        return check_walk(iso,profile,args.donor.resolve(),folder,args.arrival)
    if args.arrival=="gear":
        return check_gear(iso,profile,args.donor.resolve(),folder)
    if args.arrival=="clear":
        return check_clear(iso,profile,args.donor.resolve(),folder)
    if args.arrival in ("quest","forest","caves"):
        return check_quest(iso,profile,args.donor.resolve(),folder,args.arrival)
    source = {"acceptance":"village","edge":"baskets","fall":"baskets","greetings":"village","thareil":"guard"}.get(args.arrival,args.arrival)
    spawn = prepare(iso,args.donor.resolve(),folder,source)
    if args.arrival=="fall":
        # Only override the temporary intro spawn. The normal basket
        # platform has a known unsupported spot just past its rail.
        entry = folder/"entry.bin"
        archive = entry.read_bytes()
        original = struct.pack("<3f",*spawn)
        assert archive.count(original)==1
        entry.write_bytes(archive.replace(original,struct.pack("<3f",289,1065,120)))
    if args.import_from:
        check_import_return(iso,game,folder,args.import_from)
    elif args.arrival=="patrol" and not args.play:
        check_patrol(iso,profile,args.donor.resolve(),folder)
        verify(folder,game,args.arrival,spawn,args.party)
    elif args.play:
        play(iso,game,folder,native_scene.kelethin_environment(folder),"temporary saves")
    elif args.rta_control:
        native_scene.capture(iso,profile,folder,False,hub=True,kelethin="rta-control")
        log = (folder/"run.log").read_text(errors="replace")
        assert log.count("[campaign] picker frame=")==2
        assert "[campaign] selected=rta" in log and "[campaign] selected=con" not in log
        assert "[campaign] Kelethin meshes=" not in log and "[roster] players=1 attachments=" in log
        print(game,"Campaign Back and RTA control passed")
    else:
        native_scene.capture(iso,profile,folder,False,hub=True,kelethin=args.arrival,
                             party=args.party,ranger=args.party)
        verify(folder,game,args.arrival,spawn,args.party)


if __name__ == "__main__":
    run()
