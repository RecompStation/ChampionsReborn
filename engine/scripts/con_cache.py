"""Build once per verified host and donor pair. Play only reads published builds."""
import argparse
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile
import uuid

SCRIPTS=Path(__file__).resolve().parent
sys.path.insert(0,str(SCRIPTS))
import rta_campaigns as discs
from rta_build import installation, real_directory

ROOT=SCRIPTS.parent.parent
INSTALL=installation(ROOT)
# Keep standalone builds in their original location. All updates share a
# separate cache so rolling back never requires modifying the original build.
CACHE=(INSTALL/".rta-build" if INSTALL!=ROOT else ROOT/"engine/build")/"con-assets"


def candidates(game,profile):
    """Only read older installations. Publish exclusively under CACHE."""
    yield CACHE/game/profile
    if INSTALL==ROOT:
        return
    updates=INSTALL/".updates"
    try:
        project=json.loads((INSTALL/"project.json").read_bytes())
        stages=list(updates.iterdir())
    except (OSError,ValueError):
        return
    for stage in [INSTALL,*stages]:
        try:
            if stage!=INSTALL:
                if not re.fullmatch("[0-9a-f]{32}",stage.name) or not real_directory(stage):
                    continue
                if json.loads((stage/"project.json").read_bytes())!=project:
                    continue
            base=stage/"engine/build/con-assets"/game/profile
            if base.is_dir() and base.resolve()==base:
                yield base
        except (OSError,ValueError,RuntimeError):
            continue


# Bump only when the on-disk result must change. Gameplay and renderer
# edits that consume the same files do not invalidate the campaign.
# Terrain changes also rebuild the room metadata that references its pages.
REVISIONS = {"terrain": 1, "speech": 1, "campaign": 4, "music": 1}
# Legacy builders verified against clean terrain and speech output for
# these specific pairs. Unknown builders must take the full upgrade path.
LEGACY = {
    ("rta","con-us","2133e63c106f3ff8b88d8d4d92c2659c785693a1476031eda03e811be0aa2245"),
    ("rta","con-eu","2d769dc81d9a6646d9cc207b9fd1cd7c1bbb76b973605c98b1afe34e4abe1bc2"),
}
REQUIRED = ("entry.bin","return.bin","campaign.txt","speech.bin","kelethin.caq","faydark.bin","music.bin")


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
    audio_only: bool = False
    source: Path | None = None
    migrate: bool = False
    upgrade: bool = False


def group(name):
    if name=="music.bin":return "music"
    if name.endswith(".caq"):return "terrain"
    if name=="speech.bin":return "speech"
    return "campaign"


def inspect_build(base,key):
    folder=current(base)
    if not folder or not real_directory(folder):
        return Check(None,"No build for this RTA and CON edition pair.")
    try:
        info=json.loads((folder/"manifest.json").read_bytes())
        prev,files=info["inputs"],info["files"]
        if not isinstance(prev,dict) or not isinstance(files,dict) or not all(k in files for k in REQUIRED if k!="music.bin"):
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
    if "music.bin" not in files:changed.add("music")
    reasons=[]
    if changed:
        reasons.append("Updated CON "+", ".join(sorted(changed))+" assets")
    if prev.get("language")!=key["language"]:
        changed.add("campaign")
        reasons.append("CON language changed")
    bad={n for n in files.keys()|actual.keys() if files.get(n)!=actual.get(n) or not actual.get(n,[0])[0]}
    if bad:
        reasons.append("Missing or changed file: "+min(bad))
    if not reasons:return Check(folder,reuse=tuple(actual))
    # Only copy known, intact files from the same verified disc pair.
    # A campaign rebuild always writes its room records and page counts.
    audio_only=(changed|{group(n) for n in bad})<={"speech","music"}
    reuse=tuple(n for n in actual if n not in bad and group(n) not in changed
                and (audio_only or group(n)!="campaign"))
    return Check(None,". ".join(reasons)+".",reuse,audio_only,folder,
                 upgrade=bool(changed) and not bad and prev.get("language")==key["language"])


def inspect_pair(key):
    bases=candidates(key["host"],key["profile"])
    base=next(bases)
    best=inspect_build(base,key)
    if best.folder or current(base):
        return best
    # First use after upgrading an older installation. Prefer a complete
    # match, otherwise salvage intact groups for an incremental build.
    for older in bases:
        check=inspect_build(older,key)
        if check.folder:
            return Check(None,"Compatible CON build from a previous update.",
                         check.reuse,source=check.folder,migrate=True)
        if ((check.upgrade,len(check.reuse))>(best.upgrade,len(best.reuse))
                or (not best.source and check.source)):
            best=check
    return best


def lookup(base,key):
    return inspect_build(base,key).folder


def companion(key):
    """Find the other RTA edition's complete build of this exact CON disc."""
    other="rta-eu-101" if key["host"]=="rta" else "rta"
    for base in candidates(other,key["profile"]):
        folder=current(base)
        if not folder or not real_directory(folder):
            continue
        try:
            stamp=json.loads((folder/"manifest.json").read_bytes())["inputs"]["hostStamp"]
        except (OSError,ValueError,KeyError,TypeError):
            continue
        # The other RTA disc need not be mounted. Only the CON data is reused.
        match=lookup(base,dict(key,host=other,hostStamp=stamp))
        if match:
            return match


def can_switch_host(key,check):
    # A broken build of this pair needs explicit repair. Do not silently
    # substitute another edition while deciding whether to mount CON.
    return not check.source and not current(CACHE/key["host"]/key["profile"])


def can_adapt(root,iso,game):
    key=inputs(root,iso,game)
    check=inspect_pair(key)
    return check.migrate or check.upgrade or (can_switch_host(key,check) and companion(key) is not None)


# The two verified RTA translations have different disc offsets, hub and
# text archives, and executable addresses. The 60 packed rooms are identical
# for each English donor. Fall back to packing and comparing for new schemas.
HOST_FILES={"entry.bin","faydark.bin","gtext.lmp","inmine1.bin","inmine2.bin",
            "nitdung2.bin","cthulu.bin","superorc.bin"}


def host_only(key,files):
    return (key["language"]=="en" and key["revisions"]=={"terrain":1,"speech":1,"campaign":4,"music":1}
            and HOST_FILES.issubset(files) and "return.bin" in files)


def share(source,target):
    # Published files are immutable. Never link a file the packer may write.
    try:
        os.link(source,target)
    except OSError:
        shutil.copy2(source,target)


def deduplicate(folder,peer,reuse):
    # Room files can contain host-specific offsets and text. Only share
    # those after comparing the actual packed bytes, never by name or size.
    for dest in folder.iterdir():
        src=peer/dest.name
        if dest.name in reuse or not src.is_file() or src.is_symlink():
            continue
        if dest.stat().st_size!=src.stat().st_size:
            continue
        with dest.open("rb") as left,src.open("rb") as right:
            if any(block!=right.read(len(block)) for block in iter(lambda:left.read(1024*1024),b"")):
                continue
        link=folder/".shared"
        try:
            os.link(src,link)
        except OSError:
            continue
        link.replace(dest)


def prepare(root,iso,game,*,build=False,clean=False,progress=None,explain=None,adapt=False):
    key=inputs(root,iso,game)
    base=CACHE/game/key["profile"]
    check=inspect_pair(key)
    if explain is not None:explain(check.reason)
    if check.folder and not clean:
        return check.folder
    if not build and not adapt:
        return None
    peer=None
    if build and (clean or not check.migrate):
        peer=companion(key)
    elif not build and not (check.migrate or check.upgrade):
        if not can_switch_host(key,check):
            return None
        peer=companion(key)
        if not peer:
            return None
    base.mkdir(parents=True,exist_ok=True)
    old=current(base)
    target=base/uuid.uuid4().hex
    with tempfile.TemporaryDirectory(prefix="building-",dir=base) as tmp:
        folder=Path(tmp)
        reuse=set() if clean else set(check.reuse)
        source=check.source
        adapting=False
        if peer and not source and not clean:
            source=peer
            files=inventory(peer)
            adapting=host_only(key,files)
            reuse=({n for n in files.keys()-HOST_FILES if not n.startswith("bust-")} if adapting else
                   {n for n in files if group(n) in ("terrain","speech","music")})
        if reuse:
            if progress:progress(12,f"Reusing {len(reuse)} verified files")
            for name in reuse:
                share(source/name,folder/name)
        if not check.migrate or clean:
            import con_entry_assets
            con_entry_assets.prepare(iso,root,folder,campaign=True,progress=progress,
                                     reuse=reuse,audio_only=check.audio_only and not clean,host_source=peer if adapting else None)
        if progress:progress(98,"Checking campaign files")
        if key!=inputs(root,iso,game):
            raise ValueError("Disc or build inputs changed during preparation. Rebuild CON.")
        if adapting and not HOST_FILES.issubset(inventory(folder)):
            raise ValueError("Incomplete RTA edition files.")
        if peer and not adapting:
            deduplicate(folder,peer,reuse)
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
    if old and real_directory(old):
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
    parser.add_argument("--adapt",action="store_true")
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
                   progress=report,explain=reasons.append,adapt=args.adapt)
    if args.build or (args.adapt and folder and reasons[0]):report(100,"Campaign ready")
    compatible=not folder and can_adapt(args.root,args.iso,args.game)
    print(json.dumps(dict(folder=str(folder) if folder else None,profile=folder.parent.name if folder else "",reason="" if folder else reasons[0],compatible=compatible)))


if __name__=="__main__":
    try:
        main()
    except (ValueError,OSError,KeyError,TypeError) as exc:
        sys.exit(str(exc))
