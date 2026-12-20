"""ISO-free fixtures, plus optional end-to-end tests against a local disc."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_assets as assets


class Fixtures(unittest.TestCase):
    def test_model_bounds(self):
        data=bytearray(64)
        data[18]=1
        for start,end in ((0,64),(51,64),(64,48),(48,100)):
            struct.pack_into("<II",data,40,start,end)
            with self.assertRaises(ValueError):
                list(assets.model(data))

    def test_short_stream(self):
        with self.assertRaises(ValueError):
            list(assets.packets(struct.pack("<I",0x69288000),0,4))

    def test_placement(self):
        data=bytearray(192)
        struct.pack_into("<I",data,0,1)
        struct.pack_into("<I",data,36,64)
        struct.pack_into("<II6f2I3iHhhH",data,64,128,4,*([0]*6),64,1,8,-4,0,3,6,0,0)
        a,end,key,(matrix,shift),_=next(assets.records(data))
        self.assertEqual((a,end,key),(128,192,(3,64)))
        self.assertEqual(matrix,(0,-1,1,0))
        self.assertEqual(shift,(2,-1,0))


def live(path,exe,root,full):
    disc=assets.Disc(path)
    labels=set(assets.catalog(disc))
    samples=["world/hub","world/blood1","barrel.lmp/barrel","wcache/bow/1",
             "eqcache/bm_lethbody/11@ragnar2.lmp/b_idlea","ant.lmp/ant@ant.lmp/attack1"]
    if full:
        samples.extend(sorted(key for key in labels if key.startswith("world/") and key not in samples))
    for sample in samples:
        key,_,clip=sample.partition("@")
        assert key in labels or 'bg/data/'+key in labels
        with (root/"asset.bin").open("wb") as stream:
            assets.build(disc,key,stream,clip)
        def render(frame):
            subprocess.run([exe,"asset.bin",str(frame),
                            ".35",".85","1.2","image.ppm"],cwd=root,check=True)
            data=(root/"image.ppm").read_bytes()
            assert data.startswith(b"P6\n768 768\n255\n") and len(set(data[32:]))>32
            return data
        first=render(0)
        if clip:
            assert first!=render(13)
        print(key,"OK",flush=True)
    with (root/"asset.bin").open("r+b") as stream:
        stream.truncate(50)
    assert subprocess.run([exe,"asset.bin"],cwd=root,stderr=subprocess.PIPE).returncode==1
    disc.file.close()


if __name__=="__main__":
    if len(sys.argv)==1:
        unittest.main()
    else:
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            exe=assets.compile_viewer(root,False)
            for arg in sys.argv[1:]:
                if arg!="--all-worlds":
                    live(Path(arg),exe,root,"--all-worlds" in sys.argv)
