"""Switch the active CON registration without changing the asset builder or its fingerprint."""
from contextlib import closing
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import con_cache
import rta_campaigns as discs


def registration(root, profile):
    return discs.cache_path(root, profile).with_name("registration.json")


def previously_built(profile, stamp):
    # Older launchers retained the verified ISO stamp only in each published
    # build after another region replaced con.json. Never trust size alone.
    pairs = ((game, base) for game in ("rta", "rta-eu-101")
             for base in con_cache.candidates(game, profile))
    for game, base in pairs:
        folder = con_cache.current(base)
        if not folder or not con_cache.real_directory(folder):
            continue
        try:
            key = json.loads((folder/"manifest.json").read_bytes())["inputs"]
            if (key["profile"] == profile and key["disc"] == discs.PROFILES[profile][3]
                    and key["donorStamp"] == stamp and key["host"] == game):
                return True
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return False


def restore(root, path):
    stamp = discs.stamp(path)
    profile = next((k for k, spec in discs.PROFILES.items() if spec[0] == stamp[0]), None)
    if not profile or not path.is_file():
        return
    index = discs.cache_path(root, profile).read_bytes()
    checksum = hashlib.sha256(index).hexdigest()
    saved = registration(root, profile)
    record = dict(schema=discs.SCHEMA, profile=profile, stamp=stamp, checksum=checksum)
    try:
        known = json.loads(saved.read_bytes()) == record
    except (OSError, ValueError):
        known = False
    if not known:
        if not previously_built(profile, stamp):
            return
        # One-time migration. Verify the cached index against the disc rather
        # than blessing an unchecked index when its old checksum was lost.
        image = discs.audit.disc.Image(path)
        with closing(image.file):
            expected = discs.index_disc(image, profile)
        if json.loads(index) != expected:
            return
    if discs.stamp(path) != stamp:
        return
    if not known:
        discs.atomic(saved, json.dumps(record).encode())
    discs.atomic(root/"con.json", json.dumps(dict(record, path=str(path))).encode())


def select(root, path):
    path = path.resolve(strict=True)
    try:
        active, index = discs.load(root)
    except (OSError, ValueError, KeyError, TypeError):
        active = None
    if active:
        profile = index["profile"]
        record = json.loads((root/"con.json").read_bytes())
        del record["path"]
        discs.atomic(registration(root, profile), json.dumps(record).encode())
    if active is None or str(active) != str(path):
        try:
            restore(root, path)
        except (OSError, ValueError, KeyError, TypeError):
            # A new or incomplete installation still needs the normal Build.
            pass
    discs.atomic(root/"selected.path", str(path).encode())


if __name__ == "__main__":
    select(Path(sys.argv[1]), Path(sys.argv[2]))
