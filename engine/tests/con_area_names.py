"""Audit campaign display names against indexed CON discs and prepared RTA banks."""
from pathlib import Path
import argparse
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import con_entry_assets as stage
from con_slots import AREA_NAMES, LOCATIONS, area_title


def words(blob):
    return {key.decode("ascii").lower(): row[(len(key)+2)&~1:-2].decode("utf-16le")
            for key,row in stage.vocabulary(blob)}


def check(path):
    if path.name=="gtext.lmp":
        data=path.read_bytes()
        start,length=struct.unpack_from("<II",data,8)
        host=words(data[start:start+length])
        assert host["fay1"]=="The Orc Caves"
        assert set(LOCATIONS.values())<=host.keys()
    else:
        donor=stage.con.Donor(path)
        try:
            pool=words(donor.read(*donor.entries("bg/data/gtext.lmp")["gtext.uni"]))
            for key,title in AREA_NAMES.items():
                assert pool[key]==title,(key,title,pool[key])
            for location in LOCATIONS:
                world=location.partition("_")[0]
                assert world in donor.index["worlds"],world
                if world in pool:
                    assert area_title(location)==pool[world],location
        finally:
            donor.close()
    print(path,len(LOCATIONS),"slots passed")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources",type=Path,nargs="+")
    assert area_title("faydark1")=="Lesser Faydark"
    assert area_title("faydark2")=="Greater Faydark"
    assert area_title("orccave1")=="Orc Cave 1"
    assert area_title("gameComplete") is None
    assert all(0<len(area_title(loc))<=27 for loc in LOCATIONS)
    for source in parser.parse_args().sources:
        check(source)
