"""Four-disc preview checks. Arguments: US and EU Campaigns directories, then both RTA ISOs."""
from contextlib import closing
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import con_scene as scene


def check(folder, roots, hosts):
    exe = scene.assets.compile_viewer(folder, False)
    engine = scene.assets.ENGINE
    travel = folder/("travel.exe" if os.name=="nt" else "travel")
    compiler = (engine/"tools/portable/llvm-mingw/bin/clang++.exe" if os.name=="nt"
                else os.environ.get("CXX","c++"))
    command = [compiler,"-std=c++20","-O2","-I",engine/"runtime/include",
               engine/"tests/con_travel.cpp","-o",travel]
    if os.name=="nt":
        command.append("-static")
    subprocess.run(command,check=True)
    binary = folder/"scene.bin"
    ppm = folder/"frame.ppm"

    def render(frame):
        subprocess.run([exe, binary, str(frame), "0.2", "0.9", "1", ppm], check=True)
        image = ppm.read_bytes()
        assert len(image) == 768*768*3+15 and len(set(image[15:])) > 128
        return hashlib.sha256(image).digest()

    donors = set()
    for root in roots:
        with closing(scene.Donor(root)) as donor:
            region = donor.index["profile"]
            donors.add(region)
            variants = set()
            for variant in range(4):
                with binary.open("wb") as out:
                    scene.assets.build(donor, "world/battle1", out, vq=True, bank_variant=(4142,variant))
                variants.add(render(0))
            assert len(variants)>1, "Grouped variants produced identical views"
            with binary.open("r+b") as stream:
                stream.truncate(100)
            assert subprocess.run([exe, binary], stderr=subprocess.PIPE).returncode==1
        profiles = set()
        for index, host in enumerate(hosts):
            profile, groups, count = scene.export(root, host, binary)
            profiles.add(profile)
            assert (groups, count)==(18,103)
            assert render(0) != render(17), "Expected animated scene"
            seeds = [(0,0x133)[index]]
            if region=="con-us":
                seeds.append((0x11,0x22)[index])
            for seed in seeds:
                scene.prepare_walk(root,host,folder,seed)
                subprocess.run([travel],cwd=folder,check=True,timeout=90)
        assert profiles=={"rta","rta-eu-101"}
    assert donors=={"con-us","con-eu"}


if __name__=="__main__":
    if len(sys.argv)!=5:
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as folder:
        check(Path(folder), list(map(Path,sys.argv[1:3])), list(map(Path,sys.argv[3:])))
