"""Check authored exit branches and callback chains on a disposable Progress."""
import json
import sys
import tempfile
from collections import Counter, defaultdict
from contextlib import closing
from dataclasses import asdict
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_audit
import con_campaign
import con_scene
import con_quests
import con_events
import con_layout
import con_caves
import con_travel
import con_forest
from con_story import Script
from con_routes import Network
from con_story import Dialogue, Progress, Room, dialogue_rows


class Probe(Room):
    def native(self,name,args,budget,depth):
        if name=="getv":
            self.keys.add(self.script.string(args[0]))
        return super().native(name,args,budget,depth)


def finale_callbacks(donor,net):
    # Check the original prerequisite and end handoff independently of
    # controller timing and the isolated first-visit adjustment.
    state=Progress()
    air=Room(donor,"airhub",state)
    air.run("pickUpWeapon")
    for _ in range(400):
        air.tick()
        if air.dialog:break
    assert air.dialog=="firiona" and state.flags["ap_gotWeapon"]
    dialogue=Dialogue(air)
    index=dialogue.first()
    for expected in ("firi05_018","firi05_019"):
        _,voice,options=dialogue.line(index)
        assert voice==expected and len(options)==1
        _,callback,index=options[0]
        if callback:air.run(callback)
    assert index==-1 and air.next_world=="hate3"
    battle=Room(donor,"hate3",state)
    battle.run("start")
    assert "final2" in battle.pending
    con_events.victory(battle,net.rows["hate3"],"fay1")
    print("Final weapon, dialogue and victory handoff checked")


def item_operands(donor):
    import con_items
    # SCR pushes arguments in reverse. Removal takes a player index first.
    names=Counter()
    for world,entries in donor.index["worlds"].items():
        members=donor.entries(entries[0][0])
        if "script.scr" not in members:continue
        script=Script(donor.read(*members["script.scr"]))
        for pc,(op,arg,_) in script.ops.items():
            if op!=123:continue
            fn=script.imports[arg]
            if fn not in ("givePlayerItem","removePlayerItem","playerHasItem","countQuestItems"):continue
            push,offset,_=script.ops[pc-(24 if fn=="removePlayerItem" else 16)]
            assert push==39,(world,fn)
            name=script.string(offset)
            assert name in con_items.QUEST or name=="ring+armorbonus10",(world,fn,name)
            names[name]+=1
    assert sum(names.values())==75 and set(names)==set(con_items.QUEST)-{"kitten"}|{"ring+armorbonus10"}
    print(sum(names.values()),"item operands checked")


def prerequisites(donor,net,gates):
    # Provide object events to donor callbacks, never set the gate flags.
    # Each room change serializes script progress, discarding room locals.
    def run(world,callbacks):
        state=Progress()
        for name,steps in callbacks:
            room=Room(donor,name,Progress.read(json.dumps(asdict(state))))
            for cb in steps.split():
                room.run(cb)
                for entity in room.entities.values():entity["inside"]=True
            for _ in range(800):
                if not room.deferred or steps=="mormazFight":break
                room.tick()
                for entity in room.entities.values():entity["inside"]=True
            state=room.state
        return Room(donor,world,Progress.read(json.dumps(asdict(state))))

    brazier=sum(fields.get("initscript")=="callScri9b5f" for *_,fields in net.rows["des1"])
    guards=sum(fields.get("initscript")=="callScric8f8" for *_,fields in net.rows["kelethin"])
    assert brazier and guards
    temple=("des1","brazierInit "*brazier+"flameout "*brazier)
    cell=("gothic1","openCellsScript")
    minion=("hate1","minionDead")
    routes={
        "returnb295":("anthill2","callScrief83"),
        "return9d02":("arena1","beastDelay"),
        "returnb9f6":("battle1","checkForPut "*6),
        "return12ed":("battle3","callScrif018"),
        "returne24f":("battle3","armyIntro"),
        "returnbacf":("cloudt","lazloOnPath"),
        "return86a7":temple,"return8e74":temple,
        "return49a9":("des2","mormazlifecheck"),
        "return2a7b":("des2","mormazFight"),
        "return9747":("des2","mormazintro"),
        "return28c8":("elfhub","hatedoor"),
        "returnebd7":("faydark1","setv5ef1"),
        "returncfdb":("fay2cut","start"),
        "return4a67":("faydark3","setv7ff7"),
        "return8171":cell,"returnbf4b":("gothic2","killVampire"),"returnbaff":cell,"return9fc0":cell,
        "returnf425":("gothic2","killVampire"),
        "returnd84c":("gothic2","setv22fb"),
        "returne80f":minion,
        "returncdb2":("hate2","soulTrig"),
        "return1149":("hate3","sealBroken "*5+"sealMeter"),
        "return378":("islcaves","rondoambush"),
        "return34f3":("islcaves","savedRondo"),
        "return2937":("kelethin","goblinInitScript "*guards+"goblinDeathScript "*guards),
        "returnef27":("kerriel","byeker"),
        "return7a10":("lava2","fixedGenerator wizardScript"),
        "return7158":("ruinint1","setve60"),
        "return9525":("ruinint2","findSwitch"),
    }
    for edge in gates:
        if edge.gate=="return523c":continue
        before=run(edge.source,[]).run(edge.gate)
        after=run(edge.source,[routes[edge.gate]]).run(edge.gate)
        assert {before,after}=={0,1},(edge.source,edge.gate,before,after)
        if edge.gate=="return378":
            assert run(edge.source,[routes[edge.gate],routes["return34f3"]]).run(edge.gate)
        if edge.gate=="return2a7b":
            assert run(edge.source,[routes[edge.gate],routes["return49a9"]]).run(edge.gate)
    print("34 conditional placements changed through donor callbacks")


def branches(donor,edge,samples=None):
    # Synthetic flag combinations only for condition coverage. Discover reads
    # behind short-circuit tests as well as the default path.
    todo=[frozenset()]
    seen=set()
    results=set()
    while todo:
        flags=todo.pop()
        if flags in seen:continue
        seen.add(flags)
        state=Progress(flags=dict.fromkeys(flags,1))
        room=Probe(donor,edge.source,state)
        room.keys=set()
        opened=room.run(edge.gate)
        assert opened in (0,1) and not room.next_world and state==Progress(flags=dict.fromkeys(flags,1))
        todo.extend(flags|{key} for key in room.keys-flags)
        if samples is not None:
            samples[tuple((k,k in flags) for k in sorted(room.keys))] = opened
        results.add(opened)
        if opened and edge.action:
            room.parameter=edge.target
            room.run(edge.action)
            assert room.next_world==edge.target,(edge,room.next_world)
    return results


def chains(donor):
    state=Progress()
    def visit(world):
        nonlocal state
        state=Progress.read(json.dumps(asdict(state)))
        return Room(donor,world,state)

    room=visit("ruinint1")
    assert not room.run("return7158")
    room.run("startDia31ce")
    dialogue=Dialogue(room)
    index=dialogue.first()
    for clip in ("oeth01_005","oeth01_006"):
        _,voice,options=dialogue.line(index)
        assert voice==clip and len(options)==1
        _,action,index=options[0]
        if action:room.run(action)
    assert index==-1 and room.run("return7158")
    room.run("newWorld97a1")
    assert room.next_world=="ruinint2"
    assert visit("ruinint1").run("return7158")
    room=visit("ruinint2")
    assert not room.run("returnb10c")
    room.run("callScrib2f4")
    assert room.run("returnb10c")
    room.run("callScrie0b2")
    assert room.next_world=="actintro" and state.flags["whichAct"]==2

    assert not visit("faydark1").run("returnebd7")
    visit("faydark1").run("setv5ef1")
    assert visit("faydark1").run("returnebd7")
    visit("gothic2").run("hereTheKey")
    assert state.items["cellkey"]==1
    visit("gothic1").run("openCellsScript")
    assert state.items["cellkey"]==0 and "protect2a40" in state.quests
    assert not visit("gothic1").run("returnbaff")
    def talk(world,speaker):
        room=visit(world)
        room.dialog=speaker
        dialogue=Dialogue(room)
        index=dialogue.first()
        for _ in range(20):
            _,_,choices=dialogue.line(index)
            _,action,index=choices[0]
            if action:room.run(action)
            if index<0:return
        raise AssertionError("Unexpected dialogue loop")

    # Model the two external story events explicitly. The conversation,
    # award, quest removal, repeat guard and item hand-in are donor code.
    gold=state.gold
    state.flags["g_killedAntQueen"]=1
    for _ in range(2):talk("gnomehub","g_olak")
    assert state.gold==gold+2500 and state.flags["g_gotQueenReward"]
    talk("gnomehub","g_nobman")
    assert "returnn8e42" in state.quests
    state.flags["g_returnedDaughter"]=1
    for _ in range(2):talk("gnomehub","g_nobman")
    assert "returnn8e42" not in state.quests and state.items["mistruby"]==1
    visit("gnomehub").run("setv4d14")
    assert state.items["mistruby"]==0 and state.flags["g_gotBoat"]
    for _ in range(2):talk("beachhub","g_naviga")
    assert state.items["shell"]==1 and not visit("kerriel").run("returnef27")
    visit("kerriel").run("byeker")
    assert visit("kerriel").run("returnef27") and state.items["shell"]==0
    visit("des2").run("mormazintro")
    assert state.items["heart"]==1
    visit("des2").run("callScria158")
    assert state.items["heart"]==0 and not visit("des2").run("return2a7b")
    assert not visit("hate1").run("returne80f")
    visit("hatecut").run("setvc9ec")
    assert visit("hate1").run("returne80f")


def bindings(donor,host,net,gates,folder,story=False):
    bank=con_travel.travel_text(host,donor,net.worlds["kelethin"][0][0])
    start,size=host.archives["bg/data/fay1.gob/fay1.lmp"]
    original_world=host.read(start+15616,1495588)
    scenes=set()
    returns=0
    for edge in gates:
        (folder/"gtext.lmp").write_bytes(bank)
        kind="PortalHurt" if edge.method=="portal" else "PushTrigger"
        plan=net.plans[edge.source]
        if story:
            actors=list(con_layout.barriers(plan,net.rows[edge.source],(0,0,0)))
            actors.extend([("Player1",(0,0,0),0,{"default":"1","from":"hub"}),None])
            files=con_events.populate(host,net,edge,actors,folder,plan.collision(donor.world(edge.pair[0])))
            script=Script(files["script.scr"])
            original=Room(donor,edge.source,Progress())
            if edge.source=="ruinint1":
                for pc,(op,arg,_) in original.script.ops.items():
                    if op!=123:continue
                    call=original.script.imports[arg]
                    if call not in ("cutScene","showMonster","hideMonster","deleteMonster"):continue
                    name=original.script.string(original.script.ops[pc-16][1])
                    staged=script.string(script.ops[pc-16][1])
                    if call=="cutScene":
                        assert staged+".cut" in files
                    else:
                        assert name==staged,(call,name,staged)
            exits={e.action for e in net.edges if e.source==edge.source and e.target=="actintro"}
            for name,pc in original.script.exports.items():
                expected=original.script.exports["dummyEntryPoint"] if name in exits else pc
                assert script.exports[name]==expected
            for k,_,_,v in actors:
                if k!="Trigger" or (edge.source,v["t"]) in scenes:continue
                probe=Room(donor,edge.source,Progress())
                probe.run(v["t"])
                if not probe.cut:continue
                staged=Room(donor,edge.source,Progress())
                staged.script=script
                staged.read=lambda key:files[key] if key in files else original.read(key)
                staged.run(v["t"])
                assert staged.cut and files[staged.cut+".cut"]==original.read(probe.cut+".cut"),(edge,probe.cut)
                con_events.scene_start(net,edge.source,plan.collision(donor.world(edge.pair[0])),probe.cut,folder)
                scenes.add((edge.source,v["t"]))
        else:
            actors=[(kind,edge.position,edge.angle,{})]
            files=con_quests.bind(donor,edge,net.rows[edge.source],actors,
                                   (0,0,0),"inmine1",folder,True)
        rooms=plan.transforms or (con_forest.Room(-50,-50,50,50,0,0,0),)
        collision=con_forest.collision(donor.world(edge.pair[0]),rooms,auto_bounds=True,offset=(0,0,0))
        world=bytearray(original_world)
        con_quests.stage.transplant(world,collision,forest=True)
        files.update({"fay1.world":world, "ntsc_dialog.bin":bytes(68), "pal_en_dialog.bin":bytes(68),
                      "objects.ob":con_quests.stage.encode_objects(actors)})
        con_quests.balance(files)
        assert sorted(files)[len(files)//2]=="objects.ob"
        assert min(files)=="fay1.world"
        assert len(con_quests.stage.pack_lump(files,size))==size
        assert any(k==kind and tuple(p)==edge.position and
                   v.get("script" if kind=="PortalHurt" else "key")==edge.gate
                   for k,p,_,v in actors),edge
        room=Probe(donor,edge.source,Progress())
        room.keys=set()
        original=room.run(edge.gate)
        room.script=Script(files["script.scr"])
        assert room.run(edge.gate)==original
        if edge.action:
            destinations=[]
            def observe(name,args,budget,depth):
                if name=="newWorld":destinations.append(room.script.string(args[0]))
                return 0
            room.native=observe
            room.run(edge.action)
            assert destinations==["inmine1"],edge
        if story:
            reverse=next((e for e in net.edges if e.source==edge.target and e.target==edge.source
                          and e.method=="push"),None)
            if reverse:
                check_return(donor,host,net,reverse,folder)
                returns+=1
    if story:
        print(returns,"return placements packed")
        assert returns==23
        print(len(scenes),"automatic cinematic callbacks checked")
        assert len(scenes)==18
    print(len(gates),"staged gate bindings passed")


def check_return(donor,host,net,edge,folder):
    stage=con_quests.stage
    cap,offset,layout=con_caves.LAYOUTS[0]
    start,size=host.archives["bg/data/inmine1.gob/inmine1.lmp"]
    assert cap==size
    data=bytearray(host.read(start+offset,layout[0]))
    world=donor.world(edge.pair[0])
    plan=net.plans[edge.source]
    rooms=plan.transforms or (con_forest.Room(-50,-50,50,50,0,0,0),)
    collision=con_forest.collision(world,rooms,auto_bounds=True,offset=(0,0,0))
    stage.transplant(data,collision,forest=True,layout=layout)
    actors=list(con_layout.barriers(plan,net.rows[edge.source]))
    actors.extend([("Player1",(0,0,0),0,{"default":"1","from":"fay1"}),None])
    files=con_events.populate(host,net,edge,actors,folder,plan.collision(world),"inmine1")
    files.update({"inmine1.world":data,"objects.ob":stage.encode_objects(actors),
                  "ntsc_dialog.bin":bytes(68),"pal_en_dialog.bin":bytes(68)})
    con_quests.balance(files)
    assert min(files)=="inmine1.world"
    assert len(stage.pack_lump(files,size,"inmine1.world",offset))==size
    room=Room(donor,edge.source,Progress())
    room.script=Script(files["script.scr"])
    destinations=[]
    def observe(name,args,budget,depth):
        if name=="newWorld":destinations.append(room.script.string(args[0]))
        return 0
    room.native=observe
    room.run(edge.action)
    assert destinations==["fay1"],edge


def check_hatecut(net):
    # The conditional return is separate from the automatic Act 5 handoff.
    assert set(net.rows)-{w for edge in net.edges for w in (edge.source,edge.target)}=={
        "intro","islcave1","hatein1","hateex1"}
    assert {(e.source,e.target,e.action,e.gate) for e in net.edges
            if "hatecut" in (e.source,e.target)}=={
        ("actintro","hatecut","toAct5",""),
        ("hatecut","airhub","loadAirplane",""),
        ("hatecut","hate4","newWorld8f15","returne80f")}
    rows=net.rows["hatecut"]
    assert [kind for kind,_,_,v in rows if v.get("deathscript")=="setvc9ec"]==["TestLocation"]
    assert [v.get("wait") for kind,_,_,v in rows if kind=="Minion"]==["1"]
    room=Room(net.source,"hatecut",Progress())
    assert not room.run("returne80f")
    room.run("setvc9ec")
    assert room.state.flags["hp_minionDead"]==1 and room.run("returne80f")


def campaign_transfers(donor):
    total=0
    for world in con_campaign.SLOTS:
        room=Room(donor,world,Progress())
        before=room.script
        after=Script(con_campaign.bind_transfers(room.read("script.scr"),before))
        assert before.ops.keys()==after.ops.keys() and after.strings.startswith(before.strings)
        redirects={}
        for pc,(op,arg,_) in before.ops.items():
            if op!=123 or before.imports[arg] not in ("newWorld","simpleNewWorld"):continue
            source=before.string(before.ops[pc-16][1])
            actual=after.ops[pc-16][1]
            assert after.string(actual)==con_campaign.DESTINATIONS.get(source,source),(world,pc,source)
            if source in con_campaign.DESTINATIONS:
                assert redirects.setdefault(source,actual)==actual
                total+=1
        assert all(before.ops[pc]==after.ops[pc] or
                   (before.ops[pc][0]==39 and after.ops[pc][1] in redirects.values())
                   for pc in before.ops),world
    assert total
    print(total,"campaign transfer operands checked")


def audit(donor,host):
    table,stubs=con_audit.handlers(host.read(*host.files[next(k for k in host.files if k.startswith(("slus_","sles_")))]))
    calls=defaultdict(Counter)
    missing=defaultdict(set)
    count=0
    for world in sorted(donor.index["worlds"]):
        room=Room(donor,world,Progress())
        for op,arg,_ in room.script.ops.values():
            if op==123:
                name=room.script.imports[arg]
                if name not in table or name in stubs:calls[name][world]+=1
        for key in room.entries:
            if not key.endswith(".dbin"):continue
            for row in dialogue_rows(room.read(key)):
                count+=1
                for name in [row.condition]+[v for _,cond,action,_ in row.choices for v in (cond,action)]:
                    if name and name not in room.script.exports:missing[world].add(name)
    assert count==502 and not missing,(count,missing)
    print(count,"dialogue rows resolved")
    for name,hits in sorted(calls.items(),key=lambda item:-sum(item[1].values())):
        print(name,"stub" if name in stubs else "absent",sum(hits.values()),dict(hits))


if __name__=="__main__":
    if not sys.argv[1:]:raise SystemExit("Supply at least one donor directory")
    for path in sys.argv[1:]:
        with closing(con_scene.Donor(Path(path))) as donor:
            net=Network(donor)
            gates=[e for e in net.edges if e.gate]
            fixed=[(e.source,e.target) for e in gates if len(branches(donor,e))==1]
            print(path,len(gates),"placements, constant under Boolean inputs",fixed)
            assert len(gates)==36 and set(fixed)=={("grass","des1"),("oceanc1","desert")}
            campaign_transfers(donor)
            check_hatecut(net)
            finale_callbacks(donor,net)
            item_operands(donor)
            prerequisites(donor,net,gates)
            chains(donor)
            print("Callback chains passed")
            region="USA" if "slus_205.65" in donor.files else "Europe"
            iso,=(Path(__file__).resolve().parents[2]/"isos").glob(f"*Return*{region}*.iso")
            host=con_audit.Survey(con_audit.disc.Image(iso))
            try:
                audit(donor,host)
                with tempfile.TemporaryDirectory() as folder:
                    bindings(donor,host,net,gates,Path(folder))
                    bindings(donor,host,net,gates,Path(folder),story=True)
            finally:host.file.close()
