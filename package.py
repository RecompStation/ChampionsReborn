from pathlib import Path
import re
import sys
import subprocess
import zipfile

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root/"engine/scripts"))
import rta_content
reference, pack, loader = rta_content.distribution(root/"Content")
files = (root / 'release-files.txt').read_text(encoding='utf-8').splitlines()
if len(files) != len(set(files)):
    raise ValueError('Duplicate release entry')
# Keep the checkout launcher independent of the fingerprint stamped for players.
launcher = root/'Launcher/release/ChampionsReborn.exe'
if not launcher.is_file() or launcher.resolve()!=launcher:
    raise ValueError('Build the release launcher with Release.ps1 first.')
if sys.platform == 'win32':
    subprocess.run([str(launcher), '--check-content', reference], check=True)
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
    if path.suffix.lower() in {
        '.iso', '.ps2', '.elf', '.state', '.sav', '.inputs', '.log', '.path', '.exe', '.dll'
    } or name.startswith(('engine/games/', 'engine/generated/', 'engine/build/', 'engine/tools/portable/')):
        raise ValueError(name)
components = {}
if sys.platform == "win32" and (root/"engine/tools/portable/env.ps1").is_file():
    subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command",
                    "$ErrorActionPreference='Stop'; . ./engine/tools/portable/env.ps1 -Quiet; "
                    "& ./engine/tools/portable/python/python.exe -I engine/scripts/rta_components.py package; exit $LASTEXITCODE"],
                   cwd=root, check=True)
    for name in ("eerecomp.exe", "vurecomp.exe", "libps2runtime.a", "manifest.json"):
        components["engine/prebuilt/win32/"+name] = root/"engine/build/package-win32"/name
out = root / 'Champions-Setup.zip'
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for name in files:
        if name == "engine/scripts/rta_content.py":
            z.writestr(name, loader)
        else:
            z.write(root / name, name)
    z.write(launcher, 'ChampionsReborn.exe')
    z.writestr("Content/Reborn.pak", pack)
    for name, path in components.items():
        z.write(path, name)
files.extend(["ChampionsReborn.exe","Content/Reborn.pak"])
files.extend(components)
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
