"""Small stdin/stdout adapter to the checkout's content compiler."""
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'engine/scripts'))
import rta_content as c


def enhancement_properties():
    # Both verified editions have identical bonuses. Editing also works before a first build.
    sys.path.insert(0,str(root/'ContentEditor'))
    import preview
    for profile in json.loads((root/'engine/profiles.json').read_bytes()):
        details = {}
        try:
            preview.read_catalogue(profile,details)
            return details
        except (OSError,ValueError):
            continue
    return {}


def armor_tiers():
    # Keep both stat bases per appearance. Circlets have their own 12 helmet models.
    slots = ('Chest','Boots','Gloves','Helmet','Leggings','Circlet')
    result = {}
    for family,(standard,cloth) in enumerate([
            (235,175),(259,195),(283,215),(529,450)],1):
        width = 5 if family==4 else 6
        for grade in range(4):
            for index,slot in enumerate(slots[:width]):
                info = dict(slot=slot,tier=f'Tier {family} Variant {grade+1}')
                result[c.BASES[standard+grade*width+index]] = dict(info,source='standard')
                if index<5:
                    result[c.BASES[cloth+grade*5+index]] = dict(info,source='cloth')
    return result


def icon_pixels(data):
    # ICONS.LMP stores even scanlines first, then odd. PAL has 25x36
    # visible pixels in a padded 32x40 transfer. Keep the game proportions.
    import struct
    if len(data)!=1616 or data[311]!=20:
        raise ValueError('Unexpected skill texture')
    w,h=struct.unpack_from('<HH',data)
    if (w,h) not in ((32,32),(25,36)) or struct.unpack_from('<H',data,352)[0]!=(0x8020 if h==32 else 0x8028):
        raise ValueError('Unexpected skill icon size')
    colors=[data[i:i+3]+bytes([min(255,data[i+3]*2)]) for i in range(224,288,4)]
    out=bytearray()
    for y in range(32):
        v=(2*y+1)*h//64
        start=368+16*(v//2+(h//2)*(v%2))
        for x in range(32):
            u=(2*x+1)*w//64
            index=(data[start+u//2]>>(4*(u%2)))&15
            out.extend(colors[index])
    return bytes(out)


def skill_icons():
    import base64
    import rta_assets
    icons={str(i):dict(name=name[2:-4]) for i,name in c.SKILL_ICONS.items()}
    for path in sorted((root/'isos').glob('*.iso')):
        try:
            disc=rta_assets.Disc(path)
            with disc.file:
                entries=disc.entries('icons.lmp')
                textures=[disc.read(*entries[name]) for name in c.SKILL_ICONS.values()]
            for item,pixels in zip(icons.values(),[base64.b64encode(icon_pixels(t)).decode() for t in textures]):
                item['pixels']=pixels
            break
        except (OSError,ValueError,KeyError):
            continue
    return icons


def skill_text(disc):
    import re
    data=disc.read(*disc.files['bg/data/gtext.lmp'])
    # Keys are padded ASCII. Each English value starts on a UTF-16 boundary.
    values={}
    for m in re.finditer(rb'(?<=\0)([a-zA-Z0-9_]+)\0{1,2}(?=[^\0]\0)',data):
        a=m.end()
        if not a%2:
            values[m[1].decode().lower()]=data[a:a+2000].decode('utf-16le','ignore').split('\0')[0]
    return values


def native_columns():
    import struct
    for name,table in [('rta',0x41b170),('rta-eu-101',0x41ca70)]:
        path=root/'engine/games'/name/'explore_ram.bin'
        if not path.is_file():continue
        with path.open('rb') as f:
            result={}
            for i in sorted(set(c.NATIVE_SKILLS)|c.FIXED_SKILLS):
                f.seek(table+4*i)
                at=struct.unpack('<I',f.read(4))[0]
                if not 0x600000<=at<0x800000:continue
                f.seek(at+14)
                data=f.read(42)
                result[str(i)]=[dict(index=k,base=struct.unpack_from('<h',data,10+2*k)[0],
                    growth100=round(struct.unpack_from('<f',data,22+4*k)[0]*100))
                    for k in range(5) if struct.unpack_from('<h',data,2*k)[0]]
            return result
    return {}


def tree_catalogue():
    import rta_assets
    text={}
    for path in sorted((root/'isos').glob('*.iso')):
        try:
            disc=rta_assets.Disc(path)
            with disc.file:text=skill_text(disc)
            if text.get('blunt_name'):break
        except (OSError,KeyError,ValueError):
            continue
    result={}
    for j,(job,nodes) in enumerate(c.trees.TREES.items()):
        result[job]=[]
        for i,(sid,spell,x,y,parent,key) in enumerate(nodes):
            k=key.lower()
            title=text.get(k+'_name') or text.get(k) or {'bindwound':'Bind Wound','dualwield':'Dual Wield',
                'meditation':'Concentration','blunt':'Blunt Weapons'}.get(k,key)
            desc=text.get(k+'_desc') or text.get(k+'desc') or text.get(k+'_desc1','')
            alt=text.get(k+'_desc2','')
            if alt:desc+=' '+alt
            cap=20 if spell else {131072:20,262144:20 if j==0 else 1,64:20 if j==0 else 5,16:5,512:5}[sid]
            result[job].append([sid,spell,x,y,parent,title,dict(level=c.trees.LEVELS[job][i],maxRank=cap,
                description=desc,warning=text.get(k+'_warn',''),source=job,spell=sid if spell else 1000+c.ABILITY_MASKS.index(sid),ref=230+j*20+i)])
    return result


# Model/texture and idle clips checked on both discs. These actors do not
# have a verified friendly constructor and cannot be put in a summon group.
CREATURE_PREVIEWS="amphian ant antqueen archer1 beetle bubonian cthulu cyclops cyclops2 dozekar drachnid droid froglock ghoul goblin g_spawn hag innoruuk kobold ldemon minotaur ogre orc raloszek rat rondo samurai sant scorpion sickcyc snobeast spider udk ulthork warboar wraith".split()


def catalogue():
    bases = {}
    for i, key in enumerate(c.BASES):
        family = c.family(i)
        if family:
            bases.setdefault(family, []).append(key)
    packs = {}
    content = root / 'Content'
    for path in [content/'Base', content/'Reborn', *(content/'Official').glob('*'), *(content/'Expansions').glob('*')]:
        if path.is_dir() and (path/'manifest.json').is_file():
            try:
                info = json.loads((path/'manifest.json').read_bytes())
                items = {x['id']: x['type'] for x in info['definitions'] if 'type' in x}
                packs[path.name.lower()] = dict(items=items, merchants=info.get('merchants', {}), skillTrees=info.get("skillTrees",{}),skills=info.get("skills",[]),skillSlots=[s['slot'] for s in info.get('skills',[])])
            except (ValueError, KeyError, TypeError):
                pass  # Validation reports malformed installed packs separately.
    stacks = {c.family(i):c.stack_size(i) for i in range(len(c.BASES)) if c.stack_size(i)>1}
    return dict(creaturePreviews=CREATURE_PREVIEWS,nativeColumns=native_columns(),effectEvents=c.EFFECT_EVENTS,effectKinds=list(c.EFFECT_RULES),effectRules=c.EFFECT_RULES,nativeSkills=c.NATIVE_SKILLS,skillTrees=tree_catalogue(),slotEnd=c.trees.SKILL_END,treeRows=c.trees.AUTO_Y,treeMaxY=c.trees.MAX_Y,skillIcons=skill_icons(),skillChoices=c.SKILL_CHOICES,skillNumbers=c.SKILL_NUMBERS,bases=bases, stacks=stacks, enhancements=enhancement_properties(),armor=armor_tiers(),
                shops=c.SHOPS, stats=list(c.STATS), tiers=list(c.TIERS),
                requirements=list(c.REQUIRE), elements=list(c.ELEMENTS), packs=packs)


def check_build(sources):
    c.require(len(sources) <= 32, 'Too many content packs')
    blob = c.compile_packs(sources.items())
    c.validate_gameplay(c.split_names(blob)[0])
    c.require(c.decode_pack(c.encode_pack(blob)) == blob, 'Gameplay pack round trip failed')
    return blob


def validate(data, action='validate', content=None):
    content=content or root/'Content'
    pack = json.loads(data.decode('utf-8-sig'), object_pairs_hook=c.unique)
    key = pack['id']
    c.require(c.valid(key), 'Use a lowercase pack ID, starting with a letter (31 characters max).')
    c.require(len(data) <= 131072, 'Manifest exceeds 128 KiB.')
    sources = dict(c.inputs(content,'rta'))
    names = [name for name in sources if name.lower() == key]
    sources[names[0] if names else key] = data
    blob=check_build(sources)
    bundled=dict(c.inputs(content,'rta',bundled=True))
    installed=next((name for name in bundled if name.lower()==key),None)
    result=dict(hash=c.gameplay_hash(blob), size=len(blob))
    if action in ('promote','demote'):
        c.require(key not in ('base','reborn') and len(names)==1 and
                  (installed is None)==(action=='promote'), 'Pack location changed. Reopen the manifest.')
        before=check_build(bundled)
        if action=='promote':
            bundled[key]=data
        else:
            del bundled[key]
        after=check_build(bundled)
        def identities(payload):
            return c.saved_items(c.split_names(payload)[0].decode('ascii'))
        result['compatible']=identities(before).items()<=identities(after).items()
    elif installed:
        bundled[installed]=data
        check_build(bundled)  # Official sources cannot depend on local tests.
    return result


if __name__ == '__main__':
    try:
        result = catalogue() if sys.argv[1] == 'catalogue' else validate(sys.stdin.buffer.read(),sys.argv[1])
    except Exception as exc:
        result = {'error': str(exc) or type(exc).__name__}
    print(json.dumps(result))
