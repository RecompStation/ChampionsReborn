"""Check locally generated icon edits. Pass verified US and/or European ISO paths."""
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_glyphs as icons
from rta_motion import models


def roundtrip(original,edits):
    copy=bytearray(original)
    for i,old,new in edits:
        assert copy[i]==old and old!=new
        copy[i]=new
    assert copy!=original
    for i,old,new in edits:
        assert copy[i]==new
        copy[i]=old
    assert copy==original
    return copy


def check(iso):
    with iso.open("rb") as source:
        pal=b"SLES_" in source.read(0x200000)
    fonts,=models(iso,["pfont" if pal else "font"],".fnt")
    for name in ("gamefontmed","gamefontsmall"):
        font=fonts[name]
        height,edits=icons.patch(font,pal)
        edited=roundtrip(font,edits)
        for i,_,new in edits:
            edited[i]=new
        # The high-resolution GPU atlas uses the center of Cross/A as its
        # cache key. The even field must distinguish both icon sets.
        x,y={178:(135,53),130:(82,39),172:(66,52),132:(238,38)}[height]
        marker=icons.offset(x,2*y,height)
        assert font[marker]!=edited[marker], (name,height)
        covered=set()
        for code,x0,x1,y0,y1,*_ in struct.iter_unpack("<8h",font[532:2884]):
            changed=False
            for y in range(y0,y1):
                for x in range(x0,x1):
                    i=icons.offset(x,y,height)
                    if i>=len(font):
                        continue
                    changed |= edited[i]!=font[i]
                    if code not in icons.BUTTONS:
                        idx=font[i]
                        start=3168+4*(idx^24 if idx&24 in (8,16) else idx)
                        assert font[start:start+4]==edited[start:start+4]
            if changed:
                covered.add(code)
        assert covered==set(icons.BUTTONS), covered
    chart,=models(iso,["pconfig" if pal else "config"],".tex")
    tex=chart["dualshock2"]
    roundtrip(tex,icons.diagram(tex,pal))
    print(iso.name,"passed")


if __name__=="__main__":
    for path in sys.argv[1:]:
        check(Path(path))
