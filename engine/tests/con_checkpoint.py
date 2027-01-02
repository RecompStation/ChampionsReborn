"""Native checkpoints across all five acts, unfinished RTA, recovery and cold resume."""
import math
import os
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path
from unittest.mock import patch

import native_scene
from native_scene import ENGINE
from con_entry_assets import prepare
import rta_content
import rta_library as lib


def checkpoint_environment(game,folder):
    root = folder/"Universal"
    if folder.resolve()!=folder or root.resolve()!=root:
        raise ValueError("Checkpoint trials cannot use redirected directories")
    root.mkdir(exist_ok=True)
    digest,pack,_ = rta_content.distribution(ENGINE.parent/"Content")
    gameplay,names = rta_content.split_names(rta_content.decode_pack(pack))
    env = native_scene.kelethin_environment(folder)
    env.update(RTA_LIBRARY_GAME=game,RTA_SAVES=str(root),RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB="",
               RTA_READONLY="0",RTA_NATIVE_MESH="1",RTA_CONTENT_HASH=digest,
               RTA_CONTENT_V1=gameplay.decode(),RTA_ITEM_NAMES=names,
               RTA_LIBRARY_BASE=lib.pointer(root),RTA_LIBRARY_SESSION=lib.identifier())
    return env


def stage_hub(iso,donor,folder,room,saving):
    """Use real terrain and the unique authored Savepoint in an isolated hub."""
    import con_entry_assets as stage
    import con_forest
    con=stage.con
    source=con.Donor(donor)
    try:
        def member(name,file):
            return source.read(*source.entries(source.index["worlds"][name][0][0])[file])
        rows=list(con.objects(member(room,"objects.ob")))
        point,=[row for row in rows if row[0]=="Savepoint"]
        x,y,z=point[1]
        # Limit collision to the savepoint neighborhood to fit the small host archive.
        i,j=math.floor(x/720),math.floor(y/720)
        bounds=con_forest.Room(i-1,j-1,i+2,j+2,0,0,0)
        collision=con_forest.collision(source.world(room),[bounds],auto_bounds=True)
        data=(folder/"entry.bin").read_bytes()
        host=con.assets.Disc(iso)
        try:
            offset,_=host.archives["bg/data/hub.gob/hub.lmp"]
            world=bytearray(host.read(offset+117248,454184))
        finally:
            host.file.close()
        stage.transplant(world,collision)
        actors=[r for r in rows if r[0].endswith(("_Light","_LightD")) or r[0]=="clearColor"]
        actors.extend([point,("Player1",(x,y-(41 if saving else 135),z+1),0,{"from":"intro","default":"1"})])
        files={"hub.world":world,"objects.ob":stage.encode_objects(actors),
               "script.scr":member("goblin1","script.scr"),
               "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)}
        end=0x95800-2048
        archive=stage.pack_lump(files,end)
        (folder/"entry.bin").write_bytes(data[:4]+archive+data[4+end:])
        (folder/"return.bin").write_bytes(archive)
        with (folder/"kelethin.caq").open("wb") as out:
            con.assets.build(source,"world/"+room,out,vq=True)
        print("Checkpoint",room,point[1],flush=True)
        return point[1]
    finally:
        source.close()


def verify_position(save_log,load_log,*,campaign=False):
    def positions(text):
        return [tuple(map(float,p.split(","))) for p in
                re.findall(r"\[campaign\] frame=\d+ player=([-\d.,]+)",text)]
    _,initial,reloaded=load_log.split("[campaign] village read")
    before,after=positions(initial),positions(reloaded)
    if campaign:
        # Match the position immediately before the actual card write to
        # the arrival, before the surrounding combat can move the party.
        save_log,_,_=save_log.rpartition("[checkpoint] committed")
        after=after[:1]
    expected=positions(save_log)[-1]
    assert math.dist(before[-1],expected)>40, "Trial must start away from the checkpoint"
    assert math.dist(after[-1],expected)<1, (after[-1],expected)
    return before+after


def verify_hero(before,after,key):
    hero,=before["runs"][key]["party"]
    latest=after["heroes"][hero]
    assert latest["revision"]>before["heroes"][hero]["revision"]
    assert after["runs"][key]==before["runs"][key]
    slot=lib.con_slot(after,key)
    pos,=lib.seats(slot)
    record,_=lib.inventory(lib.tagged(latest),after["runs"][key]["quest"][hero])
    assert slot[pos:pos+36]==record[:36] and slot[pos+68:pos+lib.HERO]==record[68:]
    old=lib.con_slot(before,key)
    assert old[pos+36:pos+68]==slot[pos+36:pos+68] and old!=slot
    print("CON slot restored shared hero revision",latest["revision"],flush=True)


def verify_cards(root,version,book,key):
    """Serialize both host cards and read the resulting files independently."""
    import contextlib
    import io
    import mcformat
    for game,code in lib.REGIONS.items():
        with patch.dict(os.environ,RTA_LIBRARY_GAME=game):
            for con in (True,False):
                raw=lib.card(root,version,False,con=con)
                files=[]
                with contextlib.redirect_stdout(io.StringIO()) as report:
                    assert not mcformat.check_card("RTA",raw,files), report.getvalue()
                slots=lib.split(files,code)[1]
                expected=lib.con_slot(book,key) if con else lib.resume(book,book["visible"][0])
                assert slots=={0:expected}
    print("Both regional cards verified for both campaigns",flush=True)


def reward_state(scratch,tick,eu):
    from con_entry import inventory
    base=0x4da3f0 if eu else 0x4d8af0
    prefix=Path(scratch)/f"frame_{tick:010}"
    party=Path(f"{prefix}_004D8000.bin").read_bytes()
    xp,=struct.unpack_from("<I",party,base-0x4d8000+92)
    level,gold,bags=inventory(scratch,tick,base)
    # Same item classes and descriptor offset as the native room itemKey.
    pool=Path(f"{prefix}_00630000.bin").read_bytes()
    tables=(0x513de8,0x513e78) if eu else (0x511ba8,0x511c38)
    start=(0x1cec0 if eu else 0x1a4c0)%1280
    drops=sorted(pool[p+328:p+334] for p in range(start,len(pool)-1279,1280)
                 if struct.unpack_from("<I",pool,p+72)[0] in tables)
    print("Rewards",tick,"level",level,"XP",xp,"gold",gold,"bags",list(map(len,bags)),"ground",len(drops),flush=True)
    return level,xp,gold,bags,drops


def check_checkpoint(iso,game,donor,folder,room="hub",*,campaign=False,pending=False,cancel=False,prepared=None):
    if prepared and (not campaign or room!="hub"):
        raise ValueError("Prepared archives require the ordinary campaign opening")
    if cancel and not pending:
        raise ValueError("Cancellation requires a pending checkpoint")
    if pending and (not campaign or room!="hub"):
        raise ValueError("Pending death replay requires the campaign opening")
    eu = game!="rta"
    delay = 1000 if eu else 0
    runner = ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    root = folder/"Universal"
    env = checkpoint_environment(game,folder)
    if pending:env["RTA_CON_REWARD_TRACE"]="1"
    assets=folder
    if campaign:
        assets=prepared or folder/"assets"
        if not prepared:
            assets.mkdir()
        env.update(RTA_CON_LIBRARY=str(root),RTA_CON_ASSETS=str(assets))
    env["RTA_CON_TEST_HUB"]="" if room=="hub" else room
    env["RTA_CON_ROUTE_CHECKPOINTS"]="1" if campaign else ""
    spawns = set()
    remaining = {}
    dying = set()
    uninterrupted = set()
    rewards = {}
    awards = {}

    def run(stage,stop,*,repeat=False):
        output = folder/("repeat" if repeat else stage)
        output.mkdir()
        args = [runner,"--disc",iso,"--game-dir","games/"+game,"--memcard",root/"session",
                "--no-record","--frames",str(stop+delay),"--frames-dir",output,
                "--frame-every","100000"]
        if stage!="save" or not campaign:
            args.extend(["--press","300:start"])
        def press(t,key="cross"):
            args.extend(["--press",f"{t}:{key}"])
        def stick(t,x,y,n):
            for axis,v in (("lx",x),("ly",y)):
                args.extend(["--axis",f"{t+delay}:{axis}:{v}:{n}"])
        if stage=="save" and campaign:
            # Take the regular village route up to the first savepoint.
            pad=ENGINE/"tests"/("kelethin-"+game+".pad")
            end=6640 if eu else 5855
            rows=[line for line in pad.read_text().splitlines()
                  if line[0]!="e" and (not line.startswith("p1 ") or int(line.split()[1])<end)]
            rows.append(f"p1 {end} 0000 128 128 128 128 255 255 1")
            # Let nearby guards finish their fight and settle death callbacks.
            if not pending:
                end+=1600
            elif not eu:
                end+=25  # US guard lands the lethal hit just before +120.
            # A single Square interaction must finish without a confirmation.
            buttons=[(100,"8000")]
            if cancel:
                buttons.insert(1,(115,"2000"))
            for t,key in buttons:
                rows.append(f"p1 {end+t} {key} 128 128 128 128 255 255 1")
                rows.append(f"p1 {end+t+6} 0000 128 128 128 128 255 255 1")
            stop=end+2351
            trial=output/"save.pad"
            trial.write_text("\n".join(rows+[f"e {stop-1}"])+"\n")
            args.extend(["--replay",trial])
            args[args.index("--frames")+1]=str(stop)
            shots=(end+115 if pending else end+60,end+350,end+800,end+2200)
        elif stage=="save":
            for t in range(600,2000+delay,100):
                press(t)
            press(1650 if eu else 1250,"up:5")
            for lo,hi,step,key in ((2000,2200,10,"right:5"),(2300,2500,100,"cross"),
                                   (2500,2650,22,"right:6"),(2700,2830,22,"down:6"),
                                   (2900,2910,10,"right:7"),(3000,3200,100,"cross")):
                for t in range(lo,hi,step):
                    press(t+delay,key)
            press(3450+delay,"square:6")
            if room!="hub":  # Isolated test hubs retain the raw card interface.
                for t in (3900,4300,4750,5200):
                    press(t+delay,"cross:6")
            shots = (3500,4100,5500)
        else:
            picker = 1550 if eu else 850
            for t in range(600,picker+200,100):
                press(t)
            if stage=="resume":
                press(picker,"up:5")
            # Import is the final row in the race list.
            press(picker+350,"up:6")
            press(picker+430,"cross:6")
            for t in range(picker+1500,picker+3000,100):
                press(t,"cross:6")
            if stage=="rta":
                stick(4000,255,255,96 if eu else 146)
                if not eu:
                    stick(4180,255,0,23)
                press(4400+delay,"square:6")
                if room!="hub":
                    for t in (4800,5150,5900,6250):
                        press(t+delay,"cross:6")
                shots = (2100,4300,5600,6200)
            else:
                for t,key in ((4100,"start"),(4300,"down"),(4350,"down"),(4450,"cross"),
                              (4870,"cross"),(5200,"cross"),(5600,"cross")):
                    press(t+delay,key+":6")
                if eu:
                    press(4730+delay,"left:6")
                if campaign:
                    # The more recent RTA world is first. Select the CON row.
                    press((5060 if eu else 4660)+delay,"up:6")
                shots = (4000,4700,5100,6100)
        delay_frames=0 if campaign and stage=="save" else delay
        for t in shots:
            args.extend(["--frame-at",str(t+delay_frames)])
        tick = stop+delay_frames-101
        # Sample near the interaction and the first populated frame after load.
        # Village guards keep fighting independently once the menu closes.
        if campaign and stage=="save":
            tick=end+(250 if pending else 150)
        elif campaign and stage=="resume":
            tick=6450 if eu else 5200
        samples=[tick]
        if pending and stage=="save":
            samples.append(stop-101)
        if pending and stage=="resume":
            samples.extend([tick+350,stop+delay_frames-101])
        captures=samples+([end+95] if pending and stage=="save" else [])
        with tempfile.TemporaryDirectory(dir=output) as scratch, (output/"run.log").open("wb") as log:
            subprocess.run(args,cwd=ENGINE,env=dict(os.environ,
                           PS2_CAPTURE_AOT_DIR=scratch,PS2_CAPTURE_AOT_FRAMES=",".join(map(str,captures)),
                           PS2_CAPTURE_AOT_BASES=("0x4d8000," if pending else "")+"0x630000,0x1000000",RTA_LIBRARY_BASE=lib.pointer(root),
                           RTA_LIBRARY_SESSION=lib.identifier()),stdout=log,stderr=subprocess.STDOUT,
                           timeout=300,check=True)
            if cancel:
                log.flush()
                text=(output/"run.log").read_text(errors="replace")
                assert text.index("[checkpoint] waiting") < text.index("[checkpoint] wait cancelled")
                assert "[checkpoint] kill credit settled" not in text
                assert "[checkpoint] committed" not in text
                assert "folder save committed" not in text.split("[checkpoint] waiting",1)[1]
                assert "unmapped" not in text and "folder save failed" not in text
                return text
            if stage!="rta" and room=="hub":
                from con_entry import goblin_count, goblin_roster
                roster = goblin_roster(scratch,tick,eu)
                if stage=="save":
                    spawns.update(roster)
                alive = sum(hp>0 for hp in roster.values())
                count = goblin_count(scratch,tick)
                remaining[stage] = count
                if pending:
                    states=[reward_state(scratch,t,eu) for t in samples]
                    if repeat:
                        assert states==rewards[stage], "Rewards changed on repeated cold load"
                    else:
                        rewards[stage]=states
                print(stage,"quest count",count,"living",alive,"spawns",len(roster),flush=True)
                assert len(spawns)==32 and set(roster)==spawns
                if pending and stage=="save":
                    before_request=goblin_roster(scratch,end+95,eu)
                    dying.update(k for k,hp in before_request.items() if hp<=0)
                    assert len(dying)==1 and goblin_count(scratch,end+95)==32
                    assert count==alive==31 and states[0][1]==67
                    assert all(roster[k]<=0 for k in dying)
                    settled=goblin_roster(scratch,samples[-1],eu)
                    uninterrupted.update(k for k,v in settled.items() if v<=0)
                    assert set(settled)==spawns and dying<=uninterrupted
                    assert goblin_count(scratch,samples[-1])==len(spawns-uninterrupted)
                    print("Uninterrupted defeated",len(uninterrupted),flush=True)
                elif pending:
                    # A kill is credited only after the guest callback. The
                    # first load sample can precede it. Follow the same spawn
                    # until it is credited and require a consistent live count.
                    previous=remaining["save"]
                    for t in samples:
                        actors=goblin_roster(scratch,t,eu)
                        left=goblin_count(scratch,t)
                        live={k for k,hp in actors.items() if hp>0}
                        print("After load",t,"quest",left,"living",len(live),"pending alive",len(dying&live))
                        assert set(actors)==spawns and 0<len(live)<=left<=previous
                        previous=left
                    assert left==len(live)<32 and not dying&live
                    print("Restored defeated",len(spawns-live),"same spawns",
                          spawns-live==uninterrupted,"XP difference",
                          states[-1][1]-rewards["save"][-1][1],flush=True)
                    # These two guard fights differ between discs. Compare
                    # the same restored encounter before and after it settles.
                    # Compare owned items, not uncollected ground effects.
                    # The repeat run still compares every drop at each tick.
                    assert states[0][:4]==rewards["save"][0][:4]
                    assert count==alive==remaining["save"] and not dying & {k for k,h in roster.items() if h>0}
                    assert states[1][1]>=states[0][1] and states[1][:4]==states[2][:4]
                else:
                    assert count==alive
                if campaign and stage=="resume" and not pending:
                    assert count==remaining["save"] and 0<count<32, remaining
        text = (output/"run.log").read_text(errors="replace")
        if stage in ("save","rta") and room=="hub":
            assert text.count("[checkpoint] committed")==1, "One interaction must commit exactly once"
            assert "[worlds] save rows=" not in text and "[checkpoint] failed" not in text
        if pending and stage!="rta":
            credited={}
            for amount,spawn in re.findall(r"\[campaign-xp\] seat=0 amount=(\d+) spawn=([0-9a-f]{24})",text):
                key=struct.pack("<III",*(int(spawn[i:i+8],16) for i in (0,8,16)))
                assert key in spawns and key not in credited,"Unknown or duplicate kill credit"
                credited[key]=int(amount)
            if stage=="save":
                assert text.index("[checkpoint] waiting") < text.index("[campaign-xp]") < text.index("[checkpoint] kill credit settled") < text.index("[checkpoint] committed")
                assert sum(credited[k] for k in dying)==states[0][1]
            else:
                assert dying.isdisjoint(credited),"Reload paid the saved kill twice"
            assert sum(credited.values())==states[-1][1]-(states[0][1] if stage=="resume" else 0)
            assert awards.setdefault(stage,credited)==credited
            if stage=="resume":
                for key in credited.keys() & awards["save"].keys():
                    assert credited[key]==awards["save"][key]
                print("Uninterrupted-only awards",
                      [v for k,v in awards["save"].items() if k not in credited and k not in dying],
                      "saved kill retained",states[0][1],flush=True)
        assert "unmapped" not in text
        assert "folder save failed" not in text and "card switch failed" not in text
        assert "[campaign] selected="+("rta" if stage=="rta" else "con") in text
        if stage!="rta":
            assert "[campaign] card=kelethin" in text
        return text

    with patch.dict(os.environ,env):
        if prepared:
            from con_entry import check_campaign_assets
            check_campaign_assets(iso,assets,donor)
        else:
            prepare(iso,donor,assets,"village" if campaign else "checkpoint",campaign=campaign)
        if campaign:
            os.environ["RTA_LIBRARY_BASE"]=lib.prepare(root,launcher=True)
        if room!="hub":
            target=stage_hub(iso,donor,folder,room,True)
        save_log=run("save",5701)
        if cancel:
            assert "[campaign-xp]" in save_log
            assert not any(lib.native_slots(lib.read(root,lib.pointer(root)),True))
            print(game,"Back cancelled pending save without writing a campaign slot")
            return
        version = lib.pointer(root)
        before = lib.read(root,version)
        key = before["kelethin_slots"][0]
        village = before["runs"][key]
        hero, = village["party"]
        assert hero and village["campaign"]=="con" and not any(before["visible"])
        assert village["checkpoint"]==("kelethin" if campaign else room)
        print(village["checkpoint"],"checkpoint saved",flush=True)
        # Seed the legacy import preference to cover upgraded libraries.
        lib.manage(root,"new",next(lib.choices(before))["id"],version)
        if not campaign:
            prepare(iso,donor,folder,"village")
        log = run("rta",6601)
        assert "[campaign] village read" not in log
        version = lib.pointer(root)
        after = lib.read(root,version)
        rta = after["runs"][after["visible"][0]]
        assert rta["campaign"]=="rta" and rta["checkpoint"]=="hub"
        assert rta["party"]==[hero] and list(after["heroes"])==[hero]
        assert after["runs"][key]==village and village["world"]!=rta["world"]
        # Recover the last intact generation in a separate disposable library.
        # Exercise the actual game against the recovered copy after restart.
        damaged = folder/"interrupted"/"Universal"
        shutil.copytree(root/version,damaged/version)
        interrupted = str(int(version)+1)
        shutil.copytree(damaged/version,damaged/interrupted)
        (damaged/"current").write_text(interrupted)
        (damaged/interrupted/"library.json").write_bytes(b"{")
        try:
            lib.read(damaged,lib.pointer(damaged))
        except ValueError:
            pass
        else:
            raise AssertionError("Truncated library accepted")
        recovered = folder/"recovered"
        recovered.mkdir()
        root = recovered/"Universal"
        restored = lib.recover(damaged,version,root)
        assert lib.pointer(damaged)==interrupted
        recovered_book=lib.read(root,restored)
        assert recovered_book["runs"]==after["runs"] and recovered_book["heroes"]==after["heroes"]
        verify_hero(before,recovered_book,key)
        saved_room=recovered_book["runs"][key]["checkpoint"]
        assert saved_room==("kelethin" if campaign else room)
        os.environ.update(RTA_SAVES=str(root),RTA_CON_ASSETS=str(assets if campaign else recovered))
        if campaign:
            os.environ["RTA_CON_LIBRARY"]=str(root)
            assert lib.prepare(root,launcher=True)==restored
        else:
            prepare(iso,donor,recovered,"village")
        if room!="hub":
            assert stage_hub(iso,donor,recovered,saved_room,False)==target
        verify_cards(root,restored,recovered_book,key)
        log = run("resume",6401)
        if pending:
            assert lib.pointer(root)==restored
            run("resume",6401,repeat=True)
            assert lib.pointer(root)==restored
        assert log.count("[campaign] village read")==2 and "fall recovery" not in log
        positions=verify_position(save_log,log,campaign=campaign)
        if room=="hub":
            assert math.dist(positions[0],(-1352,-2900,119))<100
            assert math.dist(positions[-1],(-1268,656,60))<110, positions[-1]
        else:
            print("Entry and reload",positions[0],positions[-1],flush=True)
            assert math.dist(positions[-1],target)<85, positions[-1]
        final=lib.read(root,lib.pointer(root))
        assert final["runs"]==after["runs"] and final["heroes"]==after["heroes"]
        print(game,saved_room,"recovered at",positions[-1],"with one hero and two campaigns")
