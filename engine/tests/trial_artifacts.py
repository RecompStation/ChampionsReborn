"""Scope automatic cleanup to a new test directory owned by this run."""
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import tempfile


@contextmanager
def trial_directory(build, prefix, keep=False, *, preserve=()):
    parent = build.resolve(strict=True)
    folder = Path(tempfile.mkdtemp(prefix=prefix, dir=parent))
    original = folder.lstat()
    try:
        yield folder
    except BaseException:
        print("Failed or interrupted test retained in", folder, flush=True)
        raise
    if keep:
        print("Test artifacts retained in", folder, flush=True)
        return
    if (folder.parent != parent or folder.resolve() != folder
            or not os.path.samestat(original, folder.lstat())):
        raise RuntimeError(f"Test directory changed during run: {folder}")
    if not preserve:
        shutil.rmtree(folder)
        return
    for entry in folder.iterdir():
        if entry.name in preserve:
            continue
        if entry.is_symlink() or not entry.is_dir():
            entry.unlink()
        else:
            shutil.rmtree(entry)
