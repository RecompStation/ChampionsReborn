"""Disc identification shared by the Linux launcher and both native builds."""
import hashlib
import json
from pathlib import Path
import re
import sys

ENGINE = Path(__file__).resolve().parents[1]


def catalog():
    profiles = json.loads((ENGINE/"profiles.json").read_text(encoding="utf-8"))
    for key in ("id", "game", "sha256"):
        if len({p[key] for p in profiles}) != len(profiles):
            raise ValueError("Duplicate profile "+key)
    for p in profiles:
        if (not re.fullmatch(r"[a-z0-9][a-z0-9.-]*", p["id"])
                or not re.fullmatch(r"rta(?:-[a-z0-9-]+)?", p["game"])
                or not all(re.fullmatch("[A-F0-9]{64}",p[k]) for k in ("sha256","elfSha256"))
                or p["size"] <= 0 or p["patchSet"] not in ("original","enhanced")):
            raise ValueError("Invalid disc profile")
        if (p["game"]=="rta") != (p["id"]=="usa-2.00"):
            raise ValueError("Reserved USA game directory")
        if p["patchSet"] == "enhanced":
            for table in (p["hooks"], p["addresses"]):
                if not table or any(not re.fullmatch("[a-zA-Z]+", key) or
                                    not re.fullmatch("[0-9A-F]{6}", value)
                                    for key,value in table.items()):
                    raise ValueError("Invalid profile address table")
            if (not re.fullmatch("B[A-Z]{5}-[0-9]{5}",p["saveId"])
                    or p["inverse"] not in ("3F7FFFFF","3F4CCCCC")
                    or not isinstance(p["serializerCase"],int)):
                raise ValueError("Invalid profile layout")
    return profiles


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as disc:
        for chunk in iter(lambda: disc.read(4*1024*1024), b""):
            sha.update(chunk)
    return sha.hexdigest().upper()


def identify(path):
    profiles = catalog()
    candidates = [p for p in profiles if p["size"] == path.stat().st_size]
    if candidates:
        sha = digest(path)
        for p in candidates:
            if sha == p["sha256"]:
                return p
    raise ValueError("Unknown or modified ISO. Known discs: "+", ".join(p["label"] for p in profiles))


def verify_boot(profile, elf):
    cnf = (elf.parent/"SYSTEM.CNF").read_text(encoding="ascii")
    values = {k.upper():v for k,v in re.findall(r"(?im)^\s*(\w+)\s*=\s*(\S+)",cnf)}
    if (elf.name != profile["boot"] or values.get("VER") != profile["revision"]
            or values.get("VMODE") != profile["video"]
            or values.get("BOOT2","").split("\\")[-1].split(";")[0] != elf.name
            or digest(elf) != profile["elfSha256"]):
        raise ValueError("Boot executable or SYSTEM.CNF does not match "+profile["label"])


def main(args):
    action, value, *extra = args
    if action == "identify":
        p = identify(Path(value))
        print(p["label"], p["video"], p["boot"], file=sys.stderr)
        print(p["game"])
        return
    p = next((p for p in catalog() if p["game"] == value), None)
    if not p:
        raise ValueError("Unknown game profile "+value)
    verify_boot(p, Path(extra[0]))
    if action == "patch":
        if p["patchSet"] == "original":
            print("Using original game menus without US hooks")
        else:
            import runpy
            runpy.run_path(str(ENGINE/"scripts/rta_prompt.py"),
                           init_globals={"profile":p, "base":Path(extra[1]),
                                         "disc":Path(extra[2]) if len(extra)>2 else None})
    elif action != "verify":
        raise ValueError("Unknown profile command")


if __name__ == "__main__":
    try:
        main(sys.argv[1:])
    except (ValueError, OSError, KeyError) as exc:
        sys.exit(str(exc))
