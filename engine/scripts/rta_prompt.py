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
    if name in ("discClone","discEnd","discBrowser","nativeCommand","hostEvents","goldPickup","lootRoll","enemyUpdate","enemyTarget","enemyDamage","enemyCredit","playerDamage","playerHealth","combatExperience","rebornGroundDetails","lootHud") and marker in src and marker+render(snippet)+"\n" not in src:
        start=src.index(marker)
        end=src.index("#endif\n",start)+7
        if "ps2::room::" not in src[start:end]:
            raise SystemExit("Unexpected native command hook")
        src=src[:start]+src[end:]
    if name=="clearStoryFlags" and marker in src and marker+render(snippet)+"\n" not in src:
        start=src.index(marker)
        end=src.index("\n    }\n",start)+7
        if 'trip->name.starts_with("quest_")' not in src[start:end]:
            raise SystemExit("Unexpected campaign flag hook")
        src=src[:start]+src[end:]
    if name=="importType" and marker in src:
        # Upgrade the previous one-line label hook in cached translations.
        start=src.index(marker)+len(marker)
        end=src.index("\n",start)
        if src[start:end]!=render(snippet):
            path.write_text(src[:start]+render(snippet)+src[end:])
        return
    if name=="importRoute" and marker in src:
        # Replace the entire cached route, including versions predating routeRoster.
        start=src.index(marker)
        tail="    if(partyImport.action==PartyImport::show)set32(c.r[23],2);\n"
        end=src.index(tail,start)+len(tail)
        updated=src[:start]+marker+render(snippet)+"\n"+src[end:]
        if updated!=src:
            path.write_text(updated)
        return
    if marker in src:
        if name not in ("message","importInit","importTick","importCancel","mapLoaded") or marker+render(snippet)+"\n" in src:
            return
        # Upgrade previously patched translations without regenerating the disc.
        start=src.index(marker)
        end=src.index("\n    }\n",start)+7
        expected="const auto addr =" if name=="message" else "partyImport."
        if name=="mapLoaded":
            expected="ps2::campaign::kelethin.enterMap("
            if '#include "ps2/rta_scene.hpp"' not in src:
                raise SystemExit("Missing automap scene hook")
        if expected not in src[start:end]:
            raise SystemExit("Unexpected hook "+name)
        # Keep sibling hooks at the same label (lobbyCancel) in their original order.
        path.write_text(src[:start]+marker+render(snippet)+"\n"+src[end:])
        return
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


# CON scripts also use deleteMonster on named collision barriers. RTA's
# target list contains the barriers, but its monster-only filter skips them.
# Admit only the Blocker class and keep the native virtual destruction path.
def patch_blocker_deletion():
    hook = "deleteMonsterTarget"
    path = source(hook)
    src = path.read_text()
    guard = label(hook) + """
    set32(c.r[2], ld32((c.r[3].w[0] + 12u)));
    c.r[2].d[0] = c.r[2].d[0] & 32ull;
"""
    updated = guard + render("""    // CON deleteMonster also accepts a named Blocker.
    if (!c.r[2].d[0] && ps2::campaign::kelethin.selected.load() && c.r[3].w[0]) {
        const auto vt = ld32(c.r[3].w[0] + 72u);
        if (vt && ld32(vt + 12u) == 0x@blockerDestructor)
            c.r[2].d[0] = 32;
    }
""")
    if updated in src:
        return
    if src.count(guard) != 1:
        raise SystemExit("Unexpected deleteMonster target check")
    path.write_text('#include "ps2/rta_campaign.hpp"\n' + src.replace(guard, updated))


patch_blocker_deletion()

# Imported heroes can select RTA's second hub. Both native selectors
# must agree on the single Kelethin slot while playing CON.
for hook,reg in (("campaignHubLoad",5),("campaignHubName",2)):
    inject(hook, f"""    if(ps2::campaign::kelethin.selected.load()){{
        const auto p=c.r[{reg}].w[0];
        if(ld32(p)==0x32627568u && ld32(p-8)==0x00627568u){{
            set32(c.r[{reg}],p-8);
            std::fprintf(stderr,"[campaign] {hook} hub2 -> hub\\n");
        }}
    }}""","rta_campaign")

# Disposable CON routes cross borrowed RTA act boundaries.
inject("clearStoryFlags", r'''    if(c.r[31].w[0]==0x@worldFlagReturn && ps2::campaign::kelethin.selected.load()){
        const auto* trip=ps2::campaign::kelethin.destination();
        if(!ps2::campaign::kelethin.rooms.empty() || (trip && trip->name.starts_with("quest_"))){
            std::fprintf(stderr,"[campaign] retaining quest flags at %08x\n",c.r[31].w[0]);
            c.pc=c.r[31].w[0];
            return;
        }
    }''',"rta_campaign")

inject("poseStart", "    if((ps2::visual::flags()&ps2::visual::animation) && ps2::motion_player::initial(c))goto L_@poseDone;", "rta_player")
inject("curveStep", "    if((ps2::visual::flags()&ps2::visual::animation) && ps2::motion_player::step(c))goto L_@curveCommit;", "rta_player")
inject("supportResult", "    ps2::scene::traceSupport(c.r[29].w[0],c.f[20],c.r[19].w[0]);", "rta_scene")
inject("heightResult", "    ps2::scene::traceHeight(c.r[29].w[0], c.f[0]);", "rta_scene")
inject("sceneMap", "    ps2::scene::mapGrid(c,0x@mapGrid," + ("true" if profile["video"]=="PAL" else "false") + ");", "rta_scene")
if "mapLoad" in hooks:
    inject("mapLoad", "    ps2::campaign::kelethin.leaveMap(g_ram+0x@mapGrid);", "rta_campaign")
    inject("mapLoaded", """    {
        // The level name follows the WORLD descriptor, as in the scene exporter.
        char name[9]{};
        for(unsigned i=0;i<8;++i){
            auto ch=ld8(0x@mapWorld+0x50+i);
            if(!ch)break;
            name[i]=char(ch>='A' && ch<='Z'?ch+32:ch);
        }
        ps2::campaign::kelethin.enterMap(g_ram+0x@mapGrid,name,ld32(0x@mapGrid-20),ld32(0x@mapGrid-16),
            ps2::room::phase()==ps2::room::playing);
    }""", "rta_scene")
inject("sceneIcon", "    ps2::scene::beginQuad(c.r[8].w[0],0x@sceneIconEnd);", "rta_scene")
inject("scenePanel", "    ps2::scene::beginQuad(c.r[24].w[0],0x@scenePanelEnd);", "rta_scene")
inject("sceneClip", "    ps2::scene::beginQuad(c.r[25].w[0],0x@sceneClipEnd,c.r[3].d[0]|c.r[4].d[0]|c.r[2].d[0]);", "rta_scene")
inject("sceneQuad", "    ps2::scene::finishQuad(c);", "rta_scene")
# Font layout has no label between resolving a corner and recycling the
# register. Match one instruction in a verified basic block, never a line
# number or an unchecked global substitution.
def layout_value(name, instruction, snippet, *, after=False):
    path = source(name)
    src = path.read_text()
    marker = "// RTA layout "+name+" "+instruction+"\n"
    hook = "    ps2::scene::"+render(snippet)+";\n"
    if marker in src:
        if not after or marker+hook in src:
            return
        # Upgrade a generated unit that still captures before the last corner.
        pos = src.index(marker)
        if not src.startswith("    ps2::scene::glyph(",pos+len(marker)):
            raise SystemExit("Unexpected layout hook "+name)
        src = src[:pos]+src[src.index("\n",pos+len(marker))+1:]
    start = src.index(label(name)+"\n")
    end = src.index("\nL_",start+1)
    if src.count(instruction,start,end)!=1:
        raise SystemExit("Unrecognized layout block "+name+" "+instruction)
    at = src.rindex("\n",start,src.index(instruction,start,end))+1
    prefix = '#include "ps2/rta_scene.hpp"\n'
    if prefix in src:
        prefix = ""
    if after:
        at = src.index("\n",at)+1
    path.write_text(prefix+src[:at]+marker+hook+src[at:])

# A new font run carries its own initial colour before any inline changes.
layout_value("sceneInitialInk","st32((c.r[9].w[0]), c.r[25].w[0]);","ink(c.r[25].w[0],0x@sceneTextEnd)")
layout_value("sceneInk","st32((c.r[9].w[0]), c.r[24].w[0]);","ink(c.r[24].w[0],0x@sceneTextEnd)")
dest,reg = (19,8) if profile["video"]=="PAL" else (12,7)
layout_value("sceneScissor",f"st64((c.r[{dest}].w[0]), c.r[{reg}].d[0]);",f"scissor(c.r[{reg}].d[0])")
for mode,dest,uv,xy,uv2,xy2 in (("A",8,4,5,6,7),("B",7,8,5,6,4),("C",4,2,5,6,8),("D",3,2,8,4,9)):
    name="sceneGlyph"+mode
    layout_value(name,f"st64((c.r[{dest}].w[0]), c.r[{uv}].d[0]);",f"firstUV(c.r[{uv}].w[0])")
    layout_value(name,f"st64((c.r[{dest}].w[0] + 24u), c.r[{xy2}].d[0]);",
                 f"glyph(c.r[{xy}].w[0],c.r[{uv2}].w[0],c.r[{xy2}].w[0],c.r[{dest}].w[0])",after=True)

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
layout_value("scenePartyMarker","set32(c.r[17], c.r[16].w[0] + 16u);","nativePartyMarker(c)")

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
if "lootHud" in hooks:
    inject("lootHud", """#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if(ps2::room::lootBeams() && !ps2::scene::directModels()){
        if(!ps2::room::destinationAddress)ps2::room::destinationAddress=0x@destination;
        ps2::scene::originalLoot(c,"""+("true" if pal else "false")+""");
    }
#endif""","rta_scene")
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
    if(room::phase()==room::playing)partyImport.open(ld8(0x@browserPad));
    if(partyImport.action==PartyImport::show){
        st32(0x@command,1);
    }else if(partyImport.action!=PartyImport::cancel){
        partyImport.loadRoster();
    }""","rta_party")
inject("importTick", """    if(partyImport.action==PartyImport::show || partyImport.deleteStep(c.r[18].w[0])){
        if(partyImport.action==PartyImport::show)partyImport.update(ld8(0x@browserPad));
        """+jump+"""
    }""","rta_party")
inject("importSelected", """    if(partyImport.action==PartyImport::browsing){
        partyImport.queue(true);
        goto L_@importRoute;
    }""","rta_party")
inject("importCancel", """    partyImport.cancelCreation();
    if(partyImport.action==PartyImport::browsing){
        partyImport.queue(false);
        goto L_@importRoute;
    }""","rta_party")
# Universal rows already contain the decoded image. Rejoin the disc browser's
# lobby handoff before the offline player copy bypasses it.
lobby_route="        if(room::lobbyState.importing)goto L_@lobbyImport;\n" if "lobbyPaint" in hooks else ""
inject("importRoute", """    if(partyImport.drawDelete(c))goto L_@importReturn;
    partyImport.routeRoster();
    if(partyImport.action==PartyImport::cancel){
        partyImport.finish();
        goto L_@importCancel;
    }
    if(partyImport.action==PartyImport::accept){
        partyImport.finish();
"""+lobby_route+"""        set32(c.r[5],(0x@image+0x8000u)&0xffff0000u);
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

# A restored checkpoint can enter the HUD before the title menu selects
# the regional layout. Establish it before accessing the inventory or prompt.
for hook in ("rebornStatPanel", "rebornGroundDetails"):
    if hook in hooks:
        prompt = "ps2::room::rebornGroundDetails(c);" if hook == "rebornGroundDetails" else ""
        inject(hook, f"""#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if(!ps2::room::destinationAddress)ps2::room::destinationAddress=0x@destination;
    {prompt}
#endif""", "rta_room")

for hook in ("rebornSets", "rebornArmorClasses", "rebornItemRoll", "rebornItemName", "rebornMerchant",
             "rebornDamageDelta", "rebornArmorDelta", "rebornModifierDelta", "rebornSockets",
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
        ("discInventoryPoll", "if(c.r[19].w[0]==3) ps2::room::beginDiscMenuPoll(true);"),
        ("discInventoryPollEnd", "ps2::room::endDiscMenuPoll();"),
        ("discPausePoll", "if(c.r[16].w[0]==3) ps2::room::beginDiscMenuPoll(false);"),
        ("discPausePollEnd", "ps2::room::endDiscMenuPoll();"),
        # The confirmed scheduler restores its pad history before this
        # optional speculative actor allocation. Require a pending local sample.
        ("discClone", "if (ps2::room::skipDiscPrediction()) goto L_00@discResume;"),
        # 13DD88 reports no remote rows for a host-only roster. Suppress
        # only the automatic 240-frame exit, never the player's Exit command.
        ("discLastGuest", "if (ps2::room::size()==1 && ps2::room::phase()==ps2::room::playing) set32(c.r[2],0);"),
        ("discComm", "if (ps2::room::inDiscLoop()) { c.pc=c.r[31].w[0]; return; }"),
    ):
        inject(name, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+body+"\n#endif", "rta_room")

    # Treat a recent controller loss as Start at the disc's own pause check.
    # No synthetic button reaches the pad buffer, dialogue or network stream.
    path = source("discPausePoll")
    src = path.read_text()
    start = src.index(label("discPausePoll"))
    end = src.index(label("discPausePollEnd"),start)
    check = "    c.r[2].d[0] = c.r[2].d[0] & 2048ull;\n"
    if "// Solo controller loss" not in src[start:end]:
        if src[start:end].count(check)!=1:
            raise SystemExit("Unexpected pause button check")
        pause = render("""    // Solo controller loss
#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))
    if(!c.r[16].w[0] && ps2::room::disconnectFrame.load() &&
       ps2::room::takeSoloDisconnect(ps2::frames_run(),
           ps2::room::phase()==ps2::room::idle && !ld8(0x@online) && ld32(0x@count)==1 &&
           !ld8(0x@pauseOptions-16) && ld32(0x@playerRecords+0x43d8)))
        c.r[2].d[0] = 2048ull;
#endif
""")
        path.write_text(src[:start]+src[start:end].replace(check,check+pause)+src[end:])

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
# All disc type branches converge here with the stack-local display string in s1.
# Leave the source flag untouched for the actual import.
inject("importType", "    rta_options.paintImportType(c);", "rta_options")
# The pause menu has no resident headpic archive. Stop after its frame.
inject("importPortrait", "    if(rta_options.pauseImportDraw){c.pc=0x100000;return;}", "rta_options")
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
        if(unsigned grip=sandbox_motion::weaponGrip(c.r[4].w[0],c.r[7].w[0],c.r[21].w[0])){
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

inject("creationCamera", "    rta_options.racePicker.cameraStops(c);", "rta_options")
inject("creationStage", "    rta_options.racePicker.stage();", "rta_options")
inject("raceInput", """    if(auto action=rta_options.racePicker.input(c)){
        if(action==1)goto L_@raceConfirm;
        goto L_@raceDrawStart;
    }""","rta_options")
# Resume at the disc function's register restore, across the translation unit boundary.
race_case=re.search(r"case (\d+u): goto "+label("raceExit")[:-1]+";",source("raceExit").read_text())
if not race_case:
    raise SystemExit("Missing race screen epilogue")
inject("racePaint", "    if(rta_options.racePicker.draw(c)){"+unit_for("raceExit")+
       "(c,"+race_case[1]+",depth);return;}", "rta_options")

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

# Both editions compute the final row width in s0, after localization and
# custom labels. Use the same scrolling origin as the native text draw.
def patch_menu_pointer():
    path = source("draw")
    src = path.read_text()
    if 'ps2/rta_pointer.hpp' in src:
        return
    start = src.index("// RTA hook draw\n")
    end = src.index("// RTA hook restore\n", start)
    block = src[start:end]
    width = "    set32(c.r[16], c.r[2].w[0] + 40u);"
    if block.count(width) != 1 or " + 332u)" not in block:
        raise SystemExit("Unexpected RTA menu layout")
    block = block.replace("    rta_options.begin(c.r[6].w[0],0);",
        "    rta_options.begin(c.r[6].w[0],0);\n    ps2::pointer::begin(c.r[6].w[0],rta_options.page);")
    block = block.replace(width, width + """
    ps2::pointer::drawing.selected=int(c.r[18].w[0]);
    ps2::pointer::drawing.row(c.r[21].w[0],int(ld32(c.r[29].w[0]+288)),
        int(ld32(c.r[29].w[0]+332)),int(c.r[16].w[0]),
        ld32(c.r[17].w[0]+4),ld32(c.r[17].w[0]+12));""")
    path.write_text('#include "ps2/rta_pointer.hpp"\n' + src[:start] + block +
                    '    ps2::pointer::publish(ps2::frames_run());\n' + src[end:])

patch_menu_pointer()


def patch_pointer_selection():
    path = source("input")
    src = path.read_text()
    src = src.replace("ps2::pointer::begin(c.r[6].w[0],rta_options.page);",
                      "ps2::pointer::begin(c.r[6].w[0],rta_options.pointerPage(c.r[6].w[0]));")
    if "// RTA mouse selection" in src:
        src = src.replace("takeHover(ps2::frames_run(),table,rta_options.page,",
                          "takeHover(ps2::frames_run(),table,rta_options.pointerPage(table),")
        if src != path.read_text():
            path.write_text(src)
        return
    start = src.index("// RTA hook input\n")
    end = src.index("// RTA hook finish\n", start)
    key = "    c.r[16].d[0] = c.r[2].d[0] & 127ull;"
    if src[start:end].count(key)!=1 or source("input")!=source("draw"):
        raise SystemExit("Unexpected native menu selection")
    # The terminator packs current and previous rows into adjacent bytes.
    # Set both endpoints and finish the tween before native input handling.
    code = """    // RTA mouse selection
    if(ps2::room::phase()!=ps2::room::playing){
        unsigned table=c.r[17].w[0];
        int row=ps2::pointer::takeHover(ps2::frames_run(),table,rta_options.pointerPage(table),
                                        ps2::pointer::Screen::list);
        if(row>=0 && unsigned(row)<c.r[8].w[0]){
            unsigned entry=table+16*unsigned(row);
            if(ld32(entry+4)!=5 && !(ld32(entry+12)&1)){
                set32(c.r[2],unsigned(row)*257);
                st32(table+c.r[22].w[0]+4,c.r[2].w[0]);
                c.f[0]=c.f[2];
            }
        }
    }
"""
    src = src[:start]+src[start:end].replace(key,code+key)+src[end:]
    path.write_text(src.replace("ps2::pointer::publish(ps2::frames_run());",
        "ps2::pointer::publish(ps2::frames_run(),ps2::room::phase()==ps2::room::playing);"))

patch_pointer_selection()


def patch_item_pointer():
    path = source("rebornCanBuy")
    src = path.read_text()
    if "// RTA inventory pointer" in src:
        return
    # Both editions integrate the stick into the panel's cursor just before
    # clipping and edge scrolling. Do not bypass modal or disabled input.
    end = "L_001CFAAC:" if profile["game"]=="rta-eu-101" else "L_001CED5C:"
    start = src.index(end)
    key = "    c.f[0] = ld32((c.r[19].w[0] + 20u));"
    at = src.rindex(key,0,start)
    if start-at>1100 or "+ 72u)" not in src[at:start]:
        raise SystemExit("Unexpected inventory cursor update")
    code = """    // RTA inventory pointer
    {
        unsigned panel=c.r[16].w[0];
        bool network=ps2::room::phase()==ps2::room::playing;
        auto point=ps2::pointer::inventory(ps2::frames_run(),panel,c.r[4].w[0]>>2,
            int(ld32(panel)),{int(std::bit_cast<float>(ld32(panel+68))),
                             int(std::bit_cast<float>(ld32(panel+72)))},
            network,network?ps2::room::seat()-1:0);
        if(point.x>=0){
            st32(panel+68,std::bit_cast<unsigned>(float(point.x)));
            st32(panel+72,std::bit_cast<unsigned>(float(point.y)));
        }
    }
"""
    path.write_text('#include "ps2/rta_pointer.hpp"\n#include "ps2/rta_room.hpp"\n'+src[:at]+code+src[at:])


patch_item_pointer()


def patch_inventory_category():
    path = base / 'unit_0031.cpp'
    src = path.read_text()
    if '// RTA inventory category memory' in src:
        return
    # Both campaigns share this inventory. Keep the same three-tab mode
    # guard used by the disc's six-tab navigation routine.
    limited = '12788' if profile['game']=='rta-eu-101' else '19188'
    mode = f'set32(c.r[5], ld32((c.r[2].w[0] - {limited}u)));'
    owner = '    st32((c.r[12].w[0]), c.r[17].w[0]);'
    choices = [f'    st32((c.r[16].w[0] + 80u), c.r[{reg}].w[0]);' for reg in (7, 2)]
    if any(src.count(key)!=1 for key in (mode,owner,*choices,'namespace gen {')):
        raise SystemExit("Unexpected inventory category selection")
    helper = """
// RTA inventory category memory
static unsigned& inventoryCategory(unsigned pad){
    // Online menus use a local physical pad, including for seats 5-8.
    // Keep their history separate from offline play and previous rooms.
    static unsigned offline[4]{}, online[4]{}, epoch=0;
    const auto& access=ps2::room::saveAccess;
    if(!access.network)return offline[pad];
    if(epoch!=access.nativeEpoch){
        epoch=access.nativeEpoch;
        for(auto& tab:online)tab=0;
    }
    return online[pad];
}
"""
    if '#include "ps2/rta_room.hpp"' not in src:
        src='#include "ps2/rta_room.hpp"\n'+src
    src=src.replace('namespace gen {','namespace gen {\n'+helper)
    # Restore on owner assignment, before the disc applies any forced page
    # (e.g. level-up). Only actual click or left/right choices change memory.
    src=src.replace(owner, owner+f"""
    if(c.r[17].w[0]<4 && !ld32(0x00420000u-{limited}u))
        st32(c.r[2].w[0]+80u,inventoryCategory(c.r[17].w[0]));""")
    for key in choices:
        src=src.replace(key,key+"""
    if(c.r[17].w[0]<4 && c.r[19].w[0]==6 && ld32(c.r[16].w[0]+80u)<6)
        inventoryCategory(c.r[17].w[0])=ld32(c.r[16].w[0]+80u);""")
    path.write_text(src)


patch_inventory_category()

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

sys.path.insert(0,str(Path(__file__).resolve().parent))
import rta_messages
inject("message", rta_messages.hook(disc, motion["models"]))

# The successful lookup computes v0 immediately before the common epilogue.
# The host's slot ID must stay intact for travel and saves. Override only
# the returned display pointer. Refresh older translations on incremental builds.
from con_slots import LOCATIONS, area_title
unit = source("message")
src = unit.read_text()
marker = "// CON area names"
end = f"L_{int(hooks['message'],16)+32:08X}:"
start = src.index(label("message"))
stop = src.index(end,start)
pos = next((src.index(m,start,stop) for m in (marker,"// Kelethin location alias")
            if m in src[start:stop]),stop)
if not src[start:pos].endswith("    c.budget -= 5;\n"):
    raise SystemExit("Unexpected location lookup")
rows = []
for location,slot in LOCATIONS.items():
    title = area_title(location)
    if not title or not re.fullmatch(r"[a-z0-9]+",slot) or not re.fullmatch(r"[A-Za-z0-9 ']{1,31}",title):
        raise SystemExit("Unsupported CON area name for "+location)
    rows.append(f'            {{"{slot}",u"{title}"}},')
code = '''    if(ps2::campaign::kelethin.selected.load()){
        static constexpr ps2::campaign::AreaName names[]={
'''+"\n".join(rows)+'''
        };
        if(auto addr=ps2::campaign::areaName(PS2_RAM,kRamSize,c.r[29].w[0],names))
            set32(c.r[2],addr);
    }
'''
updated=src[:pos]+marker+'\n'+code+src[stop:]
if '#include "ps2/rta_campaign.hpp"' not in updated:
    updated='#include "ps2/rta_campaign.hpp"\n'+updated
if '#include <string_view>' not in updated:
    updated='#include <algorithm>\n#include <iterator>\n#include <string_view>\n'+updated
if updated!=src:
    unit.write_text(updated)

# CON Badger constructor, US 1ef064 / EU 1f6fd8. Both donors use the
# same five float bit patterns. Scope this to the two Creature constructor
# calls into setParameters and the saved Badger return address, leaving
# other species, subsequent rescaling and ordinary RTA games untouched.
creature=base/"unit_0002.cpp"
body=creature.read_text()
marker="// CON Badger parameters"
if marker not in body:
    pal=profile["video"]=="PAL"
    delta=40 if pal else 0
    entry=f"L_{0x10a620+delta:08X}:"
    for pc in (0x10a1dc+delta,0x10a20c+delta):
        if f"0x{pc:08X}u);" not in body:
            raise SystemExit("Unexpected Creature constructor")
    begin=body.index(entry)+len(entry)
    code=f"""
    {marker}
    if((c.r[31].w[0]==0x{0x10a1dc+delta:x}u || c.r[31].w[0]==0x{0x10a20c+delta:x}u) &&
       ps2::campaign::kelethin.selected.load() &&
       ld32(c.r[29].w[0]+72)==0x{0x24527c if pal else 0x24408c:x}u){{
        // Saved s0 holds the Badger variant. The live level name is
        // layout + 0x85. Developer destinations can borrow the fay1 slot.
        constexpr unsigned level=0x{int(addresses["layout"],16)+0x85:x}u;
        bool snow=ld32(c.r[29].w[0]+48)==1;
        bool forest=ld32(level)==0x31796166u && !ld8(level+4) &&
                    !ps2::campaign::kelethin.destination();
        constexpr unsigned params[][5]={{
            {{0x41200000,0x40866666,0x40200000,0x3fe66666,0x40000000}},
            {{0x41a00000,0x40933333,0x40400000,0x40400000,0x40900000}},
            {{0x40c00000,0x404ccccc,0x40400000,0x3fe66666,0x40000000}}
        }};
        std::copy_n(params[snow?2:forest?1:0],5,&c.f[12]);
    }}
"""
    # setParameters has its own 96-byte frame by the time eRand returns.
    # Use CON's exponent and six rolls (US 1093ec..109430) with the same
    # guest RNG and powf. Rejoin before the Reborn difficulty modifiers.
    saved=f"""ps2::campaign::kelethin.selected.load() &&
       (ld32(c.r[29].w[0]+32)==0x{0x10a1dc+delta:x}u ||
        ld32(c.r[29].w[0]+32)==0x{0x10a20c+delta:x}u) &&
       ld32(c.r[29].w[0]+168)==0x{0x24527c if pal else 0x24408c:x}u"""
    result=f"L_{0x10a794+delta:08X}:"
    resume="L_0010A7FC" if pal else "L_0010A7E0"
    roll=body.index(result)+len(result)
    power=body.index("    c.budget -= 8;",body.index(f"L_{0x10a774+delta:08X}:"))
    if power>=roll or resume+":" not in body:
        raise SystemExit("Unexpected Creature health calculation")
    body=body[:roll]+f"""
    if({saved}){{
        unsigned factor=18u+c.r[16].w[0]%6u;
        // Exact float encodings of 18..23, with the EE multiply.
        c.f[20]=c.f[0];
        c.f[0]=fp::ee::mul(c.fcr31,c.f[20],0x41800000u+((factor-16u)<<19));
        goto {resume};
    }}
"""+body[roll:]
    body=body[:power]+f"    if({saved})c.f[13]=0x3f4cccccu;\n"+body[power:]
    creature.write_text('#include "ps2/rta_campaign.hpp"\n'+body[:begin]+code+body[begin:])

# Reuse the native 1160-byte pool allocation, then select the donor's
# constructor directly. Neither the Orc nor Orc2 constructor runs for it.
factory=unit.with_name("unit_0016.cpp")
body=factory.read_text()
marker="// CON SuperOrc factory"
if marker not in body:
    delta=12 if profile["video"]=="PAL" else 0
    compare=f"L_{0x15b200-delta:08X}:"
    resume=f"0x{0x15b234-delta:08X}u"
    begin=body.index(compare)+len(compare)
    invoke=body.index("if (depth < kMaxDepth)",body.index("("+resume+");",begin))
    body=body[:invoke]+"""if(ps2::campaign::isSuperOrc(PS2_RAM,kRamSize,c.r[16].w[0])){
        ps2::campaign::installOrc(PS2_RAM);
        call(c,ps2::campaign::orcBase,depth+1);
    }else """+body[invoke:]
    body=body[:begin]+"\n"+marker+"""
    if(ps2::campaign::isSuperOrc(PS2_RAM,kRamSize,c.r[16].w[0]))set32(c.r[2],0);
"""+body[begin:]
    body='#include "ps2/rta_campaign.hpp"\n'+body

# Also upgrade a cached translation with the earlier SuperOrc hook.
if "ps2::campaign::isCthulu(" not in body:
    condition="if(ps2::campaign::isSuperOrc(PS2_RAM,kRamSize,c.r[16].w[0]))"
    if body.count(condition)!=2:
        raise SystemExit("Unexpected CON actor factory")
    body=body.replace(condition+"set32",condition[:-1]+""" ||
       ps2::campaign::isCthulu(PS2_RAM,kRamSize,c.r[16].w[0]))set32""")
    body=body.replace(condition+"{","""if(ps2::campaign::isCthulu(PS2_RAM,kRamSize,c.r[16].w[0])){
        ps2::campaign::installCthulu(PS2_RAM);
        call(c,ps2::campaign::cthuluBase,depth+1);
    }else """+condition+"{")
    factory.write_text(body)

# Refresh older CON-only hooks on incremental builds. The common lookup
# epilogue also handles failed native RTA lookups on both discs.
src = unit.read_text()
marker = "// CON room captions"
end = f"L_{int(hooks['message'],16)+32:08X}:"
pos = src.index(end,src.index(label("message")))+len(end)
stop = src.index("    c.r[16].d[0] = ld64((c.r[29].w[0] + 512u));",pos)
if src[pos:stop].strip() and not src[pos:stop].strip().startswith(marker):
    raise SystemExit("Unexpected message lookup epilogue")
world = "0x4516c8" if profile["video"]=="PAL" else "0x44fdc8"
code = """
    if(auto caption=ps2::campaign::kelethin.missingLabel(ps2::PS2_RAM,ps2::kRamSize,
            ld32(WORLD_ADDR),c.r[29].w[0],c.r[2].w[0],IS_PAL))
        set32(c.r[2],caption);
""".replace("WORLD_ADDR",world).replace("IS_PAL",str(profile["video"]=="PAL").lower())
updated=src[:pos]+"\n"+marker+code+src[stop:]
if updated!=src:unit.write_text(updated)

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

# The localized MemcardNoLevels2 lookup now handles the empty browser.
# Retire the previous English-only override on incremental builds too.
empty_unit = source("emptyLoad")
src = empty_unit.read_text()
marker = "// RTA hook emptyLoad\n"
if marker in src:
    start = src.index(marker)
    stop = src.index("\n    }\n", start)+7
    if "No Champions: Return to Arms save data found" not in src[start:stop]:
        raise SystemExit("Unexpected empty save browser hook")
    empty_unit.write_text(src[:start]+src[stop:])

def card_pointer(text):
    # The active slot is absolute. The first visible row lives next to
    # the browser selection, and the file count precedes the owning pad.
    # The footer also runs for an empty browser with no highlighted row.
    key = "set32(c.r[5], 320u + rta_options.saveExtension(rtaChoosingSlot));\n"
    if text.count(key)!=1:
        raise SystemExit("Missing save browser footer")
    code = """    // RTA card pointer
    if(!room::saveAccess.watching()){
        unsigned mode=ld32(rta_layout::browser);
        unsigned first=ld32(rta_layout::loadSlot+36);
        bool network=room::phase()==room::playing;
        ps2::pointer::browser(ps2::frames_run(),rta_layout::browser,mode,rtaChoosingSlot,
            first,ld32(rta_layout::browserPad-4),ld32(rta_layout::slots),network);
        if(!network){
            int slot=ps2::pointer::takeHover(ps2::frames_run(),rta_layout::browser,mode,
                                              ps2::pointer::Screen::slots);
            if(slot>=0 && unsigned(slot)-first<5){
                // Align destination and current visible rows. The browser
                // computes the absolute slot and handles confirmation itself.
                st32(rta_layout::loadSlot+28,unsigned(slot)-first);
                st32(rta_layout::loadSlot+32,unsigned(slot)-first);
                st32(rta_layout::loadSlot+44,0);
            }
        }
    }
"""
    if code in text:
        text = text.replace(code, "")
    else:
        text = '#include "ps2/rta_pointer.hpp"\n'+text
    return text.replace(key,key+code)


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
# Route spell operands through the extended registry only when the computed
# address is in the verified table. Leave original code and other data intact.
def patch_effects(pal):
    # Apply modifiers before the disc consumes the confirmed damage packet.
    for unit,addr,call in (('0005',0x116760 if pal else 0x116750,'skills::outgoingHit(c.r[16].w[0],c.f[20],c.r[17].w[0]);'),
                           ('002C',0x1b3a08 if pal else 0x1b2cc0,'skills::incomingHit(c.r[4].w[0],c.r[31].w[0]);')):
        path=base/f'unit_{unit}.cpp'
        text=path.read_text()
        key=f'L_{addr:08X}:\n'
        if unit=='0005' and 'skills::outgoingHit(c.r[16].w[0],c.f[20]);' in text:
            text=text.replace('skills::outgoingHit(c.r[16].w[0],c.f[20]);',call)
            path.write_text(text)
        if call not in text:
            if text.count(key)!=1:raise ValueError(key)
            path.write_text('#include "ps2/rta_skill_effects.hpp"\n'+text.replace(key,key+'    '+call+'\n'))

    # Each site is a verified basic block or call return in both editions.
    delta=0x1148 if pal else 0
    def wave(addr):
        return addr+delta
    def label(addr):
        return f'L_{addr:08X}'
    sites={
        0x1d5cd8 if pal else 0x1d4fbc: 'set32(c.r[2],skills::details(c.r[16].w[0],c.r[2].w[0],c.r[21].w[0],c.r[19].w[0]));',
        0x110d48 if pal else 0x110d30:'if(skills::control(c.r[4].w[0])){c.pc=c.r[31].w[0];return;}',
        wave(0x316f4c):'''skills::beginWave(c.r[18].w[0]);
    if(auto s=skills::wave(c.r[18].w[0]); s && (s->shape==2 || s->shape==3))
        set32(c.r[2],skills::waveRange(c.r[18].w[0],*s));''',
        wave(0x317640):f'''if(!skills::accepts(c.r[17].w[0],c.r[19].w[0])){{
        c.r[16].d[0]=c.r[21].d[0];goto {label(wave(0x317838))};
    }}''',
        wave(0x3177b0):'skills::hit(c.r[17].w[0],c.r[19].w[0],c.r[18].w[0],c.r[29].w[0]);',
        wave(0x316e38):'if(auto s=skills::wave(c.r[18].w[0]);s && s->sound==1)set32(c.r[2],0);',
    }
    calls={wave(0x316e38):'set32(c.r[5],skills::audio(c.r[18].w[0],c.r[5].w[0],false));'}
    for addr in (0x317294,0x3173e4,0x317534):
        calls[wave(addr)]=f'if(skills::skipEmitter(c.r[17].w[0]))goto {label(wave(addr))};\n    set32(c.r[4],skills::particle(c.r[17].w[0],c.r[4].w[0]));'
    queue=0x16d0c8 if pal else 0x16cfe0
    blocks={wave(0x3170b4):('    fpu_compare(', 'skills::advance(c.r[17].w[0],c.f[22],c.f[0]);'),
            queue:('    c.budget -=', '''if(auto s=skills::lookup(c.r[16].w[0]);s && s->animation && skills::actorAddress(c.r[30].w[0])){
        unsigned actor=c.r[30].w[0],seat=ld32(actor+968);
        if(seat<4 && c.r[4].w[0]==actor+276){
            unsigned stance=ld8(skills::party+seat*0x4c30+0x4a86);
            unsigned row=ld32(actor+36)+104*stance;
            if(stance<8 && row>=0x80000 && row<0x1fff000){
                unsigned motion=ld32(row+(s->animation==1?108:s->animation==2?100:s->animation==4?132:s->animation==5?164:116));
                if(motion)set32(c.r[5],motion);
            }
        }
    }''')}
    for unitno in sorted({(a-0x100000)//0x4000 for a in (*sites,*calls,*blocks,wave(0x3177fc))}):
        path=base/f'unit_{unitno:04X}.cpp'
        text=path.read_text()
        if '// Modular skill effects' in text:
            # Upgrade an already generated game as well as clean builds.
            if 'skills::particle(' in text and 'skills::skipEmitter(' not in text:
                for addr in (0x317294,0x3173e4,0x317534):
                    if (wave(addr)-0x100000)//0x4000!=unitno:continue
                    end=text.index(label(wave(addr))+':')
                    at=text.rindex('    set32(c.r[4],skills::particle(',0,end)
                    text=text[:at]+f'    if(skills::skipEmitter(c.r[17].w[0]))goto {label(wave(addr))};\n'+text[at:]
                path.write_text(text)
            continue
        for addr,code in sites.items():
            if (addr-0x100000)//0x4000!=unitno:continue
            key=label(addr)+':\n'
            if text.count(key)!=1:raise ValueError(key)
            text=text.replace(key,key+'    '+code+'\n')
        for addr,(key,code) in blocks.items():
            if (addr-0x100000)//0x4000!=unitno:continue
            at=text.index(key,text.index(label(addr)+':'))
            text=text[:at]+'    '+code+'\n'+text[at:]
        for addr,code in calls.items():
            if (addr-0x100000)//0x4000!=unitno:continue
            at=text.index(f'    {{ c.r[31].sd[0] = static_cast<std::int32_t>(0x{addr:08X}u);')
            text=text[:at]+'    '+code+'\n'+text[at:]
        if (wave(0x3177fc)-0x100000)//0x4000==unitno:
            at=text.index(f'0x{wave(0x3177fc):08X}u);')
            at=text.index('if (depth',at)
            text=text[:at]+'set32(c.r[5],skills::audio(c.r[17].w[0],c.r[5].w[0],true)); '+text[at:]
        path.write_text('// Modular skill effects\n#include "ps2/rta_skill_effects.hpp"\n'+text)


def patch_trees(pal):
    if '// RTA class pages' in (base/'unit_002C.cpp').read_text():return
    # Both the cursor and the drawing code choose a class page.
    for unit in ('002C','0035'):
        path=base/f'unit_{unit}.cpp'
        text=path.read_text()
        for offset in (18584,19304,20024,20744,21464,22304,23064):
            reg=19 if unit=='002C' and offset==23064 else 2
            expr=f'c.r[{reg}].w[0] + {offset+(6400 if pal else 0)}u'
            if text.count(expr)!=1:raise ValueError('Unexpected class dispatch '+expr)
            if 'skills::branch('+expr+')' not in text:
                text=text.replace(expr,'skills::branch('+expr+')')
        if text!=path.read_text():path.write_text(text)

    # The tooltip stops at END, whereas learning searches all 48 slots.
    # Start its lookup at the fixed extension slot for imported attributes.
    path=base/'unit_0035.cpp'
    text=path.read_text()
    label='L_001D5B3C:' if pal else 'L_001D4E20:'
    if '// Imported passive tooltip' not in text:
        if text.count(label)!=1:raise ValueError(label)
        text=text.replace(label,label+"""
    // Imported passive tooltip
    if(!c.r[18].w[0] && skills::registry().edited){
        unsigned sp=c.r[29].w[0];
        unsigned mask=ld32(ld32(sp+4940)+40*ld32(sp+4916)+8);
        for(unsigned i=40;i<45;i++)if(mask && ld32(c.r[16].w[0]+56*i+40)==mask){
            set32(c.r[18],i);set32(c.r[17],56*i);break;
        }
    }""")
        path.write_text(text)

    # The original input handler clamps scrolling to a constant per class.
    path=base/'unit_0033.cpp'
    text=path.read_text()
    if '// Expanded tree scrolling' not in text:
        end='L_001CEA64' if pal else 'L_001CDD2C'
        site=text.index('    set32(c.r[3], ld32((c.r[5].w[0] + 80u)));',
                        text.index('set32(c.r[7], 0u + 2239u);  if (t) { goto '+end))
        site=text.index('\n',site)+1
        code="""    if(c.r[3].w[0]<7){
        const auto &branch=skills::registry().branches[c.r[3].w[0]];
        if(branch.size){
            unsigned bottom=0;
            for(unsigned i=0;i<branch.size;i++)
                if(branch.nodes[i].y>bottom)bottom=branch.nodes[i].y;
            set32(c.r[7],bottom>170?bottom-170:0);
            goto SCROLL;
        }
    }
"""
        path.write_text('// Expanded tree scrolling\n#include "ps2/rta_skills.hpp"\n'+text[:site]+code.replace('SCROLL',end)+text[site:])

    # The disc draws pipes using class-specific, fixed coordinates. Edited pages
    # draw clipped segments through the same solid rectangle path as the HUD.
    path=base/'unit_0035.cpp'
    text=path.read_text()
    # Evaluate extended prerequisites before the disc's fixed mastery cases.
    probe='    c.r[5].d[0] = ld64((c.r[16].w[0] + 24u));'
    done='L_001D6488' if pal else 'L_001D576C'
    if 'skills::requirements(' not in text:
        if text.count(probe)!=1 or done+':' not in text:raise ValueError('Skill requirement hook changed')
        text=text.replace(probe, """    if(auto allowed=skills::requirements(c.r[19].w[0],c.r[16].w[0])){
        set32(c.r[18],*allowed?1u:0u);
        goto """+done+""";
    }
"""+probe)
    text=text.replace('if(n.parent==1 ? (id!=60 && id!=61) : n.parent!=p.source+2)continue;',
                      'if(!n.connects(p.source,id))continue;')
    if text!=path.read_text():path.write_text(text)
    if '// Edited skill links' not in text and '// Regional skill pipes' not in text:
        entry='L_001D670C:' if pal else 'L_001D59F0:'
        start=text.index(entry)
        site=text.index('    c.budget -= 20;',text.index('set32(c.r[22], c.r[30].w[0] - c.r[18].w[0]);',start))
        skip='c.pc=0x001D8298u; [[clang::musttail]] return unit_0036(c,25u,depth);' if pal else 'goto L_001D757C;'
        text=text[:site]+'''    if(c.r[3].w[0]<7 && skills::registry().branches[c.r[3].w[0]].size){
        c.r[30].d[0]=c.r[2].d[0]^1ull;
        '''+skip+'''
    }
'''+text[site:]
        text=text.replace(entry,entry+'\n    // Edited skill links')
        path.write_text(text)
    path=base/'unit_001E.cpp'
    text=path.read_text()
    if '0x534b4943u' not in text:
        a=text.index('L_0017AE90:' if pal else 'L_0017AB50:')
        b=text.index('L_0017B288:' if pal else 'L_0017AF48:',a)
        block=text[a:b]
        # Size only the destination rectangle. The second field UV offset
        # still depends on half the original interleaved texture height.
        match='ld32(c.r[29].w[0]+256)=='+('0x001D8328u' if pal else '0x001D760Cu')+' && ld32(c.r[29].w[0]+420)==0x534b4943u'
        width='ld16((c.r[18].w[0]))'
        block=block.replace(width,'(('+match+') ? '+('42' if pal else '52')+'u : '+width+')')
        height='set32(c.r[2], c.r[16].w[0] + c.r[2].w[0]);'
        if block.count(height)!=3:raise ValueError('Skill sprite layout')
        block=block.replace(height,'if('+match+')set32(c.r[2],'+str(16*(60 if pal else 52))+'u);\n    '+height)
        path.write_text(text[:a]+block+text[b:])


def patch_pipes(pal):
    path=base/'unit_0035.cpp'
    text=path.read_text()
    if '// Regional skill pipes' in text:return
    start=text.index('    // Edited skill links')
    end=text.index('    set32(c.r[29], c.r[29].w[0] - 256u);',start)
    code='''    // Regional skill pipes
    if(!c.r[11].w[0] && skills::registry().edited){
        skills::drawPipes(c.r[10].w[0],c.r[4].w[0],int(c.r[7].w[0])+25,183-int(c.r[8].w[0]),
            [&](int x,int y,int X,int Y,unsigned color){
                Cpu pen=c;
                set32(pen.r[4],unsigned(x));set32(pen.r[5],unsigned(y));
                set32(pen.r[6],unsigned(X));set32(pen.r[7],unsigned(Y));
                set32(pen.r[8],5);set32(pen.r[9],color);
                set32(pen.r[31],RETURN_PC);
                pen.pc=FILL_PC;
                call(pen,pen.pc,depth+1u);
            });
    }
'''.replace('FILL_PC','0x0017C118u' if pal else '0x0017BD30u').replace('RETURN_PC','0x001D670Cu' if pal else '0x001D59F0u')
    text=text[:start]+code+text[end:]
    for limit in (7,16):
        text=text.replace(f'if(c.r[3].w[0]<{limit} && skills::registry().branches[c.r[3].w[0]].size){{',
                          'if(!skills::stockPipes(c.r[3].w[0])){')
    key='if(!skills::stockPipes(c.r[3].w[0])){'
    end=text.index('    c.budget -= 20;',text.index(key))
    text=text[:end]+'    set32(c.r[3],skills::registry().base(c.r[3].w[0]));\n'+text[end:]
    if 'ps2/rta_tree_art.hpp' not in text:text='#include "ps2/rta_tree_art.hpp"\n'+text
    path.write_text(text)


def patch_new_gear(pal):
    # A successful append falls through to the same epilogue as rejected
    # purchases and stack merges. Only mark the fallthrough, before its label.
    header = '#include "ps2/rta_new_gear.hpp"\n'
    guard = '#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n'
    for unit in ('0030', '0033'):
        path = base / f'unit_{unit}.cpp'
        text = path.read_text()
        tint = 'set32(c.r[8], ps2::newGear::pulse(c.r[8].w[0]));'
        def models(body):
            if unit != '0033':
                return body
            # Include the hover stencil so its shadow follows the rotated silhouette.
            end = ('001CDC14','001CDCA0') if pal else ('001CCEDC','001CCF68')
            finish = guard + """    if (ps2::comfort::models3D)
        ps2::newGear::finishIcon(ld32(c.r[29].w[0]+104), ld32(c.r[29].w[0]+96), c.r[20].w[0]!=0);
#endif
"""
            if 'ps2::newGear::beginIcon();' in body:
                body = body.replace(finish, '')
            else:
                body = insert_start(body)
            for pc in end:
                label = 'L_' + pc + ':\n'
                if body.count(label) != 1:
                    raise ValueError('Unexpected inventory return ' + pc)
                body = body.replace(label, label + finish)
            return body

        def insert_start(body):
            marker = '    if (ps2::newGear::highlighted('
            if body.count(marker) != 2:
                raise ValueError('Unexpected inventory model hooks')
            body = body.replace(marker, '    if (ps2::comfort::models3D) ps2::newGear::beginIcon();\n' + marker)
            return body
        if header in text:
            if unit == '0033' and tint not in text:
                old = 'c.r[20].w[0]!=0))\n        set32(c.r[8], 0x8040B0FFu);'
                if text.count(old) != 2:
                    raise ValueError('Unexpected cached inventory highlight')
                text = text.replace(old, 'c.r[20].w[0]!=0))\n        ' + tint)
            updated = models(text)
            if updated != path.read_text():
                path.write_text(updated)
            continue
        if unit == '0030':
            add = 'L_001C298C:' if pal else 'L_001C1C7C:'
            erase = 'L_001C2D64:' if pal else 'L_001C2054:'
            if text.count(add) != 1 or text.count(erase) != 1:
                raise ValueError('Unexpected inventory mutation sites')
            text = text.replace(add, guard +
                '    ps2::newGear::acquired(c.r[18].w[0], c.r[2].w[0], c.r[19].w[0]);\n#endif\n' + add)
            text = text.replace(erase, erase + '\n' + guard +
                '    ps2::newGear::removed(c.r[10].w[0], ld32(c.r[29].w[0]));\n#endif')
        else:
            # Both icon paths carry the native inspection flag in s4. Tint
            # only the item sprite, preserving equip and restriction backplates.
            for pc in (('001CDC00', '001CDC8C') if pal else ('001CCEC8', '001CCF54')):
                call = '    { c.r[31].sd[0] = static_cast<std::int32_t>(0x' + pc + 'u);'
                if text.count(call) != 1:
                    raise ValueError('Unexpected inventory icon draw ' + pc)
                text = text.replace(call, guard + """    if (ps2::newGear::highlighted(ld32(c.r[29].w[0]+104), ld32(c.r[29].w[0]+96), c.r[20].w[0]!=0))
        """ + tint + """
#endif
""" + call)
        path.write_text(header + models(text))


def patch_inventory_layers(pal):
    # The stock sheet contains all of the old nodes and paths. Omit only
    # this final background sprite when the layout has been rearranged.
    path=base/'unit_0035.cpp'
    text=path.read_text()
    key='L_001D66A0:' if pal else 'L_001D5984:'
    end='L_001D66DC' if pal else 'L_001D59C0'
    if '// Baked tree sheet' not in text:
        text=text.replace(key,key+f"""
    // Baked tree sheet
    if(auto job=skills::pageJob(ld32(c.r[29].w[0]+4940));job!=7 && !skills::stockPipes(job))goto {end};""")
    text=text.replace('183-int(c.r[8]', '185-int(c.r[8]').replace('set32(pen.r[8],5);','set32(pen.r[8],3);')
    path.write_text(text)
    path=base/'unit_0037.cpp'
    text=path.read_text()
    key='L_001DEB68:' if pal else 'L_001DDDC8:'
    if '// Spell wheel name' not in text:
        text=text.replace(key,key+"""
    // Spell wheel name. Original skill strings come from the disc.
    if(auto id=ld16(c.r[17].w[0]);skills::registry().find(id) && skills::install())
        set32(c.r[2],skills::title(ld32(skills::bank+4*id),c.r[2].w[0]));""")
        path.write_text(text)

    if '// Pack wheel icon' not in text:
        text='#include "ps2/rta_tree_art.hpp"\n'+text
        for key,source in (('L_001DE6C0:' if pal else 'L_001DD920:', 'ld16(c.r[16].w[0])'),
                           ('L_001DECCC:' if pal else 'L_001DDF24:', 'ld32(c.r[29].w[0]+488)')):
            if text.count(key)!=1:raise ValueError('Unexpected wheel icon call')
            text=text.replace(key,key+f"""
    // Pack wheel icon
    if(auto id={source};auto skill=skills::registry().find(id))
        if(auto image=ps2::art::get(skill->id,"icon",0))
            if(auto tex=skills::treeTexture(id,true,image,c.r[2].w[0]))set32(c.r[2],tex);""")
        path.write_text(text)


def patch_classes(pal):
    # Both regional equip paths read the compatibility class separately
    # for cloth, other armor and weapons. Do not mutate the player record.
    gear=base/'unit_0031.cpp'
    text=gear.read_text()
    if '// Class equipment permissions' not in text:
        end=text.index('// RTA hook rebornArmorClasses')
        start=text.rindex('    set32(c.r[7], ld32((c.r[19].w[0])));',0,end)
        block=text[start:end]
        for reg in (3,2,20):
            key=f'ld32((c.r[{reg}].w[0] + 80u))'
            if block.count(key)!=1:raise ValueError('Unexpected equipment class lookup')
            block=block.replace(key,f'skills::equipmentClass(c.r[{reg}].w[0])')
        gear.write_text('// Class equipment permissions\n#include "ps2/rta_skill_adapter.hpp"\n'+text[:start]+block+text[end:])
    title=base/('unit_004A.cpp' if pal else 'unit_0049.cpp')
    ui=title.read_text()
    if '// Class medallion' in ui:
        start=ui.index('    // Class medallion')
        end=ui.index('\n    }',start)+6
        ui=ui[:start].rstrip()+ui[end:]
    if 'drawClassGrid(c)' not in ui:
        # Both editions begin the creation font batch 96 bytes after the
        # title hook. Resume at the original wrapped description.
        key=f"L_{int(hooks['sandboxTitle'],16)+96:08X}:\n"
        resume=label("sandboxTraits")[:-1]
        target=source("sandboxTraits").read_text()
        case=re.search(r"case (\d+u): goto "+resume+";",target)
        if ui.count(key)!=1 or not case:
            raise ValueError("Unexpected class picker layout")
        jump=f"goto {resume};" if pal else f"unit_004A(c,{case[1]},depth);return;"
        code="""    if(ps2::drawClassGrid(c)){
        set32(c.r[18],6);
        """+jump+"""
    }
"""
        title.write_text('#include "ps2/rta_class_grid.hpp"\n'+ui.replace(key,key+code))
    for unit in ('002C','0033','0035'):
        path=base/f'unit_{unit}.cpp'
        text=path.read_text()
        if '// RTA class pages' in text:continue
        if unit=='0033':
            text=text.replace('branches[c.r[3].w[0]]','branches[skills::registry().identity(c.r[3].w[0],ld32(c.r[5].w[0]+skills::classOffset))]')
        else:
            hero='skills::party+c.r[17].w[0]*0x4c30' if unit=='002C' else 'ld32(c.r[29].w[0]+4920u)'
            for offset in (18584,19304,20024,20744,21464,22304,23064):
                reg=19 if unit=='002C' and offset==23064 else 2
                expr=f'skills::branch(c.r[{reg}].w[0] + {offset+(6400 if pal else 0)}u)'
                if text.count(expr)!=1:raise ValueError('Unexpected class page hook')
                text=text.replace(expr,expr[:-1]+','+hero+')')
            if unit=='002C':
                site=text.index('    c.r[16].d[0] = ld64((c.r[29].w[0] + 16u));',text.index('L_001B3178:' if pal else 'L_001B2430:'))
                text=text[:site]+'    rta_options.sandbox.finishClass(c.r[19].w[0]);\n'+text[site:]
            else:
                entry=text.index('// Edited skill links')
                site=text.index('    set32(c.r[3], ld32((c.r[3].w[0])));',entry)
                text=text[:site]+text[site:].replace('    set32(c.r[3], ld32((c.r[3].w[0])));','    set32(c.r[3],skills::classOf(c.r[3].w[0]-80));',1).replace('if(c.r[3].w[0]<7 && skills::registry().branches','if(c.r[3].w[0]<16 && skills::registry().branches',1)
        path.write_text('// RTA class pages\n'+text)
    patch_pipes(pal)


def patch_specializations(pal):
    # Both purchase branches use the same hero and ID registers. Read the
    # shifted kind at entry, then route each debit by skill ownership.
    path=base/'unit_0030.cpp'
    text=path.read_text()
    if 'skills::purchasePoints(' not in text:
        start=text.index('!skills::learn(')
        load='ld32((c.r[18].w[0] + 232u))'
        store='st32((c.r[18].w[0] + 232u), c.r[2].w[0])'
        end=text.index(store,text.index(store,start)+len(store))+len(store)
        body=text[start:end]
        if body.count(load)!=3 or len(body)>12000:raise ValueError('Unexpected skill purchase routine')
        body=body.replace(load,'skills::purchasePoints(c.r[18].w[0],c.r[5].w[0]>>24,c.r[16].w[0])',1)
        for kind in (0,1):
            body=body.replace(store,f'skills::purchasePoints(c.r[18].w[0],{kind},c.r[16].w[0],true)',1)
        path.write_text(text[:start]+body+text[end:])
    # The inventory updates a panel's pad before drawing the skill sheet.
    # Intercept just the tab and its modal, leaving cursor movement, scroll,
    # node inspection and purchasing with the original input path.
    path=base/'unit_0033.cpp'
    text=path.read_text()
    header='#include "ps2/rta_specialization_menu.hpp"\n'
    if 'skills::tabs::input(' not in text:
        key='L_001CE7A4:\n' if pal else 'L_001CDA6C:\n'
        lookup='skills::registry().identity(c.r[3].w[0],ld32(c.r[5].w[0]+skills::classOffset))'
        if text.count(key)!=1 or text.count(lookup)!=1:
            raise ValueError('Unexpected skill panel input')
        text=text.replace(lookup,'skills::activeTree(c.r[5].w[0])')
        text=text.replace(key,key+'''    skills::tabs::input(ld32(c.r[29].w[0]+996),ld32(c.r[29].w[0]+1000),
                        c.r[22].w[0],c.r[30].w[0]);
''')
        path.write_text(header+text)
    # The skill help uses the second inventory text buffer, before the
    # disc's single-line and split-screen paths diverge.
    footer=base/('unit_0033.cpp' if pal else 'unit_0032.cpp')
    body=footer.read_text()
    if 'skills::tabs::footer(' not in body:
        key='L_001CC6D8:\n' if pal else 'L_001CB9B0:\n'
        if body.count(key)!=1:raise ValueError('Unexpected inventory footer')
        footer.write_text(header+body.replace(key,key+'    skills::tabs::footer(c.r[21].w[0],c.r[29].w[0]+16);\n'))
    path=base/'unit_0035.cpp'
    text=path.read_text()
    if 'skills::tabs::draw(' not in text:
        key='L_001D5444:\n' if pal else 'L_001D4728:\n'
        done='L_001D66DC' if pal else 'L_001D59C0'
        lookup='skills::classOf(c.r[3].w[0]-80)'
        if text.count(key)!=1 or text.count(lookup)!=1 or done+':' not in text:
            raise ValueError('Unexpected skill panel draw')
        text=text.replace(lookup,'skills::activeTree(c.r[3].w[0]-80)')
        text=text.replace(key,key+f'''    if(skills::tabs::draw(c,ld32(c.r[29].w[0]+4920),c.r[22].w[0]))goto {done};
''')
        path.write_text(header+text)
        text=header+text
    if 'skills::panelPoints(' not in text:
        for register in (4,5,7):
            hero=f'c.r[{register}].w[0]'
            key=f'ld32(({hero} + 232u))'
            if text.count(key)!=1:raise ValueError('Unexpected skill panel balance')
            balance='skills::tabs::badge' if register==4 else 'skills::panelPoints'
            text=text.replace(key,f'{balance}({hero})')
        path.write_text(text)
    if 'skills::tabs::captionY(' not in text:
        site='001D5634' if pal else '001D4918'
        key=f'0x{site}u); set32(c.r[5], 0u + 106u);'
        if text.count(key)!=1:raise ValueError('Unexpected skill points caption')
        path.write_text(text.replace(key,key.replace('0u + 106u','skills::tabs::captionY(ld32(c.r[29].w[0]+4920),c.r[16].w[0])')))


def patch_companions(pal):
    # Normal action dispatch uses the same ABI on both discs. Resume at the
    # original call return so guest preemption still registers each effect once.
    def add(unit,site,body):
        path=base/f'unit_{unit:04X}.cpp'
        text=path.read_text()
        anchor='L_00'+site+':'
        if body in text:return
        if text.count(anchor)!=1:raise ValueError('Companion site changed: '+anchor)
        if 'ps2/rta_skill_adapter.hpp' not in text:
            text='#include "ps2/rta_skill_adapter.hpp"\n'+text
        path.write_text(text.replace(anchor,anchor+'\n    '+body))
    add(0x78,'2E3348' if pal else '2E21EC','skills::spawnedPet(c.r[21].w[0],c.r[17].w[0],c.r[18].w[0]);')
    add(0x84,'311B3C' if pal else '3109E0','skills::spawnedPet(c.r[22].w[0],c.r[17].w[0],c.r[18].w[0]);')
    # The second native check would reject a partial group until all members die.
    add(0x29,'1A4CA0' if pal else '1A4360',"""if(auto skill=skills::lookup(c.r[19].w[0]);skill && !skill->pets.empty()){
        unsigned seat=ld32(c.r[17].w[0]+968);
        set32(c.r[2],seat<4 && skills::petCapacity(seat,*skill));
    }""")
    resume='001A4ED0' if pal else '001A45A0'
    add(0x29,'1A4EA8' if pal else '1A4578',"""if(auto skill=skills::lookup(c.r[19].w[0]);skill && !skill->pets.empty()){
        if(c.r[17].w[0]==ld32(skills::prediction)){set32(c.r[2],0);goto L_RETURN;}
        set32(c.r[4],skills::nextPet(c.r[19].w[0],c.r[17].w[0],c.r[2].w[0],c.r[16].w[0],c.r[29].w[0],true));
        goto petDispatch;
    }
    if(false){
    petDispatch:
        unsigned obj=c.r[4].w[0];
        if(!obj){set32(c.r[2],0);goto L_RETURN;}
        unsigned b=skills::petSeat(ld32(c.r[17].w[0]+968)),method=ld32(obj+96)+16;
        set32(c.r[4],obj+static_cast<std::int16_t>(ld16(method)));
        set32(c.r[5],ld32(b+4));set32(c.r[6],c.r[17].w[0]);set32(c.r[7],c.r[29].w[0]);set32(c.r[8],ld32(b+8));
        set32(c.r[31],0xRETURNu);
        c.pc=ld32(method+4);call(c,c.pc,depth+1u);
        if(c.pc!=0xRETURNu)return;
        goto L_RETURN;
    }""".replace('RETURN',resume))
    add(0x29,'1A4F18' if pal else '1A45E8',"""if(auto skill=skills::lookup(c.r[19].w[0]);skill && !skill->pets.empty()){
        unsigned next=skills::nextPet(c.r[19].w[0],c.r[17].w[0],0,0,c.r[29].w[0],false);
        if(next){set32(c.r[4],next);goto petDispatch;}
    }""")
    add(0x2a,'1ABFB8' if pal else '1AB620',"""if(auto skill=skills::lookup(c.r[16].w[0]);skill && !skill->pets.empty()){
        unsigned seat=ld32(c.r[30].w[0]+968);
        set32(c.r[2],seat<4 && skills::petCapacity(seat,*skill));
    }""")


def patch_weapon_casts(pal):
    # Weapon casts check the selected shortcut before the swing, then commit
    # in a separate dispatcher. Multifire also reads a literal ID for ammo.
    def insert(unit,anchor,code):
        path=base/f'unit_{unit:04X}.cpp'
        text=path.read_text()
        # A normal cast already spent its cooldown before reaching the shared dispatcher.
        legacy="if(c.r[2].w[0] && !skills::ready(c.r[19].w[0],c.r[17].w[0]))set32(c.r[2],0);"
        if legacy in text:
            text=text.replace(legacy,"if(c.r[2].w[0] && ld32(c.r[19].w[0]+8)>=7 && !skills::ready(c.r[19].w[0],c.r[17].w[0]))set32(c.r[2],0);")
            path.write_text(text)
        if code in text:return
        if text.count(anchor)!=1:raise ValueError('Weapon skill path changed: '+anchor)
        path.write_text(text.replace(anchor,anchor+'\n    '+code))
    insert(0x29,'L_001A79C8:' if pal else 'L_001A7090:', '''if(c.r[2].w[0]){
        unsigned id=ld16(c.r[18].w[0]+32);
        if(skills::registry().find(id) && !skills::ready(skills::object(id-102),c.r[30].w[0],false))set32(c.r[2],0);
    }''')
    insert(0x29,'L_001A4CA0:' if pal else 'L_001A4360:',
           'if(c.r[2].w[0] && ld32(c.r[19].w[0]+8)>=7 && !skills::ready(c.r[19].w[0],c.r[17].w[0]))set32(c.r[2],0);')
    insert(0x2a,'''c.r[3].sd[0] = static_cast<std::int16_t>(ld16((c.r[23].w[0] + 32u)));
    set32(c.r[2], 0u + 46u);''','''if(auto skill=skills::registry().find(c.r[3].w[0]);skill && skill->native==46){
        set32(c.r[COUNT],ld32(c.r[29].w[0]+3672));
        set32(c.r[16],skills::object(skill->slot-102));
        set32(c.r[2],skills::rank(c.r[17].w[0],skill->slot));
        goto L_RETURN;
    }'''.replace('COUNT','21' if pal else '20').replace('RETURN','001A99C8' if pal else '001A9028'))


def patch_rank_values(base,pal):
    path=base/'unit_00B2.cpp'
    text=path.read_text()
    if 'skills::statRule(' in text:return
    for addr in (('003C9EEC','003C9F80') if pal else ('003C85FC','003C8690')):
        label='L_'+addr+':'
        if text.count(label)!=1:raise ValueError('Rank calculator moved')
        text=text.replace(label,label+"""
    if(auto rule=skills::statRule(c.r[4].w[0],c.r[5].w[0])){
        unsigned n=c.r[6].w[0];
        set32(c.r[2],n?rule->at(n):0);
        c.pc=c.r[31].w[0];return;
    }""")
    path.write_text('#include "ps2/rta_skill_adapter.hpp"\n'+text)


def patch_combat_rules(base,pal):
    # Apply at common instruction boundaries, including the EU offline path.
    sites=[
        ('003A','1E8E40','1E9BB4','skills::rules::nativeCritical(c.r[20].w[0],c.r[18].w[0]);'),
        ('002A','1A8190','1A8AE0','skills::rules::haste(c.r[23].w[0],c.f[20]);'),
        ('002A','1A9FF8','1AA998','skills::rules::haste(c.r[23].w[0],c.f[25]);'),
        ('002A','1A94A8','1A9E48','skills::rules::discount(c.r[18].w[0],c.f[1]);'),
        ('0029','1A7230','1A7B68','skills::rules::discount(c.r[20].w[0],c.f[20]);'),
        ('0034','1D3150','1D3E84','skills::rules::reward(c.r[4].w[0],c.r[5].w[0],skills::rules::Experience);'),
        ('0037','1DC268','1DD008','skills::rules::reward(c.r[4].w[0],c.r[6].w[0],skills::rules::Gold);')]
    armor=base/'unit_002D.cpp'
    text=armor.read_text()
    anchor='rta_options.sandbox.resist(c.r[19].w[0]);'
    if 'skills::rules::Armor' not in text:
        if text.count(anchor)!=1:raise ValueError(anchor)
        armor.write_text(text.replace(anchor,anchor+'\n    set32(c.r[23],c.r[23].w[0]+skills::rules::playerStat(c.r[19].w[0],skills::rules::Armor));'))
    for unit,us,eu,code in sites:
        path=base/f'unit_{unit}.cpp'
        text=path.read_text()
        tag='L_00'+(eu if pal else us)+':'
        if text.count(tag)!=1:raise ValueError(tag)
        line=tag+'\n    '+code
        if line not in text:
            if '#include "ps2/rta_skill_adapter.hpp"' not in text:text='#include "ps2/rta_skill_adapter.hpp"\n'+text
            path.write_text(text.replace(tag,line))

def patch_skills():
    # Update pre-existing generated units before the per-site idempotence checks.
    for index in ('0035','0072','0073','0079','0085','0086'):
        unit=base/f'unit_{index}.cpp'
        if not unit.exists():continue
        old=unit.read_text()
        updated=old.replace('float(skill->mana)','float(skill->value(0,c.r[5].w[0],skill->mana))')
        updated=updated.replace('s->range+s->radius','skills::waveRange(c.r[18].w[0],*s)')
        updated=updated.replace('skills::details(c.r[16].w[0],c.r[2].w[0])','skills::details(c.r[16].w[0],c.r[2].w[0],c.r[21].w[0],c.r[19].w[0])')
        updated=updated.replace('skills::rankText(c.r[16].w[0],c.r[29].w[0],c.r[21].w[0])','skills::rankText(c.r[16].w[0],c.r[29].w[0],c.r[21].w[0],c.r[19].w[0])')
        if updated!=old:unit.write_text(updated)
    patch_rank_values(base,profile["game"]=="rta-eu-101")
    pal=profile['game']=='rta-eu-101'
    patch_combat_rules(base,pal)
    if pal:
        import runpy
        runpy.run_path(str(Path(__file__).with_name("rta_simulation.py")))["character_addresses"](base)
    off=13712 if pal else 20112
    start=27864 if pal else 21464
    resume='001D82BC' if pal else '001D75A0'
    patches={
        ('1A5B8C' if pal else '1A525C'):'skills::step(c.r[30].w[0]);',
        ('1D67CC' if pal else '1D5AB0'):'''st32(c.r[29].w[0]+148,
        skills::nodeIcon(c.r[23].w[0],c.r[21].w[0],c.r[19].w[0],c.r[16].w[0],int(c.r[18].w[0])));''',
        ('1D8328' if pal else '1D760C'):'''if(unsigned id=ld32(c.r[29].w[0]+148); (id>=300 && id<440) || (id && id<=101) || skills::registry().find(id)){
        if(auto tex=skills::treeTexture(id)){
            st32(c.r[29].w[0]+148,0x534b4944u);
            set32(c.r[2],tex);
            goto L_RETURN;
        }
        if(id>=300)goto L_FRAME_done;
        st32(c.r[29].w[0]+148,0x534b4943u);
        unsigned obj=ld32(skills::bank+id*4);
        unsigned method=ld32(obj+96)+56;
        set32(c.r[4],obj+static_cast<std::int16_t>(ld16(method)));
        set32(c.r[31],0xRETURNu);
        c.pc=ld32(method+4);
        call(c,c.pc,depth+1u);
        if(c.pc!=0xRETURNu)return;
        goto L_RETURN;
    }
L_FRAME_done:'''.replace('RETURN',resume).replace('FRAME','001D8328' if pal else '001D760C'),
        ('1D82F4' if pal else '1D75D8'):'''if(ld32(c.r[29].w[0]+148)==0x534b4944u)set32(c.r[3],128);
    if(ld32(c.r[29].w[0]+148)==0x534b4943u){
        set32(c.r[5],c.r[5].w[0]+ICON_X);
        set32(c.r[6],c.r[6].w[0]+20);
        set32(c.r[3],c.r[20].w[0]?128:72);
    }'''.replace('ICON_X','5' if pal else '8'),
        ('1EB2CC' if pal else '1EA554'):'''if(!c.r[2].w[0]){
        auto actor=c.r[18].w[0];
        auto seat=ld32(actor+968);
        for(unsigned i=0;i<skills::registry().count;i++){
            auto &s=skills::registry().entries[i];
            if(s.type!=3 || !skills::eligible(seat,s))continue;
            if(auto n=skills::rank(seat,s.slot)){
                set32(c.r[4],skills::object(i));set32(c.r[5],actor);
                set32(c.r[6],c.r[20].w[0]);set32(c.r[7],n);
                set32(c.r[31],0xRETURNu);
                c.pc=0xHANDLERu;
                call(c,c.pc,depth+1u);
                if(c.pc!=0xRETURNu)return;
                goto L_RETURN;
            }
        }
    }'''.replace('RETURN','001EB2E8' if pal else '001EA570').replace('HANDLER','002DEE2C' if pal else '002DDCCC'),
        ('1D5C88' if pal else '1D4F6C'):'set32(c.r[2],skills::title(c.r[16].w[0],c.r[2].w[0]));',
        ('1ABFB8' if pal else '1AB620'):'if(c.r[2].w[0] && !skills::ready(c.r[16].w[0],c.r[30].w[0]))set32(c.r[2],0);',
        ('1C3358' if pal else '1C2648'):'if((c.r[5].w[0]==1 && !skills::learn(c.r[4].w[0],c.r[6].w[0])) || (c.r[5].w[0]==0 && !skills::allowedNative(c.r[4].w[0],0,c.r[6].w[0]))){c.pc=c.r[31].w[0];return;}',
    }
    # The bolt and enchantment use literal costs instead of stat column four.
    for site in (('2CC470','2E5F44') if pal else ('2CB33C','2E4DCC')):
        patches[site]='''if(auto skill=skills::lookup(c.r[4].w[0])){
        c.f[0]=std::bit_cast<unsigned>(float(skill->value(0,c.r[5].w[0],skill->mana)));c.pc=c.r[31].w[0];return;
    }'''
    for path in base.glob('unit_*.cpp'):
        text=path.read_text()
        if '// Wizard skill registry' in text:
            # Replace earlier frame hooks in place. The US entry and
            # sprite draw are in one unit, while PAL splits them in two.
            for addr,code in patches.items():
                key='L_00'+addr+':\n'
                if key not in text or code in text:continue
                start=text.index(key)+len(key)
                if addr in ('1D67CC','1D5AB0') and text.startswith('    st32(c.r[29].w[0]+148,',start):
                    text=text[:start]+text[text.index(';',start)+1:].lstrip('\n')
                if addr in ('1D8328','1D760C','1D82F4','1D75D8') and '0x534b4943u' in text:
                    text=text[:start]+text[text.index('\n    }',start)+7:]
                if code not in text:
                    text=text.replace(key,key+'    '+code+'\n')
                    path.write_text(text)
            continue
        old=text
        expr=r'c[.]r\[\d+\][.]w\[0\] - '+str(off)+'u'
        text=re.sub(expr,lambda m:'skills::address('+m[0]+')',text)
        if path.stem in ('unit_002C','unit_0035'):
            key=f'c.r[2].w[0] + {start}u'
            if text.count(key)!=1:raise ValueError('Wizard skill tree layout changed')
            text=text.replace(key,'skills::branch('+key+')')
        for addr,code in patches.items():
            key='L_00'+addr+':\n'
            text=text.replace(key,key+'    '+code+'\n')
        if old!=text:
            path.write_text('// Wizard skill registry\n#include "ps2/rta_skill_adapter.hpp"\n'+text)


    unit=base/('unit_0036.cpp' if pal else 'unit_0035.cpp')
    text=unit.read_text()
    if 'ps2/rta_tree_art.hpp' not in text:
        unit.write_text('#include "ps2/rta_tree_art.hpp"\n'+text)
    patch_weapon_casts(pal)
    patch_companions(pal)
    patch_trees(pal)
    patch_classes(pal)
    patch_specializations(pal)
    patch_new_gear(pal)
    patch_inventory_layers(pal)
    patch_effects(pal)
    path=base/'unit_0035.cpp'
    content=path.read_text()
    if 'skills::rankText(' not in content:
        site='L_001D5D24:' if pal else 'L_001D5008:'
        if content.count(site)!=1:raise ValueError(site)
        path.write_text(content.replace(site,site+'\n    skills::rankText(c.r[16].w[0],c.r[29].w[0],c.r[21].w[0],c.r[19].w[0]);'))


def patch_world_browser():
    # Both discs dispatch browser state zero before issuing a memory card request.
    world_unit=source("init")
    body=world_unit.read_text()
    pal_world=profile["video"]=="PAL"
    anchor="L_0021D3A8:\n" if pal_world else "L_0021C520:\n"
    epilogue="L_0021F580" if pal_world else "L_0021E590"
    confirm=label("confirm")+"\n"
    lobby_code="""        if(rta_options.pickingCampaign && room::lobbyState.active &&
           ld32(rta_layout::browser)==4 && *RtaOptions::env("RTA_LIBRARY_SESSION")){
            int result=rta_options.worlds.step(c,false,&rta_options);
            if(result<0)st32(rta_layout::browser,~0u);
            set32(c.r[2],unsigned(result));
            goto EPILOGUE;
        }
""".replace("EPILOGUE",epilogue)
    marker="worldSelected=worldBound=false;\n"
    if "// Universal world browser" in body and "worlds.step(c,false,&rta_options)" not in body:
        if body.count(marker)!=1:raise SystemExit("Missing lobby world hook")
        world_unit.write_text(body.replace(marker,marker+lobby_code))
    if "// Universal world browser" not in body:
        if body.count(anchor)!=1 or body.count(confirm)!=1 or epilogue+":" not in body:
            raise SystemExit("Missing world browser hooks")
        body=body.replace("thread_local bool rtaChoosingSlot = false;", "thread_local bool rtaChoosingSlot = false, worldSelected = false, worldBound = false;")
        code="""    // Universal world browser
        worldSelected=worldBound=false;
        if(!room::saveAccess.network && !room::lobbyState.active && *RtaOptions::env("RTA_LIBRARY_SESSION") &&
           std::string_view(RtaOptions::env("RTA_READONLY"))!="1" && !*RtaOptions::env("RTA_CON_TEST_HUB")){
            auto m=ld32(rta_layout::browser);
            if(m==4){
                int result=rta_options.worlds.step(c,false);
                if(result<=0){
                    if(result<0)st32(rta_layout::browser,~0u);
                    set32(c.r[2],unsigned(result));
                    goto EPILOGUE;
                }
                worldSelected=worldBound=true;
            }
        }
    """.replace("EPILOGUE",epilogue)
        # Forward only the selected load slot.
        choose="""    if(worldBound && static_cast<std::int32_t>(ld32(c.r[17].w[0]))>0){
            rtaChoosingSlot=true;
            set32(c.r[21],ld32(worldSelected?rta_layout::yes:rta_layout::back));
            worldSelected=false;
            set32(c.r[30],0);
        }
    """
        world_unit.write_text(body.replace(anchor,anchor+code.replace(marker,marker+lobby_code)).replace(confirm,confirm+choose))
    patch_instant_checkpoint(pal_world, epilogue)


def patch_instant_checkpoint(pal, epilogue):
    # Preserve card validation, allocation, serialization and async IOP waits.
    # Skip the presentation states only for a projected, single-run card.
    inner=source("init")
    outer=source("saveTick")
    files={p:p.read_text() for p in (inner,outer)}
    def at(path,us,eu,code):
        key=f"L_00{eu if pal else us}:\n"
        marker="    // Instant checkpoint\n"
        body=files[path]
        if key+marker in body:
            return
        if body.count(key)!=1:
            raise SystemExit("Missing checkpoint site "+key)
        files[path]=body.replace(key,key+marker+render(code)+"\n")

    # Suppress the card-check panel. Leave its result and frame timer intact.
    at(inner,"21C084","21CEE0","    if(rta_options.worlds.automatic())goto "+
       ("L_0021D1F4;" if pal else "L_0021C36C;"))
    # The mounted run is always row zero, even on a full library. Do not
    # let the ordinary save browser enumerate or offer any other row.
    body=files[inner]
    key="if(m==3 || m==4){"
    if key in body:
        files[inner]=body.replace(key,"if(m==4){").replace("worlds.step(c,m==3)","worlds.step(c,false)")
    at(inner,"21C520","21D3A8","""    if(rta_options.worlds.automatic() && !rta_options.worlds.beginCheckpoint()){
        set32(c.r[2],~0u);
        goto """+epilogue+""";
    }""")
    # State dispatcher. Clear only the minimum presentation delay. The
    # disc still polls the card command before advancing each operation.
    at(inner,"21C4FC","21D384","""    if(rta_options.worlds.automatic()){
        st32(rta_layout::browser+36,0);
        set32(c.r[30],0);
        set32(c.r[21],0);
        const auto stage=ld32(rta_layout::browser+60);
        if(stage==4){
            // Consume no real input, including a held interaction button.
            worldBound=false;
            rtaChoosingSlot=true;
            set32(c.r[17],rta_layout::slotHeaders-4);
            set32(c.r[21],ld32(rta_layout::yes));
            goto L_@confirm;
        }
        if(stage==5){
            set32(c.r[21],128); // Disc overwrite action.
            goto """+("L_0021DE50" if pal else "L_0021CFAC")+""";
        }
        if(stage==8 || stage==15)st32(rta_layout::browser+60,14); // Cancel on card error.
    }""")
    # Flush the current batch before returning without the panel background.
    at(inner,"21D5BC","21E59C","    if(rta_options.worlds.automatic()){set32(c.r[2],0);goto "+epilogue+";}")
    # saveAccess.open runs at directory initialization, after the early
    # mount. Authorize only this player's own native transaction.
    body=files[inner]
    key="    rtaChoosingSlot = false; // RTA two-step save"
    confirm="""    if(rta_options.worlds.automatic() && room::saveAccess.network)
        room::saveAccess.confirm(ld8(rta_layout::browserPad));
"""
    if confirm not in body:
        if body.count(key)!=1:raise SystemExit("Missing checkpoint consent")
        files[inner]=body.replace(key,confirm+key)

    # Skip the disc's progress and success dialogs. State nine is an I/O
    # error, and must take the same cleanup path as Back.
    at(outer,"218C68","2198A4","""    if(rta_options.worlds.automatic()){
        set32(c.r[16],0x890000);
        if(ld32(rta_layout::browser+8)==9)goto L_@saveBack;
        goto """+("L_002198C8" if pal else "L_00218C8C")+""";
    }""")
    at(outer,"218EE8","219B24","""    if(rta_options.worlds.automatic()){
        set32(c.r[2],ld8(0x@online));
        goto L_@saveSuccess;
    }""")
    # Advance the private card browser in small batches, never the surrounding
    # simulation or network handshake. Yield on exhausted guest CPU budget.
    at(outer,hooks["saveReturn"],hooks["saveReturn"],"""    if(c.budget>0 && rta_options.worlds.automatic() &&
       (!room::saveAccess.network || (room::discBrowserActive ||
        (room::privateSave.stage==room::PrivateSave::active && !room::privateSave.queued && !room::waitingForSave))) &&
       rta_options.worlds.pollAgain())goto L_@saveTick;""")
    for name,value in (("saveSuccess","true"),("saveCancel","false")):
        at(outer,hooks[name],hooks[name],"    rta_options.worlds.finishCheckpoint("+value+");")
    for path,body in files.items():
        if path.read_text()!=body:path.write_text(body)


def patch_local_camera():
    # Only zoom and rotation use the local stick. Player simulation must
    # continue to read the confirmed controls for each actor.
    path=base/"unit_0041.cpp"
    body=path.read_text()
    pal=profile["video"]=="PAL"
    start=body.index("L_002065C0:" if pal else "L_00205880:")
    end=body.index("L_00207120:" if pal else "L_00206400:",start)
    code=body[start:end]
    if "ps2::room::localCameraAxis(" in code:
        if code.count("ps2::room::localCameraAxis(")!=5:
            raise SystemExit("Incomplete native camera hooks")
        return
    for address,axis,count in (
        ("c.r[22].w[0]",1,2),
        ("c.r[2].w[0] + 32u",1,1),
        ("c.r[1].w[0] - "+("9996u" if pal else "16396u"),0,1),
        ("c.r[2].w[0] + 28u",0,1),
    ):
        load="ld32(("+address+"))"
        if code.count(load)!=count:
            raise SystemExit("Unexpected camera stick load "+load)
        code=code.replace(load,f"ps2::room::localCameraAxis({load},{axis})")
    body=body[:start]+code+body[end:]
    if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
    path.write_text(body)


def patch_camera_preferences():
    # The campaigns share the regional RTA camera. Restore only when the
    # constructor selects its default preset, before it looks up the lens.
    # Leave scripted overrides, dialogue, and in-flight blends alone.
    pal=profile["video"]=="PAL"
    path=base/("unit_0041.cpp" if pal else "unit_0040.cpp")
    body=path.read_text()
    header='#include "ps2/rta_comfort.hpp"\n'
    store="st32((c.r[16].w[0] + 84u), c.r[2].w[0]);"
    init="st32((c.r[16].w[0] + 88u), 0u);\n    "+store
    restore="""st32((c.r[16].w[0] + 88u), 0u);
    { const int zoom=ps2::comfort::zoom.load();
      st32((c.r[16].w[0] + 84u), unsigned(zoom)<=2u ? unsigned(zoom) : c.r[2].w[0]); }"""
    if restore not in body:
        if body.count(init)!=1:raise SystemExit("Unexpected camera preset initialization")
        path.write_text(header+body.replace(init,restore))

    path=base/"unit_0041.cpp"
    body=path.read_text()
    start=body.index("L_002065C0:" if pal else "L_00205880:")
    end=body.index("L_00207120:" if pal else "L_00206400:",start)
    code=body[start:end]
    # Only the two successful stick-driven zoom steps update the preference.
    # The earlier automatic preset write has the same destination.
    manual=code.index("L_002069A8:" if pal else "L_00205C70:")
    constant="c.r[1].sd[0] = static_cast<std::int32_t>(0x43400000u);\n    "
    speed=constant+"c.f[1] = c.r[1].w[0];"
    scaled="c.f[1] = std::bit_cast<unsigned>(192.0f * ps2::comfort::sensitivity.load() / 100.0f);"
    # Native P5-P8 use the fourth physical camera slot with a local stick.
    save="""{ const unsigned seat=ps2::room::onlineChat.local.load();
      if(seat==ps2::room::OnlineChat::offline || c.r[18].w[0]==(seat<4?seat:3u))
          ps2::comfort::saveZoom(c.r[2].w[0]); }"""
    if save in code or scaled in code:
        if code.count(save)!=2 or code.count(scaled)!=1:raise SystemExit("Incomplete camera preferences")
        return
    if code[manual:].count(store)!=2 or code.count(speed)!=1:
        raise SystemExit("Unexpected manual camera controls")
    code=code[:manual]+code[manual:].replace(store,store+"\n    "+save)
    # Adjust angular speed after the native dead zone and response curve.
    # Keep the original integer register, input axes and player actions intact.
    code=code.replace(speed,constant+scaled)
    if header in body:header=""
    path.write_text("#include <bit>\n"+header+body[:start]+code+body[end:])


def patch_chat_display():
    # Skip only the disc chat line renderer (including its idle cursor).
    # Its producer and validated network commands still run as usual.
    path=base/"unit_0087.cpp"
    body=path.read_text()
    label="L_0031E6D4:" if profile["video"]=="PAL" else "L_0031D554:"
    anchor=label+"\n    set32(c.r[29], c.r[29].w[0] - 1104u);"
    hook="    if(ps2::room::onlineChat.local.load()<ps2::room::OnlineChat::offline){c.pc=c.r[31].w[0];return;}"
    if label+"\n"+hook in body:return
    if body.count(anchor)!=1:raise SystemExit("Unexpected native chat draw routine")
    body=body.replace(anchor,label+"\n"+hook+anchor[len(label):])
    if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
    path.write_text(body)


if "discStart" in hooks:
    patch_local_camera()
    patch_camera_preferences()
    patch_chat_display()


def patch_extra_race():
    path=base/"unit_0039.cpp"
    body=path.read_text()
    pal=profile["video"]=="PAL"
    load,skin,end=("001E6058","001E6110","001E6320") if pal else ("001E52B8","001E5370","001E5580")
    # Repeat the race-specific measurement after clearing the size array
    # and before the single allocation pass. Both labels survive EE yields.
    equipment=base/"unit_0028.cpp"
    code=equipment.read_text()
    scan,allocate=("001A329C","001A35A4") if pal else ("001A2944","001A2C4C")
    hook="    if(ps2::room::nextEquipmentRace(c))goto L_"+scan+";"
    if hook not in code:
        anchor="L_"+allocate+":\n"
        if code.count(anchor)!=1 or code.count("L_"+scan+":\n")!=1:
            raise SystemExit("Missing shared equipment sizing pass")
        code=code.replace(anchor,anchor+
            "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n"+hook+"\n#endif\n")
        if '#include "ps2/rta_room.hpp"' not in code:code='#include "ps2/rta_room.hpp"\n'+code
        equipment.write_text(code)
    # Repeat the compact multiplayer archive pass. Bypass 1A2900 because
    # it indexes equipment tables by a physical seat, including on load.
    for anchor,finish in (
        ("L_001E6308:\n" if pal else "L_001E5568:\n",False),
        ("L_001E62EC:\n" if pal else "L_001E554C:\n",True),
    ):
        action=("switch(ps2::room::extraRaceAssets(c,"+("true" if finish else "false")+
                ")){case 1:goto L_"+load+";case 2:goto L_"+skin+";"+
                ("case 3:goto L_"+end+";" if finish else "")+"}")
        if action in body:continue
        if body.count(anchor)!=1:raise SystemExit("Missing race preload entry "+anchor)
        body=body.replace(anchor,anchor+
            "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+action+"\n#endif\n")
    if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
    if body!=path.read_text():path.write_text(body)

def patch_extra_battle():
    # The PAL edition moved both the proximity query and its compilation
    # unit. Keep new control flow within the original disc routines.
    pal=profile["video"]=="PAL"
    # PAL already observes enemyUpdate and enemyDamage in rta_simulation.
    # Add the remaining native actor hooks here for cached units as well.
    # The legacy host's enemyCredit handler isn't part of lockstep.
    pal_events = (
        (3,0x10e254,"if(ps2::room::inDiscLoop())ps2::room::enemyTarget(c);"),
        (0x2c,0x1b3a08,"if(ps2::room::inDiscLoop())ps2::room::playerDamage(c);"),
        (0x29,0x1a5b8c,"if(ps2::room::inDiscLoop())ps2::room::playerHealth(c);"),
    ) if pal else ()
    for unit,anchor,action in (
        *pal_events,
        (2,0x109f20 if pal else 0x109ef8,"ps2::room::lifecycle::created(c.r[17].w[0]);"),
        (5,0x117138 if pal else 0x117128,"ps2::room::lifecycle::destroyed(c.r[4].w[0]);"),
        (0x16,0x159c88 if pal else 0x159c94,"ps2::room::lifecycle::beginFactory(c);"),
        (0x17,0x15d99c if pal else 0x15d9a8,"ps2::room::lifecycle::endFactory(c);"),
        # Shared RTA/CON cinematic entry, clock, controller skip and cleanup.
        (0x26,0x19bd9c if pal else 0x19b4dc,"if(ps2::room::scriptDecision::open(c))return;"),
        (0x26,0x19a490 if pal else 0x199bc0,"ps2::room::scriptDecision::advance(c);"),
        (0x26,0x19a6ac if pal else 0x199dd8,"ps2::room::scriptDecision::extraSkip();"),
        (0x26,0x19a6f8 if pal else 0x199e24,"ps2::room::scriptDecision::skip();"),
        (0x26,0x19a7cc if pal else 0x199ef8,
         "if(!ps2::room::scriptDecision::finishScene())goto "+("L_0019A860;" if pal else "L_00199F8C;")),
        # Before shared actor initialization, AI transition validation, loot
        # rolls and construction. Keep raw model / actor addresses local.
        (2,0x10a9e0 if pal else 0x10a9c0,"ps2::room::worldDecision::action(c);"),
        (0,0x100d98 if pal else 0x100d54,"ps2::room::worldDecision::roll(c);"),
        (0x15,0x1559ec if pal else 0x155a0c,"ps2::room::worldDecision::item(c,1);"),
        (0x16,0x1590e0 if pal else 0x1590ec,"ps2::room::worldDecision::item(c,2);"),
        (0x16,0x15955c if pal else 0x159568,"ps2::room::worldDecision::item(c,3);"),
        (0x63,0x28fbac if pal else 0x28ea38,"ps2::room::worldDecision::item(c,4);"),
        # Authorize HP before either death branch, and each distinct source
        # of healing before later gameplay can observe the restored health.
        (4,0x111490 if pal else 0x111478,"ps2::room::enemyVerdict(c);"),
        (0x2d if pal else 0x2c,0x1b411c if pal else 0x1b33d4,"ps2::room::playerVerdict(c);"),
        (0x2d if pal else 0x2c,0x1b4a68 if pal else 0x1b3d20,"ps2::room::playerHealing(c,false);"),
        (0x2d if pal else 0x2c,0x1b4aa0 if pal else 0x1b3d58,"ps2::room::playerHealing(c,true);"),
        (0x48,0x222c24 if pal else 0x221aa8,"if(!c.r[17].w[0])ps2::room::captureExtraCheckpoint();"),
        (0x48,0x2236a0 if pal else 0x222524,"ps2::room::serializeExtraOwner(c.r[16].w[0]);"),
        (0x15,0x155058 if pal else 0x155078,"ps2::room::extraSharedPickup(c);"),
        (0x16,0x159b84 if pal else 0x159b90,"ps2::room::extraSharedPickup(c);"),
        (0x37,0x1dd084 if pal else 0x1dc2e4,"ps2::room::extraGoldDelivery(c);"),
        (0x13,0x14dc24,"if(ps2::room::extraActivation(c))goto L_0014DBE0;"),
        (0x3a if pal else 0x39,0x1e8658 if pal else 0x1e78c0,
         "if(ps2::room::extraProximity(c))goto "+("L_001E85F0;" if pal else "L_001E7858;")),
        (4,0x111f40 if pal else 0x111f28,
         "if(ps2::room::extraKillerSkill(c))goto "+("L_00111F50;" if pal else "L_00111F38;")),
        (4,0x112160 if pal else 0x112148,"if(ps2::room::extraPartyExperience(c))return;"),
    ):
        path=base/f"unit_{unit:04X}.cpp"
        body=path.read_text()
        label=f"L_{anchor:08X}:\n"
        if action in body:continue
        if body.count(label)!=1:raise SystemExit("Missing native combat hook "+label)
        body=body.replace(label,label+
            "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+action+"\n#endif\n")
        if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
        path.write_text(body)

    # Only the local controller may arm, zoom or release the automap.
    # Do not filter the synchronized input used by combat and menus.
    path=base/"unit_0039.cpp"
    body=path.read_text()
    if "ps2::room::mapInput(" not in body:
        start="L_001E5180:" if pal else "L_001E43C0:"
        stop="L_001E5360:" if pal else "L_001E45B8:"
        a=body.index(start)+len(start)
        b=body.index(stop,a)
        chunk=body[a:b]
        pressed="ld32((c.r[4].w[0] + 12u))"
        held="ld32((c.r[3].w[0]))"
        released="ld32((c.r[30].w[0]))"
        for operand,index in [(pressed,1),(held,0),(released,0)]:
            if index==0 and operand==held:
                chunk=chunk.replace("set32(c.r[2], "+held+");","set32(c.r[2], ps2::room::mapInput("+held+",0));")
                continue
            if chunk.count(operand)!=1:raise SystemExit("Unexpected automap input "+operand)
            chunk=chunk.replace(operand,f"ps2::room::mapInput({operand},{index})")
        guard="\n    if(!ps2::room::mapOwner(c.r[23].w[0]))goto "+stop[:-1]+";"
        path.write_text('#include "ps2/rta_room.hpp"\n'+body[:a]+guard+chunk+body[b:])

    # Constructor arguments must already be copied into the actor's own
    # frame. Overwriting the source could move the summoner / map marker.
    path=base/"unit_0002.cpp"
    body=path.read_text()
    call="ps2::room::worldDecision::spawn(c);"
    if call not in body:
        start=body.index("L_00109D90:" if pal else "L_00109D68:")
        end=body.index("L_00109DE4:" if pal else "L_00109DBC:",start)
        anchor="    c.budget -= 21;\n"
        if body[start:end].count(anchor)!=1 or "0x0014CB10u" not in body[start:end]:
            raise SystemExit("Missing native actor spawn hook")
        hook="#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+call+"\n#endif\n"
        path.write_text(body[:start]+body[start:end].replace(anchor,hook+anchor)+body[end:])

def patch_animation_wrap():
    path=base/"unit_001B.cpp"
    body=path.read_text()
    label="0016DF00" if profile["video"]=="PAL" else "0016DE18"
    start=body.index("L_"+label+":\n")
    end=body.index("    st32((c.r[17].w[0] + 24u), c.f[1]);",start)
    block=body[start:end]
    compare="fp::key(c.f[0]) <= fp::key(c.f[1])"
    guarded="ps2::motion_player::wrapAgain(c, "+compare+")"
    if guarded in block:return
    if block.count(compare)!=1 or "fp::ee::sub(c.fcr31, c.f[21], c.f[0])" not in block:
        raise SystemExit("Missing animation wrap at "+label)
    body=body[:start]+block.replace(compare,guarded)+body[end:]
    if '#include "ps2/rta_player.hpp"' not in body:body='#include "ps2/rta_player.hpp"\n'+body
    path.write_text(body)

def patch_angle_wrap():
    # One radian loop pair and six pairs in 16-bit turn units. Patch the
    # arithmetic at the back-edge targets, including resumes after EE yields.
    pal=profile["video"]=="PAL"
    units={}
    def guard(unit,pc,dst,src,ref,turn,op):
        path=base/f"unit_{unit:04X}.cpp"
        if path not in units:units[path]=path.read_text()
        body=units[path]
        label=f"L_{pc:08X}:\n"
        start=body.index(label)
        end=body.index("    c.budget -=",start)
        block=body[start:end]
        expr=f"fp::ee::{op}(c.fcr31, c.f[{src}], c.f[{turn}])"
        prefix=f"c.f[{dst}] = "
        wrapped=f"ps2::motion_player::angleStep(c.f[{src}], c.f[{ref}], {expr}, c.f[{turn}], 0x{pc:08X}u)"
        if prefix+wrapped in block:return
        if block.count(prefix+expr)!=1:raise SystemExit("Missing angle step "+label)
        body=body[:start]+block.replace(prefix+expr,prefix+wrapped)+body[end:]
        if '#include "ps2/rta_player.hpp"' not in body:body='#include "ps2/rta_player.hpp"\n'+body
        units[path]=body
    guard(0x1B,0x16F450 if pal else 0x16F368,7,1,9,3,"sub")
    guard(0x1B,0x16F498 if pal else 0x16F3B0,7,1,9,3,"add")
    for us,eu,reg,ref in (
        (0x1979DC,0x1982B8,20,21),(0x197B98,0x198474,1,21),
        (0x197CE4,0x1985C0,1,20),(0x197EF8,0x1987D4,20,21),
        (0x1982E0,0x198BBC,20,21),(0x198C78,0x199550,20,22),
    ):
        pc=eu if pal else us
        unit=0x26 if pc>=0x198000 else 0x25
        guard(unit,pc,reg,reg,ref,0,"sub")
        guard(unit,pc+(0x34 if ref==22 else 0x38),reg,reg,ref,0,"add")
    for path,body in units.items():
        if body!=path.read_text():path.write_text(body)

def patch_extra_actor():
    patch_animation_wrap()
    patch_angle_wrap()
    patch_extra_battle()
    pal=profile["video"]=="PAL"
    patch_extra_race()
    # The branch for a dead resident jumps directly to the loop compare.
    # Re-enter the original call there only after the fourth resident.
    path=base/"unit_0026.cpp"
    body=path.read_text()
    for compare,resume,phase in (
        ("0019AF78" if pal else "0019A6A4","0019AF48" if pal else "0019A674","false"),
        ("0019ADC8" if pal else "0019A4F4","0019ADC4" if pal else "0019A4F0","true"),
    ):
        name="L_extra_cutscene_"+resume
        label=f"L_{compare}:\n"
        if name+":" in body:continue
        call=f"    {{ c.r[31].sd[0] = static_cast<std::int32_t>(0x{resume}u);"
        if body.count(call)!=1 or body.count(label)!=1:raise SystemExit("Missing cutscene hook "+label)
        body=body.replace(call,name+":\n"+call)
        body=body.replace(label,label+
            "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n"
            f"    if(ps2::room::extraCutsceneActor(c,{phase}))goto {name};\n#endif\n")
    if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
    if body!=path.read_text():path.write_text(body)
    for unit,anchor,action in (
        (0x29,0x1a5124 if pal else 0x1a47f4,"ps2::room::localPrompt(c);"),
        (0x29,0x1a5124 if pal else 0x1a47f4,"ps2::room::updateQuickEquip(c);"),
        (0x2b,0x1ad0fc if pal else 0x1ac764,"ps2::room::extraPlayerReturn(c);"),
        (0x29,0x1a5960 if pal else 0x1a5030,"if(ps2::room::extraPlayerUpdate(c,depth))return;"),
        (0x3a if pal else 0x39,0x1e8244 if pal else 0x1e74ac,"ps2::room::extraPartySurvivors(c);"),
        (0x3a if pal else 0x39,0x1e8490 if pal else 0x1e76f8,"ps2::room::extraPartyRestore(c);"),
        (0x63,0x28e96c if pal else 0x28d7f8,"ps2::room::extraCheckpointRange(c);"),
        (0x63,0x28e6a8 if pal else 0x28d534,
         "if(ps2::room::extraCheckpointRevive(c))goto "+("L_0028E794;" if pal else "L_0028D620;")),
        (0x23,0x18c9e8 if pal else 0x18c230,"ps2::room::beginExtraGate(c);"),
        (0x36,0x1d9b30 if pal else 0x1d8e20,"ps2::room::endExtraGate();"),
        (0x23,0x18cbf4 if pal else 0x18c440,"ps2::room::extraGateEffects(c);"),
        (0x2d,0x1b6f7c if pal else 0x1b6254,"ps2::room::extraGateTravel(false);"),
        (0x2d,0x1b7008 if pal else 0x1b62e0,"ps2::room::extraGateTravel(true);"),
    ):
        path=base/f"unit_{unit:04X}.cpp"
        body=path.read_text()
        label=f"L_{anchor:08X}:\n"
        if action in body:continue
        if body.count(label)!=1:raise SystemExit("Missing native actor hook "+label)
        body=body.replace(label,label+
            "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    "+action+"\n#endif\n")
        if '#include "ps2/rta_room.hpp"' not in body:body='#include "ps2/rta_room.hpp"\n'+body
        path.write_text(body)

def patch_checkpoints():
    # Defer CON savepoint activation before the browser pauses the simulation.
    for number,usa,eur,action in (
        (0x63,0x28dc30,0x28eda4,"if(checkpoint::defer(c.r[4].w[0],c.r[5].w[0])){set32(c.r[2],0);c.pc=c.r[31].w[0];return;}"),
        (0x29,0x1a525c,0x1a5b8c,"checkpoint::update(c,c.r[30].w[0]);")):
        path=base/f"unit_{number:04X}.cpp"
        body=path.read_text()
        label_pc=eur if profile["video"]=="PAL" else usa
        anchor=f"L_{label_pc:08X}:\n"
        if action not in body:
            if body.count(anchor)!=1:raise SystemExit("Missing savepoint hook")
            path.write_text('#define RTA_CHECKPOINT_GAME\n#include "ps2/rta_checkpoint.hpp"\n'+
                            body.replace(anchor,anchor+"    "+action+"\n"))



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
    updated=card_pointer(save_browser(text))
    if updated!=unit.read_text():
        unit.write_text(updated)
    patch_skills()
    patch_checkpoints()
    patch_extra_actor()
    patch_world_browser()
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
unit.write_text(card_pointer(save_browser(text)))

if profile["game"] == "rta-eu-101":
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).with_name("rta_simulation.py")))["apply"](base)

patch_skills()
patch_checkpoints()
patch_extra_actor()
patch_world_browser()
