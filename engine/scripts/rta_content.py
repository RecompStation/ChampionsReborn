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
PACK_LIMIT = HEADER.size + 64 * (ROW.size + 63) + 32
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


def compile_packs(sources):
    packs, rules = {}, {}
    for name, data in sources:
        pack = json.loads(data.decode('utf-8-sig'), object_pairs_hook=unique)
        require(type(pack) is dict and set(pack) == {'id','schema','version','requires','definitions','labels'}
                and number(pack['schema'], 1, 1), f'Invalid manifest schema in {name}')
        key = pack['id']
        require(valid(key) and key == name.lower() and key not in packs
                and number(pack['version'], 1, 65535), f'Invalid pack ID or version in {name}')
        require(type(pack['requires']) is dict and type(pack['definitions']) is list
                and type(pack['labels']) is dict, f'Invalid fields in {key}')
        packs[key] = pack
        for rule in pack['definitions']:
            require(type(rule) is dict and set(rule) == {'id','event','stat','add','basisPoints'}, 'Invalid modifier schema')
            uid = rule['id']
            require(isinstance(uid,str) and uid.startswith(key+'.') and valid(uid[len(key)+1:])
                    and uid not in rules and len(rules)<64, f'Invalid or duplicate modifier {uid}')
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
    # Wire version 1 defines pickup.gold only. Sorted IDs define evaluation order.
    payload = '1|' + ';'.join(f"{uid},{r['add']},{r['basisPoints']}" for uid,r in sorted(rules.items()))
    return payload.encode('ascii')


def encode_pack(blob):
    require(blob.startswith(b'1|'), 'Unknown gameplay format')
    rows = blob[2:].split(b';') if blob[2:] else []
    data = bytearray(HEADER.pack(b'CRPK', 1, len(rows)))
    for row in rows:
        name, add, points = row.split(b',')
        data += ROW.pack(len(name), int(add), int(points)) + name
    # The trailer detects accidental damage. Approval uses the separate build hash.
    return bytes(data) + hashlib.sha256(data).digest()


def decode_pack(raw):
    require(HEADER.size + 32 <= len(raw) <= PACK_LIMIT, REPAIR)
    data = raw[:-32]
    require(hashlib.sha256(data).digest() == raw[-32:], REPAIR)
    magic, version, count = HEADER.unpack_from(data)
    require(magic == b'CRPK' and version == 1 and count <= 64, REPAIR)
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
    require(offset == len(data), REPAIR)
    return b'1|' + b';'.join(rows)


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
            require(image.find(b"RTA_CONTENT_V1") >= 0, 'Rebuild this ISO once for Reborn gameplay.')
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
    require(re.fullmatch(rb'1\|[a-z0-9_,.;-]*', blob), 'Invalid gameplay cache')
    return digest, blob.decode('ascii')


def validate(directory, digest):
    path = directory/'content.json'
    if not digest and not path.exists():
        return
    require(digest and path.is_file() and path.stat().st_size<=256, 'Missing Reborn gameplay data')
    payload = json.loads(path.read_bytes(), object_pairs_hook=unique)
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
