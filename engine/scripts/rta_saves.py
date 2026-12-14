"""Convert the running game's page stream to atomic generations of individual save files."""
import os, sys, time, json, contextlib, re, shutil
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import mcformat as mc

def load(root):
    index = root / 'current'
    items = []
    if index.exists():
        version = index.read_text().strip()
        if not version.isdigit():
            raise ValueError('Bad generation')
        directory = root / version
        # A manual reset can leave only the pointer behind. Never silently
        # replace a damaged generation or ignore surviving backups.
        try:
            directory.lstat()
        except FileNotFoundError:
            if any(p.name.isdigit() for p in root.iterdir()):
                raise
            return mc.make_card(time.localtime(), items=[])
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
    return mc.make_card(time.localtime(), items=items)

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
        pointer = root / 'current'
        version = pointer.read_text().strip() if pointer.is_file() else ''
        folder = root / version
        if version.isdigit() and (folder / 'index.json').is_file():
            manifest = json.loads((folder / 'index.json').read_text())
            if any(path == name and (folder / f'{i:03}.sav').read_bytes() == data
                   for i, (_, path, _) in enumerate(manifest)):
                continue
        raise ValueError('Incomplete character slot, keeping previous progress')


def store(root, raw):
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if len(raw) != 8650752 or not raw.startswith(mc.MAGIC) or mc.check_card('RTA', raw, items):
            raise ValueError('Invalid save data')
        mc.make_card(time.localtime(), items=items)  # verify it can be loaded again
    check_slots(root, items)
    version = str(time.time_ns())
    folder = root / version
    folder.mkdir(parents=True)
    manifest = []
    for i, (kind, name, *data) in enumerate(items):
        if data:
            (folder / f'{i:03}.sav').write_bytes(data[0])
        manifest.append([kind, name, len(data[0]) if data else 0])
    (folder / 'index.json').write_text(json.dumps(manifest, indent=2))
    (root / 'pending').write_text(version)
    (root / 'pending').replace(root / 'current')
    older = sorted(p for p in root.iterdir() if re.fullmatch(r'[0-9]{19}',p.name) and p.name != version and (p/'index.json').is_file())
    for p in older[:-9]:
        if not p.is_symlink() and (os.name != 'nt' or not p.is_junction()):
            shutil.rmtree(p, ignore_errors=True)

if __name__ == '__main__':
    root = Path(os.environ['RTA_SAVES'])
    if sys.argv[1] == 'load':
        sys.stdout.buffer.write(load(root))
    else:
        store(root, sys.stdin.buffer.read())
