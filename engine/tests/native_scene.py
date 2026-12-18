"""Run with no inputs for fixtures or pass built, supported ISO paths for live tests."""
import io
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


def capture(iso,profile,folder,enabled,hub=False):
    game = profile["game"]
    usa = game=="rta"
    frame = 8400 if usa else (9400 if hub else 4100)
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
    if hub:
        args.extend(["--save-state",f"{frame-100}:{folder/'hub.state'}"])
    delay=1000 if hub and not usa else 0
    for start,stop,step,key in inputs:
        for n in range(start if start==600 else start+delay,min(stop+delay,frame),step):
            args.extend(["--press",f"{n}:{key}"])
    env = dict(os.environ,RTA_SCENE_DIR=str(folder),RTA_SCENE_FRAME=str(frame if enabled else 0),
               RTA_NATIVE_MESH="1",RTA_SAVES=str(folder))
    with (folder/"run.log").open("wb") as log:
        subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                       check=True,timeout=600)
    return folder/f"scene-{frame}.json"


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


def check_effects(iso,profile,folder,state,pipeline=False):
    # Compare the same settled hub frame, independent of controller timing.
    game=profile["game"]
    frame=8400 if game=="rta" else 9400
    runner=ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    args=[runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",folder/"test.ps2",
          "--no-record","--load-state",state,"--frames",str(frame+20),"--frame-at",str(frame),
          "--frame-every","10000","--frames-dir",folder]
    def replay(bits):
        env=dict(os.environ,RTA_VISUAL=str(bits),RTA_SAVES=str(folder),RTA_TEXT="1",
                 RTA_SCENE_DIR=str(folder),RTA_SCENE_FRAME=str(frame))
        if pipeline:
            env.update(RTA_ENGINE_STATS="1",RTA_NATIVE_PREVIEW="1",RTA_NATIVE_SCENE="1")
            (folder/f"scene-{frame}.native.ppm").unlink(missing_ok=True)
        image=folder/f"frame_{frame:05}.ppm"
        draw=folder/f"scene-{frame}.draw"
        image.unlink(missing_ok=True)
        draw.unlink(missing_ok=True)
        with (folder/f"{bits}.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=env,stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=150)
        return image.read_bytes(),draw.read_bytes()
    if pipeline:
        original,geometry=replay(479)
        for bits in (991,1503,2015):
            image,draw=replay(bits)
            assert image==original and draw==geometry, f"Pipeline mismatch for {bits}"
            log=(folder/f"{bits}.log").read_bytes()
            if bits&512:
                assert b"[native] triangles=" in log
            if bits&1024:
                assert b"[native] poses=" in log and b"[native] skinned vertices=" in log
            preview=(folder/f"scene-{frame}.native.ppm").read_bytes()
            assert preview.startswith(b"P6\n640 480\n255\n") and sum(bool(x) for x in preview)>10000
            print(profile["id"],bits,"native paths active, identical draws and image",flush=True)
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
    elif sys.argv[1] in ("--effects","--pipeline"):
        if len(sys.argv)<3:
            sys.exit("Pass at least one built ISO path after the test switch")
        for name in sys.argv[2:]:
            iso=Path(name).resolve()
            profile=rta_profile.identify(iso)
            with tempfile.TemporaryDirectory() as tmp:
                root=Path(tmp)
                capture(iso,profile,root,False,hub=True)
                check_effects(iso,profile,root,root/"hub.state",sys.argv[1]=="--pipeline")
    else:
        for name in sys.argv[1:]:
            live(Path(name).resolve())
