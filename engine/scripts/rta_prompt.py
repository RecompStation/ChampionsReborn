"""Apply the US v2.00 menu and party changes after EE translation."""
from pathlib import Path
import sys

base = Path(sys.argv[1])

# Bracket the US v2.00 level loader, including resumed translated calls.
loader = base / 'unit_0088.cpp'
src = loader.read_text()
if 'room::beginArea();' not in src:
    for pc, action in [('00322CD4','beginArea'),('003231D8','finishArea')]:
        label = 'L_'+pc+':\n'
        if src.count(label)!=1: raise SystemExit('Unexpected level loader '+pc)
        src=src.replace(label,label+'#if defined(_WIN32) || (defined(__linux__) && !defined(__EMSCRIPTEN__))\n    ps2::room::'+action+'();\n#endif\n')
    loader.write_text('#include "ps2/rta_room.hpp"\n'+src)

# Reuse the pause Load Game transition with an in-memory party snapshot.
# The native serializer and return label must match this translation.
if 'case 161u: goto L_00221914;' not in (base / 'unit_0048.cpp').read_text():
    raise SystemExit('Unexpected party serializer entry')
for number, hooks in {
    '0023': {'0018D9AC': 'rta_party.prepareLoad();'},
    '0046': {
        '002195C4': """if (rta_party.pending) {
        rta_party.serializing=true;
        set32(c.r[4],0); set32(c.r[5],0); set32(c.r[31],0x2195cc);
        if(depth < kMaxDepth) unit_0048(c,161u,depth+1u);
        else { c.pc=0x221914; return; }
        if(c.pc!=0x2195cc)return;
        goto L_002195CC;
    }""",
        '002195CC': """if (rta_party.serializing) {
        if (rta_party.change()) {
            st32(0x88d3a8,4);
            st32(0x879e08,ld32(0x506044));
            goto L_002197BC;
        }
        st32(0x88d3a0,0xffffffff);
        st8(0x4f8f28,0);
        goto L_00219A60;
    }"""
    }
}.items():
    f=base / ('unit_'+number+'.cpp')
    src=f.read_text()
    if 'ps2/rta_party.hpp' in src: continue
    for pc,stmt in hooks.items():
        label='L_'+pc+':\n'
        if src.count(label)!=1: raise SystemExit('Unexpected party translation '+pc)
        src=src.replace(label,label+'    '+stmt+'\n')
    f.write_text('#include "ps2/rta_party.hpp"\n'+src)

# Feed the original US name editor's keyboard register before its Backspace,
# Done and printable-character checks. The guest owns the length limit and validation.
editor = base / 'unit_004B.cpp'
src = editor.read_text()
if 'room::nextName(' not in src:
    label = 'L_0022C358:\n'
    if src.count(label)!=1 or 'L_0022C6DC:' not in src:
        raise SystemExit('Unexpected name editor translation')
    src=src.replace(label,label+'    if(auto key=room::nextName(ld8(0x8e2c01),frames_run())) st32(0x8e2c5c,key);\n')
    editor.write_text('#include "ps2/rta_room.hpp"\n#include "ps2/system.hpp"\n'+src)

menu = base / 'unit_0028.cpp'

code = menu.read_text()
if 'ps2/rta_options.hpp' not in code:
    for pc, statement in {
        '07C4':'rta_options.begin(c.r[6].w[0],0);',
        '0B44':'rta_options.label(c.r[17].w[0],c.r[29].w[0]+16);',
        '11F4':'rta_options.restore();',
        '01D0':'rta_options.begin(c.r[4].w[0],c.r[5].w[0]);',
        '0738':'set32(c.r[16],rta_options.finish(c.r[16].w[0]));',
    }.items():
        label='L_001A'+pc+':\n'
        if code.count(label)!=1:
            raise SystemExit('Unexpected menu translation '+pc)
        code=code.replace(label,label+'    '+statement+'\n')
    menu.write_text('#include "ps2/rta_options.hpp"\n'+code)

# Change the compiled constants, since writing the original instructions
# after static translation does not update the native projection routines.
for number, aspect_count, inverse_count in [(0x22,1,1),(0x25,0,1),(0x26,5,0),(0x6a,2,0),(0x30,0,0)]:
    unit = base / f'unit_{number:04X}.cpp'
    src = unit.read_text()
    if 'ps2/rta_aspect.hpp' in src:
        continue
    for hi,lo,count in [('3FAA',15728,aspect_count),('3F7F',65535,inverse_count)]:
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

def inject(label, snippet):
    key = 'L_00'+label+':\n'
    files = [p for p in base.glob('unit_*.cpp') if key.encode().rstrip() in p.read_bytes()]
    if len(files) != 1:
        raise SystemExit('Missing RTA hook '+label)
    path = files[0]
    src = path.read_text()
    marker = '// RTA '+label
    if marker not in src:
        if src.count(key) != 1:
            raise SystemExit('Ambiguous RTA hook '+label)
        path.write_text('#include "ps2/system.hpp"\n'+src.replace(key,key+marker+'\n'+snippet+'\n'))

# Replace only successful lookups of the English status messages. Leave failures actionable.
inject('173DA8', '''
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
inject('218FD8', '''
    {
        static std::uint64_t previous=0, start=0;
        const auto now=ps2::frames_run();
        const auto timer=c.r[19].w[0]+4604u;
        if (now<previous || now-previous>4 || ld32(timer)!=8u) start=now;
        previous=now;
        if (now-start>=60 && ld32(timer)==8u) st32(timer,0xfffffff0u);
    }''')
matches = [p for p in base.glob('unit_*.cpp') if b'L_0021C700:' in p.read_bytes()]
if len(matches) != 1:
    raise SystemExit('Unsupported save menu translation')
unit = matches[0]
# Also update previously generated two-step menus on incremental builds.
# Skip the highlight only during Yes/No. E510 resumes the panel background.
inject('21E4A8', '''    if (ld32(0x88d3a0u) == 3u && !rtaChoosingSlot)
        goto L_0021E510;''')
# The prompt reuses the new-save caption draw. In the slot list skip only
# that caption and resume the original row loop, preserving empty slots.
inject('21D9DC', '''    if (ld32(0x88d3a0u) == 3u && rtaChoosingSlot)
        goto L_0021D9FC;''')
text = unit.read_text()
if '// RTA two-step save' in text:
    sys.exit(0)
if '// RTA save prompt' in text:
    raise SystemExit('Regenerate the EE units before updating the old save prompt')

# Reset at browser initialization, not when returning from overwrite confirmation.
text = 'namespace { thread_local bool rtaChoosingSlot = false; }\n' + text
condition = 'ld32(0x88d3a0u) == 3u && !rtaChoosingSlot'
def hook(label, code):
    global text
    key = 'L_0021' + label + ':\n'
    if text.count(key) != 1:
        raise SystemExit('Missing save menu label '+label)
    text = text.replace(key,key+'    if ('+condition+') {\n'+code+'\n    }\n')

def string_at(offset, message):
    return f'''        constexpr char16_t prompt[] = u"{message}";
        const auto dest = c.r[29].w[0] + {offset}u;
        for (unsigned i=0; i<sizeof(prompt)/2; ++i) st16(dest+2*i,prompt[i]);
        set32(c.r[2],dest);'''

if text.count('L_0021C5D0:\n') != 1:
    raise SystemExit('Missing browser initialization')
text = text.replace('L_0021C5D0:\n','L_0021C5D0:\n    rtaChoosingSlot = false; // RTA two-step save\n')
# Use the two-button footer without changing any game slot indices.
hook('C700','''        c.r[16].sd[0] = 0x00420000;
        c.r[4].sd[0] = 0x00540000;
        goto RTA_footer;''')
line = next(line for line in text.splitlines() if 'static_cast<std::int32_t>(0x0021C740u)' in line)
text = text.replace(line,'RTA_footer:\n'+line)
hook('C740',string_at(16,'%c Yes     %c No'))
hook('C8B8','''        // Consume Yes here so the same input cannot also select or overwrite a slot.
        if (static_cast<std::int32_t>(ld32(c.r[17].w[0])) <= 0) goto L_0021CCCC;
        if ((c.r[21].w[0] & ld32(0x41bfbcu)) != 0) {
            rtaChoosingSlot = true;
            goto L_0021D5B4;
        }
        c.r[2].sd[0] = 0x00420000;
        goto L_0021CCA4;''')
hook('DC70','''        c.r[30].sd[0] = 0x00500000;
        set32(c.r[18],0x88d3b0u);
        c.r[2].sd[0] = 0x00890000;
        goto L_0021E2CC;''')
hook('D91C','''        set32(c.r[19],0u);
        set32(c.r[21],5u);
        goto L_0021D9DC;''')
hook('D9DC',string_at(16,'Save your progress?'))
hook('D9FC','''        goto L_0021DC6C;''')
start=text.index('L_0021D9DC:')
end=text.index('L_0021D9FC:',start)
block=text[start:end].replace('0u + 100u','0u + 210u').replace('c.r[5].w[0] + 128u','c.r[5].w[0] + 158u')
text=text[:start]+block+text[end:]
unit.write_text(text)
