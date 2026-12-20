from pathlib import Path
import re
import zipfile

root = Path(__file__).resolve().parent
files = (root / 'release-files.txt').read_text(encoding='utf-8').splitlines()
if len(files) != len(set(files)):
    raise ValueError('Duplicate release entry')
files.append('ChampionsReborn.exe')
# Match the Linux package. Never bundle credentials or query tokens.
config = root / 'rooms.url.txt'
if config.exists():
    if config.is_symlink() or not re.fullmatch(r'wss://[A-Za-z0-9.-]+(?::[0-9]+)?/rooms', config.read_text(encoding='utf-8-sig').strip()):
        raise ValueError('Expected one public wss://hostname/rooms URL')
    files.append(config.name)
for name in files:
    path = (root / name).resolve()
    if not path.is_file() or path.relative_to(root).as_posix() != name:
        raise ValueError(name)
    if name != 'ChampionsReborn.exe' and (path.suffix.lower() in {
        '.iso', '.ps2', '.elf', '.state', '.sav', '.inputs', '.log', '.path', '.exe', '.dll'
    } or name.startswith(('engine/games/', 'engine/generated/', 'engine/build/', 'engine/tools/portable/'))):
        raise ValueError(name)
out = root / 'Champions-Setup.zip'
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for name in files:
        z.write(root / name, name)
with zipfile.ZipFile(out) as z:
    if z.testzip() or z.namelist() != files:
        raise RuntimeError('Setup archive verification failed')
print(len(files), 'files verified')

# A different artifact for operators. Never copy deployment secrets or builds.
if (root / 'Rooms').is_dir():
    server = ['Rooms.csproj', 'Program.cs', 'Dockerfile', 'compose.yaml', 'Caddyfile', 'README.md']
    archive = root / 'Champions-Rooms.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as z:
        for name in server:
            path = root / 'Rooms' / name
            if path.resolve() != path:
                raise ValueError(name)
            z.write(path, name)
    with zipfile.ZipFile(archive) as z:
        if z.testzip() or z.namelist() != server:
            raise RuntimeError('Rooms archive verification failed')
    print(len(server), 'room service files verified')
