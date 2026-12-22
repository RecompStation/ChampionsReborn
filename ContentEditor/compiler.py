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
    for family,(title,standard,cloth) in enumerate([
            ('Leather',235,175),('Chain',259,195),('Plate',283,215),('Champion',529,450)],1):
        width = 5 if family==4 else 6
        for grade in range(4):
            for index,slot in enumerate(slots[:width]):
                info = dict(slot=slot,tier=f'{title} {grade+1}',cloth=f'Cloth {family} · {grade+1}')
                result[c.BASES[standard+grade*width+index]] = dict(info,source='standard')
                if index<5:
                    result[c.BASES[cloth+grade*5+index]] = dict(info,source='cloth')
    return result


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
                packs[path.name.lower()] = dict(items=items, merchants=info.get('merchants', {}))
            except (ValueError, KeyError, TypeError):
                pass  # Validation reports malformed installed packs separately.
    stacks = {c.family(i):c.stack_size(i) for i in range(len(c.BASES)) if c.stack_size(i)>1}
    return dict(bases=bases, stacks=stacks, enhancements=enhancement_properties(),armor=armor_tiers(),
                shops=c.SHOPS, stats=list(c.STATS), tiers=list(c.TIERS),
                requirements=list(c.REQUIRE), elements=list(c.ELEMENTS), packs=packs)


def check_build(sources):
    c.require(len(sources) <= 32, 'Too many content packs')
    blob = c.compile_packs(sources.items())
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
