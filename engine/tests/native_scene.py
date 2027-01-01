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
    def test_branch_closures(self):
        import con_layout as layout
        import con_scene
        for side in range(4):
            port=layout.Port("EdgeMarker2",side,1,2)
            plan=layout.Layout((),(),(),(port,),(),())
            rows=[(port.kind,(360,720,15),0,{})]
            offset=(100,-20,7)
            blockers=list(layout.barriers(plan,rows,offset))
            self.assertEqual(len(blockers),24)
            wall,=layout.closures(plan,rows,offset)
            x,y,z,dx,dy,width=wall
            self.assertEqual((x+dx*24,y+dy*24,z,width),(460,700,22,720))
            out=io.BytesIO()
            con_scene.write_closures(out,[wall],3,64,64)
            data=out.getvalue()
            self.assertEqual(struct.unpack_from("<III",data),(24,3,12))
            # One full-width course and a half-block offset on alternating rows.
            self.assertEqual(len(data),34*(12+24*40+12*3))
            self.assertEqual(struct.unpack_from("<3f",data,24),(-dx,-dy,0))

    def test_story_roundtrip_timing(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder=Path(tmp)
            self.assertEqual(roundtrip_presses(folder),(4350,5050))
            self.assertEqual(roundtrip_stop(folder,1000),7300)
            (folder/"interaction-frames.txt").write_text("4800 11752")
            self.assertEqual(roundtrip_stop(folder,0),12052)
            (folder/"revisit.txt").write_text("0 0 0")
            self.assertEqual(roundtrip_presses(folder),(4800,11752,12652,13452))
            self.assertEqual(roundtrip_stop(folder,1000),14752)

    def test_native_torches(self):
        import con_entry_assets as stage
        import con_scene
        actors=[("Player1",(0,0,0),0,{"default":"1"}),
                ("Torch",(-3.5,12,8),0,{"alias":"torch"}),
                ("PushTrigger",(1,2,3),0,{"action":"next"}),
                ("Torch",(4,5,-6),0,{})]
        packed=stage.native_torches(stage.encode_objects(actors))
        rows=list(con_scene.objects(packed))
        self.assertEqual([(k,v) for k,_,_,v in rows],[(k,v) for k,_,_,v in actors[::2]])
        self.assertEqual(struct.unpack_from("<6fI4s",packed,len(packed)-32),
                         (-3.5,12,8,4,5,-6,2,b"CTF1"))
        self.assertEqual(stage.native_torches(packed),packed)
        plain=stage.encode_objects(actors[::2])
        self.assertEqual(stage.native_torches(plain),plain)

    def test_kelethin_encounters(self):
        import random
        from con_entry_assets import encounter
        def group(angle=0,**changes):
            props = dict(type="2,goblinrecruit,goblinsoldier-ao",chance="1",
                         radius="60",countmin="3",countmax="3",multitype="1")
            props.update(changes)
            return list(encounter(props,(10,20,30),angle,random.Random(1)))
        self.assertEqual(group(chance="0"),[])
        self.assertEqual(group(),group())
        self.assertEqual([actor for actor,_ in group()],["goblinsoldier","goblinrecruit","goblinrecruit"])
        self.assertEqual([pos for _,pos in group(line="40")],[(-10,20,30),(10,20,30),(30,20,30)])
        self.assertEqual(group(line="60",countmin="1",countmax="1")[0][1],(10,20,30))
        import math
        for (_,pos),y in zip(group(line="40",angle=math.pi/2),(0,20,40)):
            self.assertAlmostEqual(pos[0],10)
            self.assertAlmostEqual(pos[1],y)
        for invalid in [dict(type="2,goblinrecruit"),dict(type="1,unknown"),
                        dict(countmin="0"),dict(countmax="17"),dict(chance="nan")]:
            with self.assertRaises(ValueError):
                group(**invalid)

    def test_generated_bindings(self):
        import random
        from con_entry_assets import actor_binding, generated_objects
        self.assertEqual(actor_binding("cyclopsgreygrey")[0],"cyclopsgrey")
        self.assertEqual(actor_binding("mummydso-o")[0],"mummydesertsoldier")
        self.assertEqual(actor_binding("fish3")[1]["lumpname"],"fish")
        props=dict(type="1,(gobchest;lumpname=gobchest;autochest=1)",
                   countmin="2",countmax="1",radius="5")
        group=list(generated_objects(props,(0,0,0),0,random.Random(17)))
        self.assertIn(len(group),(1,2))
        self.assertEqual(group[0][3],{"lumpname":"gobchest","autochest":"1"})
        for name in ("npc","cthulu","(gobchest;lumpname=unknown)","(gobchest;run=script)"):
            with self.assertRaises(ValueError):actor_binding(name)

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


def check_party_inventory(log):
    events=re.findall(rb"\[inventory-owner\] model=(\d+) slot=(\d+)|\[roster\] players=(\d+)",log)
    owners=[(model,slot) for model,slot,_ in events if model]
    assert owners==[(b"11",b"0")]*2+[(b"10",b"1")]*3+[(b"11",b"0")],owners
    assert re.findall(rb"\[inventory-pass\] reborn=(\d)",log)==[b"1",b"0"]*3
    assert events[-1][2]==b"2"


def kelethin_environment(folder):
    return dict(RTA_CON_ASSETS=str(folder),RTA_READONLY="1",RTA_ENGINE_STATS="1",
                RTA_SAVES=str(folder),RTA_LIBRARY_SESSION="",RTA_NATIVE_SCENE="1",
                RTA_LIVE="0",RTA_ISO_TEXTURES="0",RTA_TERRAIN_PASS="native-only",
                RTA_VISUAL="65552",RTA_TEXT="1",PS2_NO_LOG_COPY="1")


GREETING_TICKS = range(3510,6030,210)


def trip_interval(count):
    return 350 if count>5 else 650


def trip_tick(i,count,delay,populated=False):
    return 3850+delay+i*(300 if populated else trip_interval(count))


def roundtrip_presses(folder):
    timing=folder/"interaction-frames.txt"
    out,back=map(int,timing.read_text().split()) if timing.exists() else (4350,5050)
    if (folder/"revisit.txt").exists():
        return out,back,back+900,back+1700
    return out,back


def roundtrip_stop(folder,delay):
    return max(6300,roundtrip_presses(folder)[-1]+300)+delay


def capture(iso,profile,folder,enabled,hub=False,ranger=False,party=False,lifecycle=False,checkpoint=False,shop=False,kelethin=False,*,hd=False,xbox=False):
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
    importing=kelethin=="links" and folder.name=="Universal"
    if importing:
        picker=850 if usa else 1550
        inputs=[]
        for start,end in [(600,picker+200),(picker+1500,picker+1800)]:
            for n in range(start,end,100):
                args.extend(["--press",f"{n}:cross"])
        args.extend(["--press",f"{picker}:up:5","--press",f"{picker+350}:triangle:5"])
    if party:
        args.extend(["--press",f"{1050 if usa else 1450}:down:5"])
    elif hub and not kelethin:
        args.extend(["--save-state",f"{frame-100}:{folder/'hub.state'}"])
    delay=1000 if hub and not usa else 0
    for start,stop,step,key in inputs:
        for n in range(start if start==600 else start+delay,min(stop+delay,frame),step):
            if (not party and kelethin in ("links","travel","baskets","edge","fall","portal","quest","forest","caves","clear","walk","respawn","guard","patrol","greetings","thareil","acceptance") and n>=3200+delay) or (kelethin in ("shop","gear") and n>=5050+delay):
                break
            if kelethin=="village" and not party and n>=3200+delay:
                break
            if shop and n>6700:
                break
            if not party or n<5700+delay:
                args.extend(["--press",f"{n}:{key}"])
            if party and 1400+delay<=n<5600+delay:
                args.extend(["--press",f"{n+4800+delay}:p2:{key}"])
    if party:
        # P1 accepts the handoff. P2 picks Vah Shir and finishes creation.
        args.extend(["--press",f"{5830+delay}:p2:down:5"])
        for n in range(10400,10500 if kelethin=='links' else 13000,100):
            pad="p2" if n<11400 else "p1"
            args.extend(["--press",f"{n+2*delay}:{pad}:cross"])
        tick=13200+2*delay
        args[args.index("--frames")+1]=str(tick+1002)
        for offset,key in [(20,"select"),(140,"p2:select"),(240,"circle"),
                           (360,"p2:select"),(490,"p2:cross"),(610,"p2:circle"),
                           (750,"select"),(880,"circle")]:
            args.extend(["--press",f"{tick+offset}:{key}:5"])
    if ranger:
        # Wait for Appearance to close before choosing Ranger from Shaman.
        for n in range(1650 if usa else 2050, 1710 if usa else 2110, 20):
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
    if kelethin=="forest":
        env["PS2_TRACE_SOUNDS"]="1"
    if kelethin in ("thareil","greetings","forest"):
        env.setdefault("PS2_DUMP_AUDIO",str(folder/"speech.wav"))
    if kelethin=="rta-control":
        args.extend(["--press",f"{1250 if usa else 1650}:circle:5"])
        env.update(kelethin_environment(folder))
    elif kelethin and party and kelethin!="links":
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        for offset in (0,200,500,950):
            args.extend(["--frame-at",str(tick+offset)])
        env.update(kelethin_environment(folder))
    elif kelethin=="acceptance":
        env.update(kelethin_environment(folder))
        # Match rta_visual.hpp's quality selection, including the filter
        # bits that opt into the scalable typeface.
        if hd:
            env["RTA_VISUAL"]=str(int(env["RTA_VISUAL"]) | (1<<19) | (3<<21))
        env["PS2_REPLAY_PAD"]="xbox" if xbox else "playstation"
        env.update(RTA_LOOT_BEAMS="0",RTA_GROUND_DETAILS="0",RTA_MENU_LOG="1")
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        # Enter Pause > Options > Gameplay with both input sources.
        events = [(3700,"start"),(3900,"down"),(4000,"down"),(4100,"down"),(4180,"cross"),
                  (4400,"down"),(4460,"down"),(4520,"down"),(4580,"cross")]
        events.extend((4800+60*i,"down") for i in range(7))
        events.extend([(5250,"cross"),(5370,"cross"),(5490,"up"),(5570,"cross"),
                       (5690,"cross"),(5800,"circle"),(5950,"circle"),(6100,"circle")])
        for tick,key in events:
            args.extend(["--key-press" if tick==3900 else "--press",f"{tick+delay}:{key}:6"])
        for tick in (3850,3970,4070,4750,5340,5650,6200,6650):
            args.extend(["--frame-at",str(tick+delay)])
        args.extend(["--axis",f"{6300+delay}:ly:255:38"])
        args[args.index("--frames")+1]=str(6701+delay)
    elif kelethin=="greetings":
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        # Walk west into interaction range before the first Square press.
        # At the raw village spawn Square can attack instead of talking.
        if usa:  # PAL already starts closer to the guard.
            args.extend(["--axis","3370:lx:0:17","--axis","3370:ly:0:17"])
        for tick in GREETING_TICKS:
            t = tick+delay
            args.extend(["--press",f"{t}:square:6","--press",f"{t+105}:cross:6",
                         "--press",f"{t+150}:cross:6","--frame-at",str(t+85)])
        # Walk around the guard to Leithkorias on the same platform.
        for tick,x,duration in ((6100,255,17 if usa else 14),(6140,0,25 if usa else 21)):
            args.extend(["--axis",f"{tick+delay}:lx:{x}:{duration}",
                         "--axis",f"{tick+delay}:ly:0:{duration}"])
        args.extend(["--press",f"{6300+delay}:square:6","--frame-at",str(6250+delay),
                     "--frame-at",str(6430+delay)])
        args[args.index("--frames")+1]=str(6701+delay)
    elif kelethin in ("walk","respawn"):
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        def walk(tick,segments):
            for direction,ntsc in segments:
                duration = ntsc if usa else round(ntsc*5/6)
                x,y = {"N":(255,0),"E":(255,255),"W":(0,0)}[direction]
                args.extend(["--axis",f"{tick+delay}:lx:{x}:{duration}",
                             "--axis",f"{tick+delay}:ly:{y}:{duration}"])
                tick += duration
        # From the original arrival, skirt the opening and take the ramp to Thareil.
        walk(3350,[("E",38),("N",262),("E",44),("N",145),("W",56),("N",160)])
        for tick in (4250,4340,4430):
            args.extend(["--press",f"{tick+delay}:cross:8"])
        # West of the lift, east of Nenmar's shop, then across the long bridge.
        walk(4550,[("W",100),("N",170),("E",85),("N",120),("E",96),("N",50),
                   ("E",48),("N",75),("W",54),("N",150),("W",100),("N",530)])
        walk(6200,[("E",185)])
        for tick in range(6220,6800,28):
            args.extend(["--press",f"{tick+delay}:cross:8"])
        for tick in (3350,4220,5100,5700,6100,6350,6600,6800):
            args.extend(["--frame-at",str(tick+delay)])
        if kelethin=="respawn":
            # Continue the same attack cadence into the eastern group.
            for tick in range(6808,8010,28):
                args.extend(["--press",f"{tick+delay}:cross:8"])
            for tick in (7300,7600,8050,8750):
                args.extend(["--frame-at",str(tick+delay)])
        stop = 8751 if kelethin=="respawn" else 6801
        args[args.index("--frames")+1]=str(stop+delay)
    elif kelethin=="patrol":
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        for axis in ("lx","ly"):
            args.extend(["--axis",f"{3820+delay}:{axis}:255:104"])
        for tick in range(3330,3820,28):
            args.extend(["--press",f"{tick+delay}:cross:8"])
        for tick in (3350,3550,3800,3900,4050):
            args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str(4051+delay)
    elif kelethin in ("travel","links"):
        env.update(kelethin_environment(folder),RTA_CON_TRAVEL="1")
        if importing:
            import rta_content
            digest,pack,_=rta_content.distribution(ENGINE.parent/"Content")
            gameplay,names=rta_content.split_names(rta_content.decode_pack(pack))
            env.update(RTA_LIBRARY_GAME=game,RTA_CONTENT_HASH=digest,
                       RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=names)
        else:
            args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        if party:delay=10500+2*delay
        visits=len((folder/"travel.txt").read_text().splitlines())
        steps=visits*(3 if kelethin=="links" else 2)
        if (folder/"chain.txt").exists():steps=2*visits+1
        walkfile=folder/"walks.txt"
        if walkfile.exists():
            steps-=1  # Finish on the last crossing before returning to the hub.
            for j,line in enumerate(walkfile.read_text().splitlines()):
                x,y=((255,255),(255,0),(0,0),(0,255))[int(line.split()[2])]
                move=trip_tick(j*2,visits,delay)+155
                for axis,value in (("lx",x),("ly",y)):
                    duration=36 if usa else 30
                    args.extend(["--axis",f"{move}:{axis}:{value}:{duration}"])
                    if j+1<visits:
                        args.extend(["--axis",f"{move+60}:{axis}:{255-value}:{duration}"])
        if (folder/"encounter.txt").exists():
            steps=1
            khathuun=(folder/"encounter.txt").read_text()=="khathuun"
            combat_end=5600 if khathuun else 4450
            for t in range((3950 if khathuun else 4000)+delay,combat_end+delay,18 if khathuun else 24):
                args.extend(["--press",f"{t}:cross:10"])
        populated=(folder/"population.txt").exists()
        if populated and (folder/"walk-exit.txt").exists():
            # Single P5 approach. Leave time for a stationary sample before
            # the stick input and a second sample before the interaction.
            lx,ly,frames=map(int,(folder/"walk-exit.txt").read_text().split())
            for axis,strength in (("lx",lx),("ly",ly)):
                args.extend(["--axis",f"{4005+delay}:{axis}:{strength}:{frames}"])
        story=(folder/"story.txt").exists()
        if story:
            steps=0
            args.extend(["--press",f"{3850+delay}:square:6"])
        if (folder/"reward.txt").exists():
            if (folder/"reward.txt").read_text()=="ruby":
                args.extend(["--press",f"{4550+delay}:square:6"])
            env.update(PS2_CAPTURE_AOT_DIR=str(folder),PS2_CAPTURE_AOT_BASES="0x4d8000",
                       PS2_CAPTURE_AOT_FRAMES=",".join(str(t+delay) for t in (3700,4300,6150)))
        if (folder/"leader.txt").exists():
            for tick in range(6800 if usa else 7240,10500,24):
                args.extend(["--press",f"{tick}:cross:12"])
            env.update(RTA_ENTITY_TRACE="1",PS2_CAPTURE_AOT_DIR=str(folder),PS2_CAPTURE_AOT_BASES="0x620000",
                       PS2_CAPTURE_AOT_FRAMES="7500,10000,10200,10500")
        if (folder/"boss.txt").exists():
            # Enter attack range after the eggsack timeline releases control.
            tick,duration=(5480,105) if usa else (6200,115)
            args.extend(["--axis",f"{tick}:lx:255:{duration}","--axis",f"{tick}:ly:0:{duration}"])
            for t in range(tick+duration-5,6290+delay,24):
                args.extend(["--press",f"{t}:cross:12"])
            if (folder/"defeat.txt").exists():
                start=5600 if usa else 6330
                args.extend(["--axis",f"{6295+delay}:lx:255:1","--axis",f"{6295+delay}:ly:0:1"])
                for t in range(6291+delay,11000+delay,24):
                    args.extend(["--press",f"{t}:cross:12"])
                args.extend(["--axis",f"{start}:lx:255:4800","--axis",f"{start}:ly:0:4800",
                             "--press",f"{start+5000}:square:6","--press",f"{start+5450}:square:6"])
        if (folder/"roundtrip.txt").exists():
            presses=roundtrip_presses(folder)
            if (folder/"revisit.txt").exists():
                if not (folder/"wait-for-cut.txt").exists():
                    args.extend(["--press",f"{presses[1]-350+delay}:start:6"])
            stick=folder/"return-stick.txt"
            if stick.exists():
                if (folder/"advance-return.txt").exists():
                    if (folder/"revisit.txt").exists():
                        dialogue=range(presses[1]-290,presses[1]-30,16)
                    else:
                        dialogue=range(presses[0]+200,presses[1]-180,30)
                    for tick in dialogue:
                        args.extend(["--press",f"{tick+delay}:cross:8"])
                # Keep the same walking time on the 50 Hz and 60 Hz builds.
                walk=31 if usa else 26
                if (folder/"return-walk.txt").exists():
                    walk=int((folder/"return-walk.txt").read_text())
                for axis,value in zip(("lx","ly"),stick.read_text().split(),strict=True):
                    args.extend(["--axis",f"{presses[-1]-75+delay}:{axis}:{value}:{walk}"])
            for tick in presses:
                args.extend(["--press",f"{tick+delay}:square:6"])
        transfer=(folder/"transfer.txt").exists()
        if transfer:
            from con_events import PRESENTATIONS
            duration=10000 if (folder/"transfer.txt").read_text() in PRESENTATIONS else 9000
            env["PS2_DUMP_AUDIO"]=str(folder/"speech.wav")
            steps=0
            sequence=folder/"sequence.txt"
            if sequence.exists():
                from con_events import SEQUENCES
                duration=SEQUENCES[sequence.read_text()][2]
            if (folder/"finale.txt").exists():
                if usa:args.extend(["--press","4370:square:6"])
                for tick in (4490,4750,5050,5260,5460,5700):
                    args.extend(["--press",f"{tick+delay}:cross:6"])
            if (folder/"victory.txt").exists():
                duration=15000
                approach=7910 if usa else 8400
                length=210 if usa else 1
                args.extend(["--axis",f"{approach}:lx:255:{length}","--axis",f"{approach}:ly:0:{length}"])
                for tick in range(approach+30,13000 if usa else 10800,24):
                    args.extend(["--press",f"{tick}:cross:12"])
                if not usa:
                    for tick in range(10800,14300,16):
                        args.extend(["--press",f"{tick}:cross:10"])
            for tick in ((3850,) if sequence.exists() or (folder/"finale.txt").exists() else (3850,4350)):
                args.extend(["--press",f"{tick+delay}:square:6"])
        quest=folder/"quest.txt"
        if quest.exists():
            steps=0
            for tick in (3850,4250,5400,5900,6900,7400):
                args.extend(["--press",f"{tick+delay}:square:6"])
            for tick in ((4460,4660,4900) if quest.read_text()=="quest" else ()):
                args.extend(["--press",f"{tick+delay}:cross:6"])
            for axis in ("lx","ly"):
                args.extend(["--axis",f"{5150+delay}:{axis}:255:36"])
                if quest.read_text()=="quest":
                    args.extend(["--axis",f"{6650+delay}:{axis}:255:36"])
            for tick in (4180,4400,4600,5100,5650):
                args.extend(["--frame-at",str(tick+delay)])
        for i in range(steps):
            if kelethin=="links" and i%3==1 and (folder/"automatic.txt").exists():continue
            tick=trip_tick(i,visits,delay,populated)
            if i==2 and (folder/"early-return.txt").exists():
                # The destination is sampled at this tick before input takes effect.
                # Never retry a return blindly: another press can leave the hub.
                tick-=100
            args.extend(["--press",f"{tick}:square:6"])
            if visits<=5:args.extend(["--frame-at",str(tick+500)])
        if (folder/"defeat.txt").exists():
            stop=11900+delay
        elif (folder/"leader.txt").exists():
            stop=10600
        elif story:
            stop=6300+delay
            if (folder/"roundtrip.txt").exists():
                stop=roundtrip_stop(folder,delay)
        elif transfer:
            stop=duration+delay
        elif quest.exists():
            stop=7800+delay
        else:
            stop=trip_tick(steps,visits,delay,populated)
            if (folder/"encounter.txt").exists():
                stop=max(stop,combat_end+delay+50)
        args[args.index("--frames")+1]=str(stop)
    elif kelethin in ("guard","thareil"):
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        for tick in (3545,3590,3635,4050):
            args.extend(["--press",f"{tick+delay}:cross:18"])
        if kelethin=="thareil":
            # Approach from the village side, as in the quest replay.
            args.extend(["--axis",f"{4210+delay}:ly:255:{20 if usa else 15}",
                         "--axis",f"{4210+delay}:lx:{128 if usa else 255}:{20 if usa else 2}",
                         "--press",f"{4500+delay}:square:6"])
            for tick in (3450,4000,4600):
                args.extend(["--frame-at",str(tick+delay)])
            args[args.index("--frames")+1]=str(4601+delay)
        else:
            args.extend(["--axis",f"{4200+delay}:ly:0:52","--axis",f"{4200+delay}:lx:255:52",
                         "--press",f"{4300+delay}:square:5"])
            for tick in (3350,3450,3550,3650,3750,4290,4600,5050):
                args.extend(["--frame-at",str(tick+delay)])
            args[args.index("--frames")+1]=str(5051+delay)
    elif kelethin in ("quest","forest","caves","clear"):
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5"])
        for tick in (3545,3590,3635,4050):
            args.extend(["--press",f"{tick+delay}:cross:18"])
        for tick in (3520,3550,3990):
            args.extend(["--frame-at",str(tick+delay)])
        if kelethin=="clear":
            args[0] = runner.with_name("kelethin_clear"+runner.suffix)
            env.update(RTA_CLEAR_TEST="1")
            for tick in range(4151,7650,28):
                args.extend(["--press",f"{tick+delay}:cross:8"])
            for tick in (4320,5500,7000,7900):
                args.extend(["--frame-at",str(tick+delay)])
            delay += 3650
        else:
            # Stay on the village side of the lift prompt to target Thareil.
            args.extend(["--axis",f"{4210+delay}:ly:255:{20 if usa else 31}",
                         "--axis",f"{4210+delay}:lx:{128 if usa else 255}:{20 if usa else 2}"])
        args.extend(["--press",f"{4370+delay}:square:6"])
        # Dismiss the all-clear, descend, walk back to the lift and return.
        # Repeat the descent to catch quest resets on village reload.
        args.extend(["--press",f"{4790+delay}:cross:5"])
        if kelethin=="caves":
            # Start at the bottom. Climb, approach the stairs from the
            # east and descend using normal movement and interaction.
            if not usa:args.extend(["--axis",f"{4885+delay}:ly:0:19"])
            for tick,x,y,n in ((4910,255,0,52),(5450,255,0,55),(6100,0,0,20 if usa else 26),
                               (6160,255,0,45 if usa else 34),(6240,0,0,62)):
                args.extend(["--axis",f"{tick+delay}:lx:{x}:{n}","--axis",f"{tick+delay}:ly:{y}:{n}"])
            for tick in (5000,5525,6310):
                args.extend(["--press",f"{tick+delay}:square:5"])
            for tick in (5350,6000,6305,6650):
                args.extend(["--frame-at",str(tick+delay)])
        elif kelethin=="forest":
            # Walk the southern road, skirting the torch on the west.
            for tick,x,y,frames in ((4910,255,0,52),(5450,0,255,375 if usa else 315),
                                    (5830,0,0,38 if usa else 32),(5890,0,255,360 if usa else 300)):
                args.extend(["--axis",f"{tick+delay}:lx:{x}:{frames}",
                             "--axis",f"{tick+delay}:ly:{y}:{frames}"])
            if not usa:
                args.extend(["--axis",f"{4885+delay}:ly:0:19"])
            args.extend(["--press",f"{5000+delay}:square:5"])
            args.extend(["--press",f"{7300+delay}:start:5",
                         "--axis",f"{7900+delay}:ly:255:95","--axis",f"{7900+delay}:lx:0:95"])
            for tick in (4740,5350,5850,6200,6600,6900,7100,7200,7500,8200):
                args.extend(["--frame-at",str(tick+delay)])
        else:
            # Walk around the baskets beside the return spawn first.
            sidestep = 13
            args.extend(["--axis",f"{6105+delay}:lx:255:{sidestep}",
                         "--axis",f"{6105+delay}:ly:255:{sidestep}"])
            if not usa:
                args.extend(["--axis",f"{4885+delay}:ly:0:19"])
            for tick,duration in ((4910,52),(5500,45),(6200,52)):
                args.extend(["--axis",f"{tick+delay}:ly:0:{duration}",
                             "--axis",f"{tick+delay}:lx:255:{duration}"])
            for tick in (5000,5700,6350):
                args.extend(["--press",f"{tick+delay}:square:5"])
            for tick in (4350,4740,5350,5650,6100,6300,6650):
                args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str((8301 if kelethin=="forest" else 6701)+delay)
    elif kelethin=="portal":
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5",
                     "--axis",f"{3350+delay}:ly:0:18","--press",f"{3700+delay}:square:5"])
        for tick in (3350,3600,3800,4400):
            args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str(4401+delay)
    elif kelethin=="fall":
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5",
                     "--axis",f"{4550+delay}:ly:255:16"])
        for tick in (4450,4750):
            args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str(4801+delay)
    elif kelethin=="edge":
        env.update(kelethin_environment(folder))
        args.extend(["--press",f"{1250 if usa else 1650}:up:5",
                     # Push toward the platform edge and then walk back in.
                     "--axis",f"{3300+delay}:ly:255:130","--axis",f"{3300+delay}:lx:0:130",
                     "--axis",f"{3500+delay}:ly:0:22","--axis",f"{3500+delay}:lx:255:22"])
        for tick in (3300,3450,3500,3550,3800):
            args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str(3801+delay)
    elif kelethin=="baskets":
        env.update(kelethin_environment(folder),RTA_LIFECYCLE="1")
        args.extend(["--press",f"{1250 if usa else 1650}:up:5","--axis",f"{3300+delay}:ly:255:12"])
        for tick in range(3310,3650,40):
            args.extend(["--press",f"{tick+delay}:cross:20"])
        for tick in (3300,3450,3500,3550,3650,3800):
            args.extend(["--frame-at",str(tick+delay)])
        args[args.index("--frames")+1]=str(3801+delay)
    elif kelethin:
        # Approach the arrival NPC, open dialogue, then resume the walk
        # with the normal confirmation inputs and inspect equipment.
        talk = 3450 if kelethin in ("shop","gear") else 3810
        if kelethin=="village" and not party:
            # Match the guard approach used by the greetings replay. Creation
            # inputs continuing into gameplay can move us out of talk range.
            if usa:
                args.extend(["--axis","3370:lx:0:17","--axis","3370:ly:0:17"])
            for tick in (4110,4250,4400):
                args.extend(["--press",f"{tick+delay}:cross:6"])
        args.extend(["--press",f"{talk+delay}:square:6",
                     "--frame-at",str(3800+delay),"--frame-at",str(4010+delay)])
        # PAL covers more distance per frame. End on the guard platform
        # before opening inventory, as in the US replay.
        walk = 26 if kelethin=="village" and not usa and not party else 38
        args.extend(["--press",f"{1250 if usa else 1650}:up:5",
                     "--axis",f"{frame+10}:ly:255:{walk}",
                     "--press",f"{frame+100}:select:5","--press",f"{frame+330}:circle:5"])
        for offset in (80,250,510):
            args.extend(["--frame-at",str(frame+offset)])
        args[args.index("--frames")+1]=str(frame+515)
        if kelethin=="gear":
            args[0] = runner.with_name("kelethin_clear"+runner.suffix)
            env.update(RTA_CLEAR_TEST="gear")
            # Leave Buy, exit the store, then exercise Nenmar's repeat greeting.
            for tick,key in ((5180,"circle"),(5350,"circle"),(5620,"square"),(6050,"cross"),
                             (6210,"cross"),(6370,"cross"),(6800,"square")):
                args.extend(["--press",f"{tick+delay}:{key}:5"])
            for tick in (5050,5500,6000,6700,6950,7100):
                args.extend(["--frame-at",str(tick+delay)])
            args[args.index("--frames")+1]=str(7101+delay)
        elif kelethin=="shop":
            for tick in (3350,3450,3550,3650,3750,4700,5050):
                args.extend(["--frame-at",str(tick+delay)])
            # Move from the weapon to the fire potion. Buy once, then
            # attempt a second purchase with insufficient gold.
            args.extend(["--axis",f"{5060+delay}:ly:0:9",
                         "--press",f"{5180+delay}:square:5","--press",f"{5330+delay}:square:5"])
            # Close the denial, switch to Sell, and sell the same potion.
            for tick,key in ((5650,"cross"),(5780,"circle"),(5920,"down"),(6010,"cross"),(6510,"square")):
                args.extend(["--press",f"{tick+delay}:{key}:6"])
            args.extend(["--axis",f"{6350+delay}:lx:0:7","--axis",f"{6365+delay}:ly:0:10"])
            # Try selling the equipped club. Reject once, then confirm.
            args.extend(["--axis",f"{6870+delay}:lx:0:6"])
            for tick,key in ((7090,"square"),(7370,"cross"),(7580,"square"),(7770,"left"),(7960,"cross")):
                args.extend(["--press",f"{tick+delay}:{key}:6"])
            for tick in (5150,5260,5470,5600,6470,6800,7000,7270,7500,7900,8250):
                args.extend(["--frame-at",str(tick+delay)])
            args[args.index("--frames")+1]=str(8251+delay)
        env.update(kelethin_environment(folder))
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
        if kelethin=="links":
            # A corrupt guest pointer can generate billions of reads in one
            # replay. Preserve the first trap and stop this child promptly.
            import time
            env["PS2_TRAP_UNMAPPED"]="1"
            with (folder/"run.log").open("rb") as trace, subprocess.Popen(
                    args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT) as proc:
                deadline=time.monotonic()+600
                tail=b""
                try:
                    while proc.poll() is None:
                        block=tail+trace.read(1024*1024)
                        if b"at unmapped " in block:
                            raise ValueError("Unmapped guest access during route replay")
                        tail=block[-16:]
                        if time.monotonic()>deadline:
                            raise subprocess.TimeoutExpired(args,600)
                        if len(block)<1024*1024:
                            time.sleep(.05)
                    if proc.returncode:
                        raise subprocess.CalledProcessError(proc.returncode,args)
                finally:
                    if proc.poll() is None:
                        proc.kill()
        else:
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
    assert "[inventory-pass] reborn=1" in log and "[inventory-pass] reborn=0" in log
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


def check_inventory_picture(image,reference,name):
    # Different lighting and field sampling are expected. Check the grid,
    # character and pedestal independently so a missing model cannot hide
    # behind the much larger static UI.
    x,y=(data.split(b"\n",3) for data in (image,reference))
    assert x[:3]==y[:3] and x[0]==b"P6",name
    w,h=map(int,x[1].split())
    assert len(x[3])==len(y[3])==3*w*h,name
    for left,right,top,bottom,limit in ((0,50,0,100,16),(64,87,23,78,30),(63,88,81,95,24)):
        delta=[abs(x[3][i]-y[3][i]) for row in range(h*top//100,h*bottom//100)
               for i in range(3*(row*w+w*left//100),3*(row*w+w*right//100),5)]
        assert sum(delta)/len(delta)<limit,(name,left,sum(delta)/len(delta))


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
    assert re.findall(rb"\[inventory-pass\] reborn=(\d)",log)==[b"1",b"0"]
    assert b"[inventory-owner] model=11 slot=0" in log
    # Same checkpoint and inputs. Compare the original moving preview,
    # pedestal and UI together, including a right-stick turn.
    reference=folder/"hybrid"
    reference.mkdir()
    subprocess.run(args[:-1]+[reference],cwd=ENGINE,
                   env=dict(os.environ,RTA_SAVES=str(folder),RTA_VISUAL="16"),
                   stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True,timeout=240)
    opening_levels,closing_levels=[],[]
    for offset in (*opening,100,200,300,400,*closing):
        name=f"frame_{frame+offset:05}.ppm"
        a=(folder/name).read_bytes()
        x=a.split(b"\n",3)[3]
        if offset in opening or offset in closing:
            (opening_levels if offset in opening else closing_levels).append(sum(x)/len(x))
        else:
            check_inventory_picture(a,(reference/name).read_bytes(),name)
    # The native fade uses whole frames, independent of GS field feedback.
    # Both transitions must reach black without a flash or an early world.
    for levels in (opening_levels,closing_levels):
        bottom=levels.index(min(levels))
        assert levels[0]>10 and levels[-1]>10 and levels[bottom]<1,levels
        assert all(-1<=a-b<=levels[0]*.2 for a,b in zip(levels[:bottom],levels[1:])),levels
        assert all(b>=a-1 for a,b in zip(levels[bottom:],levels[bottom+1:])),levels
    def preview(offset):
        pixels=(folder/f"frame_{frame+offset:05}.ppm").read_bytes().split(b"\n",3)[3]
        return pixels[len(pixels)//4:len(pixels)*3//4]
    assert sum(abs(a-b)>30 for a,b in zip(preview(100),preview(300)))>3000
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
    assert frames and b"reborn=1" in frames[-1],frames[-3:]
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
        check_inventory_picture(pixels,(reference/name).read_bytes(),name)
    print(profile["id"],"both native inventory fields checked against Hybrid",flush=True)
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


def check_creation(iso,profile,folder):
    """Confirm a previously parked Wood Elf, cycle all classes, back out and confirm again."""
    game=profile["game"]
    usa=game=="rta"
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2","--no-record"]
    def press(t,key):
        args.extend(["--press",f"{t}:{key}:5"])
    press(300,"start")
    for tick in range(600,1500 if usa else 1900,100):
        press(tick,"cross")
    con=bool(os.environ.get("RTA_CON_ASSETS"))
    if con:
        press(1250 if usa else 1650,"up")
    t=(1550 if usa else 2450)+(200 if con else 0)
    for key in ("down","down","down","down","up"):
        press(t,key)
        t+=50
    t+=200
    press(t,"cross")
    press(t+400,"cross")
    for j in range(7):
        press(t+520+60*j,"right")
    press(t+960,"circle")
    press(t+1100,"cross")
    press(t+1250,"right")
    press(t+1350,"cross")
    args.extend(["--frames",str(t+1530)])
    env=dict(os.environ,RTA_SAVES=str(folder),RTA_ENTITY_TRACE="1",RTA_NATIVE_SCENE="1",
             RTA_NATIVE_MESH="1",PS2_NO_LOG_COPY="1",RTA_READONLY="1")
    log=subprocess.run(args,cwd=ENGINE,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                       check=True,timeout=300).stdout.decode(errors="replace")
    if con:
        assert "[campaign] selected=con" in log
    gesture=re.findall(r"\[creation-intro\] race=2 clock=([\d.]+) weight=([\d.]+)",log)
    assert len({clock for clock,weight in gesture if float(weight)>.5})>=3,gesture
    rows=[tuple(map(int,m)) for m in re.findall(
        r"\[creation-kit\] frame=(\d+) race=2 class=(\d+) weapon=(\d+) stance=(\d+) grips=(\d+)",log)]
    def at(offset):
        return next(row[1:] for row in rows if t+offset<=row[0]<t+offset+15)
    expected=[(36,0),(75,0),(15,0),(0,4),(112,3),(36,0),(70,0)]
    for j in range(7):
        job,weapon,stance,grips=at(490+j*60)
        assert job==(3+j)%7 and (weapon,stance)==expected[job] and grips>0,(j,job,weapon,stance,grips)
    assert at(1050)[0]==0xffffffff,at(1050)
    assert at(1480)[:3]==(4,112,3),at(1480)
    print(game,"CON" if con else "RTA","selection gesture, seven kits, Back and confirmation passed")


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
        # gs.cpp seals direct geometry after building it. Legacy display
        # presents the previous seal before sealing the previous submission.
        # Keep the scene dump on the same simulation tick in both modes.
        display_frame=frame+(2 if native_frame and handoff!="native-only" else 0)
        args[args.index("--frame-at")+1]=str(display_frame)
        image=folder/f"frame_{display_frame:05}.ppm"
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
        assert replay(bits)==(baseline,source)
        # Only native-only packs the GPU lighting frame. Keep the lit
        # geometry comparison above, then isolate HUD coverage under
        # identical lighting. A lighting change should not count as a HUD.
        lit_world=world
        bits &= ~2
        baseline,source=replay(bits)
        world,unlit_counts=capture_frame("native-only",0)
        combined,combined_counts=capture_frame("native",1)
        assert counts==unlit_counts==combined_counts and world!=baseline and world!=lit_world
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
    elif sys.argv[1] in ("--checkpoint-audio","--native-route","--native-effects","--native-ranger","--native-creation","--native-selection","--native-inventory","--native-lifecycle"):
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
                    check_party_inventory(log)
                    print(profile["game"],"local inventory passed")
                    continue
                if sys.argv[1]=="--native-creation":
                    check_creation(iso,profile,folder)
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
