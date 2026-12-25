"""Run with no inputs for fixtures or pass built, supported ISO paths for live tests."""
import io
import re
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ENGINE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ENGINE/"scripts"))
import rta_profile
import rta_scene as scene


class SceneTests(unittest.TestCase):
    def test_portable_headers_do_not_call_guest_runtime(self):
        headers = list((ENGINE / "runtime/include/champions").glob("*.hpp"))
        reusable = list((ENGINE / "runtime/include/engine").rglob("*.hpp"))
        self.assertTrue(reusable)
        for path in reusable:
            self.assertNotRegex(path.read_text(), r'\bchampions\b|usa-2\.00|eu-1\.01')
        headers.extend(reusable)
        self.assertTrue(headers)
        for path in headers:
            with self.subTest(header=path.name):
                self.assertNotRegex(path.read_text(), r'ps2::|#include\s*[<"](?:\.\./)?ps2/|\bg_ram\b|\b(?:ld|st)(?:8|16|32|64)\(')

    def test_native_models_have_no_draw_hooks(self):
        patch=(ENGINE/"scripts/rta_prompt.py").read_text()
        scene_header=(ENGINE/"runtime/include/ps2/rta_scene.hpp").read_text()
        for name in ("sceneObject","sceneWorn","objectPose(","wornModel(","transientActors("):
            self.assertNotIn(name,patch)
            self.assertNotIn(name,scene_header)

    def test_skin_strip(self):
        # One rigid run followed by a two-joint vertex. Slot 3 reuses vertex 0.
        positions = struct.pack("<9h",0,0,0,16,0,0,0,16,0)
        scatter = bytes(12)+struct.pack("<9H",32769,1,13,32773,1,1,9,1,1)
        weights = bytes([0,255,255,2,0,128,4,127])
        tags = struct.pack("<H",32772)+bytes(30)
        parts = list(zip([105,106,105,110,109,108,101],
                         [positions,bytes(9),scatter,weights,bytes(8),tags,bytes(16)]))
        result = scene.decode_strip(parts)
        self.assertEqual(result["indices"],[0,1,2,0])
        self.assertEqual(result["triangles"],[[0,1,2],[2,1,3]])
        self.assertEqual(result["skin"][2],[(0,128/255),(1,127/255)])
        self.assertEqual(result["positions"][1],[1,0,0])
        for i in range(7):
            broken = parts.copy()
            broken[i] = (parts[i][0],b"")
            with self.assertRaises(ValueError):
                scene.decode_strip(broken)
        with self.assertRaises(ValueError):
            list(scene.strips(bytes(48)))

    def test_affine(self):
        m = [0,1,0,-1,0,0,0,0,1,10,20,30]
        self.assertEqual(scene.camera_space(m,[1,2,3]),[8,21,33])

    def test_draws(self):
        vertex = scene.VERTEX.pack(1,2,3,4,0.5,1.,2.,8,9,10)
        data = b"RGS1"
        for prim,n in enumerate([1,2,2,3,3,3,2,1]):
            data += scene.STATE.pack(prim,*([0]*10))+vertex*n
        self.assertEqual([len(v) for _,v in scene.draws(data+b"DONE")],list(scene.COUNTS))
        for suffix in (b"",b"FULL",b"DON"):
            with self.assertRaises(ValueError):
                list(scene.draws(data+suffix))

    def test_bad_extent(self):
        with self.assertRaises(ValueError):
            list(scene.entries(io.BytesIO(b"\x01\x00\x00\x00"+bytes(12)),0,16))

    def test_ambiguous_bindings(self):
        pair = dict(signature=123,width=8,height=4,textureSample=42,family="test")
        assets = dict(archives={},equipment={"one":[dict(pair,variant=i) for i in (7,8)]})
        meta = dict(bindings=[dict(pair,mesh=1),dict(pair,mesh=2)])
        meta["bindings"][1]["textureSample"] = 24
        scene.link(meta,assets)
        self.assertEqual(len(meta["bindings"][0]["candidates"]),2)
        self.assertFalse(meta["bindings"][1]["candidates"])


def capture(iso,profile,folder,enabled,hub=False,ranger=False,party=False,lifecycle=False,checkpoint=False,shop=False):
    game = profile["game"]
    usa = game=="rta"
    frame = 8400 if usa else (9400 if hub else 4100)
    if shop:
        frame = 8740
    exe = "ps2run.exe" if os.name=="nt" else "ps2run"
    runner = ENGINE/"build"/("native-"+game)/exe
    args = [runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
            "--frames",str(frame+5),"--no-record","--frame-every","1000",
            "--frames-dir",folder,"--frame-at",str(frame),"--press","300:start"]
    # Standard PAL coverage stops at creation. Explicit exports enter the hub on both discs.
    inputs = [(600,frame,100,"cross")]
    if usa or hub:
        inputs = [(600,2000,100,"cross"),(2000,2200,10,"right:5"),(2300,2500,100,"cross"),
                  (2500,2650,22,"right:6"),(2700,2830,22,"down:6"),(2900,2910,10,"right:7"),
                  (3000,3700,100,"cross"),(3850,4400,12,"right:5"),(4500,5200,100,"cross"),
                  (5300,5310,10,"up"),(5400,5410,10,"left"),(5500,frame,100,"cross")]
    if party:
        args.extend(["--press",f"{1050 if usa else 1450}:down:5"])
    elif hub:
        args.extend(["--save-state",f"{frame-100}:{folder/'hub.state'}"])
    delay=1000 if hub and not usa else 0
    for start,stop,step,key in inputs:
        for n in range(start if start==600 else start+delay,min(stop+delay,frame),step):
            if shop and n>6700:
                break
            if not party or n<5700+delay:
                args.extend(["--press",f"{n}:{key}"])
            if party and 1400+delay<=n<5600+delay:
                args.extend(["--press",f"{n+4800+delay}:p2:{key}"])
    if party:
        # P1 accepts the handoff. P2 picks Vah Shir and finishes creation.
        for n in (5800,5830):
            args.extend(["--press",f"{n+delay}:p2:right:5"])
        for n in range(10400,13000,100):
            pad="p2" if n<11400 else "p1"
            args.extend(["--press",f"{n+2*delay}:{pad}:cross"])
        tick=13200+2*delay
        args[args.index("--frames")+1]=str(tick+1002)
        for offset,key in [(20,"select"),(140,"p2:select"),(240,"circle"),
                           (360,"p2:select"),(490,"p2:cross"),(610,"p2:circle"),
                           (750,"select"),(880,"circle")]:
            args.extend(["--press",f"{tick+offset}:{key}:5"])
    if ranger:
        # Change the default Iksar class before leaving the class picker.
        for n in range(1550 if usa else 1950, 1610 if usa else 2010, 20):
            args.extend(["--press",f"{n}:left:5"])
    if lifecycle:
        # Exit through the pause menu to repopulate the original intro pool.
        args[args.index("--frames")+1]=str(frame+2605)
        for offset,key in [(20,"select"),(340,"circle"),(710,"start"),
                           (800,"down"),(830,"down"),(860,"down"),(890,"down"),
                           (920,"down"),(1040,"cross"),(1170,"left"),(1230,"cross")]:
            args.extend(["--press",f"{frame+offset}:{key}:5"])
    env = dict(os.environ,RTA_SCENE_DIR=str(folder),RTA_SCENE_FRAME=str(frame if enabled else 0),
               RTA_NATIVE_MESH="1",RTA_SAVES=str(folder))
    if shop:
        import rta_content
        digest,pack,_ = rta_content.distribution(ENGINE.parent/"Content")
        gameplay,titles=rta_content.split_names(rta_content.decode_pack(pack))
        env.update(RTA_CONTENT_HASH=digest,RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=titles,
                   PS2_NO_LOG_COPY="1",PS2_KEYS=str(folder/"keys.ini"))
        # First conversation, enter Firiona's shop, buy tab, then hover the sword.
        args[args.index("--save-state")+1]=f"{frame}:{folder/'shop.state'}"
        args.extend(["--axis","6810:lx:255:48","--axis","6810:ly:0:48",
                     "--axis","8660:lx:255:5"])
        for key in ("7130:square:6 7270:cross:4 7360:cross:6 7440:cross:6 7520:cross:6 "
                    "7580:cross:6 7640:cross:6 7700:cross:6 7780:cross:6 7890:square:6 "
                    "8010:cross:7 8100:cross:7 8350:down:6 8400:cross:7 8540:cross:6").split():
            args.extend(["--press",key])
    if lifecycle:
        env["RTA_LIFECYCLE"]="1"
    if checkpoint:
        # Save before the title-to-hub music switch. Replay with the same
        # absolute input timestamps and compare raw pre-device samples.
        cut = 5000 if usa else 6000
        state = folder/"early.state"
        args[args.index("--save-state")+1] = f"{cut}:{state}"
        args[args.index("--frame-every")+1] = "99999"
        args.extend(["--quick-dir",folder])
        env.update(PS2_NO_LOG_COPY="1",PS2_KEYS=str(folder/"keys.ini"),
                   PS2_DUMP_AUDIO=str(folder/"continuous.wav"))
    with (folder/"run.log").open("wb") as log:
        subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                       check=True,timeout=600)
    if checkpoint:
        i = args.index("--save-state")
        args[i:i+2] = ["--load-state",state]
        env["PS2_DUMP_AUDIO"] = str(folder/"resume.wav")
        with (folder/"resume.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=600)
        def cycles(name):
            text = (folder/name).read_text(errors="replace")
            return int(re.search(rf"stopped after {frame+5} frames, (\d+) cycles",text)[1])
        import wave
        def samples(name):
            with wave.open(str(folder/name),"rb") as wav:
                assert (wav.getnchannels(),wav.getsampwidth(),wav.getframerate()) == (2,2,48000)
                return wav.readframes(wav.getnframes())
        resumed = samples("resume.wav")
        assert len(resumed)>4*48000 and samples("continuous.wav").endswith(resumed)
        assert cycles("run.log")==cycles("resume.log")
        print(game,cut,cycles("resume.log"),"cycles,",len(resumed)//4,"matching stereo frames")
    return folder/f"scene-{frame}.json"


def transient_samples(log):
    # Only count complete, shared submissions. An identity alone is not
    # evidence that any part was successfully drawn.
    drawn={(frame,actor):int(generation) for frame,actor,generation,n,total in re.findall(
        r"\[transient-draw\] frame=(\d+) id=(\d+) generation=(\d+) shared=(\d+) pieces=(\d+)",log)
        if generation!="0" and n==total and n!="0"}
    for frame,role,slot,actor in re.findall(
            r"\[transient-life\] frame=(\d+) role=(\w+) slot=(\d+) id=(\d+)",log):
        if (frame,actor) in drawn:
            yield int(frame),role,int(slot),int(actor),drawn[frame,actor]


def check_shots(log):
    shots={}
    for _,role,slot,actor,generation in transient_samples(log):
        if role=="shot":
            assert shots.setdefault(slot,{}).setdefault(actor,generation)==generation
    repeated=[(slot,ids) for slot,ids in shots.items() if len(ids)>1]
    assert repeated,"No reused projectile slot rendered"
    for slot,ids in repeated:
        assert len(set(ids.values()))==len(ids)
        for actor,generation in list(ids.items())[:-1]:
            assert f"slot={slot} event=release retired={actor}\n" in log
            assert f"event=despawn generation={generation} parent=0" in log
    return sum(map(len,shots.values()))


def check_breakage(log):
    records={}
    for frame,role,slot,actor,generation in transient_samples(log):
        records.setdefault(slot,[]).append((frame,role,actor,generation))
    for slot,items in records.items():
        before,after=items[0],items[-1]
        if before[1]!="barrel" or after[1]!="fragment":
            continue
        assert before[2]!=after[2] and before[3]!=after[3]
        assert f"slot={slot} event=release retired={before[2]}\n" in log
        assert f"event=despawn generation={before[3]} parent=0" in log
        for adjacent in (slot-1,slot+1):
            neighbors=records[adjacent]
            assert neighbors[0][0]<=before[0] and neighbors[-1][0]>=after[0]
            assert len({row[1:] for row in neighbors})==1
        return slot
    raise AssertionError("No visible barrel-to-fragment slot reuse")


def check_lifecycle(log,frame):
    check_shots(log)
    # Match IDs dynamically. A slot number is local to the adapter, a
    # generation belongs to the renderer, and neither is a game address.
    areas=re.findall(r"\[terrain\] gameplay area=([0-9a-f]+)",log)
    assert "6f72746e69" in areas and "627568" in areas[areas.index("6f72746e69")+1:]
    assert "6f72746e69" in areas[areas.index("627568")+1:], "Intro did not reload"
    replacements=[]
    freed={}
    allocated=set()
    actors={}
    links={}
    events={}
    for line in log.splitlines():
        if line.startswith("[pool-life]"):
            row=dict(x.split("=") for x in line.split()[1:])
            slot=row["slot"]
            if row["event"]=="release":
                freed[slot]=row["retired"]
                allocated.discard(slot)
            elif freed.get(slot,"0")!="0":
                allocated.add(slot)
        elif line.startswith("[actor-life]"):
            row=dict(x.split("=") for x in line.split()[1:])
            slot=row["slot"]
            if slot in allocated and row["allocated"]=="1" and row["released"]=="1":
                assert row["id"]!=freed[slot]
                actors[row["id"]]=slot
                if row["sameModel"]=="1" and row["prior"]==freed[slot]:
                    replacements.append((slot,row["prior"],row["id"]))
        elif line.startswith("[actor-link]"):
            row=dict(x.split("=") for x in line.split()[1:])
            links.setdefault(int(row["frame"]),{})[row["id"]]=row["generation"]
        elif line.startswith("[graph-life]"):
            row=dict(x.split("=") for x in line.split()[1:])
            events.setdefault(row["generation"],[]).append(row["event"])
    assert actors, "No recycled pool slot observed"
    assert "[inventory-pass] original=1" in log and "[inventory-pass] original=0" in log
    survivors=[]
    for actor,generation in links.get(frame,{}).items():
        if actor not in actors or links.get(frame+600,{}).get(actor)!=generation:
            continue
        changes=events[generation]
        if changes[:3]==["spawn","hidden","shown"]:
            survivors.append(actors[actor])
    assert survivors, "No recycled actor retained across inventory"
    rendered=[]
    generations={actor:g for sample in links.values() for actor,g in sample.items()}
    for slot,old,new in replacements:
        if old not in generations or new not in generations:
            continue
        a,b=generations[old],generations[new]
        assert old!=new and a!=b and events[a][-1]=="despawn" and events[b][0]=="spawn"
        rendered.append(slot)
    assert rendered, "No same-model actor slot reuse across intro reload"
    return survivors,rendered


def check_ranger(iso,profile,folder):
    game=profile["game"]
    frame=8400 if game=="rta" else 9400
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
          "--no-record","--load-state",folder/"hub.state","--frames",str(frame+505),
          "--press",f"{frame+20}:select:5","--axis",f"{frame+200}:rx:255:90",
          "--press",f"{frame+420}:circle:5","--frame-every","100"]
    # Same absolute field numbers for each renderer. Include both parities,
    # the first fully black field, and the return from the menu to the hub.
    opening=range(21,68)
    closing=range(420,489 if game=="rta" else 478)
    for offset in (*opening,*closing):
        args.extend(["--frame-at",str(frame+offset)])
    args.extend(["--frames-dir",folder])
    log=subprocess.run(args,cwd=ENGINE,env=dict(os.environ,RTA_SAVES=str(folder)),
                       stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True,timeout=240).stdout
    for trace in ((folder/"run.log").read_bytes(),log):
        assert b"[retarget] model=11 job=3 bones=64" in trace
        assert b"[bow-socket] model=11 joint=42" in trace
        assert re.search(rb"\[socket\].*joint=42\b",trace)
        assert not re.search(rb"\[(native-incomplete|native-fallback|model-miss|asset-miss)\]|unsupported=[1-9]",trace)
    assert re.findall(rb"\[inventory-pass\] original=(\d)",log)==[b"1",b"0"]
    assert b"[inventory-owner] model=11 slot=0" in log
    # Same checkpoint and inputs. Compare the original moving preview,
    # pedestal and UI together, including a right-stick turn.
    reference=folder/"hybrid"
    reference.mkdir()
    subprocess.run(args[:-1]+[reference],cwd=ENGINE,
                   env=dict(os.environ,RTA_SAVES=str(folder),RTA_VISUAL="16"),
                   stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True,timeout=240)
    fadeOut,fadeIn=[],[]
    closingBlack=False
    for offset in (*opening,100,200,300,400,*closing):
        name=f"frame_{frame+offset:05}.ppm"
        a=(folder/name).read_bytes()
        b=(reference/name).read_bytes()
        if offset in closing and not closingBlack and not any(b.split(b"\n",3)[3]):
            assert a==b,name
            closingBlack=True
        if offset<=43 or closingBlack:
            # Reborn retains its own lighting on both sides of the panel.
            # Check the actual fade, including the full world and black end,
            # while keeping byte equality for the original animated menu.
            x,y=(image.split(b"\n",3)[3] for image in (a,b))
            assert len(x)==len(y)>0,name
            (fadeOut if offset<=43 else fadeIn).append(sum(x)/len(x))
            if offset==43:
                assert not any(y) and max(x)<=1,name
            if closingBlack and min(max(x),max(y))==0:
                assert max(max(x),max(y))<=8,name
        else:
            assert a==b,name
    assert closingBlack
    for levels in (fadeOut,fadeIn[::-1]):
        assert levels[0]>10 and levels[-1]<6
        assert all(-.5<=a-b<=levels[0]*.2 for a,b in zip(levels,levels[1:])),levels
    print(profile["id"],"Iksar Ranger hub and inventory submission verified")


def check_native_effects(iso,profile,folder):
    # No scene dump, preview flag or GS capture. Exercise normal player settings.
    game=profile["game"]
    frame=8400 if game=="rta" else 9400
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
          "--no-record","--load-state",folder/"hub.state","--frames",str(frame+5),
          "--frame-at",str(frame),"--frame-every","10000","--frames-dir",folder]
    def replay(flags,dense=False,content=True,cull=True):
        env=dict(os.environ,RTA_GPU_CULL=str(int(cull)),RTA_CONTENT=str(int(content)),RTA_VISUAL=str(65536|16|flags),RTA_ENGINE_STATS="1",
                 RTA_TEXT="1",RTA_SAVES=str(folder))
        for key in ("RTA_TERRAIN_PASS","RTA_SCENE_FRAME","RTA_NATIVE_SCENE","RTA_NATIVE_PREVIEW"):
            env.pop(key,None)
        image=folder/f"frame_{frame:05}.ppm"
        image.unlink(missing_ok=True)
        cmd=args.copy()
        if dense:
            cmd[cmd.index("--frame-every")+1]="1"
        log=subprocess.run(cmd,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                           check=True,timeout=240).stdout
        if flags&1024 and content:
            assert b"[content] entries=" in log and b"[content] sampled imported animation" in log
        if dense:
            uploads=re.findall(rb"\[native-upload\] frames=(\d+) requested=(\d+) reused=(\d+) capacity=(\d+)",log)
            assert uploads and 0<int(uploads[-1][2])<=int(uploads[-1][1]), uploads
            meshes=re.findall(rb"\[resident\] meshes=(\d+) groups=(\d+) uploaded=(\d+) total=(\d+)",log)
            assert meshes and any(0<int(groups)<=int(n) and int(sent)<int(total)
                                  for n,groups,sent,total in meshes), meshes
            print(profile["id"],"resident geometry",meshes[-1],"atlas traffic",uploads[-1],flush=True)
        assert b"[native-fallback]" not in log
        assert b"overlay=0" in log and b"[native-incomplete]" not in log and b"[model-miss]" not in log
        if flags&4096:
            side=192 if flags&32768 else 384
            assert re.search(rb"casters=[1-9]\d* water=\d* map="+str(side*side).encode(),log)
        return image.read_bytes()
    # Enter the inventory via normal controls and let the opening animation settle.
    menu=args.copy()
    menu[menu.index("--frames")+1]=str(frame+303)
    menu[menu.index("--frame-at")+1]=str(frame+301)
    menu[menu.index("--frame-every")+1]=str(frame+300)
    menu.extend(["--press",f"{frame+20}:select:5","--press",f"{frame+140}:left:15",
                 "--axis",f"{frame+200}:lx:0:12","--axis",f"{frame+200}:ly:0:6"])
    env=dict(os.environ,RTA_VISUAL="97744",RTA_ENGINE_STATS="1",RTA_SAVES=str(folder))
    trace=subprocess.run(menu,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                         check=True,timeout=240).stdout
    frames=[line for line in trace.splitlines() if line.startswith(b"[inventory-pass]")]
    assert frames and b"original=1" in frames[-1],frames[-3:]
    assert b"[model-miss]" not in trace
    # Adjacent original fields alternate. Compare each to the corresponding
    # Hybrid field rather than treating interlacing as a layout change.
    reference=folder/"hybrid-fields"
    reference.mkdir()
    control=menu.copy()
    control[control.index("--frames-dir")+1]=reference
    subprocess.run(control,cwd=ENGINE,env=dict(env,RTA_VISUAL=str(97744 & ~65536)),
                   stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True,timeout=240)
    for index in (frame+300,frame+301):
        name=f"frame_{index:05}.ppm"
        pixels=(folder/name).read_bytes()
        assert pixels.startswith(b"P6") and pixels==(reference/name).read_bytes(),name
    print(profile["id"],"both inventory fields matched Hybrid",flush=True)
    base=replay(0)
    for flag in (64,128,256,2048,4096,8192,16384,31168,31168|32768):
        image=replay(flag)
        changes=sum(a!=b for a,b in zip(image,base))
        assert len(image)==len(base) and changes>100,(flag,changes)
        print(profile["id"],"native effect",flag,changes,"changed bytes")
        if flag==31168:
            assert replay(flag,True)==image, "Atlas reuse changed the rendered frame"
            assert replay(flag,cull=False)==image, "Visibility pass removed visible geometry"
    assert replay(0)==base
    assets=ENGINE/"games"/game
    if (assets/"native.pack").is_file() and not (assets/"overrides").exists():
        # Equal animation sampling, shading and placement with either asset source.
        flags=31168|1024
        assert replay(flags)==replay(flags,content=False), "Imported scene differs from disc"


def check_indoor(iso,progress,breakables=False):
    """Load the second US campaign slot from an isolated copy and exercise Blood1."""
    import shutil
    game=rta_profile.identify(iso)["game"]
    if game!="rta":
        raise ValueError("This input recording requires USA 2.00 with Blood1 in slot 2")
    pointer=(progress/"current").read_text().strip()
    if not pointer.isdecimal():
        raise ValueError("Expected a numbered Progress snapshot")
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    with tempfile.TemporaryDirectory() as tmp:
        folder=Path(tmp)
        shutil.copytree(progress/pointer,folder/pointer)
        (folder/"current").write_text(pointer)
        env=dict(os.environ,RTA_SAVES=tmp,RTA_VISUAL=str(65552|31168),RTA_ENGINE_STATS="1",RTA_TEXT="1")
        for key in ("RTA_TERRAIN_PASS","RTA_SCENE_FRAME","RTA_NATIVE_SCENE","RTA_NATIVE_PREVIEW"):
            env.pop(key,None)
        args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"card.ps2",
              "--no-record","--frames-dir",folder,"--frames","4005","--frame-every","500"]
        if breakables:
            env.update(RTA_VISUAL="65552",RTA_LIFECYCLE="1")
            args.extend(["--save-state",f"3010:{folder/'indoor.state'}"])
        for key in ("300:start","600:down","660:down","730:cross","1150:down","1250:cross",
                    "1470:cross","1700:cross","2200:cross","3050:cross:120","3300:cross:100",
                    "3700:cross:120"):
            args.extend(["--press",key])
        log=subprocess.run(args,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                           check=True,timeout=600).stdout
        area=b"gameplay area="+format(int.from_bytes(b"blood1","little"),"x").encode()
        assert area in log, "Expected a Blood1 campaign in the second slot"
        if breakables:
            replay=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"card.ps2",
                    "--no-record","--load-state",folder/"indoor.state","--frames","3505",
                    "--axis","3020:lx:20:95","--axis","3020:ly:65:95","--press","3115:cross:250"]
            result=subprocess.run(replay,cwd=ENGINE,env=env,stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT,check=True,timeout=600)
            print(game,"recycled barrel slot",check_breakage(result.stdout.decode(errors="replace")))
            return
        level=log.split(area)[-1]
        assert b"frames=4000" in level and b"overlay=0" in level
        assert not re.search(rb"native-incomplete|native-fallback|asset-miss|model-miss|(?:incomplete|unsupported|modelPackets|dropped)=[1-9]",log)
        rows=re.findall(rb"parts=(\d+)/(\d+) rejected=(\d+) batches=(\d+)/(\d+)",level)
        assert rows and all(a==b and c==b"0" and d==e for a,b,c,d,e in rows)
        assert re.search(rb"\[props\] visible=[1-9]",level)
        assert re.search(rb"\[simulation-effects\].*?quads=[1-9]",level)
        assert len(set((folder/"frame_04000.ppm").read_bytes()[64:]))>64
        print("Blood1 coverage",rows[-1],flush=True)


def check_selection(iso,profile,folder):
    """Cycle in both directions with overlapping selection actors and backdrop."""
    game=profile["game"]
    start=1400 if game=="rta" else 1800
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
          "--no-record","--frames",str(start+2170),"--press","300:start"]
    for tick in range(600,start,100):
        args.extend(["--press",f"{tick}:cross"])
    for j in range(26):
        key="right" if j<13 else "left"
        args.extend(["--press",f"{start+80*j}:{key}:5"])
    env=dict(os.environ,RTA_SAVES=str(folder),RTA_ENTITY_TRACE="1",RTA_UI_TRACE="1",RTA_UI_DIR="")
    log=subprocess.run(args,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                       check=True,timeout=300).stdout
    # Passing through Modes must bind the built-in logo even without a UI pack.
    size=b"360x110" if game=="rta" else b"288x125"
    assert re.search(rb"\[ui-page\] \w+ "+size+rb" label=0 replacement=1",log), "Missing native Reborn logo"
    previews=re.findall(rb"\[entity\].* row=([1-9a-f][0-9a-f]*) .* joints=(\d+)",log)
    sizes={int(n) for _,n in previews}
    assert {60,62,63,64}<=sizes and len({row for row,_ in previews})>=12, previews[-10:]
    peak=max(int(n) for n in re.findall(rb"\[models\].* joints=(\d+)",log))
    assert peak>1024, "Did not exercise the overlapping Wood Elf transition"
    assert not re.search(rb"unsupported=[1-9]|rejected=[1-9]|modelPackets=[1-9]|\[(model-miss|asset-miss|native-fallback|native-incomplete)\]",log)
    print(profile["id"],"selection rig sizes",sorted(sizes),"peak joints",peak)


def check_import(iso,progress):
    """Exercise a single-character save from a disposable copy of Progress."""
    import shutil
    profile=rta_profile.identify(iso)
    game=profile["game"]
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    usa=game=="rta"
    presses=["300:start"]+[f"{n}:cross" for n in range(600,1000 if usa else 1700,100)]
    if usa:
        presses+=["1040:triangle","1530:cross"]
    else:
        presses+=["2040:triangle","2650:cross"]
    pointer=(progress/"current").read_text().strip()
    if not pointer.isdecimal():
        raise ValueError("Expected a numbered Progress snapshot")
    with tempfile.TemporaryDirectory() as tmp:
        folder=Path(tmp)
        shutil.copytree(progress/pointer,folder/pointer)
        (folder/"current").write_text(pointer)
        frame=1900 if usa else 3000
        args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"card.ps2",
              "--frames",str(frame+2),"--no-record","--frame-at",str(frame),
              "--frame-every","10000","--frames-dir",folder]
        for key in presses:
            args.extend(["--press",key])
        env=dict(os.environ,RTA_VISUAL="65552",RTA_ENGINE_STATS="1",RTA_TEXT="1",RTA_SAVES=tmp)
        env.pop("RTA_TERRAIN_PASS",None)
        log=subprocess.run(args,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                           check=True,timeout=300).stdout
        report=re.search(rb"\[import-preview\] frame="+str(frame).encode()+
                         rb" race=(\d+) bones=([1-9]\d*) parts=([1-9]\d*)",log)
        assert report, "Expected an equipped character in the first import slot"
        assert not re.search(rb"unsupported=[1-9]|rejected=[1-9]|modelPackets=[1-9]|\[model-miss\]",log)
        assert b"[native-incomplete]" not in log and b"[native-fallback]" not in log
        draws=re.findall(rb"\[models\].*?parts=(\d+)/(\d+) rejected=0 batches=(\d+)/(\d+)",log)
        assert draws and all(a==b and c==d for a,b,c,d in draws)
        image=(folder/f"frame_{frame:05}.ppm").read_bytes()
        assert len(set(image.split(b"\n",3)[-1]))>64
        print(profile["id"],report.group().decode(),draws[-1])


def check_route(folder,path):
    log=(folder/"run.log").read_bytes()
    coverage=re.findall(rb"\[native-coverage\] frames=(\d+) idle=(\d+) incomplete=(\d+)",log)
    rigid = re.findall(rb"\[scenery\] mesh=([0-9a-f]+) texture=([0-9a-f]+) points=(\d+) indices=(\d+)", log)
    assert rigid and all(int(k,16) and int(n)>=3 and int(i)%3==0 for k,_,n,i in rigid), "Missing rigid meshes"
    assert any(int(i)>0 for _,_,_,i in rigid), "No drawable rigid scenery"
    sockets = re.findall(rb"\[socket\] mesh=([0-9a-f]+) texture=([0-9a-f]+) points=(\d+) indices=(\d+) joint=(\d+)", log)
    assert any(int(m,16) and int(t,16) and int(n)>=3 and int(i)>=3 and int(i)%3==0 and int(j)<64
               for m,t,n,i,j in sockets), "No drawable equipment on a resolved joint"
    assert coverage and int(coverage[-1][0])>=8400 and int(coverage[-1][2])==0, coverage[-1:]
    assert b"[native-incomplete]" not in log and b"[native-fallback]" not in log
    assert b"[model-miss]" not in log and b"[asset-miss]" not in log
    displays=re.findall(rb"\[native-frame\].*?terrain=(\d+) actors=(\d+) sky=(\d+).*?sprites=(\d+) overlay=0",log)
    assert re.search(rb"\[resident\] meshes=[1-9]\d* groups=[1-9]",log), "No GPU skinning"
    assert re.search(rb"\[native-frame\] display=0 .*overlay=0",log), "No independent output"
    assert len(displays)>=9 and all(int(x)>0 for x in displays[-1]), displays
    assert not any(len(v)==3 for _,v in scene.draws(path.with_suffix(".draw").read_bytes()))
    assert re.search(rb"\[native-input\] .*?detached=[1-9]\d* ui=[1-9]\d* dropped=0",log)
    assert not re.search(rb"\[native-input\].*?(?:dropped|modelPackets)=[1-9]",log)
    actions=re.findall(rb"\[actions\] frame=\d+ clips=(\d+) unsupported=(\d+)",log)
    assert actions and any(int(n)>0 for n,_ in actions), "No native action sampling"
    assert all(int(missing)==0 for _,missing in actions), "Unsupported animated models"
    art=re.findall(rb"\[native-art\] images=(\d+) hits=(\d+) resident=(\d+)",log)
    assert art and int(art[-1][0]) and int(art[-1][1]), "No disc UI art used"
    assert all(int(n)<=256 for _,_,n in art)
    assert re.search(rb"\[placement\] linked=[1-9]\d*",log), "No WORLD placement traversal"
    assert re.search(rb"\[roster\] players=1 attachments=[1-9]",log), "No equipped player"
    assert re.search(rb"\[resident\] active=[1-9]\d* visible=[1-9]",log), "No resident actors"
    models=re.findall(rb"\[models\].*?parts=(\d+)/(\d+) rejected=(\d+) batches=(\d+)/(\d+)",log)
    assert models, "No native model coverage"
    for bound,total,rejected,issued,planned in models:
        assert bound==total and rejected==b"0" and issued==planned, (bound,total,rejected,issued,planned)
    images=sorted(folder.glob("frame_*.ppm"))
    assert len(images)>=9, "Missing route captures"
    for ppm in images:
        assert len(set(ppm.read_bytes().split(b"\n",3)[-1]))>64, ppm
    # The allocation modal covers the lower stat description. Check its
    # plain lower-left interior, away from the translated message and icon.
    modal=folder/("frame_02000.ppm" if int(coverage[-1][0])==8400 else "frame_03000.ppm")
    _,dims,_,pixels=modal.read_bytes().split(b"\n",3)
    w,h=map(int,dims.split())
    region=[(w*y+x)*3 for y in range(h*52//100,h*58//100)
            for x in range(w*13//100,w*25//100)]
    bright=sum(pixels[p]>90 and pixels[p+1]>80 for p in region)
    assert bright*50<len(region), ("Text leaking through allocation modal",bright,len(region))
    print("Native route",coverage[-1],len(displays),"presentations verified")


def check_hub_passes(path):
    # In the USA hub, each tagged triangle is replayed in context 1.
    # Compare the fixed-point coordinates and depth, ignoring UV and colour.
    later = set()
    checked = 0
    for state, vertices in reversed(list(scene.draws(path.with_suffix(".draw").read_bytes()))):
        attr = state[0]
        xyz = tuple(v[:3] for v in vertices)
        if attr==0x15c:
            later.add(xyz)
        elif attr>>32 and (attr&0x7ff)==0x35c:
            assert xyz in later, f"Mesh {attr>>32} has mismatched depth passes"
            checked += 1
    assert checked


def check_native(path):
    """Read standalone glTF data and reproject every index against the source."""
    import json,math
    raw=path.with_suffix(".glb").read_bytes()
    magic,version,size,n,kind=struct.unpack_from("<5I",raw)
    assert (magic,version,size,kind)==(0x46546c67,2,len(raw),0x4e4f534a)
    doc=json.loads(raw[20:20+n])
    buf=memoryview(raw)[28+n:]
    assert struct.unpack_from("<II",raw,20+n)==(len(buf),0x004e4942)
    assert doc["buffers"]==[{"byteLength":len(buf)}]
    meta=json.loads(path.read_bytes())
    assert doc["scenes"][0]["extras"]["frame"]==meta["frame"]
    nodes=doc["nodes"]
    assert nodes[0]["children"]==list(range(1,len(nodes)))
    cam=nodes[1]["matrix"]
    lens=doc["cameras"][0]["perspective"]
    fy=1/math.tan(lens["yfov"]/2)
    fx=fy/lens["aspectRatio"]
    actors=[o for o in meta["objects"] if o["kind"]=="player" and o["slot"]==0]
    player=next(node for node in nodes if node.get("name")=="Player 0")
    assert player["matrix"][12:15]==actors[0]["position"]
    def triangles():
        for st,vs in scene.draws(path.with_suffix(".draw").read_bytes()):
            attr,tex,_,_,_,test,frame,z,xy=st[:9]
            if attr not in (0x15c,0x11c) or (z>>32)&1 or test&0x70000!=0x50000 or frame>>32 or (frame>>24)&63!=2:
                continue
            w,h=(32768-(xy&65535))//16,(32768-((xy>>32)&65535))//16
            if not (240<=w<=768 and 100<=h<=320 and (frame>>16&63)*64==2*w):continue
            a,b,c=vs
            if (b[0]-a[0])*(c[1]-a[1])==(c[0]-a[0])*(b[1]-a[1]):continue
            if any(not 0<v[2]<=65535 for v in vs):continue
            for v in vs:yield v,w,h
    stream=triangles()
    index_base=doc["bufferViews"][1]["byteOffset"]
    assert index_base==doc["accessors"][0]["count"]*24
    used=tagged=0
    for node in nodes:
        if "mesh" not in node:continue
        mesh=doc["meshes"][node["mesh"]]
        prim=mesh["primitives"][0]
        mat=doc["materials"][prim["material"]]["extras"]
        acc=doc["accessors"][prim["indices"]]
        assert acc["byteOffset"]==used*4 and acc["count"]%3==0
        if mesh["extras"]["stripKey"]:tagged+=1
        for _ in range(acc["count"]):
            v,w,h=next(stream)
            i,=struct.unpack_from("<I",buf,index_base+used*4)
            assert i*24<index_base
            x,y,z,u,t=struct.unpack_from("<5f",buf,i*24)
            assert (u*16*mat["width"],t*16*mat["height"])==v[7:9]
            delta=[p+node["matrix"][12+k]-cam[12+k] for k,p in enumerate((x,y,z))]
            a,b,c=[sum(delta[k]*cam[j+k] for k in range(3)) for j in (0,4,8)]
            assert c<0
            assert abs(32768-16*w*fx*a/c-v[0])<1
            assert abs(32768+16*h*fy*b/c-v[1])<1
            used+=1
    assert used>3000 and tagged and index_base+used*4==len(buf) and next(stream,None) is None
    print(meta["edition"],used//3,"triangles reprojected,",tagged,"validated strip groups",flush=True)


def check_effects(iso,profile,folder,state,pipeline=False,enhanced=False,terrain_pass=False,world_pass=False,actor_pass=False,native_frame=False):
    # Compare the same settled hub frame, independent of controller timing.
    game=profile["game"]
    frame=8400 if game=="rta" else 9400
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
          "--no-record","--load-state",state,"--frames",str(frame+20),"--frame-at",str(frame),
          "--frame-every","10000","--frames-dir",folder]
    def replay(bits,live="1",handoff="0"):
        env=dict(os.environ,RTA_VISUAL=str(bits),RTA_SAVES=str(folder),RTA_TEXT="1",
                 RTA_SCENE_DIR=str(folder),RTA_SCENE_FRAME=str(frame))
        if actor_pass or native_frame:
            env.update(RTA_TERRAIN_PASS=handoff,RTA_ENGINE_STATS="1",RTA_LIVE="0",
                       RTA_ISO_TEXTURES="0",RTA_NATIVE_SCENE="1")
        if terrain_pass:
            env.update(RTA_TERRAIN_PASS=handoff,RTA_ENGINE_STATS="1",RTA_LIVE="1",RTA_NATIVE_SCENE="1")
        if world_pass:
            env.update(RTA_TERRAIN_PASS=handoff,RTA_ENGINE_STATS="1",RTA_LIVE="0",
                       RTA_ISO_TEXTURES="0",RTA_NATIVE_SCENE="1")
        if pipeline or enhanced:
            env.update(RTA_LIVE=live,RTA_ENGINE_STATS="1",RTA_NATIVE_PREVIEW="1",RTA_NATIVE_SCENE="1")
            (folder/f"scene-{frame}.native.ppm").unlink(missing_ok=True)
            (folder/f"scene-{frame}.terrain.ppm").unlink(missing_ok=True)
        image=folder/f"frame_{frame:05}.ppm"
        draw=folder/f"scene-{frame}.draw"
        image.unlink(missing_ok=True)
        draw.unlink(missing_ok=True)
        with (folder/f"{bits}.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=150)
        return image.read_bytes(),draw.read_bytes()
    if native_frame:
        args.extend(["--axis",f"{frame-85}:lx:255:80","--axis",f"{frame-60}:rx:255:40"])
        # Compare identical world settings. Native postprocessing runs before
        # HUD composition and has its own on/off replay in --native-effects.
        bits=2015 & ~(64 | 128 | 256)
        baseline,source=replay(bits)
        def capture_frame(mode,overlay):
            image,commands=replay(bits,handoff=mode)
            assert len(image)==len(baseline)
            if overlay:
                assert commands==source
            else:
                assert commands!=source, "Game still submitted the legacy scene"
                assert not any(len(vertices)==3 for _,vertices in scene.draws(commands)), "Legacy geometry survived"
            log=(folder/f"{bits}.log").read_bytes()
            matches=re.findall(rb"\[native-frame\].*?terrain=(\d+) actors=(\d+) sky=(\d+) vertices=(\d+) sprites=(\d+) overlay=(\d+)",log)
            assert matches, "Native presentation fell back"
            packets=re.findall(rb"\[native-input\].*?modelPackets=(\d+)",log)
            assert packets and (any(int(n) for n in packets) == bool(overlay)), packets
            terrain,actors,sky,vertices,sprites,hud=map(int,matches[-1])
            if not overlay:
                assert re.search(rb"\[native-input\] frame="+str(frame).encode()+
                                 rb" detached=[1-9]\d* ui=[1-9]\d* dropped=0",log)
                assert b"[native-incomplete]" not in log and b"[native-fallback]" not in log
                assert sprites, "No native HUD"
                edges=re.findall(rb"\[native-frame\].*? overlay=0 edges=(\d+)",log)
                assert edges
                vertices-=6*sprites+3*int(edges[-1])
            match=re.search(rb"\[models\] frame="+str(frame).encode()+
                            rb" .*?parts=(\d+)/(\d+) rejected=0 batches=(\d+)/(\d+)",log)
            assert match, "No model data"
            parts,total,drawn,planned=map(int,match.groups())
            assert parts==total>0 and drawn==planned>0, "Incomplete native models"
            assert terrain and actors and sky and vertices>3*terrain and hud==overlay
            assert len(set(image[-len(image)//2:]))>64
            return image,(terrain,actors,sky,vertices)
        world,counts=capture_frame("native-only",0)
        combined,combined_counts=capture_frame("native",1)
        assert counts==combined_counts and world!=baseline
        delta=sum(a!=b for a,b in zip(world,combined))
        assert 100<delta<len(world)//3, ("Missing overlay or background covered the world",delta,len(world))
        assert replay(bits)==(baseline,source)
        print(profile["id"],"native frame",counts,"overlay changed bytes",delta,flush=True)
        return
    if actor_pass:
        args.extend(["--axis",f"{frame-85}:lx:255:80","--axis",f"{frame-60}:rx:255:40"])
        baseline,source=replay(2015,handoff="world")
        def actors(mode):
            image,draw=replay(2015,handoff=mode)
            assert draw==source and len(image)==len(baseline), "Source stream changed"
            log=(folder/"2015.log").read_bytes()
            match=re.search(rb"\[actors\] frame="+str(frame).encode()+
                            rb" models=(\d+) equipment=(\d+) fallback=(\d+) primary=(\d+) secondary=(\d+) remaining=(\d+)",log)
            assert match, "No native actor draws"
            return image,tuple(map(int,match.groups()))
        native,counts=actors("actors")
        omitted,control=actors("actors-omit")
        isolated,strict=actors("actors-only")
        assert counts==control==strict and min(counts[:2]+counts[3:5])>0
        assert isolated!=omitted
        def error(buf):
            return sum(abs(a-b) for a,b in zip(buf,baseline))
        print(profile["id"],counts,"actor error vs omitted",error(native),error(omitted),flush=True)
        assert error(omitted)>100000 and error(native)<error(omitted)
        assert error(isolated)<error(omitted), "Missing native geometry with original triangles disabled"
        assert replay(2015,handoff="world")== (baseline,source)
        return
    if world_pass:
        args.extend(["--axis",f"{frame-85}:lx:255:80","--axis",f"{frame-60}:rx:255:40"])
        baseline,source=replay(2015)
        def world(mode):
            image,draw=replay(2015,handoff=mode)
            assert draw==source and len(image)==len(baseline)
            log=(folder/"2015.log").read_bytes()
            match=re.search(rb"\[world-pass\] frame="+str(frame).encode()+
                            rb" materials=(\d+) submitted=(\d+) suppressed=(\d+) words=(\d+)",log)
            assert match, "No independent terrain batch"
            return image,tuple(map(int,match.groups()))
        native,counts=world("world")
        omitted,control=world("world-omit")
        assert min(counts)>0 and control==(counts[0],0,*counts[2:])
        def error(buf):
            return sum(abs(a-b) for a,b in zip(buf,baseline))
        print(profile["id"],counts,"world error vs omitted",error(native),error(omitted),flush=True)
        assert error(omitted)>100000 and error(native)<error(omitted)*.6
        assert replay(2015)==(baseline,source)
        return
    if terrain_pass:
        args.extend(["--axis",f"{frame-85}:lx:255:80","--axis",f"{frame-60}:rx:255:40"])
        baseline,source=replay(2015)
        def run(mode):
            image,draw=replay(2015,handoff=mode)
            assert draw==source and len(image)==len(baseline)
            log=(folder/"2015.log").read_bytes()
            match=re.search(rb"\[terrain-pass\] frame="+str(frame).encode()+
                            rb" strips=(\d+) suppressed=(\d+) issued=(\d+)",log)
            assert match, "No terrain handoff"
            return image,tuple(map(int,match.groups()))
        native,counts=run("1")
        omitted,control=run("omit")
        assert counts[:2]==control[:2] and min(counts)>0 and control[2]==0
        # The native geometry should fill the holes left by suppression, even
        # with different shading or a one-frame difference in camera timing.
        def error(buf):
            return sum(abs(a-b) for a,b in zip(buf,baseline))
        assert error(omitted)>100000 and error(native)<error(omitted)
        assert replay(2015)==(baseline,source)
        print(profile["id"],counts,"RGB error vs omitted",error(native),error(omitted),flush=True)
        return
    if enhanced:
        original,geometry=replay(2015)
        for bit in (2048,4096,8192,16384,30720,63488):
            bits=2015|bit
            image,draw=replay(bits)
            assert geometry==draw and len(image)==len(original)
            delta=sum(a!=b for a,b in zip(original,image))
            assert delta>100, f"Scene effect {bit} made no visible change"
            log=(folder/f"{bits}.log").read_bytes()
            assert b"[native] GPU projections=" in log
            if bit&8192:
                assert b"[live-material]" in log
            print(profile["id"],bit,delta,"changed RGB bytes, identical source draws",flush=True)
        assert replay(2015)==(original,geometry)
        return
    if pipeline:
        original,geometry=replay(479)
        for bits in (991,1503,2015):
            image,draw=replay(bits)
            assert image==original and draw==geometry, f"Pipeline mismatch for {bits}"
            log=(folder/f"{bits}.log").read_bytes()
            if bits&512:
                assert b"[native] triangles=" in log and b"[native] GPU projections=" in log
                assert re.search(rb"direct=[1-9]",log)
                totals=re.findall(rb"\[live\] model=(\d+) equipment=(\d+) world=(\d+) hybrid=(\d+)",log)
                assert totals and all(int(v)>0 for v in totals[-1]), "Missing live or hybrid coverage"
            if bits&1024:
                assert b"[native] poses=" in log and b"[native] skinned vertices=" in log
            preview=(folder/f"scene-{frame}.native.ppm").read_bytes()
            assert preview.startswith(b"P6\n640 480\n255\n") and sum(bool(x) for x in preview)>10000
            print(profile["id"],bits,"native paths active, identical draws and image",flush=True)
        import json
        def pose():
            snapshot=json.loads((folder/f"scene-{frame}.json").read_bytes())
            player=next(obj for obj in snapshot["objects"] if obj["kind"]=="player")
            return player["position"],snapshot["camera"][:9]
        initial=pose()
        args.extend(["--axis",f"{frame-85}:lx:255:80","--axis",f"{frame-60}:rx:255:40",
                     "--press",f"{frame-24}:cross:12"])
        control=replay(2015,live="0")
        terrain=folder/f"scene-{frame}.terrain.ppm"
        reference=terrain.read_bytes()
        assert b"[terrain] gameplay area=" in (folder/"2015.log").read_bytes()
        assert reference.startswith(b"P6\n640 480\n255\n") and sum(bool(x) for x in reference)>100000
        moved=pose()
        assert all(a!=b for a,b in zip(initial,moved)), "Player or camera did not move"
        assert replay(2015)==control and pose()==moved, "Moving camera pipeline mismatch"
        assert terrain.read_bytes()==reference, "ISO terrain depends on live strip substitution"
        log=(folder/"2015.log").read_bytes()
        assert b"[terrain] ISO texture setups=" in log
        assert b"[equipment] ISO texture setups=" in log
        assert re.search(rb"\[equipment\] worn=[1-9]\d* groups=[1-9]",log)
        enhanced_image,draw=replay(32735)
        assert draw==control[1] and enhanced_image!=control[0] and pose()==moved
        print(profile["id"],"moving camera and player matched",flush=True)
        return
    original,geometry=replay(31)
    for bit in (64,128,256,448):
        image,draw=replay(31|bit)
        assert draw==geometry, f"Draw stream changed for {bit}"
        assert len(image)==len(original)
        delta=sum(x!=y for x,y in zip(original,image))
        assert delta>1000, f"Effect {bit} had no appreciable impact"
        print(profile["id"],bit,delta,"RGB bytes changed with identical draws",flush=True)


def live(iso):
    profile = rta_profile.identify(iso)
    assets = scene.catalog(iso)
    assert not assets["unparsed"]
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        a,b = root/"capture",root/"control"
        a.mkdir()
        b.mkdir()
        path = capture(iso,profile,a,True)
        meta = scene.inspect(path)
        assert meta["edition"]==profile["id"] and meta["camera"] and meta["projection"]
        assert meta["materials"] and meta["bindings"] and scene.compare(path,path)["equal"]
        scene.link(meta,assets)
        scene.link_strips(meta,assets,iso)
        assert meta["strips"]
        linked = [r for r in meta["strips"].values() if r.get("candidates")]
        print(profile["id"],len(meta["strips"]),"strip keys,",len(linked),"linked",flush=True)
        matches = [i for i in meta["bindings"] if i.get("candidates")]
        assert matches
        if profile["game"]=="rta":
            check_hub_passes(path)
            assert any(r.get("models") for r in meta["strips"].values())
            assert any(c["player"]==0 for r in linked for c in r["candidates"])
            assert any(i["player"]==0 for i in matches)
            player = next(o for o in meta["objects"] if o["kind"]=="player" and o["slot"]==0)
            assert abs(player["cameraSpace"][0])<1
        capture(iso,profile,b,False)
        assert not list(b.glob("scene-*"))
        frames = sorted(a.glob("frame_*.ppm"))
        assert frames and [f.name for f in frames]==sorted(f.name for f in b.glob("frame_*.ppm"))
        differences = []
        for f in frames:
            left,right = f.read_bytes(),(b/f.name).read_bytes()
            if left!=right:
                delta = [abs(x-y) for x,y in zip(left,right) if x!=y]
                differences.append((f.name,len(left),len(right),len(delta),max(delta,default=0)))
        assert not differences, ("capture/control bytes, differing bytes, max delta",differences)
        print(profile["id"],len(matches),"bindings matched,",len(frames),"frames identical")


if __name__=="__main__":
    if len(sys.argv)==1:
        unittest.main()
    elif sys.argv[1]=="--emberfang":
        iso=Path(sys.argv[2]).resolve()
        profile=rta_profile.identify(iso)
        if profile["game"]!="rta-eu-101":
            raise ValueError("This input recording requires EU 1.01")
        with tempfile.TemporaryDirectory() as tmp:
            folder=Path(tmp)
            capture(iso,profile,folder,False,hub=True,shop=True)
            # Stock alone is insufficient. The tooltip is only populated when
            # the native shop successfully placed the item under the cursor.
            state=(folder/"shop.state").read_bytes()
            if "Emberfang\0".encode("utf-16-le") not in state:
                raise AssertionError("Missing Emberfang tooltip in Firiona's shop")
            print("Verified Emberfang in Firiona's shop")
    elif sys.argv[1] in ("--checkpoint-audio","--native-route","--native-effects","--native-ranger","--native-selection","--native-inventory","--native-lifecycle"):
        if len(sys.argv)<3:
            sys.exit("Pass at least one built ISO path after the test switch")
        # Launch through the persisted selector, with only default smoothing enabled.
        os.environ.pop("RTA_TERRAIN_PASS",None)
        os.environ.pop("RTA_NATIVE_SCENE",None)
        os.environ.update(RTA_VISUAL=str(65536|16),RTA_ENGINE_STATS="1",RTA_TEXT="1")
        for name in sys.argv[2:]:
            iso=Path(name).resolve()
            profile=rta_profile.identify(iso)
            with tempfile.TemporaryDirectory() as tmp:
                folder=Path(tmp)
                if sys.argv[1]=="--checkpoint-audio":
                    capture(iso,profile,folder,False,hub=True,checkpoint=True)
                    continue
                if sys.argv[1]=="--native-lifecycle":
                    capture(iso,profile,folder,False,hub=True,ranger=True,lifecycle=True)
                    slots,reused=check_lifecycle((folder/"run.log").read_text(errors="replace"),
                                          8400 if profile["game"]=="rta" else 9400)
                    print(profile["game"],"retained across inventory",slots,"new generations on reload",reused)
                    continue
                if sys.argv[1]=="--native-inventory":
                    capture(iso,profile,folder,False,hub=True,ranger=True,party=True)
                    log=(folder/"run.log").read_bytes()
                    events=re.findall(rb"\[inventory-owner\] model=(\d+) slot=(\d+)|\[roster\] players=(\d+)",log)
                    owners=[(model,slot) for model,slot,_ in events if model]
                    assert owners==[(b"11",b"0")]*2+[(b"10",b"1")]*3+[(b"11",b"0")],owners
                    assert re.findall(rb"\[inventory-pass\] original=(\d)",log)==[b"1",b"0"]*3
                    assert events[-1][2]==b"2"
                    print(profile["game"],"local inventory passed")
                    continue
                if sys.argv[1]=="--native-selection":
                    check_selection(iso,profile,folder)
                    continue
                ranger=sys.argv[1]=="--native-ranger"
                path=capture(iso,profile,folder,True,hub=True,ranger=ranger)
                if ranger:
                    check_ranger(iso,profile,folder)
                    continue
                check_route(folder,path)
                if sys.argv[1]=="--native-effects":
                    check_native_effects(iso,profile,folder)
    elif sys.argv[1] in ("--native-indoor","--native-breakables"):
        if len(sys.argv)!=4:
            sys.exit(f"Usage: {sys.argv[1]} <USA ISO> <Progress directory with Blood1 slot 2>")
        check_indoor(Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve(),sys.argv[1]=="--native-breakables")
    elif sys.argv[1]=="--native-import":
        if len(sys.argv)!=4:
            sys.exit("Usage: --native-import <built ISO> <matching Progress directory>")
        check_import(Path(sys.argv[2]).resolve(),Path(sys.argv[3]).resolve())
    elif sys.argv[1]=="--export-scene":
        if len(sys.argv)!=4:
            sys.exit("Usage: --export-scene <built ISO> <new file.glb>")
        iso=Path(sys.argv[2]).resolve()
        output=Path(sys.argv[3])
        if output.suffix.lower()!=".glb" or output.exists():
            sys.exit("Choose a new .glb path")
        with tempfile.TemporaryDirectory() as tmp:
            os.environ["RTA_VISUAL"]="17"
            os.environ["RTA_NATIVE_SCENE"]="1"
            path=capture(iso,rta_profile.identify(iso),Path(tmp),True,hub=True)
            check_native(path)
            with output.open("xb") as out:
                out.write(path.with_suffix(".glb").read_bytes())
    elif sys.argv[1] in ("--effects","--pipeline","--scene-effects","--terrain-pass","--world-pass","--actor-pass","--native-frame"):
        if len(sys.argv)<3:
            sys.exit("Pass at least one built ISO path after the test switch")
        for name in sys.argv[2:]:
            iso=Path(name).resolve()
            profile=rta_profile.identify(iso)
            with tempfile.TemporaryDirectory() as tmp:
                root=Path(tmp)
                capture(iso,profile,root,False,hub=True)
                check_effects(iso,profile,root,root/"hub.state",sys.argv[1]=="--pipeline",sys.argv[1]=="--scene-effects",sys.argv[1]=="--terrain-pass",sys.argv[1]=="--world-pass",sys.argv[1]=="--actor-pass",sys.argv[1]=="--native-frame")
    else:
        for name in sys.argv[1:]:
            live(Path(name).resolve())
