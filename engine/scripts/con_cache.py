"""Build once per verified host and donor pair. Play only reads published builds."""
import argparse
import hashlib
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


def inputs(root,iso,game):
    if game not in ("rta","rta-eu-101"):
        raise ValueError("Unsupported Return to Arms edition")
    donor,index=discs.load(root)
    language=root/"language.txt"
    code=language.read_text(encoding="ascii").strip() if language.exists() else "en"
    digest=hashlib.sha256()
    for src in sorted([*SCRIPTS.glob("con_*.py"),SCRIPTS/"rta_assets.py",SCRIPTS/"rta_campaigns.py"]):
        digest.update(src.name.encode())
        digest.update(src.read_bytes())
    return dict(host=game,hostStamp=discs.stamp(iso),profile=index["profile"],
                disc=index["digest"],donorStamp=discs.stamp(donor),language=code,
                builder=digest.hexdigest())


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


def lookup(base,key):
    folder=current(base)
    if folder and not folder.is_symlink():
        try:
            info=json.loads((folder/"manifest.json").read_bytes())
            if (info["inputs"]==key and "campaign.txt" in info["files"]
                    and info["files"]==inventory(folder)):
                return folder
        except (OSError,ValueError,KeyError,TypeError):
            pass


def prepare(root,iso,game,*,build=False,clean=False,progress=None):
    key=inputs(root,iso,game)
    base=CACHE/game/key["profile"]
    hit=lookup(base,key)
    if not build or (hit and not clean):
        return hit
    import con_entry_assets
    base.mkdir(parents=True,exist_ok=True)
    old=current(base)
    target=base/uuid.uuid4().hex
    with tempfile.TemporaryDirectory(prefix="building-",dir=base) as tmp:
        folder=Path(tmp)
        con_entry_assets.prepare(iso,root,folder,campaign=True,progress=progress)
        if progress:progress(98,"Checking campaign files")
        if key!=inputs(root,iso,game):
            raise ValueError("Disc or build inputs changed during preparation. Rebuild CON.")
        files=inventory(folder)
        for required in ("entry.bin","return.bin","campaign.txt","speech.bin","kelethin.caq","faydark.bin"):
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
    folder=prepare(args.root,args.iso,args.game,build=bool(args.build),clean=args.clean,progress=report)
    if args.build:report(100,"Campaign ready")
    print(json.dumps(dict(folder=str(folder) if folder else None,profile=folder.parent.name if folder else "")))


if __name__=="__main__":
    try:
        main()
    except (ValueError,OSError,KeyError,TypeError) as exc:
        sys.exit(str(exc))
