"""Run the native pipeline test over each supported disc's player archives."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_motion
import rta_profile


def check(executable, iso):
    profile = rta_profile.identify(iso)
    with tempfile.TemporaryDirectory() as tmp:
        clips = Path(tmp)/"clips"
        with clips.open("wb") as output:
            for model, archive in zip(rta_motion.MODELS, rta_motion.archives(iso), strict=True):
                if not archive:
                    raise ValueError("No motions for "+model)
                for data in archive.values():
                    output.write(struct.pack("<I", len(data)))
                    output.write(data)
        print(profile["id"], flush=True)
        subprocess.run([executable, clips], check=True)


if __name__ == "__main__":
    if len(sys.argv)<3:
        sys.exit("Usage: native_clips.py <native_pipeline executable> <ISO> [<ISO> ...]")
    for name in sys.argv[2:]:
        check(Path(sys.argv[1]).resolve(), Path(name))
