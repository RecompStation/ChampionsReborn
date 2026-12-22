"""Compile bounded declarative gameplay packs. Original never reads packs."""
import hashlib
import json
from pathlib import Path
import re
import tempfile
import sys
import struct

# The packagers stamp player copies. A missing pack must never enable JSON fallback.
RELEASE_HASH = None
HEADER = struct.Struct("<4sHH")
ROW = struct.Struct("<Bhh")
WEAPON = struct.Struct("<BBBHHBBBB")
PRICE = struct.Struct("<I")
MAX_PRICE = 9_999_999
NATIVE_PRICE = 0xffffffff
SHOPS = ("hub","hub2","islgnome","stobonus")
OFFER = struct.Struct("<BBBB")
MAX_EXTRAS = 4
PACK_LIMIT = HEADER.size + 64 * (ROW.size + 63) + 32 + 1 + 32 * (WEAPON.size + PRICE.size + 56) + len(SHOPS)*MAX_EXTRAS*OFFER.size
TIERS = {'uncommon':1, 'rare':2, 'epic':3}
ELEMENTS = {'fire':21, 'cold':22, 'poison':23, 'shock':24}
# Only the first 45 catalogue entries are supported here. Index 10 is ammunition.
WEAPONS = ('shortbow longbow compbow darkwoodbow huntersbow recurvebow trueshotbow greatbow battlebow warbow '
           'arrows dagger dirk kris blade shortsword lightsword gladiussword longsword rapier scimitar shamshir '
           'falchion sword heavysword claymore broadsword flamberge bastardsword greatsword warsword twohandedsword '
           'cleaver hatchet handaxe lightaxe axe longaxe twinaxe largeaxe heavyaxe broadaxe battleaxe waraxe greataxe').split()
REPAIR = "Missing or damaged Reborn.pak. Restore Content/Reborn.pak from the same setup archive or reinstall."

GAMES = {'rta': '1DC268', 'rta-eu-101': '1DD008'}


def require(ok, why):
    if not ok:
        raise ValueError(why)


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), 'Duplicate JSON key')
    return obj


def number(n, low, high):
    return type(n) is int and low <= n <= high


def valid(name):
    return isinstance(name, str) and re.fullmatch('[a-z][a-z0-9_]{0,30}', name)


def inputs(root, game, *, bundled=False):
    require(game in GAMES, 'Unsupported disc for Reborn gameplay')
    paths = [root/'Base', root/'Reborn']
    expansions = root/'Expansions'
    if not bundled and expansions.exists():
        paths.extend(sorted(p for p in expansions.iterdir() if p.is_dir()))
    require(all(p.name == p.name.lower() for p in paths[2:]), 'Use lowercase expansion folders')
    require(len(paths) <= 32, 'Too many content packs')
    for folder in paths:
        path = folder/'manifest.json'
        require(path.stat().st_size <= 131072, 'Oversized manifest')
        yield folder.name, path.read_bytes()


def weapon_rows(items):
    seen, totals, result = set(), {}, []
    require(len(items)<=32, 'Too many weapons')
    for uid, values in sorted(items.items()):
        base, tier, loot, shop, damage, element, low, high, *prices = values
        require(not prices or (len(prices)==1 and number(prices[0],0,MAX_PRICE)),
                f'Invalid price for {uid}, expected integer gold from 0 to {MAX_PRICE}')
        require(re.fullmatch(r'[a-z][a-z0-9_]{0,30}\.[a-z][a-z0-9_]{0,23}', uid)
                and number(base,0,44) and base!=10 and number(tier,1,3)
                and number(loot,0,10000) and number(shop,0,10000) and (loot or shop)
                and number(damage,1,50) and number(element,21,24)
                and number(low,1,50) and number(high,low,50), f'Invalid weapon {uid}')
        signature = base, damage, element, low, high
        require(signature not in seen, f'Duplicate weapon effects for {uid}')
        seen.add(signature)
        a,b = totals.get(base,(0,0))
        require(max(a+loot,b+shop)<=10000, f'Roll weights exceed 100% for {uid}')
        totals[base] = a+loot,b+shop
        result.append(','.join([uid,*map(str,values)]))
    return ('|'+';'.join(result)).encode('ascii') if result else b''


def merchant_rows(offers, item_count):
    # Weapon indices address the canonical sorted registry only within this pack.
    totals = [0]*len(SHOPS)
    previous = (-1,-1)
    rows = []
    for shop,index,chance,quantity in offers:
        require(number(shop,0,len(SHOPS)-1) and number(index,0,item_count-1)
                and number(chance,1,100) and number(quantity,1,MAX_EXTRAS)
                and (shop,index)>previous, 'Invalid or duplicate merchant offer')
        totals[shop] += quantity
        require(totals[shop]<=MAX_EXTRAS, f'Too many extra weapons for {SHOPS[shop]}')
        previous = shop,index
        rows.append(f'{shop},{index},{chance},{quantity}')
    return ('|'+';'.join(rows)).encode('ascii') if rows else b''


def compile_packs(sources):
    packs, rules, items = {}, {}, {}
    for name, data in sources:
        pack = json.loads(data.decode('utf-8-sig'), object_pairs_hook=unique)
        require(type(pack) is dict and set(pack)-{'merchants'} == {'id','schema','version','requires','definitions','labels'}
                and number(pack['schema'], 1, 1), f'Invalid manifest schema in {name}')
        key = pack['id']
        require(valid(key) and key == name.lower() and key not in packs
                and number(pack['version'], 1, 65535), f'Invalid pack ID or version in {name}')
        require(type(pack['requires']) is dict and type(pack['definitions']) is list
                and type(pack['labels']) is dict, f'Invalid fields in {key}')
        packs[key] = pack
        for rule in pack['definitions']:
            if type(rule) is dict and rule.get('type')=='weapon':
                require(set(rule)-{'price'}=={'id','type','base','rarity','lootBP','shopBP','damage','element','min','max'},
                        'Invalid weapon schema')
                uid = rule['id']
                require(isinstance(uid,str) and uid.startswith(key+'.') and uid not in items and uid not in rules
                        and rule['base'] in WEAPONS and isinstance(rule['rarity'],str) and isinstance(rule['element'],str),
                        'Invalid or duplicate weapon')
                items[uid] = (WEAPONS.index(rule['base']), TIERS.get(rule['rarity']), rule['lootBP'],rule['shopBP'],
                              rule['damage'], ELEMENTS.get(rule['element']), rule['min'],rule['max'])
                if 'price' in rule:
                    items[uid] += (rule['price'],)
                continue
            require(type(rule) is dict and set(rule) == {'id','event','stat','add','basisPoints'}, 'Invalid modifier schema')
            uid = rule['id']
            require(isinstance(uid,str) and uid.startswith(key+'.') and valid(uid[len(key)+1:])
                    and uid not in rules and uid not in items and len(rules)<64, f'Invalid or duplicate modifier {uid}')
            require(rule['event']=='pickup' and rule['stat']=='gold'
                    and number(rule['add'], -10000, 10000) and number(rule['basisPoints'], -10000, 10000),
                    f'Unsupported event or modifier in {uid}')
            rules[uid] = rule
        for uid, labels in pack['labels'].items():
            require(uid.startswith(key+'.') and uid in rules and type(labels) is dict and 'en' in labels
                    and all(valid(lang) and isinstance(label,str) and 0<len(label)<=128 for lang,label in labels.items()),
                    f'Invalid localization for {uid}')
    done = set()
    def verify(key, stack):
        require(key not in stack, 'Cyclic pack dependency')
        if key in done:
            return
        for dep, version in packs[key]['requires'].items():
            require(dep in packs and number(version,1,65535) and packs[dep]['version']==version,
                    f'{key} requires {dep} version {version}')
            verify(dep, stack | {key})
        done.add(key)
    for key in packs:
        verify(key, set())
    # Retain the original modifier section and append sorted weapon definitions when present.
    payload = '1|' + ';'.join(f"{uid},{r['add']},{r['basisPoints']}" for uid,r in sorted(rules.items()))
    offers = []
    indices = {uid:i for i,uid in enumerate(sorted(items))}
    for key,pack in packs.items():
        shops = pack.get('merchants',{})
        require(type(shops) is dict and set(shops)<=set(SHOPS), f'Unknown merchant area in {key}')
        for area,entries in shops.items():
            require(type(entries) is list, f'Expected an offer list for {area}')
            for entry in entries:
                require(type(entry) is dict and set(entry)=={'item','chance','quantity'}
                        and isinstance(entry['item'],str) and entry['item'] in indices,
                        f'Invalid weapon offer in {key} for {area}')
                uid = entry['item']
                require(uid.startswith(key+'.') or uid.split('.')[0] in pack['requires'],
                        f'Missing pack dependency for {uid}')
                require(number(entry['chance'],1,100) and number(entry['quantity'],1,MAX_EXTRAS),
                        f'Invalid merchant chance or quantity for {uid}')
                offers.append((SHOPS.index(area),indices[uid],entry['chance'],entry['quantity']))
    return payload.encode('ascii') + weapon_rows(items) + merchant_rows(sorted(offers),len(items))


def encode_pack(blob):
    require(blob.startswith(b'1|'), 'Unknown gameplay format')
    modifiers, _, weapons = blob[2:].partition(b'|')
    weapons, _, offers = weapons.partition(b'|')
    rows = modifiers.split(b';') if modifiers else []
    # Keep existing unpriced content byte-identical, including its save fingerprint.
    priced = any(row.count(b',')==9 for row in weapons.split(b';'))
    version = 4 if priced else 3 if offers else 2 if weapons else 1
    data = bytearray(HEADER.pack(b'CRPK', version, len(rows)))
    for row in rows:
        name, add, points = row.split(b',')
        data += ROW.pack(len(name), int(add), int(points)) + name
    if weapons:
        entries = weapons.split(b';')
        data.append(len(entries))
        for entry in entries:
            name,*values = entry.split(b',')
            data += WEAPON.pack(len(name),*map(int,values[:8])) + name
            if priced:
                data += PRICE.pack(int(values[8]) if len(values)==9 else NATIVE_PRICE)
    if offers:
        for row in offers.split(b';'):
            data += OFFER.pack(*map(int,row.split(b',')))
    # The trailer detects accidental damage. Approval uses the separate build hash.
    return bytes(data) + hashlib.sha256(data).digest()


def decode_pack(raw):
    require(HEADER.size + 32 <= len(raw) <= PACK_LIMIT, REPAIR)
    data = raw[:-32]
    require(hashlib.sha256(data).digest() == raw[-32:], REPAIR)
    magic, version, count = HEADER.unpack_from(data)
    require(magic == b'CRPK' and version in (1,2,3,4) and count <= 64, REPAIR)
    offset, previous, rows = HEADER.size, b'', []
    for _ in range(count):
        require(offset + ROW.size <= len(data), REPAIR)
        length, add, points = ROW.unpack_from(data, offset)
        offset += ROW.size
        name = data[offset:offset+length]
        offset += length
        require(len(name) == length and previous < name and
                re.fullmatch(rb'[a-z][a-z0-9_]{0,30}\.[a-z][a-z0-9_]{0,30}', name)
                and abs(add) <= 10000 and abs(points) <= 10000, REPAIR)
        rows.append(b'%s,%d,%d' % (name, add, points))
        previous = name
    items = {}
    if version>=2:
        require(offset<len(data) and 1<=data[offset]<=32, REPAIR)
        previous = ''
        length = data[offset]
        offset += 1
        for _ in range(length):
            require(offset+WEAPON.size<=len(data), REPAIR)
            size,*values = WEAPON.unpack_from(data,offset)
            offset += WEAPON.size
            name = data[offset:offset+size].decode('ascii',errors='replace')
            require(name>previous and all(row.split(b',')[0]!=data[offset:offset+size] for row in rows), REPAIR)
            previous = name
            offset += size
            if version==4:
                require(offset+PRICE.size<=len(data), REPAIR)
                price, = PRICE.unpack_from(data,offset)
                offset += PRICE.size
                if price!=NATIVE_PRICE:
                    values.append(price)
            items[name] = values
    merchants = b''
    if version==4:
        require(any(len(values)==9 for values in items.values()), REPAIR)
    if version==3 or (version==4 and offset<len(data)):
        require(offset<len(data) and (len(data)-offset)%OFFER.size==0, REPAIR)
        merchants = merchant_rows(OFFER.iter_unpack(data[offset:]),len(items))
    else:
        require(offset == len(data), REPAIR)
    return b'1|' + b';'.join(rows) + weapon_rows(items) + merchants


def distribution(root):
    # Never promote a local test expansion into a release.
    blob = compile_packs(inputs(root, 'rta', bundled=True))
    pack = encode_pack(blob)
    require(decode_pack(pack) == blob, 'Content round trip failed')
    digest = hashlib.sha256(blob).hexdigest()
    source = Path(__file__).read_bytes()
    marker = b'RELEASE_HASH = ' + b'None'
    require(source.count(marker) == 1, 'Build releases from development sources')
    return digest, pack, source.replace(marker, b'RELEASE_HASH = ' + repr(digest).encode())


def launch(root, game, progress, binary, build_hash=None):
    if RELEASE_HASH and build_hash:
        require(RELEASE_HASH == build_hash, 'Reborn loader and launcher versions differ. Restore the matching setup files.')
    reference = RELEASE_HASH or build_hash or distribution(root)[0]
    digest, payload = prepare(root, game, progress, binary, reference=reference)
    return digest, payload, 'official' if digest == reference else 'modified'


def prepare(root, game, progress, binary=None, *, reference=None):
    require(game in GAMES, 'Unsupported disc for Reborn gameplay')
    if binary:
        import mmap
        with binary.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as image:
            require(image.find(b"RTA_CONTENT_V1") >= 0 and image.find(b"RTA_SHOPS_V2") >= 0, 'Rebuild this ISO once for Reborn gameplay.')
    if RELEASE_HASH is not None:
        try:
            with (root/'Reborn.pak').open('rb') as stream:
                blob = decode_pack(stream.read(PACK_LIMIT+1))
        except OSError as exc:
            raise ValueError(REPAIR) from exc
        return checked(progress, hashlib.sha256(blob).hexdigest(), blob, RELEASE_HASH)
    sources = list(inputs(root,game))
    # Include compiler code in the input key, but only compiled gameplay in
    # session/save identity. Different languages and line endings interoperate.
    key = hashlib.sha256(Path(__file__).read_bytes())
    for name, data in sources:
        key.update(name.encode() + b'\0' + hashlib.sha256(data).digest())
    cache = progress.parent/'ContentCache'
    cache.mkdir(parents=True, exist_ok=True)
    index = cache/'current'
    if index.is_file() and index.stat().st_size == 129:
        source, _, digest = index.read_bytes().decode('ascii',errors='replace').partition(':')
        if source == key.hexdigest() and re.fullmatch('[a-f0-9]{64}', digest):
            target = cache/(digest+'.bin')
            if target.is_file() and target.stat().st_size <= 8192:
                cached = target.read_bytes()
                if hashlib.sha256(cached).hexdigest() == digest:
                    return checked(progress, digest, cached, reference)
    blob = compile_packs(sources)
    digest = hashlib.sha256(blob).hexdigest()
    target = cache/(digest+'.bin')
    if not target.is_file() or target.stat().st_size!=len(blob) or target.read_bytes()!=blob:
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            temp = Path(tmp)/'pack'
            temp.write_bytes(blob)
            temp.replace(target)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        marker = Path(tmp)/'current'
        marker.write_bytes((key.hexdigest()+':'+digest).encode())
        marker.replace(index)
    return checked(progress, digest, blob, reference)


def checked(progress, digest, blob, reference):
    if reference and digest != reference:
        progress = progress.parent/'Modified'/digest/'Progress'
    if (progress/'current').exists():
        version = (progress/'current').read_text().strip()
        require(re.fullmatch('[0-9]{19}', version), 'Invalid Reborn save pointer')
        validate(progress/version, digest)
    require(re.fullmatch(rb'1\|[a-z0-9_,.;-]*(?:\|[a-z0-9_,.;]+(?:\|[0-9,;]+)?)?', blob), 'Invalid gameplay cache')
    return digest, blob.decode('ascii')


def validate(directory, digest):
    path = directory/'content.json'
    if not digest and not path.exists():
        return
    require(digest and path.is_file() and path.stat().st_size<=256, 'Missing Reborn gameplay data')
    payload = json.loads(path.read_bytes(), object_pairs_hook=unique)
    # Both official upgrades retain the preceding weapon identities. Only the
    # next successful save stamps the new fingerprint. Mods stay isolated.
    weapons = 'd675daba0a4bebcf35cbc047a9aea417cdcf755ca475fa97a1b80ea4ccd011a7'
    merchants = '64013d484d1dfa2dbfc4650427ed7e7e6e771ae5e6c12190773e71b2861b4d8e'
    if digest in (weapons, merchants) and payload == extension(hashlib.sha256(b'1|').hexdigest()):
        return
    if digest == merchants and payload == extension(weapons):
        return
    require(type(payload) is dict and number(payload.get("schema"),1,1) and payload==extension(digest),
            'Different Reborn gameplay data. Restore the matching content packs before playing.')


def extension(digest):
    require(re.fullmatch('[0-9a-f]{64}', digest), 'Invalid gameplay fingerprint')
    return {'schema':1, 'gameplay':digest}


if __name__ == '__main__':
    try:
        if len(sys.argv)==3 and sys.argv[1]=='--fingerprint':
            print(distribution(Path(sys.argv[2]))[0])
        else:
            print(*launch(Path(sys.argv[1]),sys.argv[2],Path(sys.argv[3]),Path(sys.argv[4]),
                          sys.argv[5] if len(sys.argv)>5 else None))
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
