"""Build a Linux setup with Unix permissions and LF scripts."""
import sys
import os
import tarfile
import re
import io
import json
import subprocess
from pathlib import Path

root = Path(__file__).resolve().parents[1]
OUTPUT = root/"engine/build/release-preview" if os.environ.get("CHAMPIONS_PREPARE_ONLY")=="1" else root
sys.path.insert(0, str(root/"engine/scripts"))
import rta_content
sys.path.insert(0, str(root/"Linux"))
from project_package import settings
project_files = settings(root)
reference, pack, loader = rta_content.distribution(root/"Content")
sources = (root / "Packaging/release-files.txt").read_text(encoding="utf-8").splitlines()
subprocess.run(["dotnet","publish",str(root/"Linux/Bridge.csproj"),"-c","Release","-r","linux-x64",
                "--self-contained","true","-p:PublishSingleFile=true","-p:EnableCompressionInSingleFile=true",
                f"-p:GameplayHash={reference}","-p:DebugType=None","-o",str(root/"Linux/bin/portable")],check=True)
assets=json.loads((root/"Linux/obj/project.assets.json").read_text(encoding="utf-8-sig"))
runtime="Microsoft.NETCore.App.Runtime.linux-x64"
version=next(dep["version"].strip("[]").split(",")[0] for dep in
             assets["project"]["frameworks"]["net10.0"]["downloadDependencies"] if dep["name"]==runtime)
package=next(Path(folder)/runtime.lower()/version for folder in assets["packageFolders"]
             if (Path(folder)/runtime.lower()/version).is_dir())
extra={"Linux/Bridge":root/"Linux/bin/portable/Bridge",
       "Linux/dotnet/LICENSE.TXT":package/"LICENSE.TXT",
       "Linux/dotnet/THIRD-PARTY-NOTICES.TXT":package/"THIRD-PARTY-NOTICES.TXT"}
if sys.platform == "linux":
    subprocess.run(["bash", "-ec", "source Linux/tools.sh; prepare_tools; "
                    "python3 -I engine/scripts/rta_components.py package"], cwd=root, check=True)
    for name in ("eerecomp", "vurecomp", "libps2runtime.a", "manifest.json"):
        extra["engine/prebuilt/linux/"+name] = root/"engine/build/package-linux"/name
names = ["VERSION","CHANGELOG.md","Linux/tools.sh","Linux/tools.lock", "Linux/updates.py", "LICENSE", "Launcher/OnlineRoom.cs", "Launcher/ConRegions.delta", "Linux/Bridge.csproj",
         "Linux/Bridge.cs", "Linux/launcher.py", "Linux/desktop.py", "Linux/README.md", "Linux/Champions.sh"]
names.extend(("Linux/scenery.py","Linux/patch_notes.py"))
names.extend(n for n in sources if n.startswith("Launcher/Art/") and n.endswith(".png"))
names.extend(n for n in sources if n.startswith("engine/") and not n.endswith((".cmd",".ps1",".bat")))
# Bundle only a plain public service address, never credentials or query tokens.
names.extend(project_files)
archive = OUTPUT/"Champions-Setup-Linux.tar.gz"
expected = []
with tarfile.open(archive,"w:gz") as out:
    entry = tarfile.TarInfo("Champions-Reborn/Content/Reborn.pak")
    entry.size = len(pack)
    expected.append(entry.name)
    out.addfile(entry, io.BytesIO(pack))
    for name,path in extra.items():
        data=path.read_bytes()
        if name=="Linux/Bridge" and not data.startswith(b"\x7fELF"):
            raise ValueError("Expected a Linux bridge")
        entry=tarfile.TarInfo("Champions-Reborn/"+name)
        expected.append(entry.name)
        entry.size=len(data)
        entry.mode=0o755 if path.name in {"Bridge","eerecomp","vurecomp"} else 0o644
        out.addfile(entry,io.BytesIO(data))
    for name in names:
        path = (root/name).resolve()
        if not path.is_file() or path.relative_to(root).as_posix()!=name or path.suffix.lower() in {
            ".iso",".bin",".elf",".state",".sav",".ps2",".inputs",".exe",".dll",".key",".log",".path"} or name.startswith(
            ("engine/games/","engine/build/","engine/generated/","engine/tools/portable/")):
            raise ValueError(name)
        destination = "Champions-Reborn/"+("Champions.sh" if name=="Linux/Champions.sh" else name)
        if destination in expected:
            raise ValueError(destination)
        expected.append(destination)
        data=loader if name=="engine/scripts/rta_content.py" else path.read_bytes()
        if path.suffix in {".py",".sh",".cs",".csproj",".md",".lock"}:
            data=data.replace(b"\r\n",b"\n")
        if name=="Linux/Champions.sh":
            data=data.replace(b'cd "$(dirname "$0")/.."',b'cd "$(dirname "$0")"')
        entry=tarfile.TarInfo(destination)
        entry.size=len(data)
        entry.mode=0o755 if path.suffix in {".sh",".py"} else 0o644
        out.addfile(entry,io.BytesIO(data))
with tarfile.open(archive) as check:
    if check.getnames()!=expected:
        raise ValueError("Archive contents mismatch")
    for member in check:
        data=check.extractfile(member).read()
        if member.name.endswith(".py"):
            compile(data,member.name,"exec")
print(archive.name,len(expected),"files verified")
