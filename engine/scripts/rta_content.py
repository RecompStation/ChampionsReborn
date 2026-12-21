"""Compile bounded declarative gameplay packs. Original never reads packs."""
import hashlib
import json
from pathlib import Path
import re
import tempfile
import sys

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


def inputs(root, game):
    require(game in GAMES, 'Unsupported disc for Reborn gameplay')
    paths = [root/'Base', root/'Reborn']
    expansions = root/'Expansions'
    if expansions.exists():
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


def prepare(root, game, progress, binary=None):
    if binary:
        import mmap
        with binary.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as image:
            require(image.find(b"RTA_CONTENT_V1") >= 0, 'Rebuild this ISO once for Reborn gameplay.')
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
                    return checked(progress, digest, cached)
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
    return checked(progress, digest, blob)


def checked(progress, digest, blob):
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
        print(*prepare(Path(sys.argv[1]),sys.argv[2],Path(sys.argv[3]),Path(sys.argv[4])))
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
