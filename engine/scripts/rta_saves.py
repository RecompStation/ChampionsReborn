"""Convert the running game's page stream to atomic generations of individual save files."""
import os, sys, time, json, contextlib, re, shutil, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import mcformat as mc
import rta_content

# Container format only. Guest slot bytes and disc-specific filenames stay intact.
FORMAT = b'1'
BACKUP = 'before-v1'


def generation_format(directory):
    try:
        with (directory / 'format').open('rb') as stream:
            if stream.read(2) != FORMAT:
                raise ValueError('Unsupported save format. Update Champions Reborn before loading or saving.')
    except FileNotFoundError:
        return 0  # original unversioned index.json
    return 1


def load(root, generation=None, *, prefix=False):
    index = root / 'current'
    items = []
    if generation is not None or index.exists():
        version = generation if generation is not None else index.read_text().strip()
        if not version.isdigit():
            raise ValueError('Bad generation')
        directory = root / version
        # A manual reset can leave only the pointer behind. Never silently
        # replace a damaged generation or ignore surviving backups.
        try:
            directory.lstat()
        except FileNotFoundError:
            if generation is not None or any(p.name.isdigit() for p in root.iterdir()):
                raise
            return mc.make_card(time.localtime(), items=[], prefix=prefix)
        generation_format(directory)
        rta_content.validate(directory, os.environ.get("RTA_CONTENT_HASH",""))
        for i, (kind, name, size) in enumerate(json.loads((directory / 'index.json').read_text())):
            if kind == 'folder':
                items.append((kind, name))
            elif kind == 'file':
                data = (directory / f'{i:03}.sav').read_bytes()
                if len(data) != size:
                    raise ValueError('Incomplete save')
                items.append((kind, name, data))
            else:
                raise ValueError('Invalid save')
    return mc.make_card(time.localtime(), items=items, prefix=prefix)

def recover_copy(root, generation, destination):
    """Validate a retained generation and publish in a new, private directory."""
    if not re.fullmatch(r'[0-9]{19}', generation):
        raise ValueError('Expected a numbered save generation')
    if destination.resolve().is_relative_to(root.resolve()):
        raise ValueError('Recovery must be outside the original progress directory')
    raw = load(root, generation)
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if mc.check_card('RTA', raw, items) or not items:
            raise ValueError('Empty or invalid save generation')
    check_slots(None, items)
    destination.mkdir(mode=0o700, exist_ok=False)
    return publish(destination, items)


def check_slots(root, items):
    # A valid filesystem can still contain an allocated slot whose character
    # pages were never written. Do not publish that as a new save. Allow an
    # unchanged pre-existing broken slot so other slots can still be saved.
    for kind, name, *payload in items:
        if kind != 'file' or not re.search(r'_slot[0-4]$', name):
            continue
        data = payload[0]
        if len(data) == 0x4bc78 and data[0x68:0x6c] != b'\xff' * 4 and data[0x31c:0x320] != b'\xff' * 4:
            continue
        if root is None:
            raise ValueError('Incomplete character slot')
        pointer = root / 'current'
        version = pointer.read_text().strip() if pointer.is_file() else ''
        folder = root / version
        if version.isdigit() and (folder / 'index.json').is_file():
            manifest = json.loads((folder / 'index.json').read_text())
            if any(path == name and (folder / f'{i:03}.sav').read_bytes() == data
                   for i, (_, path, _) in enumerate(manifest)):
                continue
        raise ValueError('Incomplete character slot, keeping previous progress')


def merge_completion(items, completion):
    # Only the verified USA online build emits this trailer. Never use its
    # settings to replace existing local options or any character slot.
    if len(completion) != 1 + 0x2f8 or not completion[0] or completion[0] & ~0x38:
        raise ValueError('Invalid campaign completion')
    mask = completion[0]
    folder = '/BASLUS-20973'
    config = folder + folder
    for i, item in enumerate(items):
        if item[1] == config:
            if item[0] != 'file' or len(item[2]) != 0x2f8:
                raise ValueError('Invalid campaign settings')
            data = item[2]
            items[i] = ('file', config, bytes([data[0] | mask]) + data[1:])
            return
    if ('folder', folder) not in items:
        items.append(('folder', folder))
    # A first-time guest may have no card files. Seed local settings, with
    # only the earned completion flags in the progress word.
    items.append(('file', config, mask.to_bytes(4, 'little') + completion[5:]))


def durable_file(path, payload):
    with path.open("xb") as stream:
        stream.write(payload)
        stream.flush()
        os.fsync(stream.fileno())


def sync_folder(path):
    if os.name == "posix":
        # Some removable filesystems cannot sync directory handles.
        with contextlib.suppress(OSError):
            fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)


def migrate_original(root, destination, digest):
    """Explicit one-way copy. Never modify, merge or overwrite progression."""
    if os.environ.get('RTA_CONTENT_HASH'):
        raise ValueError("Expected an Original save source")
    extension = rta_content.extension(digest)
    version = (root/'current').read_text().strip()
    if not re.fullmatch('[0-9]{19}', version) or destination.resolve().is_relative_to(root.resolve()):
        raise ValueError('Invalid migration paths or generation')
    raw = load(root, version)
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if mc.check_card('RTA', raw, items) or not items:
            raise ValueError('Empty or invalid save generation')
    check_slots(None, items)
    destination.mkdir(mode=0o700, parents=True, exist_ok=False)
    return publish(destination, items, migration=extension)


def publish(root, items, *, migration=None):
    root.mkdir(parents=True, exist_ok=True)
    if migration and (root/'current').exists():
        raise ValueError("Migration requires fresh progression")
    previous = None
    if (root / 'current').exists():
        current = (root / 'current').read_text().strip()
        if not re.fullmatch(r'[0-9]{19}', current):
            raise ValueError('Bad generation')
        rta_content.validate(root/current, os.environ.get("RTA_CONTENT_HASH",""))
        if generation_format(root / current) == 0:
            # Validate the original before converting on the first successful write.
            # A reset with no surviving generations is still a fresh card.
            load(root, prefix=True)
            if (root / current).is_dir():
                previous = current
    version = str(time.time_ns())
    # A failed write must never leave a partial numbered generation.
    with tempfile.TemporaryDirectory(prefix=".saving-", dir=root) as temp:
        stage = Path(temp)
        folder = stage / version
        folder.mkdir()
        manifest = []
        for i, (kind, name, *data) in enumerate(items):
            if data:
                durable_file(folder / f'{i:03}.sav', data[0])
            manifest.append([kind, name, len(data[0]) if data else 0])
        durable_file(folder / 'index.json', json.dumps(manifest, indent=2).encode())
        digest = os.environ.get("RTA_CONTENT_HASH")
        if digest or migration:
            payload = migration or rta_content.extension(digest)
            durable_file(folder / 'content.json', json.dumps(payload).encode())
        durable_file(folder / 'format', FORMAT)
        durable_file(stage / 'pointer', version.encode())
        if previous:
            durable_file(stage / BACKUP, previous.encode())
            (stage / BACKUP).replace(root / BACKUP)
        sync_folder(folder)
        folder.rename(root / version)
        sync_folder(root)
        (stage / 'pointer').replace(root / 'current')
        sync_folder(root)
    return version


def store(root, raw, completion=None):
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if len(raw) != 8650752 or not raw.startswith(mc.MAGIC) or mc.check_card('RTA', raw, items):
            raise ValueError('Invalid save data')
        if completion is not None:
            merge_completion(items, completion)
        mc.make_card(time.localtime(), items=items)  # verify it can be loaded again
    check_slots(root, items)
    version = publish(root, items)
    older = sorted(p for p in root.iterdir() if re.fullmatch(r'[0-9]{19}',p.name) and p.name != version and (p/'index.json').is_file())
    pinned = (root / BACKUP).read_text().strip() if (root / BACKUP).is_file() else None
    for p in older[:-9]:
        if p.name == pinned:
            continue
        if not p.is_symlink() and (os.name != 'nt' or not p.is_junction()):
            shutil.rmtree(p, ignore_errors=True)

if __name__ == '__main__':
    root = Path(os.environ['RTA_SAVES'])
    if sys.argv[1] == 'load':
        sys.stdout.buffer.write(load(root))
    elif sys.argv[1] == 'load-prefix':
        data = load(root, prefix=True)
        sys.stdout.buffer.write((len(data) // mc.RAW_PAGE).to_bytes(2, 'little'))
        sys.stdout.buffer.write(data)
    elif sys.argv[1] == 'migrate-copy' and len(sys.argv) == 4:
        print(migrate_original(root, Path(sys.argv[2]), sys.argv[3]))
    elif sys.argv[1] == 'recover-copy' and len(sys.argv) == 4:
        print(recover_copy(root, sys.argv[2], Path(sys.argv[3])))
    elif sys.argv[1] == 'store-completion':
        store(root, sys.stdin.buffer.read(8650752), sys.stdin.buffer.read())
    elif sys.argv[1] == 'store':
        store(root, sys.stdin.buffer.read())
    else:
        raise ValueError('Invalid save operation')
