"""No media required. Exercise publication and invalidation with a tiny build."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_cache as cache
import con_entry_assets


class CampaignCache(unittest.TestCase):
    def test_publish(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            host=root/"rta.iso"
            donor=root/"con.iso"
            host.write_bytes(b"host")
            donor.write_bytes(b"source")
            index=dict(profile="con-us",digest="test")
            def pack(iso,source,folder,**kwargs):
                for name in ("entry.bin","return.bin","campaign.txt","speech.bin","kelethin.caq","faydark.bin"):
                    (folder/name).write_bytes(b"example")
            def read(**kwargs):
                return cache.prepare(root,host,"rta",**kwargs)
            with patch.object(cache,"CACHE",root/"cache"),patch.object(cache.discs,"load",return_value=(donor,index)),patch.object(con_entry_assets,"prepare",side_effect=pack) as builder:
                self.assertIsNone(read())
                self.assertFalse(builder.called)
                first=read(build=True)
                self.assertEqual(first,read())
                self.assertEqual(first,read(build=True))
                self.assertEqual(builder.call_count,1)
                self.assertIsNone(cache.prepare(root,host,"rta-eu-101"))
                (root/"language.txt").write_text("fr")
                self.assertIsNone(read())
                (root/"language.txt").write_text("en")
                self.assertEqual(first,read())
                builder.side_effect=OSError("interrupted")
                with self.assertRaises(OSError):
                    read(build=True,clean=True)
                self.assertEqual(first,read())
                builder.side_effect=pack
                second=read(build=True,clean=True)
                self.assertNotEqual(first,second)
                self.assertFalse(first.exists())
                (second/"speech.bin").write_bytes(b"x")
                self.assertIsNone(read())
                third=read(build=True)
                (third/"entry.bin").unlink()
                self.assertIsNone(read())
                read(build=True)
                host.write_bytes(b"changed host")
                self.assertIsNone(read())
                read(build=True)
                donor.write_bytes(b"changed donor")
                self.assertIsNone(read())


if __name__=="__main__":
    unittest.main()
