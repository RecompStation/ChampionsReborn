"""Compare native terrain topology with the reference importer per ISO."""
from pathlib import Path
import os
import subprocess
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_assets
import rta_profile

def check(executable, iso):
    game=rta_profile.identify(iso)["game"]
    folder=Path(__file__).resolve().parents[1]/"games"/game
    d=rta_assets.Disc(iso)
    expected={}
    try:
        select=d.entries("select.lmp")
        # Dark Elf beard 4 shares both geometry and the old middle TEX sample.
        hair=[]
        for style in ("hef_hair2", "dem_beard4"):
            hair.extend(["--hair", select[style+"a.vif"][0], *(select[f"{style}{t}.tex"][0] for t in "abc")])
        for file in d.files:
            if not file.endswith(".tex"):
                continue
            name=Path(file).stem
            archive=file[:-4]+".gob/"+name+".lmp"
            if archive not in d.archives:
                continue
            at,n=d.archives[archive]
            w=d.world(name)
            key=at+d.read(at,n).index(w)
            counts={}
            total=0
            for s,e,p,*_ in rta_assets.records(w):
                if not p[1]:
                    continue
                if (s,e) not in counts:
                    counts[s,e]=sum(len(strip["triangles"]) for strip in rta_assets.packets(w,s,e))
                total+=counts[s,e]
            if total:
                expected[key]=(name,total)
    finally:
        d.file.close()
    result=subprocess.check_output([executable,folder,iso,*map(str,hair),*map(str,expected)],text=True,
                                   env=dict(os.environ,RTA_TERRAIN_PASS="native-only"))
    signatures={}
    failed=[]
    for line in result.splitlines():
        key,count,missing,materials,signature,bindings=map(int,line.split())
        name,want=expected.pop(key)
        signatures[name]=(signature,materials,bindings)
        if count!=want or missing or not materials:
            failed.append((name,want,count,missing))
    print(game,len(result.splitlines()),"levels checked",failed,expected,flush=True)
    assert not failed and not expected and signatures
    return game,signatures

if __name__=="__main__":
    if len(sys.argv)<3:
        sys.exit("Pass the rta_terrain executable and one or more built ISO paths")
    imports = dict(check(Path(sys.argv[1]).resolve(), Path(name)) for name in sys.argv[2:])
    if "rta" in imports and "rta-eu-101" in imports:
        us, eu = imports["rta"], imports["rta-eu-101"]
        assert us.keys() == eu.keys(), us.keys() ^ eu.keys()
        for i, label in enumerate(("heightfields", "material counts", "terrain bindings and pixels")):
            differences = sorted(name for name in us if us[name][i] != eu[name][i])
            assert not differences, (label + " differ from USA 2.00", differences)
            print(len(us), "matching", label)
        print(sum(row[1] for row in us.values()), "materials per edition")
