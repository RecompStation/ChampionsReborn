"""Compare the same live Pause menu across Reborn text and glyph settings."""
import argparse
from pathlib import Path
import tempfile
import sys

sys.path.insert(0,str(Path(__file__).resolve().parent))
from con_entry import ENGINE, native_scene, prepare, rta_profile, verify


def check(iso, donor):
    profile=rta_profile.identify(iso)
    game=profile["game"]
    tick=3850 if game=="rta" else 4850
    def run(hd,xbox):
        with tempfile.TemporaryDirectory(dir=ENGINE/"build") as tmp:
            folder=Path(tmp)
            spawn=prepare(iso,donor,folder,"village")
            native_scene.capture(iso,profile,folder,False,hub=True,kelethin="acceptance",
                                 hd=hd,xbox=xbox)
            verify(folder,game,"acceptance",spawn)
            assert "unmapped" not in (folder/"run.log").read_text(errors="replace")
            _,dims,_,pixels=(folder/f"frame_{tick:05}.ppm").read_bytes().split(b"\n",3)
            w,h=map(int,dims.split())
            assert len(pixels)==3*w*h
            return pixels[:3*w*(9*h//10)],pixels[3*w*(9*h//10):]
    def difference(a,b):
        assert len(a)==len(b)
        return sum(abs(x-y)>40 for x,y in zip(a,b))
    for hd in (False,True):
        menu,footer=run(hd,False)
        other,pad=run(hd,True)
        print(game,"HD" if hd else "Classic","glyph delta",difference(footer,pad))
        assert difference(footer,pad)>100
        if hd:
            assert difference(classic,menu)>difference(menu,other)+100
        else:
            classic=menu


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso",type=Path)
    parser.add_argument("donor",type=Path)
    args=parser.parse_args()
    check(args.iso.resolve(),args.donor.resolve())
