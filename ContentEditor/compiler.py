"""Small stdin/stdout adapter to the checkout's content compiler."""
import json
import os
import shutil
import tempfile
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'engine/scripts'))
import rta_content as c
import rta_pack_art

default_content = root / 'Content'
# Keep UI fixtures independent of the author's installed expansions and skill IDs.
if __name__ == '__main__' and os.getenv("REBORN_EDITOR_SMOKE") == "1":
    fixture = tempfile.TemporaryDirectory()
    default_content = Path(fixture.name) / "Content"
    fixtures = root / "Tests/Fixtures"
    shutil.copytree(root / "Content/Base", default_content / "Base")
    shutil.copytree(fixtures / "Reborn", default_content / "Reborn")
    shutil.copytree(fixtures / "packs/nova", default_content / "Official/nova")
    shutil.copytree(fixtures / "packs", default_content / "Expansions/_samples")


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


from rta_equipment import skill_text


def native_columns():
    from rta_equipment import spell_columns
    return spell_columns("rta") or spell_columns("rta-eu-101")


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
    for j,job in enumerate(c.trees.CLASS_IDS):
        nodes=c.trees.TREES[job]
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


def samples(content):
    library = content/'Expansions'/'_samples'
    # A locally authored pack can be disabled and restored without a template.
    folders = {}
    for parent in (library, content/'Expansions', content/'DisabledSamples'):
        if c.linked(parent):
            continue
        for folder in sorted(parent.glob('*')):
            key = folder.name.replace('-', '_') if parent == library else folder.name
            if not c.valid(key) or key in ('base', 'reborn') or c.linked(folder) or not (folder/'manifest.json').is_file():
                continue
            folders.setdefault(key, folder.name)
    for key, name in sorted(folders.items()):
        active = content/'Expansions'/key
        parked = content/'DisabledSamples'/key
        yield dict(id=key, folder=name, enabled=(active/'manifest.json').is_file(),
                   saved=parked.exists(), official=(content/'Official'/key).exists())


def check_switch(entry, content, sources, details=None):
    """Preview the same checks that run immediately before the actual move."""
    key, enable = entry['id'], not entry['enabled']
    active = content/'Expansions'/key
    parked = content/'DisabledSamples'/key
    template = content/'Expansions'/'_samples'/entry['folder']
    source, target = (parked, active) if enable else (active, parked)
    fresh = enable and not entry['saved']
    if fresh:
        source = template
    manifest = source/'manifest.json'
    for path in (active.parent, parked.parent, active, parked, template, manifest):
        c.require(not c.linked(path), 'Cannot move linked sample paths.')
    c.require(not target.exists() or (target.is_dir() and not any(target.iterdir())),
              'Another copy already exists in ' + str(target))
    sources = sources.copy()
    if enable:
        c.require(manifest.stat().st_size <= 131072, 'This pack is too large (128 KiB maximum).')
        data = manifest.read_bytes()
        info = json.loads(data.decode('utf-8-sig'), object_pairs_hook=c.unique)
        c.require(info['id'] == key, 'Pack ID differs from folder.')
        c.require(key not in sources, 'A pack with this ID is already installed.')
        sources[key] = data
    else:
        data = sources.pop(key)
    if details is not None:
        try:
            pack = json.loads(data)
            if isinstance(pack, dict) and isinstance(pack.get('requires'), dict):
                details['requires'] = pack['requires']
                details['version'] = pack.get('version')
        except ValueError:
            pass  # An unreadable active pack can still be disabled.
    # Check the resulting set before moving any files, including dependents and slot conflicts.
    try:
        check_build(sources)
    except ValueError as exc:
        if enable and str(exc) == 'Duplicate skill slot or ID':
            for name, raw in sources.items():
                if name == key:
                    continue
                slots = {s['slot'] for s in json.loads(raw).get('skills', [])}
                for skill in info.get('skills', []):
                    if skill['slot'] in slots:
                        raise ValueError(f"Skill number {skill['slot']} is already used by {name}.") from exc
        raise
    return source, target, fresh


def test_packs(content):
    sources = dict(c.inputs(content, 'rta'))
    rows = list(samples(content))
    # The launcher uses the gameplay fingerprint, not the number of folders.
    # Art-only changes can share the standard library.
    result = dict(rows=rows)
    try:
        official = check_build(dict(c.inputs(content, 'rta', bundled=True)))
        result['modified'] = c.gameplay_hash(check_build(sources)) != c.gameplay_hash(official)
    except (ValueError, TypeError, KeyError, OSError, IndexError, AttributeError) as exc:
        result['problem'] = str(exc) or 'Check installed packs.'
    for row in rows:
        if row['official']:
            continue
        try:
            check_switch(row, content, sources, row)
        except (ValueError, TypeError, KeyError, OSError, IndexError, AttributeError) as exc:
            row['blocked'] = str(exc) or 'Check this pack before switching.'
    return result


def toggle_sample(request, content):
    key, enable = request['id'], request['enable']
    entry = next((row for row in samples(content) if row['id'] == key), None)
    c.require(entry and not entry['official'] and type(enable) is bool and entry['enabled'] != enable,
              'Pack status changed. Refresh Test packs.')
    source, target, fresh = check_switch(entry, content, dict(c.inputs(content, 'rta')))
    target.parent.mkdir(exist_ok=True)
    if fresh:
        template = source
        c.require(not any(c.linked(p) for p in template.rglob('*')), 'Linked sample asset.')
        staging = content/'DisabledSamples'
        staging.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=staging) as temp:
            source = Path(temp)/key
            shutil.copytree(template, source)
            if target.exists():
                target.rmdir()
            source.rename(target)
    else:
        if target.exists():
            target.rmdir()
        source.rename(target)
    return {}


def catalogue():
    bases = {}
    for i, key in enumerate(c.BASES):
        family = c.family(i)
        if family:
            bases.setdefault(family, []).append(key)
    packs = {}
    content = default_content
    for path in [content/'Base', content/'Reborn', *(content/'Official').glob('*'), *(content/'Expansions').glob('*')]:
        if path.is_dir() and (path/'manifest.json').is_file():
            try:
                info = json.loads((path/'manifest.json').read_bytes())
                items = {x['id']: x['type'] for x in info['definitions'] if 'type' in x}
                packs[path.name.lower()] = dict(items=items,gear=[x for x in info['definitions'] if x.get('type') in c.CLASS_GEAR or x.get('type')=='throwing weapon'],version=info['version'],classes=info.get("classes",[]),
                    specializations=info.get("specializations",[]), specializationLevel=info.get("specializationLevel"),
                    classOverrides=info.get('classOverrides',{}), bindings=info.get('bindings',{}),
                    merchants=info.get('merchants', {}), skillTrees=info.get("skillTrees",{}),skills=info.get("skills",[]),skillSlots=[s['slot'] for s in info.get('skills',[])])
            except (ValueError, KeyError, TypeError):
                pass  # Validation reports malformed installed packs separately.
    stacks = {c.family(i):c.stack_size(i) for i in range(len(c.BASES)) if c.stack_size(i)>1}
    return dict(samples=list(samples(default_content)),creatureStats=sorted(c.CREATURE_STATS),ruleFields=c.RULE_FIELDS,travelFields=c.TRAVEL_FIELDS,startGear=c.START_GEAR,classEnd=c.trees.CLASS_END,baseStats=c.BASE_STATS,creaturePreviews=CREATURE_PREVIEWS,nativeColumns=native_columns(),effectEvents=c.EFFECT_EVENTS,effectKinds=list(c.EFFECT_RULES),effectRules=c.EFFECT_RULES,nativeSkills=c.NATIVE_SKILLS,skillTrees=tree_catalogue(),slotEnd=c.trees.SKILL_END,treeRows=c.trees.AUTO_Y,treeMaxY=c.trees.MAX_Y,skillIcons=skill_icons(),skillChoices=c.SKILL_CHOICES,skillNumbers=c.SKILL_NUMBERS,bases=bases, stacks=stacks, enhancements=enhancement_properties(),armor=armor_tiers(),
                shops=c.SHOPS, stats=list(c.STATS), tiers=list(c.TIERS), rarityColors=c.RARITY_COLORS,
                requirements=list(c.REQUIRE), elements=list(c.ELEMENTS), packs=packs)


def check_build(sources):
    c.require(len(sources) <= 32, 'Too many content packs')
    blob = c.compile_packs(sources.items())
    c.validate_gameplay(c.split_names(blob)[0])
    c.require(c.decode_pack(c.encode_pack(blob)) == blob, 'Gameplay pack round trip failed')
    return blob


def skill_warnings(packs, current, issues=None):
    """Non-blocking authoring checks. Gameplay validity is enforced by check_build."""
    warnings=[]
    def warn(message):
        warnings.append(message)
        if issues is not None:
            issue = dict(message=message, page=page, key=record)
            if issue not in issues:
                issues.append(issue)
    classes=c.trees.class_map(packs)
    specs=c.trees.specialization_map(packs)
    bases={i:base for i,base in classes.values()}
    bases.update({i:key for key,(i,_) in specs.items()})
    permissions={p['id']:p.get('equipment',c.trees.CLASS_IDS.index(p['base'])) for pack in packs for p in pack.get('classes',[])}
    def flag(job,mask):
        if job in specs:job=specs[job][1]
        if job in classes:return classes[job][0] if mask&128 else permissions[job]
        return c.trees.CLASS_IDS.index(job)
    skills={s['slot']:s for pack in packs for s in pack.get('skills',[])}
    gear=[g for pack in packs for g in pack['definitions'] if g.get('type') in ('weapon','shield')]
    for s in current.get('skills',[]):
        page, record = 'Skills', s['id']
        name=s['displayName']
        if s['level']+s['maxRank']-1>60:
            warn(f"{name} reaches rank {61-s['level']} at level 60. Lower the unlock level or maximum rank.")
        if s.get('native') in (34,49,38,41,84,43,44,45,46,47,98,99):
            n=s['native']
            need=('a shield' if n in (34,49) else 'a two-handed mace or hammer' if n==38 else
                  'a melee weapon' if n in (41,84) else 'a throwing axe' if n in (98,99) else 'a bow and arrows')
            warn(f'{name} uses {need}. Check equipment access for each selected class.')
            if n in (34,49,43,44,45,46,47):
                shield=n in (34,49)
                matches=[g for g in gear if (g['type']=='shield' if shield else
                         g['type']=='weapon' and g['base'].endswith('bow'))]
                # A zero or missing mask delegates to the game. Only make a
                # definite exclusion claim for explicit, published flags.
                if matches and all(g.get('classMask') for g in matches):
                    missing=[job for job in c.trees.assignments(s['tree'],classes,specs)
                             if not any(g['classMask'] & (1<<flag(job,g['classMask'])) or flag(job,g['classMask']) in g.get('classSlots',[]) for g in matches)]
                    if missing:
                        category='shields' if shield else 'bows'
                        warn(f"{name} / {', '.join(missing)} excluded by all custom {category} in these packs. Original equipment may still work.")
        if s.get('native') in (40,91):
            warn(f"{name} needs "+('undead targets.' if s['native']==40 else 'nearby corpses.'))
        if s.get('template')=='fireRing' and s.get('status','none')=='none' and s.get('stacking','refresh')!='refresh':
            warn(name+' has stacking enabled without a status to stack.')
        seen=set()
        for effect in s.get('effects',[]):
            key=(effect['kind'],effect['event'])
            if key in seen:warn(f"{name} repeats {key[0]} on {key[1]}. Check for duplicate triggers.")
            if key[1]=='waveHit' and key[0]==s.get('status') and key[0] in ('burn','poison','slow','freeze'):
                warn(f"{name} applies {key[0]} through both delivery and wave hit. These share a timer.")
            seen.add(key)
        if any(('damageReduction',e) in seen and ('vulnerability',e) in seen for e in c.EFFECT_EVENTS):
            warn(name+' increases and reduces incoming damage on the same trigger.')
    # Propagate prerequisite levels through every branch including replacements,
    # native donors and links to skills supplied by another installed pack.
    required={}
    for j,i,x,y,p,*refs in sorted(c.trees.layout(packs),key=lambda row:row[3]):
        if j==7:continue  # Unassigned slot
        job=c.trees.CLASS_IDS[j] if j<7 else bases[j]
        if i in skills:
            level=skills[i]['level']
            label=skills[i]['displayName']
        else:
            source,index=divmod(i-230,20) if i>=230 else (j,i)
            origin=c.trees.CLASS_IDS[source] if source<7 else bases[source]
            level=c.trees.LEVELS[origin][index]
            label=c.trees.TREES[origin][index][5]
        if not refs and p>=2:refs=[p-2]
        if p==c.trees.GROUPED_PARENTS:
            groups={}
            for value in refs:
                g,k=divmod(value,c.trees.GROUP_STRIDE)
                groups.setdefault(g or -(k+1),[]).append(required[j,k])
            parent=max(min(levels) for levels in groups.values())
            refs=[value%c.trees.GROUP_STRIDE for value in refs]
        else:
            parent=(max if p==c.trees.ALL_PARENTS else min)((required[j,k] for k in refs),default=1)
        required[j,i]=max(level,parent)
        page, record = 'Trees', next((key for key,(slot,_) in classes.items() if slot==j),job)
        if parent>level and (i in skills or any(k in skills for k in refs) or job in current.get('skillTrees',{})):
            warn(f'{job} / {label} unlocks at level {level}, but its prerequisite path requires level {parent}.')
    return list(dict.fromkeys(warnings))


def validate(data, action='validate', content=None):
    content=content or default_content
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
    if action=='validate':
        result['issues']=[]
        result['warnings']=skill_warnings([json.loads(raw.decode('utf-8-sig')) for raw in sources.values()],pack,result['issues'])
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
        result['compatible']=c.compatible_items(identities(before),identities(after))
    elif installed:
        bundled[installed]=data
        check_build(bundled)  # Official sources cannot depend on local tests.
    return result


def rank_preview(request):
    s=request['skill']
    caster=request.get('caster',1)
    c.require(c.number(caster,1,60) and c.number(s['maxRank'],1,20),'Check the caster level and maximum rank.')
    fields=c.rank_fields(s)
    curves=s.get('progression',{})
    t=s['template']
    pets=s.get('companions',[])
    details=s.get('description','')
    line=s.get('rankDescription','')
    if not details:
        if pets:
            details=('Summons {creature} and {creature2} companions to fight alongside you.' if len(pets)==2
                     else 'Summons {creature} companions to fight alongside you.')
        elif t=='fireRing':
            verb=dict(ring='Release an expanding ring',cone='Strike in a cone',bolt='Launch a bolt',
                      chain='Chain attacks between enemies',cloud='Create a lingering cloud')[s.get('shape','ring')]
            status=s.get('status','none')
            details=verb+' dealing {element} damage.'+(' Can '+status+' enemies.' if status!='none' else '')
        elif t.startswith('passive'):details='Permanently increases an attribute while this skill is learned.'
        elif t=='trait':
            events=['while learned','after casting','on cast','when dealing damage','when taking damage','on spell contact','in a party aura']
            details='Passive effects '+', '.join(dict.fromkeys(events[c.EFFECT_EVENTS.index(e['event'])] for e in s.get('effects',[])))+'.'
    if t=='trait' and s.get('rules') and not s.get('effects'):
        if not s.get('description'):details='Passive combat rules while learned.'
        if not line:line=c.rule_summary(s)
    if not line:
        if len(pets)==2:line='{count} x {creature} Lv {level}, {count2} x {creature2} Lv {level2}.'
        elif pets:
            line='{count} x {creature} Lv {level}.'
            if pets[0]['creature']!=90:line+=' Enchant {enchant}%.'
        elif t.startswith('passive'):line='+{power} '+t[7:]+' while learned.'
        elif t=='trait':
            labels=['damage %','crit %','dodge %','guard %','leech %','heal','party heal','freeze','slow %','burn','poison','damage','vulnerability %','STR','INT','DEX','STA']
            line=', '.join('{effect'+str(i+1)+'} '+labels[list(c.EFFECT_RULES).index(e['kind'])] for i,e in enumerate(s.get('effects',[])))
        elif t=='fireRing' and (curves or s.get('shape','ring')!='ring' or s.get('element','fire')!='fire' or s.get('status','none')!='none'):
            shape=s.get('shape','ring')
            line='{power} {element} power, '+('{range}' if shape in ('bolt','chain') else '{radius}')+' ft {shape}.'
            if shape=='chain':line+=' Targets {targets}.'
            if shape=='cloud' or s.get('status','none')!='none':line+=' Duration {duration} ticks.'
            line+=' Mana {mana}.'
        elif curves:
            if t=='native':
                line=''.join('Stat '+str(col['index']+1)+' {stat'+str(col['index'])+'}. ' for col in s.get('columns',[]) if col['index']<4)
                if line:line+='Mana {mana}.'
            elif t=='riposte':line='Counterattack power {power}.'
            else:line={'heal':'Healing','fireWeapons':'Fire weapon','diseaseBolt':'Disease'}[t]+' power {power}. Mana {mana}.'
    result=dict(fields=fields,rows=[],details=details,line=line)
    try:c.rank_data(s)
    except (ValueError,TypeError,KeyError) as exc:
        result['problem']=str(exc)
        curves={}
    for n in range(1,s['maxRank']+1):
        row=dict(rank=n,maxRank=s['maxRank'],caster=caster,name=s['displayName'])
        if t=='fireRing':row.update(element=s.get('element','fire'),shape=s.get('shape','ring'))
        for k in fields:
            if k in s:row[k]=s[k]
            elif k in c.SKILL_NUMBERS:row[k]=c.SKILL_NUMBERS[k][2]
        if 'power' in fields:row['power']=s['power']+s['perRank']*(n-1)
        for col in s.get('columns',[]):
            if col['index']<4:row['stat'+str(col['index'])]=col['base']+((n-1)*col['growth100']+50)//100
        for i,rule in enumerate(s.get('rules',[])):
            row['rule'+str(i+1)]=rule.get('amount',20)+(n-1)*rule.get('growth',0)
        for i,e in enumerate(s.get('effects',[])):row['effect'+str(i+1)]=e['amount']+(n-1)*e['growth']
        for i,p in enumerate(pets):
            z='2' if i else ''
            for k in ('count','limit','seconds','health','damage','guard','size'):row[k+z]=p[k]
            creature=p['creature']
            row['creature'+z]='Skeleton Warrior' if creature==11 else 'Badger' if creature==90 else c.PET_NAMES[creature-101]
            row['level'+z]=[n+(0 if creature==90 else 12),caster,p['level']][p['scaling']]
            if creature!=90:row['enchant'+z]=5*n
        row.update({k:c.rank_value(rule,n,caster) for k,rule in curves.items()})
        result['rows'].append(row)
    result['tokens']=list(result['rows'][0])
    if not result.get('problem'):
        for row in result['rows']:
            if len(details.format_map(row))>159:result['problem']='Rendered details exceed 159 characters.'
            if len(line.format_map(row))>500:result['problem']='Rendered rank line exceeds 500 characters.'
    return result


if __name__ == '__main__':
    try:
        if sys.argv[1] == "sample":
            result = toggle_sample(json.load(sys.stdin), default_content)
        elif sys.argv[1] == "test-packs":
            result = test_packs(default_content)
        elif sys.argv[1] == "achievements":
            import rta_achievements
            rta_achievements.validate(json.load(sys.stdin))
            result = {}
        else:
            result = rta_pack_art.library(json.load(sys.stdin)) if sys.argv[1]=="library" else rta_pack_art.preview(json.load(sys.stdin)) if sys.argv[1]=='asset' else rank_preview(json.load(sys.stdin)) if sys.argv[1]=='ranks' else catalogue() if sys.argv[1] == 'catalogue' else validate(sys.stdin.buffer.read(),sys.argv[1])
    except Exception as exc:
        result = {'error': str(exc) or type(exc).__name__}
    print(json.dumps(result))
