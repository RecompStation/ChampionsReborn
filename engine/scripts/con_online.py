"""Local CON party helper. Only the launcher owns the network connection."""
from contextlib import closing, redirect_stdout
import hashlib
import json
from pathlib import Path
import re
import secrets
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parent))
import con_scene as scene
import con_saves
import con_story
from rta_campaigns import atomic, require
import rta_content

VERSION="con-party-1"
RULES=b"party-health-2"
LIMIT=0x4bc78


def wire(action,data):
    print(action,data.hex(),flush=True)
    line=sys.stdin.readline()
    if not line:raise SystemExit("CON room closed")
    return bytes.fromhex(line)


def encode(obj):
    return json.dumps(obj,sort_keys=True,separators=(",",":")).encode("ascii")


def agree(count,digest):
    require(wire("sync",digest)==digest*count,"Different CON rules, roster or room layout")


def validate(data,profile,difficulty,content):
    require(0<len(data)<=LIMIT,"Invalid CON save size")
    state=json.loads(data,object_pairs_hook=rta_content.unique)
    require(state["version"]==VERSION and state["region"]==profile and state["content"]==content and
            state["difficulty"]==difficulty and re.fullmatch("[a-f0-9]{32}",state["run"]) and
            type(state["seed"])==int and 0<=state["seed"]<2**32,"Incompatible CON campaign")
    require(set(state)=={"version","run","region","seed","content","difficulty","world","story"} and
            type(state["difficulty"])==int and isinstance(state["world"],str) and
            set(state["story"])==set(vars(con_story.Progress())),"Invalid CON checkpoint fields")
    if state["world"]:
        require(re.fullmatch(r"[0-9.e+ \n-]+patrol1 [0-9.e+ -]+\n?",state["world"]),
                "Invalid CON checkpoint text")
        lines=state["world"].splitlines()
        require(len(lines)==5 and lines[0] in ("0","1","2"),"Invalid CON area")
        con_saves.check_walk(lines[1:4],state["seed"])
        con_saves.check_patrol(lines[4])
    return state,con_story.Progress.read(encode(state["story"]))


def play(root,host,content,seat,roster,path):
    count=len(roster)//7
    require(len(roster)==1+7*count and roster[0]==0 and 2<=count<=4 and 0<=seat<count and
            re.fullmatch("[0-9a-f]{64}",content),"Invalid CON room")
    code=roster[7]
    difficulty=roster[5]-1
    profile=scene.campaigns.Resolver(root).index["profile"]
    base=193 if profile=="con-us" else 195
    require(code in (base,base+1) and 1<=difficulty<=3,"Missing compatible CON edition")
    for i in range(count):
        job,level,race,busy,_,_,choice=roster[1+7*i:8+7*i]
        require(choice==code and 1<=job<=7 and 1<=level<=60 and race<12 and not busy,
                "Unconfirmed CON player")
    agree(count,hashlib.sha256(VERSION.encode()+RULES+roster+bytes.fromhex(content)).digest())
    # Online previews have a separate host checkpoint per edition and tier.
    target=root/"Online"/f"{profile}-{difficulty}.json"
    prior=None
    local=b""
    if not seat:
        prior=target.read_bytes() if target.exists() else None
        if code==base+1:
            require(prior and validate(prior,profile,difficulty,content)[0]["world"],
                    "No online CON checkpoint at this difficulty")
            local=prior
        else:
            seed=secrets.randbits(32)
            local=encode(dict(version=VERSION,run=secrets.token_hex(16),region=profile,
                seed=seed,content=content,difficulty=difficulty,world="",
                story=vars(con_story.Progress(rng=seed))))
    state,progress=validate(wire("world",local).rstrip(b"\0"),profile,difficulty,content)
    with redirect_stdout(sys.stderr):
        game=scene.prepare_walk(root,host,path,state["seed"])
        require(scene.con_items.installed(scene.assets.ENGINE.parent/"Content",game)==content,
                "Gameplay changed since joining the lobby")
        viewer=scene.assets.compile_viewer(path,True)
    layout=hashlib.sha256(encode(state))
    for i in range(3):
        with (path/f"area{i}.bin").open("rb") as f:
            for block in iter(lambda:f.read(1048576),b""):layout.update(block)
    with closing(scene.Donor(root)) as donor:
        archive=donor.index["worlds"]["kelethin"][0][0]
        story=con_story.Story(donor,list(scene.objects(donor.read(*donor.entries(archive)["objects.ob"]))),progress)
        level=sum(roster[2::7])//count
        story.market.level_bonus=min(12,(level-1)//3)
        story.room.players=count
        # No script or asset bytes are transferred. Every peer verifies its own scene.
        layout.update(encode(vars(progress)))
        agree(count,layout.digest())
        if state["world"]:(path/"resume.txt").write_text(state["world"],encoding="ascii")
        (path/"party.txt").write_text(f"{seat} {count}",encoding="ascii")
        (path/"hero.txt").write_text(f"{difficulty} {level}",encoding="ascii")
        def checkpoint(world):
            nonlocal prior
            if seat:return
            state.update(world=world,story=vars(progress))
            payload=encode(state)
            validate(payload,profile,difficulty,content)
            require((target.read_bytes() if target.exists() else None)==prior,"Online checkpoint changed")
            if prior and code==base and json.loads(prior)["run"]!=state["run"]:
                atomic(target.with_suffix(".previous.json"),prior)
            atomic(target,payload)
            prior=payload

        def tick(fields):
            _,buttons,stamp,snapshot=fields
            world=bytes.fromhex(snapshot).decode("ascii")
            digest=hashlib.sha256(encode(vars(progress))+world.encode()+stamp.encode()).digest()[:16]
            frame=struct.pack("<I",int(buttons))+digest
            batch=wire("sync",frame)
            require(len(batch)==count*len(frame),"Incomplete party frame")
            inputs=[]
            for bits,check in struct.iter_unpack("<I16s",batch):
                require(bits<65536 and check==digest,"Party simulation diverged")
                inputs.append(bits)
            if tick.number%90==0 or any(b&32768 for b in inputs):checkpoint(world)
            tick.number+=1
            return " ".join(map(str,inputs))
        tick.number=0
        with subprocess.Popen([viewer,"--explore"],cwd=path,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                              text=True,encoding="ascii") as process:
            try:story.serve(process,path,tick)
            except BaseException:
                process.kill()
                raise
            require(process.wait()==0 and tick.number,"CON viewer failed")
        checkpoint((path/"result.txt").read_text(encoding="ascii"))
        agree(count,hashlib.sha256(b"finished").digest())
        print("done",flush=True)


if __name__=="__main__":
    root,host,content,seat,roster=sys.argv[1:]
    with tempfile.TemporaryDirectory() as folder:
        play(Path(root),Path(host),content,int(seat),bytes.fromhex(roster),Path(folder))
