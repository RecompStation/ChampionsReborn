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

def store(root, raw):
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if len(raw) != 8650752 or not raw.startswith(mc.MAGIC) or mc.check_card('RTA', raw, items):
            raise ValueError('Invalid save data')
        mc.make_card(time.localtime(), items=items)  # verify it can be loaded again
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
