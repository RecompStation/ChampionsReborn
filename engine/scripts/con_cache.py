"""Build once per verified host and donor pair. Play only reads published builds."""
import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import uuid

SCRIPTS=Path(__file__).resolve().parent
sys.path.insert(0,str(SCRIPTS))
import rta_campaigns as discs

CACHE=SCRIPTS.parent/"build"/"con-assets"


# Bump only when the on-disk result must change. Gameplay and renderer
# edits that consume the same files do not invalidate the campaign.
# Terrain changes also rebuild the room metadata that references its pages.
REVISIONS = {"terrain": 1, "speech": 1, "campaign": 1}
# Legacy builders verified against clean terrain and speech output for
# these specific pairs. Unknown builders must take the full upgrade path.
LEGACY = {
    ("rta","con-us","2133e63c106f3ff8b88d8d4d92c2659c785693a1476031eda03e811be0aa2245"),
    ("rta","con-eu","2d769dc81d9a6646d9cc207b9fd1cd7c1bbb76b973605c98b1afe34e4abe1bc2"),
}
REQUIRED = ("entry.bin","return.bin","campaign.txt","speech.bin","kelethin.caq","faydark.bin")


def inputs(root,iso,game):
    if game not in ("rta","rta-eu-101"):
        raise ValueError("Unsupported Return to Arms edition")
    donor,index=discs.load(root)
    language=root/"language.txt"
    code=language.read_text(encoding="ascii").strip() if language.exists() else "en"
    return dict(host=game,hostStamp=discs.stamp(iso),profile=index["profile"],
                disc=index["digest"],donorStamp=discs.stamp(donor),language=code,
                revisions=REVISIONS.copy())


def current(base):
    try:
        name=(base/"current").read_text(encoding="ascii")
        if re.fullmatch("[0-9a-f]{32}",name):
            return base/name
    except (OSError,UnicodeError):
        pass


def inventory(folder):
    return {p.name:[p.stat().st_size,p.stat().st_mtime_ns] for p in folder.iterdir()
            if p.name!="manifest.json" and p.is_file() and not p.is_symlink()}


@dataclass
class Check:
    folder: Path | None
    reason: str = ""
    reuse: tuple = ()
    speech_only: bool = False
    source: Path | None = None


def group(name):
    if name.endswith(".caq"):return "terrain"
    if name=="speech.bin":return "speech"
    return "campaign"


def inspect_build(base,key):
    folder=current(base)
    if not folder or folder.is_symlink():
        return Check(None,"No build for this RTA and CON edition pair.")
    try:
        info=json.loads((folder/"manifest.json").read_bytes())
        prev,files=info["inputs"],info["files"]
        if not isinstance(prev,dict) or not isinstance(files,dict) or not all(k in files for k in REQUIRED):
            return Check(None,"Incomplete CON manifest.")
        for field,label in (("host","RTA edition"),("hostStamp","RTA ISO"),
                            ("profile","CON edition"),("disc","CON disc"),("donorStamp","CON ISO")):
            if prev.get(field)!=key[field]:
                return Check(None,label+" changed since the last build.")
        versions=prev.get("revisions")
        if versions is None and (key["host"],key["profile"],prev.get("builder")) in LEGACY:
            versions={"terrain":1,"speech":1,"campaign":0}
        if not isinstance(versions,dict):
            return Check(None,"Older CON build needs a one-time compatibility update.")
        actual=inventory(folder)
    except (OSError,ValueError,KeyError,TypeError):
        return Check(None,"Missing or unreadable CON manifest.")
    changed={k for k,v in key["revisions"].items() if versions.get(k)!=v}
    reasons=[]
    if changed:
        reasons.append("Updated CON "+", ".join(sorted(changed))+" assets")
    if prev.get("language")!=key["language"]:
        changed.add("campaign")
        reasons.append("CON language changed")
    bad={n for n in files.keys()|actual.keys() if files.get(n)!=actual.get(n) or not actual.get(n,[0])[0]}
    if bad:
        reasons.append("Missing or changed file: "+min(bad))
    if not reasons:return Check(folder)
    # Only copy known, intact files from the same verified disc pair.
    # A campaign rebuild always writes its room records and page counts.
    speech_only=(changed|{group(n) for n in bad})=={"speech"}
    reuse=tuple(n for n in actual if n not in bad and group(n) not in changed
                and (speech_only or group(n)!="campaign"))
    return Check(None,". ".join(reasons)+".",reuse,speech_only,folder)


def lookup(base,key):
    return inspect_build(base,key).folder


def prepare(root,iso,game,*,build=False,clean=False,progress=None,explain=None):
    key=inputs(root,iso,game)
    base=CACHE/game/key["profile"]
    check=inspect_build(base,key)
    if explain is not None:explain(check.reason)
    if not build or (check.folder and not clean):
        return check.folder
    import con_entry_assets
    base.mkdir(parents=True,exist_ok=True)
    old=current(base)
    target=base/uuid.uuid4().hex
    with tempfile.TemporaryDirectory(prefix="building-",dir=base) as tmp:
        folder=Path(tmp)
        reuse=() if clean else check.reuse
        if reuse:
            if progress:progress(12,f"Reusing {len(reuse)} verified files")
            for name in reuse:
                shutil.copy2(check.source/name,folder/name)
        con_entry_assets.prepare(iso,root,folder,campaign=True,progress=progress,
                                 reuse=set(reuse),speech_only=check.speech_only and not clean)
        if progress:progress(98,"Checking campaign files")
        if key!=inputs(root,iso,game):
            raise ValueError("Disc or build inputs changed during preparation. Rebuild CON.")
        files=inventory(folder)
        for required in REQUIRED:
            if not files.get(required,[0])[0]:
                raise ValueError("Missing campaign file "+required)
        (folder/"manifest.json").write_text(json.dumps(dict(inputs=key,files=files)),encoding="ascii")
        folder.rename(target)
    try:
        discs.atomic(base/"current",target.name.encode("ascii"))
    except OSError:
        shutil.rmtree(target,ignore_errors=True)
        raise
    if old and not old.is_symlink():
        shutil.rmtree(old,ignore_errors=True)
    return target


def report(percent,message):
    print(f"{percent}|CON|{message}",flush=True)


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("root",type=Path)
    parser.add_argument("iso",type=Path)
    parser.add_argument("game")
    parser.add_argument("--build",type=Path)
    parser.add_argument("--clean",action="store_true")
    args=parser.parse_args()
    if args.build:
        report(1,"Checking the selected disc")
        try:
            registered,_=discs.load(args.root)
        except (OSError,ValueError,TypeError,KeyError):
            registered=None
        if args.clean or args.build.resolve()!=registered:
            discs.register(args.root,args.build,report)
        report(11,"Checking campaign index and build cache")
    reasons=[]
    folder=prepare(args.root,args.iso,args.game,build=bool(args.build),clean=args.clean,
                   progress=report,explain=reasons.append)
    if args.build:report(100,"Campaign ready")
    print(json.dumps(dict(folder=str(folder) if folder else None,profile=folder.parent.name if folder else "",reason="" if folder else reasons[0])))


if __name__=="__main__":
    try:
        main()
    except (ValueError,OSError,KeyError,TypeError) as exc:
        sys.exit(str(exc))
