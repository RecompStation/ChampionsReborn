"""Hand a synthetic library to another OS without copying settings or build paths."""
import contextlib
import io
import os
from pathlib import Path
import struct
import sys

from rta_library_test import DIGEST, P, items, lib, mc, sample, saves


def transfer(root, step):
    game = ("rta", "rta-eu-101", "rta", "rta-eu-101")[step]
    region = lib.REGIONS[game]
    with lib.gameplay(DIGEST, "1|"):
        version = lib.prepare(root)
        os.environ.update(RTA_LIBRARY_SESSION=lib.identifier(), RTA_LIBRARY_GAME=game,
                          RTA_LIBRARY_BASE=version, RTA_READONLY="0")
        if step == 0:
            if version:
                raise ValueError("Start with an empty test directory.")
            slot = bytearray(sample())
        else:
            files = []
            with contextlib.redirect_stdout(io.StringIO()):
                if mc.check_card("RTA", saves.load(root), files):
                    raise ValueError("Invalid transferred card.")
            slot = bytearray(lib.split(files, region)[1][0])
            if slot[P+88] != 18+step or struct.unpack_from("<i", slot, P+228)[0] != 500-step:
                raise ValueError("Character changes did not survive the transfer.")
        slot[P+88] += 1
        struct.pack_into("<i", slot, P+228, 499-step)
        version = lib.save(root, items(region, [slot]))
        book = lib.read(root, version)
        key = book["visible"][0]
        if len(book["runs"]) != 1 or len(book["heroes"]) != 1 or lib.resume(book, key)[P+88] != 19+step:
            raise ValueError("Transferred a different character or campaign.")
        print(sys.platform, game, key, book["runs"][key]["party"])


if __name__ == "__main__":
    transfer(Path("transfer-fixture/Reborn/Universal"), int(sys.argv[1]))
