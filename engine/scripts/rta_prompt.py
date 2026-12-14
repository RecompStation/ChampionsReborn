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
    if marker in src:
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


for action in ("beginArea","finishArea"):
    inject(action, "#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n"
           f"    ps2::room::{action}();\n#endif", "rta_room")

if f"case {profile['serializerCase']}u: goto {label('serializer')[:-1]};" not in source("serializer").read_text():
    raise SystemExit("Unexpected party serializer entry")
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
inject("editName","    if(auto key=room::nextName(ld8(0x@naming),frames_run())) st32(0x@nameKey,key);","rta_room")

for name, statement in {
    "draw":"rta_options.begin(c.r[6].w[0],0);",
    "label":"rta_options.label(c.r[17].w[0],c.r[29].w[0]+16);",
    "restore":"rta_options.restore();",
    "input":"rta_options.begin(c.r[4].w[0],c.r[5].w[0]);",
    "finish":"set32(c.r[16],rta_options.finish(c.r[16].w[0]));",
}.items():
    inject(name,"    "+statement,"rta_options")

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
unit = source("footer")
# Also update previously generated two-step menus on incremental builds.
# Skip the highlight only during Yes/No. E510 resumes the panel background.
inject('highlight', '''    if (ld32(0x@browser) == 3u && !rtaChoosingSlot)
        goto L_@background;''')
# The prompt reuses the new-save caption draw. In the slot list skip only
# that caption and resume the original row loop, preserving empty slots.
inject('caption', '''    if (ld32(0x@browser) == 3u && rtaChoosingSlot)
        goto L_@rows;''')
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
        unit.write_text(text[:start]+block+text[end:])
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

def string_at(offset, message):
    return f'''        constexpr char16_t prompt[] = u"{message}";
        const auto dest = c.r[29].w[0] + {offset}u;
        for (unsigned i=0; i<sizeof(prompt)/2; ++i) st16(dest+2*i,prompt[i]);
        set32(c.r[2],dest);'''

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
unit.write_text(text)
