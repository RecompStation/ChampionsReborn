"""Optional local campaign catalogue. Never modifies the RTA boot profile."""
import argparse
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import con_audit as audit

SCHEMA = 1
PROFILES = {
    "con-us": (8319303680, "slus_205.65", 2050720,
               "76c661a42d912cecfdf513ff809cd77621a4aaa5f8c63f336ef50ddfc5e6dd0b",
               "9a60f13c5c316d619a288821cc9496cc61864106b7872b52ee141caed3756ff0"),
    "con-eu": (8522956800, "sles_523.25", 2077216,
               "727df7d1c987e9985c2017add1e2c0799c87eeb428eb63f35c65c6d155b1563b",
               "db4c737d1c5841343b3de85598d8e2c49a9a7110e9ccb28715694639f4c19fcc"),
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def stamp(path):
    stat = path.stat()
    return [stat.st_size, stat.st_mtime_ns, stat.st_dev, stat.st_ino]


def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as folder:
        temp = Path(folder)/path.name
        with temp.open("wb") as out:
            out.write(data)
            out.flush()
            os.fsync(out.fileno())
        temp.replace(path)


def index_disc(image, profile):
    size, boot, base, digest, elf = PROFILES[profile]
    require([layer.base for layer in image.layers] == [0, base], "Unexpected DVD layer layout.")
    source = audit.Survey(image)
    require(not source.conflicts, "Conflicting DVD layer files.")
    require(boot.encode() in source.read(*source.files["system.cnf"]).lower() and
            source.digest(*source.files[boot]) == elf, "Unexpected campaign executable.")
    files, archives, worlds = {}, {}, {}
    for path, layer, sector, length in image.files():
        path = path.lower()
        files.setdefault(path, []).append([layer.index, sector*2048, length])
    for archive, (at, length) in source.archives.items():
        outer = archive.partition(".gob/")[0]
        outer = outer+".gob" if outer != archive else archive
        origin = source.files[outer][0]
        members = {}
        for name, pos, n in audit.members(image.file, at, length):
            members.setdefault(name, []).append([pos-origin, n])
            if name.endswith(".world") and outer.endswith(".gob"):
                world = Path(outer).stem
                bank = outer[:-4]+".tex"
                require(bank in files, "Missing texture bank for "+world)
                worlds.setdefault(world, []).append([archive, name, bank])
        archives[archive] = [outer, members]
    require(len(worlds) == 58 and "kelethin" in worlds, "Incomplete campaign world index.")
    return dict(schema=SCHEMA, campaign="con", profile=profile, digest=digest,
                files=files, archives=archives, worlds=worlds)


def cache_path(root, profile):
    return root/"Cache"/PROFILES[profile][3]/f"index-{SCHEMA}.json"


def register(root, path, progress=None):
    path = path.resolve(strict=True)
    before = stamp(path)
    profile = next((k for k, spec in PROFILES.items() if spec[0] == before[0]), None)
    require(profile and path.is_file(), "Choose a supported Champions of Norrath USA or Europe ISO.")
    with path.open("rb") as stream:
        h = hashlib.sha256()
        last=0
        for block in iter(lambda: stream.read(4 << 20), b""):
            h.update(block)
            percent=10*stream.tell()//before[0]
            if progress and percent>last:
                progress(percent,"Verifying Champions of Norrath ISO")
                last=percent
    require(h.hexdigest() == PROFILES[profile][3], "ISO verification failed. Use an unmodified CON disc.")
    image = audit.disc.Image(path)
    with closing(image.file):
        index = index_disc(image, profile)
    require(stamp(path) == before, "ISO changed during verification. Try again.")
    payload = json.dumps(index, separators=(",", ":"), sort_keys=True).encode()
    record = dict(schema=SCHEMA, profile=profile, path=str(path), stamp=before,
                  checksum=hashlib.sha256(payload).hexdigest())
    atomic(cache_path(root, profile), payload)
    atomic(root/"con.json", json.dumps(record).encode())
    return profile


def load(root):
    record = json.loads((root/"con.json").read_bytes())
    require(isinstance(record, dict) and record.get("schema") == SCHEMA, "Unsupported registration.")
    profile = record["profile"]
    path = Path(record["path"])
    require(profile in PROFILES and path.is_absolute() and stamp(path) == record["stamp"],
            "Disc changed. Register it again.")
    data = cache_path(root, profile).read_bytes()
    require(hashlib.sha256(data).hexdigest() == record["checksum"], "Damaged index. Register the disc again.")
    index = json.loads(data)
    require(index["schema"] == SCHEMA and index["campaign"] == "con" and
            index["profile"] == profile and index["digest"] == PROFILES[profile][3],
            "Mismatched disc index.")
    return path, index


def registry(root, host):
    require(host in ("rta", "rta-eu-101"), "Unsupported RTA host.")
    try:
        path, index = load(root)
        con = dict(profile=index["profile"], path=str(path), worlds=len(index["worlds"]),
                   playable=False, status="Indexed. Choose Modes > Campaign > Champions of Norrath to test Kelethin. Native rendering is enabled while registered. CON progress is temporary.")
    except (OSError, KeyError, TypeError, ValueError, OverflowError, RecursionError):
        con = dict(profile="", playable=False, status="Choose a CON ISO and build it on the Play tab.")
    return {"rta": dict(profile=host, playable=True), "con": con}


class Resolver:
    """Resolve exact archive paths. Retain layer copies and repeated member names."""
    def __init__(self, root):
        self.path, self.index = load(root)
        self.stamp = stamp(self.path)

    def read(self, archive, member=None, *, layer=None, occurrence=0):
        key = archive.lower()
        if member is None:
            outer, offset, size = key, 0, None
        else:
            outer, members = self.index["archives"][key]
            require(occurrence >= 0, "Invalid member occurrence.")
            offset, size = members[member.lower()][occurrence]
        copies = self.index["files"][outer]
        choice = next((row for row in copies if layer is None or row[0] == layer), None)
        require(choice is not None, "File unavailable on that layer.")
        _, at, length = choice
        if size is None:
            size = length
        require(0 <= offset <= offset+size <= length and 0 <= at <= self.stamp[0]-length,
                "Invalid disc extent.")
        require(stamp(self.path) == self.stamp, "Disc changed. Register it again.")
        with self.path.open("rb") as f:
            f.seek(at+offset)
            data = f.read(size)
        require(len(data) == size, "Truncated campaign file.")
        return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--host", default="rta")
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument("--register", type=Path)
    actions.add_argument("--remove", action="store_true")
    args = parser.parse_args()
    if args.register:
        register(args.root, args.register)
    elif args.remove:
        (args.root/"con.json").unlink(missing_ok=True)
    print(json.dumps(registry(args.root, args.host)["con"]))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError) as exc:
        sys.exit(str(exc))
