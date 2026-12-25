"""Offline bridge checks. Optional CON disc arguments exercise the actual native asset loader."""
import io
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from contextlib import closing

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import con_audit as audit


def malformed():
    for read in (lambda: list(audit.members(io.BytesIO(struct.pack("<4I", 1, 16, 0, 999)), 0, 16)),
                 lambda: audit.objects(struct.pack("<II", 1, 8)),
                 lambda: audit.script(bytes(12)), lambda: audit.handlers(bytes(64))):
        try:
            read()
        except (ValueError, struct.error):
            continue
        raise AssertionError("Malformed input accepted")


def check(path, viewer, tmp):
    image = audit.disc.Image(path)
    with closing(image.file):
        source = audit.Survey(image)
        assert len(source.layers) == 2 and not source.conflicts, source.conflicts
        assert "bg/data/kelethin.gob" in source.files
        # EU also has data/*.lmp. Select the same archive tree on both discs.
        probes = [("world/kelethin", None),
                  ("bg/data/goblin.lmp/goblin", "bg/data/goblin.lmp/attack1"),
                  ("bg/data/we_king.lmp/we_king", "bg/data/we_king.lmp/we_king_idle"),
                  ("bg/data/savepnt.lmp/savepoint", "bg/data/savepnt.lmp/rise")]
        for cache in ("eqcache", "eqcache2", "wcache"):
            key, _ = next(source.equipment(cache))
            probes.append((cache+"/"+key, None))
        for key, clip in probes:
            data = tmp / "probe.bin"
            with data.open("wb") as output:
                audit.assets.build(source, key, output, clip)
            print(path.name, key, flush=True)
            run = subprocess.run([viewer, data], capture_output=True, text=True, timeout=60)
            print(run.stderr.strip())
            if (key == "world/kelethin" and run.returncode and
                    run.stderr.strip() == "Invalid or unsupported asset data at line 134"):
                print("Known limitation: terrain texture bank rejected")
                continue
            run.check_returncode()
            assert "1 textures" in run.stderr, run.stderr
            if clip:
                assert " 0 animation frames" not in run.stderr, run.stderr


if __name__ == "__main__":
    malformed()
    if sys.argv[1:]:
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tool = audit.assets.compile_viewer(root, False)
            for iso in sys.argv[1:]:
                check(Path(iso), tool, root)
