"""Run the native pipeline test over each supported disc's player archives."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_motion
import rta_assets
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
    if sys.argv[2]=="--all":
        for name in sys.argv[3:]:
            iso=Path(name)
            print(rta_profile.identify(iso)["id"],flush=True)
            disc=rta_assets.Disc(iso)
            try:
                with tempfile.TemporaryDirectory() as tmp:
                    clips=Path(tmp)/"clips"
                    with clips.open("wb") as out:
                        for extent in disc.archives.values():
                            for key,size,at,_ in rta_assets.scene.entries(disc.file,*extent):
                                if not key.endswith(".anm"):
                                    continue
                                data=disc.read(at,size)
                                # The artist's empty skin test has no joints.
                                if key=="skintest.anm" and data[:4]==bytes(4):
                                    continue
                                out.write(struct.pack("<I",size))
                                out.write(data)
                    subprocess.run([Path(sys.argv[1]).resolve(),clips],check=True)
            finally:
                disc.file.close()
        sys.exit(0)
    for name in sys.argv[2:]:
        check(Path(sys.argv[1]).resolve(), Path(name))
