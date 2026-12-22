"""Apply shared enhancements to the verified disc translation."""
import re
import sys

if globals().get("profile", {}).get("patchSet") != "enhanced":
    raise SystemExit("Use rta_profile.py with a verified build profile")

hooks = profile["hooks"]
addresses = profile["addresses"]


def unit_for(name):
    # The translator groups guest code into 16 KiB units from the EE base.
    return f"unit_{(int(hooks[name],16)-0x100000)//0x4000:04X}"


def source(name):
    return base / (unit_for(name)+".cpp")


def render(code):
    def resolve(match):
        name = match[1]
        if name == "serializerCase":
            return str(profile[name])+"u"
        if name == "serializerUnit":
            return unit_for("serializer")
        return "00"+hooks[name] if name in hooks else addresses[name]
    return re.sub(r"@([A-Za-z]+)", resolve, code)


def label(name):
    return "L_00"+hooks[name]+":"

# Keep addresses local to this game's generated code. The runtime library
# can be shared by several discs and must not embed a single game's layout.
save = profile["saveId"]
header = "#pragma once\nnamespace ps2::rta_layout {\n"
header += f'inline constexpr char edition[]="{profile["id"]}";\n'
header += f'inline constexpr bool pal={"true" if profile["video"]=="PAL" else "false"};\n'
for name, value in addresses.items():
    header += f"inline constexpr unsigned {name}=0x{value}u;\n"
header += f'inline constexpr char slotPattern[] = R"( "/{save}/{save}_slot%u)";\n}}\n'
target = base/"rta_layout.hpp"
if not target.exists() or target.read_text()!=header:
    target.write_text(header)


def inject(name, snippet, include="system"):
    path = source(name)
    src = path.read_text()
    key = label(name)+"\n"
    marker = "// RTA hook "+name+"\n"
    if name in ("discClone","discEnd","discBrowser","nativeCommand","hostEvents","goldPickup","lootRoll","enemyUpdate","enemyTarget","enemyDamage","enemyCredit","playerDamage","playerHealth","combatExperience") and marker in src and marker+render(snippet)+"\n" not in src:
        start=src.index(marker)
        end=src.index("#endif\n",start)+7
        if "ps2::room::" not in src[start:end]:
            raise SystemExit("Unexpected native command hook")
        src=src[:start]+src[end:]
    if marker in src:
        if name not in ("importInit","importTick") or marker+render(snippet)+"\n" in src:
            return
        # Upgrade previously patched translations without regenerating the disc.
        start=src.index(marker)
        end=src.index("\n    }\n",start)+7
        if "partyImport." not in src[start:end]:
            raise SystemExit("Unexpected import hook "+name)
        src=src[:start]+src[end:]
    if src.count(key)!=1:
        raise SystemExit("Missing or ambiguous hook "+key)
    prefix = f'#include "ps2/{include}.hpp"\n'
    if include in ("rta_party","rta_options"):
        prefix = '#include "rta_layout.hpp"\n'+prefix
    if include=="rta_room":
        prefix += '#include "ps2/system.hpp"\n'
    if src.startswith(prefix):
        prefix = ''
    path.write_text(prefix+src.replace(key,key+marker+render(snippet)+"\n"))


inject("poseStart", "    if((ps2::visual::flags()&ps2::visual::animation) && ps2::motion_player::initial(c))goto L_@poseDone;", "rta_player")
inject("curveStep", "    if((ps2::visual::flags()&ps2::visual::animation) && ps2::motion_player::step(c))goto L_@curveCommit;", "rta_player")
inject("supportResult", "    ps2::scene::traceSupport(c.r[29].w[0],c.f[20],c.r[19].w[0]);", "rta_scene")
inject("heightResult", "    ps2::scene::traceHeight(c.r[29].w[0], c.f[0]);", "rta_scene")
inject("sceneMap", "    ps2::scene::mapGrid(c,0x@mapGrid," + ("true" if profile["video"]=="PAL" else "false") + ");", "rta_scene")
inject("sceneIcon", "    ps2::scene::beginQuad(c.r[8].w[0],0x@sceneIconEnd);", "rta_scene")
inject("scenePanel", "    ps2::scene::beginQuad(c.r[24].w[0],0x@scenePanelEnd);", "rta_scene")
inject("sceneClip", "    ps2::scene::beginQuad(c.r[25].w[0],0x@sceneClipEnd,c.r[3].d[0]|c.r[4].d[0]|c.r[2].d[0]);", "rta_scene")
inject("sceneQuad", "    ps2::scene::finishQuad(c);", "rta_scene")
# Font layout has no label between resolving a corner and recycling the
# register. Match one instruction in a verified basic block, never a line
# number or an unchecked global substitution.
def layout_value(name, instruction, snippet):
    path = source(name)
    src = path.read_text()
    marker = "// RTA layout "+name+" "+instruction+"\n"
    if marker in src:
        return
    start = src.index(label(name)+"\n")
    end = src.index("\nL_",start+1)
    if src.count(instruction,start,end)!=1:
        raise SystemExit("Unrecognized layout block "+name+" "+instruction)
    at = src.rindex("\n",start,src.index(instruction,start,end))+1
    prefix = '#include "ps2/rta_scene.hpp"\n'
    if prefix in src:
        prefix = ""
    path.write_text(prefix+src[:at]+marker+"    ps2::scene::"+render(snippet)+";\n"+src[at:])

# A new font run carries its own initial colour before any inline changes.
layout_value("sceneInitialInk","st32((c.r[9].w[0]), c.r[25].w[0]);","ink(c.r[25].w[0],0x@sceneTextEnd)")
layout_value("sceneInk","st32((c.r[9].w[0]), c.r[24].w[0]);","ink(c.r[24].w[0],0x@sceneTextEnd)")
dest,reg = (19,8) if profile["video"]=="PAL" else (12,7)
layout_value("sceneScissor",f"st64((c.r[{dest}].w[0]), c.r[{reg}].d[0]);",f"scissor(c.r[{reg}].d[0])")
for mode,dest,uv,xy,uv2,xy2 in (("A",8,4,5,6,7),("B",7,8,5,6,4),("C",4,2,5,6,8),("D",3,2,8,4,9)):
    name="sceneGlyph"+mode
    layout_value(name,f"st64((c.r[{dest}].w[0]), c.r[{uv}].d[0]);",f"firstUV(c.r[{uv}].w[0])")
    layout_value(name,f"st64((c.r[{dest}].w[0] + 24u), c.r[{xy2}].d[0]);",
                 f"glyph(c.r[{xy}].w[0],c.r[{uv2}].w[0],c.r[{xy2}].w[0])")

def operand(block,dest,reg,call,width=64):
    lane = 'd' if width==64 else 'w'
    layout_value("scene"+block, f"st{width}((c.r[{dest}].w[0]), c.r[{reg}].{lane}[0]);",call)

pal=profile["video"]=="PAL"
operand("Wide",5,3,"beginQuad(0x80808080,0x@sceneWindowEnd,c.r[3].d[0])")
operand("Narrow",15 if pal else 24,4,"beginQuad(0x80808080,0x@sceneWindowEnd,c.r[4].d[0])")
operand("Backdrop",15,4,"backdrop(c,0x@sceneBackdropEnd)")
operand("Fill",10,2,"fill(c,0x@sceneFillEnd)")
operand("Arrow",2,5,"shape.start(0x@sceneArrowEnd,c.r[5].w[0],3)",32)
operand("Marker",7,2,"shape.point(c.r[2].d[0])")
operand("Marker",5,2,"shape.color=c.r[2].w[0]",32)
operand("Tip",4,2,"shape.point(c.r[2].d[0])")
operand("Tint",4,2,"shape.start(0x@sceneTileEnd,c.r[2].w[0],4)",32)
operand("Tile",4,2,"shape.uv=c.r[2].w[0]")
layout_value("sceneZero","st64((c.r[2].w[0]), 0ull);","shape.uv=0")
if not pal:
    operand("Rotate",4,2,"shape.point(c.r[2].d[0])")
operand("Corner",4 if pal else 3,2,"shape.point(c.r[2].d[0])")
layout_value("sceneGlow","set32(c.r[3], 0u + 72u);","shape.additive=true")
inject("sceneBlend","    ps2::scene::shape.additive=false;","rta_scene")
operand("Flare",8,5,"shape.start(0x@sceneHaloEnd,c.r[5].w[0],2)",32)
for reg,uv in zip((11,12,8,4) if pal else (3,4,5,9),("0x100010u","c.r[2].w[0]","c.r[2].w[0]","c.r[10].w[0]") if not pal else ("0x100010u","c.r[6].w[0]","c.r[16].w[0]","c.r[8].w[0]")):
    operand("Strip",13,reg,f"shape.corner(c.r[{reg}].d[0],{uv},4)")
operand("Halo",13,4,"shape.corner(c.r[4].d[0],c.r[9].w[0],2)")
operand("Halo",13,6,"shape.corner(c.r[6].d[0],c.r[5].w[0],2)")

# Publish each completed layout from its producer. These call sites have
# no layout inputs in their delay slots on either verified executable.
for kind in ("Icon","Panel","Clip","Window","Text","Tile","Arrow","Backdrop","Fill","Halo"):
    name="scene"+kind+"End"
    path=source(name)
    src=path.read_text()
    marker="// RTA layout "+name+"\n"
    if marker in src:
        continue
    key="    { c.r[31].sd[0] = static_cast<std::int32_t>(0x00"+hooks[name]+"u);"
    if src.count(key)!=1:
        raise SystemExit("Unexpected layout producer "+name)
    line=src[src.index(key):].splitlines()[0]
    if "0x00"+hooks["sceneSubmit"]+"u" not in line:
        raise SystemExit("Unexpected layout destination "+name)
    call=render("    if(ps2::scene::directModels())ps2::scene::finishLayout(0x@"+name+",c.r[6].w[0],c.r[5].w[0]);\n")
    path.write_text('#include "ps2/rta_scene.hpp"\n'+src.replace(key,marker+call+key))

inject("sceneSubmit", """    ps2::scene::submit(c,0x@sceneEquipmentEnd,0x@playerEquipmentReturn,0x@playerRecords);
    if(ps2::scene::consumeRecord(c,"""+("true" if pal else "false")+"""))goto L_@sceneReturn;""", "rta_scene")
inject("sceneView", "    ps2::scene::view(c.r[4].w[0]);", "rta_scene")
inject("sceneProjection", "    ps2::scene::project(c);", "rta_scene")
for kind in ("Ground","Placed"):
    inject("scene"+kind, "    ps2::scene::observePickup(c.r[4].w[0],0x@scene"+kind+"Table,0x@sceneItems);", "rta_scene")
    inject("scene"+kind+"End", "    ps2::scene::forgetPickup(c.r[4].w[0]);", "rta_scene")
# Successful pool pop after initialization (s0) and pool push entry (a0).
inject("sceneAllocate", "    ps2::scene::poolChange(c.r[16].w[0],true);", "rta_scene")
inject("sceneRelease", "    ps2::scene::poolChange(c.r[4].w[0],false);", "rta_scene")
inject("sceneEnemy", "    ps2::scene::enemy(c.r[4].w[0]);", "rta_scene")

# Keep the disc's mode-9 allocation, success bookkeeping and cleanup. Only
# spectators skip local card reads and the list renderer.
route = label("importRoute")[:-1]
if unit_for("importTick")==unit_for("importRoute"):
    jump = "goto "+route+";"
else:
    case = re.search(r"case (\d+u): goto "+route+";",source("importRoute").read_text())
    if not case:
        raise SystemExit("Missing import dispatch")
    jump = "[[clang::musttail]] return "+unit_for("importRoute")+"(c, "+case[1]+", depth);"
inject("importInit", """    partyImport.finish();
    if(room::phase()==room::playing){
        partyImport.open(ld8(0x@browserPad));
        if(partyImport.action==PartyImport::show)st32(0x@command,1);
    }""","rta_party")
inject("importTick", """    if(partyImport.action==PartyImport::show){
        partyImport.update(ld8(0x@browserPad));
        """+jump+"""
    }""","rta_party")
inject("importSelected", """    if(partyImport.action==PartyImport::browsing){
        partyImport.queue(true);
        goto L_@importRoute;
    }""","rta_party")
inject("importCancel", """    if(partyImport.action==PartyImport::browsing){
        partyImport.queue(false);
        goto L_@importRoute;
    }""","rta_party")
inject("importRoute", """    if(partyImport.action==PartyImport::cancel){
        partyImport.finish();
        goto L_@importCancel;
    }
    if(partyImport.action==PartyImport::accept){
        partyImport.finish();
        set32(c.r[5],(0x@image+0x8000u)&0xffff0000u);
        goto L_@importCopy;
    }
    if(partyImport.action==PartyImport::show)set32(c.r[23],2);""","rta_party")
inject("importText", """    if(partyImport.action==PartyImport::show)
        partyImport.draw(c.r[17].w[0]);""","rta_party")
inject("importEnd", """    if(partyImport.action==PartyImport::show)goto L_@importReturn;""","rta_party")

# Intercept the outer save-point routine after its prologue, before even
# the card check. Spectators must never run their own slot/overwrite logic.
# Upgrade the hook in cached translations as well.
save_source=source("saveTick")
old_step=render("room::privateSave.step(ld8(0x@browserPad))")
new_step=render("room::privateSave.step(ld8(0x@browserPad),room::discBrowserActive)")
cached=save_source.read_text()
for previous in (old_step,render("room::privateSave.step(ld8(0x@browserPad),ld8(0x@online)!=0)")):
    if previous in cached:
        save_source.write_text(cached.replace(previous,new_step))
        break
inject("saveTick", """    if (ld32(0x@browser)==3u && room::saveAccess.network) {
        switch(room::privateSave.step(ld8(0x@browserPad),room::discBrowserActive)){
        case room::PrivateSave::wait: goto L_@saveReturn;
        case room::PrivateSave::saved:
            set32(c.r[2],ld8(0x@online));
            goto L_@saveSuccess;
        case room::PrivateSave::cancelled: goto L_@saveBack;
        case room::PrivateSave::browse: break;
        }
    }""","rta_room")
for name,result in (("saveSuccess",1),("saveCancel",2)):
    inject(name, """    if (ld32(0x@browser)==3u && room::saveAccess.network) {
        if(room::privateSave.defer("""+str(result)+"""))goto L_@saveReturn;
        room::privateSave.clear();
        room::saveAccess.resetBrowser();
    }""","rta_room")

if "nativeCommand" in hooks:
    inject("nativeCommand", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if (ps2::room::nativeCommand(c.r[4].w[0],c.r[5].w[0],c.r[6].w[0],c.r[31].w[0])) {
        c.pc=c.r[31].w[0];
        return;
    }
#endif""","rta_room")

if "combatExperience" in hooks:
    inject("combatExperience", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if (ps2::room::combatExperience(c)) { c.pc=c.r[31].w[0]; return; }
#endif""","rta_room")

if "enemyUpdate" in hooks:
    for name in ("enemyUpdate", "enemyTarget", "enemyDamage", "enemyCredit", "playerDamage", "playerHealth"):
        inject(name, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n"
                     f"    ps2::room::{name}(c);\n#endif", "rta_room")

if "lootRoll" in hooks:
    for name, body in (
        ("directLoot", "if (ps2::room::directLoot(c)) { c.pc=c.r[31].w[0]; return; }"),
        ("placedReplay", "if (ps2::room::placedReplay(c)) { if (c.pc!=0x100d34) return; goto L_00100D34; }"),
        ("placedConstruct", "ps2::room::placedConstruct(c);"),
        ("groundDestroy", "ps2::room::forgetItem(c.r[4].w[0]);"),
        ("placedDestroy", "ps2::room::forgetItem(c.r[4].w[0]);"),
        ("localPrompt", "ps2::room::localPrompt(c);"),
        ("interactionTarget", "ps2::room::interactionTarget(c);"),
        ("interactionPrompt", "ps2::room::interactionPrompt(c);"),
        ("interactionUse", "if (ps2::room::blockInteraction(c)) goto L_001B2B8C;"),
        ("itemLanded", "ps2::room::itemLanded(c);"),
        ("mapLoot", "ps2::room::mapLoot(c);"),
        ("embeddedLoot", "ps2::room::embeddedLoot(c);"),
        ("itemReplay", "if (ps2::room::itemReplay(c)) goto L_00100C88;"),
        ("itemAllocate", "if (ps2::room::itemAllocate(c)) { c.pc=c.r[31].w[0]; return; }"),
        ("itemConstruct", "ps2::room::itemConstruct(c);"),
        ("itemResult", "ps2::room::itemResult(c);"),
        ("namedDrop", "if (ps2::room::namedDrop(c)) { c.pc=c.r[31].w[0]; return; }"),
        ("lootRoll", "if (ps2::room::lootRoll(c)) { c.pc=c.r[31].w[0]; return; }"),
        ("pickupGranted", "ps2::room::pickupGranted(c);"),
        ("groundItem", "ps2::room::trackItem(c.r[4].w[0]);"),
        ("placedItem", "ps2::room::trackItem(c.r[4].w[0]);"),
        ("itemPickup", "if (ps2::room::itemPickup(c)) { c.pc=c.r[31].w[0]; return; }"),
        ("placedPickup", "if (ps2::room::itemPickup(c)) { c.pc=c.r[31].w[0]; return; }"),
    ):
        inject(name, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+body+"\n#endif", "rta_room")

if "rebornStack" in hooks:
    inject("rebornStack", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if(ps2::room::rebornSeparateStack(c)){
        set32(c.r[21],c.r[21].w[0]+1);
        goto L_@rebornStackNext;
    }
#endif""","rta_room")

for hook in ("rebornSets", "rebornArmorClasses", "rebornItemRoll", "rebornItemName", "rebornMerchant",
             "rebornTitleColor", "rebornSetTooltip", "rebornTooltipPrice", "rebornCanBuy", "rebornCharge", "rebornSale"):
    if hook in hooks:
        inject(hook, f"""#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    ps2::room::{hook}(c);
#endif""", "rta_room")

if "goldPickup" in hooks:
    inject("goldPickup", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if (ps2::room::goldPickup(c)) { c.pc=c.r[31].w[0]; return; }
#endif""","rta_room")

if "discStart" in hooks:
    # Retire the local codec bypass in previously generated builds too.
    path = source("discPredict")
    old = "// RTA hook discPredict\n#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    if (ps2::room::inDiscLoop()) goto L_0013AC64;\n#endif\n"
    src = path.read_text()
    if old in src:
        path.write_text(src.replace(old, ""))
    elif "// RTA hook discPredict" in src:
        raise SystemExit("Unknown local controller bypass")
    for name, body in (
        ("campaignComplete", "ps2::room::campaignComplete();"),
        ("discBrowser", "ps2::room::beginDiscBrowser();"),
        ("discBrowserEnd", "ps2::room::endDiscBrowser();"),
        ("discCheckpoint", "ps2::room::discCheckpoint(c.r[4].w[0]);"),
        ("discCollect", "ps2::room::collectDiscFrame();"),
        ("discStart", "if (ps2::room::startDiscFrame(c)) { call(c,0x@discUpdate,depth+1); if(c.pc!=0x@discEnd) return; goto L_@discEnd; }"),
        ("discEnd", "if (ps2::room::presentDiscFrame(c)) { call(c,0x@discPresent,depth+1); if(c.pc!=0x@discEnd) return; } ps2::room::finishDiscFrame(); ps2::room::beginDiscCallbacks();"),
        ("discCallbacksEnd", "ps2::room::endDiscCallbacks();"),
        # The confirmed scheduler restores its pad history before this
        # optional speculative actor allocation. Require a pending local sample.
        ("discClone", "if (ps2::room::skipDiscPrediction()) goto L_00@discResume;"),
        # 13DD88 reports no remote rows for a host-only roster. Suppress
        # only the automatic 240-frame exit, never the player's Exit command.
        ("discLastGuest", "if (ps2::room::size()==1 && ps2::room::phase()==ps2::room::playing) set32(c.r[2],0);"),
        ("discComm", "if (ps2::room::inDiscLoop()) { c.pc=c.r[31].w[0]; return; }"),
    ):
        inject(name, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+body+"\n#endif", "rta_room")

if "hostEvents" in hooks:
    inject("hostEvents", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if (ps2::room::dispatchHostEvents(c)) return;
#endif""","rta_room")

for action in ("beginArea","finishArea"):
    inject(action, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n"
           f"    ps2::room::{action}();\n#endif", "rta_room")

if f"case {profile['serializerCase']}u: goto {label('serializer')[:-1]};" not in source("serializer").read_text():
    raise SystemExit("Unexpected party serializer entry")
# Mode 4 returns a choice here, before applying a local party or fading out.
if "campaignPick" in hooks:
    inject("lobbyCreate", """    if(room::lobbyState.committed && room::phase()==room::playing){
        // Run the creator's original setup before completing its first update.
        // Its exit path releases the resources allocated by 2245B8.
        set32(c.r[4],room::lobbyState.launch()?0:1);
        call(c,0x@lobbyFinish,depth+1);
        return;
    }""","rta_room")
    inject("lobbyFinish", """    if(room::lobbyState.creating && room::lobbyState.finishCreation(c.r[4].w[0]!=0))
        set32(c.r[4],1);""","rta_room")
    inject("campaignPick", """    if(rta_options.pickCampaign(c.r[2].w[0]))
        set32(c.r[2],0xffffffffu);""","rta_options")
# Earlier EU translations placed the pending party change on Save Game.
# Move only that exact patch when refreshing an existing translation.
if "partyConfirmation" in hooks:
    path = source("prepareLoad")
    text = path.read_text()
    old = "L_0018E19C:\n// RTA hook prepareLoad\n    rta_party.prepareLoad();\n"
    if old in text:
        path.write_text(text.replace(old, "L_0018E19C:\n", 1))
    # EU asks before entering the load browser. A No returns to pause,
    # where a later ordinary load must not apply the abandoned seat change.
    inject("partyConfirmation", """    if (c.r[2].d[0] == 1 && rta_party.pending) {
        rta_party.pending = false;
        rta_party.record.clear();
    }""", "rta_party")
inject("prepareLoad","    rta_party.prepareLoad();","rta_party")
inject("serialize", """    if (rta_party.pending) {
        rta_party.serializing=true;
        set32(c.r[4],0); set32(c.r[5],0); set32(c.r[31],0x@resume);
        if(depth < kMaxDepth) @serializerUnit(c,@serializerCase,depth+1u);
        else { c.pc=0x@serializer; return; }
        if(c.pc!=0x@resume)return;
        goto L_@resume;
    }""","rta_party")
inject("resume", """    if (rta_party.serializing) {
        if (rta_party.change()) {
            st32(0x@command,4);
            st32(0x@loadSlot,ld32(0x@currentSlot));
            goto L_@changed;
        }
        st32(0x@browser,0xffffffff);
        st8(0x@menuFlag,0);
        goto L_@cancelled;
    }""","rta_party")

if label("editEnd") not in source("editName").read_text():
    raise SystemExit("Unexpected name editor")
# All modes reuse the native stat panel and character constructor.
# Replace the race/class pairing and class-specific blurbs only in Sandbox.
# Each translated lookup returns its label in v0, with a scratch string at fp.
for row, field in enumerate(("RaceLabel","InfoLabel","StatsLabel","SkillLabel","Race","Info","Stats","Skill")):
    inject("sandbox"+field,
           f"    if(auto text=rta_options.sandbox.caption({row},c.r[30].w[0]))set32(c.r[2],text);",
           "rta_options")
inject("configDiagram","    rta_options.diagram(ld32(c.r[2].w[0]+4));","rta_options")
inject("sandboxSheet", "    rta_options.sandbox.sheet(c.r[16].w[0],c.r[22].w[0]);", "rta_options")
# Reuse the level line's buffer and native centered text renderer after it
# returns. The panel offset in s4 follows the character being inspected.
inject("passiveSheet", """
    if(rta_options.sandbox.passiveLine(c.r[16].w[0],c.r[22].w[0])){
        set32(c.r[4],c.r[20].w[0]+142u);
        set32(c.r[5],423u);
        set32(c.r[6],c.r[16].w[0]);
        set32(c.r[7],1000000u);
        set32(c.r[31],0x@passiveSheet);
        call(c,0x@centerText,depth+1);
        if(c.pc!=0x@passiveSheet)return;
    }""","rta_options")
# The browser queues two race reads per 16-byte summary. For the first
# player, start one word earlier and queue class + race into the spare
# second half. Leave the stream position and second player's read intact.
for start, end, old, new in [
    ("summarySeek","summaryRead","+ 98u", "+ (c.r[17].w[0] ? 98u : 94u)"),
    ("summaryRead","summaryDone","set32(c.r[6], 0u + 4u);",
     "set32(c.r[6], c.r[17].w[0] ? 4u : 8u);"),
    ("summaryRead","summaryDone","c.r[5].d[0] = c.r[16].d[0] + 0ull;",
     "set32(c.r[5], c.r[16].w[0] + (c.r[17].w[0] ? 0u : 8u));"),
]:
    path = source(start)
    src = path.read_text()
    a, b = src.index(label(start)), src.index(label(end))
    if new not in src[a:b]:
        if src[a:b].count(old) != 1:
            raise SystemExit("Unexpected summary read at "+start)
        path.write_text(src[:a]+src[a:b].replace(old,new)+src[b:])
# Restore the model index for the localized native lookup after I/O completes.
inject("summaryRace", """    {
        unsigned slot=ld32(c.r[16].w[0]);
        unsigned row=0x@summaryRows+slot*16;
        if(slot<5)st32(row,ld32(row+12));
    }""")
inject("summaryLabel", "    rta_options.sandbox.summary(c.r[29].w[0]+0x110,ld32(c.r[16].w[0]));", "rta_options")
inject("importLabel", "    rta_options.sandbox.sheet(c.r[29].w[0]+16,c.r[20].w[0]+ld32(c.r[17].w[0])+0x4c);", "rta_options")
inject("importedSheet", "    rta_options.sandbox.sheet(c.r[29].w[0]+16,c.r[18].w[0]);", "rta_options")
# Use the original motion player and writable per-skill event slots.
import runpy
from pathlib import Path
motion=runpy.run_path(str(Path(__file__).with_name("rta_motion.py")))
motion["generate"](disc,base/"rta_clips.hpp")
runpy.run_path(str(Path(__file__).with_name("rta_glyphs.py")))["generate"](
    disc,base/"rta_glyphs.hpp",motion["models"],profile["game"]=="rta-eu-101")
# The native routine has already excluded shields and checked for circlets.
# Keep s3 (the wearer) intact and let the game append its own variant.
inject("armorFamily", """    if(!c.r[2].d[0] && armor::fit(c.r[19].w[0],c.r[29].w[0]))
        goto L_@armorPrefix;""","rta_armor")
inject("drawEquipment", """    if(c.r[31].w[0]==0x@playerEquipmentReturn && c.r[10].w[0]==0xffffffffu){
        if(unsigned grip=sandbox_motion::bowGrip(c.r[4].w[0],c.r[7].w[0],c.r[21].w[0])){
            set32(c.r[7],grip);
            set32(c.r[10],0);
        }
    }""","rta_motion")
inject("stanceMotion", "    sandbox_motion::equip(c.r[4].w[0]);","rta_motion")
inject("motionLookup", """    if(!c.r[2].w[0] && c.r[18].w[0]){
        if(unsigned clip=sandbox_motion::named(c.r[20].w[0],c.r[21].w[0]))set32(c.r[2],clip);
    }""","rta_motion")
inject("playMotion", """    if(c.r[31].w[0]==0x@slamReturn || c.r[31].w[0]==0x@castReturn || c.r[31].w[0]==0x@skillAttack){
        auto kind=c.r[31].w[0]==0x@slamReturn?sandbox_motion::Slam:
                  c.r[31].w[0]==0x@castReturn?sandbox_motion::Cast:sandbox_motion::Attack;
        set32(c.r[5],sandbox_motion::select(c.r[30].w[0],c.r[5].w[0],kind));
    }""","rta_motion")
inject("queueMotion", """    if(c.r[31].w[0]==0x@castFirst || c.r[31].w[0]==0x@castSecond || c.r[31].w[0]==0x@castThird){
        set32(c.r[5],sandbox_motion::select(c.r[30].w[0],c.r[5].w[0],sandbox_motion::Cast));
    }""","rta_motion")

inject("sandboxLook", "    rta_options.sandbox.look();", "rta_options")
inject("sandboxInput", "    if(rta_options.sandbox.input()) goto L_@sandboxDraw;", "rta_options")
inject("sandboxTitle", "    rta_options.sandbox.heading(c.r[29].w[0]+16);", "rta_options")
inject("sandboxTraits", "    rta_options.sandbox.describe(c.r[29].w[0]+16);", "rta_options")
inject("sandboxMaxima", "    rta_options.sandbox.maxima(c.r[16].w[0]);", "rta_options")
inject("sandboxResist", "    rta_options.sandbox.resist(c.r[19].w[0]);", "rta_options")
inject("sandboxAttack", "    rta_options.sandbox.attack(c.r[20].w[0],c.r[21].w[0],c.f[22],c.f[23]);", "rta_options")


def sandbox_operand(name, old, new):
    # These instructions are inside basic blocks. Retain the original branches
    # and delay slots, and fail on translation drift.
    path = source(name)
    src = path.read_text()
    start = src.index(label(name))
    end = src.index("\nL_", start)
    block = src[start:end]
    if new in block:
        return
    if block.count(old) != 1:
        raise SystemExit("Unexpected Sandbox operand " + name)
    prefix = '#include "rta_layout.hpp"\n#include "ps2/rta_options.hpp"\n'
    if '#include "ps2/rta_options.hpp"' in src:
        prefix = ""
    path.write_text(prefix + src[:start] + block.replace(old, new) + src[end:])


# The disc sizes the lower section from its original class text. Reserve
# twelve lines of lore independently of that localized measurement.
sandbox_operand("sandboxLore", "0u + 17u", "0u + 14u")
for name, y in (("sandboxSkillLabel", 294), ("sandboxEffect", 311)):
    sandbox_operand(name, "c.r[5].w[0] + 2u", f"0u + {y}u")
for name, reg, natural in (("sandboxRegen", 20, "true"), ("sandboxHeal", 4, "false")):
    # Increase the gain only. The original potion pool drains at the same rate.
    sandbox_operand(name, f"c.f[0], c.f[{reg}]);",
                    f"c.f[0], rta_options.sandbox.healing(c.r[16].w[0],c.f[{reg}],{natural}));")

inject("sandboxEnd", "    rta_options.sandbox.restore();", "rta_options")
inject("sandboxCreate", "    rta_options.sandbox.create(c.r[19].w[0],c.r[3].w[0],c.r[21].w[0]);", "rta_options")

inject("editName","    if(auto key=room::nextName(ld8(0x@naming),frames_run())) st32(0x@nameKey,key);","rta_room")

for name, statement in {
    "draw":"rta_options.begin(c.r[6].w[0],0);",
    "label":"rta_options.label(c.r[17].w[0],c.r[29].w[0]+16);",
    "restore":"rta_options.restore();",
    "input":"rta_options.begin(c.r[4].w[0],c.r[5].w[0]);",
    "finish":"set32(c.r[16],rta_options.finish(c.r[16].w[0]));",
}.items():
    inject(name,"    "+statement,"rta_options")

if "lobbyPaint" in hooks:
    inject("lobbyPaint", """    if(rta_options.paintLobby(c)){
        c.pc=c.r[31].w[0];
        return;
    }""","rta_options")
    # The mode-9 reader has already checked and decoded the selected row.
    # Close via the browser cleanup instead of applying it to a live player.
    inject("lobbyImport", """    if(room::lobbyState.importing){
        rta_options.importHero();
        goto L_@importCancel;
    }""","rta_options")
    inject("lobbyCancel","    room::lobbyState.importing=false;","rta_room")

# Change the compiled constants, since writing the original instructions
# after static translation does not update the native projection routines.
for number, aspect_count, inverse_count in profile['projectionUnits']:
    unit = base / f'unit_{number:04X}.cpp'
    src = unit.read_text()
    if 'ps2/rta_aspect.hpp' in src:
        continue
    for hi,lo,count in [('3FAA',15728,aspect_count),(profile['inverse'][:4],int(profile['inverse'][4:],16),inverse_count)]:
        if not count:  # PAL also uses 0.8 outside the camera routines.
            continue
        original = f'0x{hi}0000u);\n    c.r[1].d[0] = c.r[1].d[0] | {lo}ull;'
        if src.count(original)!=count:
            raise SystemExit(f'Unexpected projection constants in {unit}')
        src=src.replace(original,f'ps2::rta_projection(0x{hi}{lo:04X}u));')
    if number==0x30:
        for old,new in [('423C','425F'),('C22D','C268'),('43F6','4422'),('C3F7','C423')]:
            value=f'0x{old}0000u'
            if src.count(value)!=1:
                raise SystemExit('Inventory layout mismatch')
            src=src.replace(value,f'ps2::rta_inventory({value},0x{new}0000u)')
    unit.write_text('#include "ps2/rta_aspect.hpp"\n'+src)

# Replace only successful lookups of the English status messages. Leave failures actionable.
inject('message', '''
    if (c.r[2].d[0] == 0) {
        const auto key = c.r[29].w[0];
        const auto addr = (ld32(c.r[17].w[0]) + c.r[18].w[0] + 2u) & ~1u;
        auto replace = [&](const char *name, const char16_t *value) {
            unsigned i=0;
            while(name[i] && ld8(key+i)==name[i]) ++i;
            if (name[i] || ld8(key+i)) return;
            for(i=0;value[i];++i) if (!ld16(addr+2*i)) return;
            for(i=0;value[i];++i) st16(addr+2*i,value[i]);
            st16(addr+2*i,0);
        };
        if (ld8(key)=='M' || ld8(key)=='m' || ld8(key)=='a') {
            replace("MemcardPS2",u"Game progress");
            replace("Memcard3SaveMsg",u"Saving progress...");
            replace("Memcard2SaveMsg",u"Saving progress...");
            replace("Memcard2OverwriteMsg",u"Updating save...");
            replace("MemcardSaveConfig2",u"Saving settings...");
            replace("memcardLoadGame",u"Loading game...");
            replace("access2",u"Checking saves...");
        }
    }''')

# Close only the successful new-save notification, using the menu's own fade-out.
inject('notice', '''
    {
        static std::uint64_t previous=0, start=0;
        const auto now=ps2::frames_run();
        const auto timer=c.r[19].w[0]+4604u;
        if (now<previous || now-previous>4 || ld32(timer)!=8u) start=now;
        previous=now;
        if (now-start>=60 && ld32(timer)==8u) st32(timer,0xfffffff0u);
    }''')
# Only the return from the difficulty draw has the matching link register.
# Other branches here include the overwrite prompt and the empty selection.
inject("init", "    rta_options.resetSaveDetails();", "rta_options")
inject("saveDetails", """    if(c.r[31].w[0]==0x@saveDetails && !room::saveAccess.watching())
        rta_options.drawSaveDetails(c);""", "rta_options")
unit = source("footer")
# Also update previously generated two-step menus on incremental builds.
# Skip the highlight only during Yes/No. E510 resumes the panel background.
inject('highlight', '''    if (ld32(0x@browser) == 3u && !rtaChoosingSlot)
        goto L_@background;''')
# The prompt reuses the new-save caption draw. In the slot list skip only
# that caption and resume the original row loop, preserving empty slots.
inject('caption', '''    if (ld32(0x@browser) == 3u && rtaChoosingSlot)
        goto L_@rows;''')
def string_at(offset, message):
    return f'''        constexpr char16_t prompt[] = u"{message}";
        const auto dest = c.r[29].w[0] + {offset}u;
        for (unsigned i=0; i<sizeof(prompt)/2; ++i) st16(dest+2*i,prompt[i]);
        set32(c.r[2],dest);'''

# MemcardNoLevels2 has just been formatted into the browser's UTF-16
# scratch buffer. Keep the original centered drawing call and Back action.
inject("emptyLoad", """    {
        constexpr char16_t message[] = u"No Champions: Return to Arms save data found";
        const auto dest = c.r[16].w[0];
        for (unsigned i=0; i<sizeof(message)/2; ++i) st16(dest+2*i,message[i]);
    }""")

def save_browser(text):
    # The outer window is centered. Move its center down half the extra
    # height so the slots, highlight, and all original hit targets stay put.
    extra = "rta_options.saveExtension(rtaChoosingSlot)"
    for anchor, old, new in [
        ("footerText", "set32(c.r[5], 0u + 320u);", f"set32(c.r[5], 320u + {extra});"),
        ("background", "set32(c.r[9], 0u + 196u);", f"set32(c.r[9], 196u + {extra});"),
        ("background", "st32((c.r[29].w[0]), 0u);", f"st32((c.r[29].w[0]), {extra}/2);"),
    ]:
        start = text.index(label(anchor)+"\n")
        end = text.index(label("confirm")+"\n",start) if anchor=="footerText" else text.index("c.budget -=", text.index("0u + 569u", start))
        block = text[start:end]
        if new not in block:
            if block.count(old)!=1:
                raise SystemExit("Unexpected save browser layout at "+anchor)
            text=text[:start]+block.replace(old,new)+text[end:]
    # The browser reads its pad index separately from the pause menu owner.
    # Apply this to incremental builds too, without moving any original labels.
    marker = "// RTA private browser"
    old_skip = render('if (ld32(0x@browser) == 3u && rtaChoosingSlot)')
    new_skip = old_skip[:-1]+' && !room::saveAccess.watching())'
    text=text.replace(old_skip,new_skip)
    if marker in text:
        return text.replace(render('room::saveAccess.open(ld8(0x@browserPad));'),
                            render('room::saveAccess.open(ld8(0x@browserPad),0x@browser);'))
    text = '#include "ps2/rta_room.hpp"\n' + text
    def insert(name, code):
        nonlocal text
        key = label(name)+"\n"
        if text.count(key)!=1:
            raise SystemExit("Missing browser label "+name)
        text = text.replace(key,key+render(code)+"\n")
    insert("init", """    // RTA private browser
    if (room::saveAccess.network)
        room::saveAccess.open(ld8(0x@browserPad),0x@browser);""")
    key = "            rtaChoosingSlot = true;"
    if text.count(key)!=1:
        raise SystemExit("Unexpected save consent hook")
    text=text.replace(key,render("""            if (room::phase()==room::playing)
                room::saveAccess.confirm(ld8(0x@browserPad));
""")+key)
    # Keep the original input and timing paths on spectators, but hide their
    # private slot rows and the buttons that only the owner can operate.
    watch = 'room::saveAccess.watching()'
    for name in ('rowStart','rows','highlight','layout','footer','footerText','caption'):
        pos = text.index(label(name)+"\n")
        guard=render('ld32(0x@browser) == 3u && !rtaChoosingSlot')
        i=text.index(guard,pos)
        if i-pos>120:
            raise SystemExit("Unexpected browser guard "+name)
        text=text[:i]+'('+guard+') || '+watch+text[i+len(guard):]
    for message,waiting in [('Save your progress?', 'Waiting for player...'),('%c Yes     %c No','')]:
        src = string_at(16,message)
        if text.count(src)!=1:
            raise SystemExit("Unexpected prompt "+message)
        text=text.replace(src, '        if ('+watch+') {\n'+string_at(16,waiting)+
                          '\n        } else {\n'+src+'\n        }')
    return text

text = unit.read_text()
# During fade-out the original branch loads a second animation value into
# register 2 in its delay slot. Jumping straight to wait leaves a stale value
# there and can keep the browser from advancing to the Cancel result.
active_prompt = 'static_cast<std::int32_t>(ld32(c.r[17].w[0])) > 0'
if '// RTA two-step save' in text:
    old = render('        if (static_cast<std::int32_t>(ld32(c.r[17].w[0])) <= 0) goto L_@wait;')
    if old in text:
        start = text.index(label('confirm'))
        end = text.index(old, start) + len(old)
        block = text[start:end]
        guard = render('ld32(0x@browser) == 3u && !rtaChoosingSlot')
        if block.count(guard) != 1 or text.count(old) != 1:
            raise SystemExit('Unexpected two-step save guard')
        block = block.replace(guard, guard+' && '+active_prompt).removesuffix('\n'+old)
        text=text[:start]+block+text[end:]
    updated=save_browser(text)
    if updated!=unit.read_text():
        unit.write_text(updated)
    sys.exit(0)
if '// RTA save prompt' in text:
    raise SystemExit('Regenerate the EE units before updating the old save prompt')

# Reset at browser initialization, not when returning from overwrite confirmation.
text = 'namespace { thread_local bool rtaChoosingSlot = false; }\n' + text
condition = render('ld32(0x@browser) == 3u && !rtaChoosingSlot')
def hook(name, code):
    global text
    key = label(name)+'\n'
    if text.count(key) != 1:
        raise SystemExit('Missing save menu label '+name)
    guard = condition + (' && '+active_prompt if name == 'confirm' else '')
    text = text.replace(key,key+'    if ('+guard+') {\n'+render(code)+'\n    }\n')

if text.count(label('init')+'\n') != 1:
    raise SystemExit('Missing browser initialization')
text = text.replace(label('init')+'\n',label('init')+'\n    rtaChoosingSlot = false; // RTA two-step save\n')
# Use the two-button footer without changing any game slot indices.
hook('footer','''        c.r[16].sd[0] = 0x00420000;
        c.r[4].sd[0] = 0x00540000;
        goto RTA_footer;''')
footer_return = f"static_cast<std::int32_t>(0x00{hooks['footerText']}u)"
line = next(line for line in text.splitlines() if footer_return in line)
text = text.replace(line,'RTA_footer:\n'+line)
hook('footerText',string_at(16,'%c Yes     %c No'))
hook('confirm','''        // Consume Yes here so the same input cannot also select or overwrite a slot.
        if ((c.r[21].w[0] & ld32(0x@yes)) != 0) {
            rtaChoosingSlot = true;
            goto L_@accepted;
        }
        c.r[2].sd[0] = 0x00420000;
        goto L_@cancel;''')
hook('layout','''        c.r[30].sd[0] = 0x00500000;
        set32(c.r[18],0x@slots);
        c.r[2].sd[0] = 0x00890000;
        goto L_@panel;''')
hook('rowStart','''        set32(c.r[19],0u);
        set32(c.r[21],5u);
        goto L_@caption;''')
hook('caption',string_at(16,'Save your progress?'))
hook('rows','''        goto L_@rowEnd;''')
start=text.index(label('caption'))
end=text.index(label('rows'),start)
block=text[start:end].replace('0u + 100u','0u + 210u').replace('c.r[5].w[0] + 128u','c.r[5].w[0] + 158u')
text=text[:start]+block+text[end:]
unit.write_text(save_browser(text))

if profile["game"] == "rta-eu-101":
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).with_name("rta_simulation.py")))["apply"](base)
