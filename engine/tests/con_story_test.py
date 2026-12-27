"""Headless story tests. Pass the US and EU Campaigns directories."""
from contextlib import closing
import json
import math
import struct
import os
from unittest.mock import patch
from pathlib import Path
import sys
import tempfile
import wave

sys.path[:0]=[str(Path(__file__).resolve().parents[1]/"scripts"),str(Path(__file__).resolve().parent)]
import con_scene as scene
import con_story as story
import con_rooms
from con_forest import room_at


class ProbeRoom(story.Room):
    def native(self,name,args,budget,depth):
        self.observed.add(name)
        return super().native(name,args,budget,depth)


def check_rooms(donor):
    without_start=set()
    markers=islands=tiled=0
    for world,variants in donor.index["worlds"].items():
        archive=variants[0][0]
        actors=scene.objects(donor.read(*donor.entries(archive)["objects.ob"]))
        area=con_rooms.Rooms(donor,world,actors)
        if not area.starts:without_start.add(world)
        tiled+=area.tiled
        markers+=len(area.starts)
        islands+=len(area.cells)
        assert sum(map(len,area.tags.values()))==sum(
            kind.startswith("zzTileType") for kind,*_ in area.rows)
        data=donor.world(world)
        count,offset=struct.unpack_from("<II",data,28)
        patches=[struct.unpack_from("<4h12x2i",data,offset+36*i) for i in range(count)]
        for marker in area.starts:
            x,y,z=marker.position
            start=area.entry(marker.origin,name=marker.name,room=marker.room,near=marker.position)
            assert start.position==marker.position and math.isclose(start.angle,marker.angle)
            assert any(l<=x<=r and b<=y<=t for l,b,r,t,_,_ in patches)
            if not area.tiled:continue
            plan=area.room_plan(marker.room,turns=1,dx=1,dy=-1)
            expected=(720-y,x-720,z)
            rotated=area.entry(marker.origin,name=marker.name,near=expected,plan=plan)
            assert rotated.position==expected
            assert math.isclose(rotated.angle,(marker.angle+math.pi/2)%math.tau)
            # Collision ownership uses the patch origin, not its bounding box.
            assert any(l<=x<=r and b<=y<=t and room_at(u,v,plan) is not None
                       for l,b,r,t,u,v in patches),(world,marker)
    assert without_start=={"kelsel","kelsel2","actintro"}
    assert (markers,tiled)==((218,36) if donor.index["profile"]=="con-us" else (200,34))
    print(donor.index["profile"],markers,"entries,",islands,"source islands,",tiled,"template sheets")


def check_push_bindings(donor):
    import con_routes,con_quests
    from con_gap_test import arrival_start,return_marker,nearby,scatter_heights,stationary_start
    net=con_routes.Network(donor)
    seen=set()
    direct=0
    for e in net.edges:
        key=e.source,e.action,e.target
        if e.method!="push" or key in seen:continue
        seen.add(key)
        room=story.Room(donor,e.source,story.Progress())
        original=room.script
        try:
            raw=con_quests.redirect(bytearray(room.read("script.scr")),original,e,"fay1")
        except ValueError as err:
            # Dynamic goblin floor transitions have no literal destination.
            assert str(err)=="No direct newWorld binding for "+e.action and e.target.startswith("goblin")
            continue
        changed=story.Script(raw)
        operand,=[pc for pc in original.ops if original.ops[pc]!=changed.ops[pc]]
        assert original.string(original.ops[operand][1])==e.target
        assert changed.string(changed.ops[operand][1])=="fay1"
        assert changed.exports==original.exports and changed.imports==original.imports
        direct+=1
    assert (direct,len(seen))==(83,96)
    beach=[e for e in net.edges if e.source=="beachhub" and e.target=="islcaves_rondo"]
    world=net.plans["beachhub"].collision(donor.world("beachhub"))
    for e in beach[:2]:
        marker=con_rooms.Entry(e.position,e.angle,"","",True,None)
        pos=nearby(world,[marker])
        assert max(scatter_heights(world,pos))-pos[2]>150
        try:return_marker(net,e)
        except ValueError as err:assert "sibling" in str(err)
        else:raise AssertionError("Buried sibling selected")
    assert arrival_start(world,return_marker(net,beach[2]))==(-579,1032,0)
    marker=con_rooms.Entry(beach[2].position,beach[2].angle,"","",True,None)
    safe=stationary_start(world,marker)
    assert math.dist(safe,marker.position)<=80 and set(scatter_heights(world,safe))=={0}


def check(donor,path):
    check_push_bindings(donor)
    check_rooms(donor)
    count=exports=0
    scripts={(archive,name) for archive in donor.archives
             for name in donor.entries(archive) if name.endswith(".scr")}
    declared=set()
    observed=set()
    named=0
    dynamic=set()
    edges=set()
    portals=set()
    for world,variants in donor.index["worlds"].items():
        for i in range(len(variants)):
            room=story.Room(donor,world,story.Progress(),i)
            scripts.remove((room.archive,"script.scr"))
            declared.update(room.script.imports)
            count+=1
            actors=scene.objects(room.read("objects.ob"))
            manifest=room.travel_manifest(actors)
            edges.update((world,r["world"]) for r in manifest["travel"])
            portals.update((world,r["world"]) for r in manifest["portals"])
            for ref in manifest["travel"]+manifest["portals"]:
                target=ref["target"]
                if ref.get("entrance"):
                    named+=1
                    dest=story.Room(donor,ref["world"],story.Progress())
                    starts=con_rooms.entries(scene.objects(dest.read("objects.ob")))
                    assert con_rooms.candidates(starts,name=ref["entrance"]),ref
                route=story.destination(target,world,donor.index["worlds"])
                if not target.startswith("!!!"):
                    assert route.resolve()==target.lower()
                    if not target.startswith(("goblin1a_","goblin2_")):continue
                if (world,target) in dynamic:continue
                dynamic.add((world,target))
                instance=world+"_f1" if route.shift else world
                probe=story.Room(donor,instance,story.Progress(),i)
                probe.parameter=target
                probe.run(ref["callback"])
                if route.shift:
                    end=0 if target.endswith("(-1)") else 2
                    assert probe.next_world==f"{world}_f{end}"
                elif route.generation is not None:
                    assert probe.next_destination.generation==2
                    assert probe.next_world==target.split("(")[1].split("_")[0]+"_0"
                    assert route.resolve(instance=2)==route.world+"_2"
                else:
                    assert probe.next_world==target
                assert story.Room(donor,probe.next_world,story.Progress()).world==ref["world"]
            assert room.script.exports
            for name in room.script.exports:
                isolated=ProbeRoom(donor,world,story.Progress(),i)
                isolated.observed=observed
                isolated.parameter="kelethin"
                isolated.run(name)
                if not i:exports+=1
    assert not scripts,sorted(scripts)
    print(donor.index["profile"],len(observed),"of",len(declared),"distinct imported services observed",
          "in isolated exports. Unobserved:",sorted(declared-observed))
    assert named==19
    assert len(dynamic)==(6 if donor.index["profile"]=="con-us" else 9)
    stairs=story.Room(donor,"goblin2_2",story.Progress())
    stairs.parameter="!!!dynamicshift(1)"
    stairs.run("newWorld4471")
    assert stairs.next_world=="goblin2_3"
    assert exports==901
    assert len(edges)==93 and len(portals)==7
    outbound=edges|portals
    assert len(outbound)==98
    reached={"kelethin"}
    while new:={dst for src,dst in outbound if src in reached}-reached:
        reached.update(new)
    # These sheets have no static outbound chain from Kelethin.
    assert donor.index["worlds"].keys()-reached=={
        "hateex1","hatein1","intro","islcave1","kelsel","kelsel2"}
    guard=story.Room(donor,"kelethin",story.Progress())
    for lang,track in (("en",0),("fr",3),("de",4),("es",0)):
        with patch.dict(os.environ,RTA_CON_LANGUAGE=lang):
            words=story.Dialogue(guard)
        expected=track if donor.index["profile"]=="con-eu" else 0
        assert words.clips["thar01_001"]==words.tracks[expected]["thar01_001"]
    for world in ("faydark1","hate1"):
        words=story.Dialogue(story.Room(donor,world,story.Progress()))
        clip=next(iter(words.clips))
        probe=path/(world+".wav")
        assert words.voice(clip,probe)
        with wave.open(str(probe),"rb") as wav:
            assert wav.getframerate()==words.clips[clip][2]
            assert any(wav.readframes(wav.getnframes()))
    hub=story.Room(donor,"elfcut",story.Progress(items={"godpart":1,"godpart2":1}))
    hub.run("callScri1d9f")
    assert hub.cut=="hatedoor"
    hub.resume()
    assert not any(hub.state.items.values())
    for world,entry in (("bronzeht","useraft"),("gnomehub","boatleave"),("gothic1","orcBoatGo")):
        vehicle=story.Room(donor,world,story.Progress())
        vehicle.run(entry)
        assert any(v.get("controlVehicle")== (1,0) for v in vehicle.entities.values())
    selection=story.Room(donor,"kelsel2",story.Progress())
    selection.run("start")
    assert [n for n,_ in selection.events]==["setupPlayerSel","startPlayerSel"]
    assert selection.deferred==["playerSelection"]
    battle=story.Room(donor,"battle1",story.Progress())
    battle.dialog="busy"
    calls=[]
    def trace(name,args,budget,depth):
        calls.append(name)
        return battle.native(name,args,budget,depth)
    battle.script.execute("checkForPut",battle.memory,trace)
    if donor.index["profile"]=="con-eu":assert calls==["dialogRunning"]
    else:assert "dialogRunning" not in calls
    archive=donor.index["worlds"]["kelethin"][0][0]
    rows=list(scene.objects(donor.read(*donor.entries(archive)["objects.ob"])))
    progress=story.Progress()
    game=story.Story(donor,rows,progress)
    assert game.room.timeline("opening")[-1][0]>38
    audio=path/"test.wav"
    voiced=set()
    for npc in game.npcs:
        game.room.dialog=npc
        for i in range(game.room.read(npc+".dbin")[0]):
            text,clip,options=game.words.line(i)
            assert text and options
            if game.words.voice(clip,audio):
                with wave.open(str(audio),"rb") as f:
                    assert f.getframerate()==24000 and f.getnframes()>4000
                    assert len(set(f.readframes(f.getnframes())))>64
                voiced.add(clip)
            else:
                assert npc=="we_sldr"
    assert len(voiced)==8
    game.handle("cancel")
    assert game.handle("we_shopk")[2]=="nenm01_001"
    assert game.handle("0")[2]=="nenm01_003"
    game.handle("0")
    assert game.room.store
    game.handle("0")
    for _ in range(4):game.handle("0")
    assert (progress.gold,game.market.bag["con.leshealingpotion"])==(0,3)
    game.handle("5")
    game.handle("3")
    game.handle("drink")
    assert game.market.bag["con.leshealingpotion"]==2
    assert game.handle("we_shopk")[2]=="nenm01_004"
    game.handle("1")
    assert game.handle("we_guard")[2]=="thar01_001"
    game.handle("0")
    assert game.active() and "Goblins" in game.handle("journal")[1]
    progress=story.Progress.read(json.dumps(vars(progress)))
    game=story.Story(donor,rows,progress)
    assert game.handle("we_guard")[2]=="thar01_003"
    game.handle("0")
    game.handle("defeat")
    assert not game.active() and game.handle("we_guard")[2]=="thar01_006"
    game.handle("0")
    game.handle("lift")
    assert game.room.next_world=="faydark1"
    # Carry the previous callback's actual destination and shared flags
    # through all five acts. The harness supplies the level triggers.
    room=story.Room(donor,game.room.next_world,progress)
    def travel(entry,expected):
        nonlocal room
        room.run(entry)
        assert room.next_world==expected
        room=story.Room(donor,room.next_world,progress)

    def transition(entry,act,expected):
        nonlocal room
        travel(entry,"actintro")
        assert progress.flags["whichAct"]==act
        room.run("start")
        room.resume()
        assert room.cut==f"act{act}intro" and room.timeline(room.cut)
        room.resume()
        assert room.next_world==expected
        room=story.Room(donor,room.next_world,progress)

    travel("newWorld7ada","faydark2")
    travel("newWorldca39","faydark3")
    travel("newWorldcc64","ruinint1")
    travel("newWorld97a1","ruinint2")
    transition("toAct2",2,"ruinint3")
    travel("tognomes","gnomehub")
    room.run("addQuesta8d9")
    assert "helpkole9ea" in progress.quests
    transition("toactthree",3,"beachhub")
    room.run("setvce93")
    assert "obtaint78ae" in progress.quests
    progress.items["horn"]=1
    travel("revealDavel","beachcut")
    assert not progress.items["horn"]
    transition("gotoActIV",4,"elfcut")
    travel("newWorld35ce","garden")
    elf=story.Room(donor,"elfhub",progress)
    elf.run("addQuestac2")
    assert "gathertc95" in progress.quests
    transition("loadHate",5,"hatecut")
    travel("newWorld8f15","hate4")
    room.run("absorbExtra")
    assert "destroyc547" in progress.quests
    travel("newWorld491c","hate3")
    room.run("final2")
    assert room.cut=="final2"
    for flag,cut in ((1,"act1intro"),(-1,"badend"),(-2,"goodend")):
        intro=story.Room(donor,"actintro",story.Progress(flags={"whichAct":flag}))
        intro.run("start")
        intro.resume()
        assert intro.cut==cut
        intro.resume()
        if flag==-2:
            for service in ("saveEndConfig","saveGame"):
                assert intro.events[-1][0]==service
                intro.saved=True  # Harness acknowledgement, no campaign card access.
                intro.tick()
        assert intro.events[-1]==("leaveGame",[int(flag==-2)])
    print(donor.index["profile"],count,"scripts,",exports,"exports, five acts, 93 travel edges, ten voice clips, quest and shop passed")
    return vars(progress),edges,portals


if __name__=="__main__":
    assert len(sys.argv)==3
    with tempfile.TemporaryDirectory() as tmp:
        results=[]
        for root in sys.argv[1:]:
            with closing(scene.Donor(Path(root))) as donor:
                results.append(check(donor,Path(tmp)))
        assert results[0]==results[1]
