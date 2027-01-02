"""No media required. Exercise publication and invalidation with a tiny build."""
from pathlib import Path
import hashlib
import json
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_cache as cache
import con_entry_assets
import rta_con_select as selection


class CampaignCache(unittest.TestCase):
    def test_regional_compatibility(self):
        sys.path.insert(0,str(Path(__file__).resolve().parent))
        import con_region_delta
        con_region_delta.verify_release()

    def test_assembled_map(self):
        from con_forest import Room,assemble_map
        # Source sector (1,0), local cell (2,3). Sector occupancy is
        # column-major, while the index table and map cells are row-major.
        for turn,(x,y,flags) in enumerate(((8,3,0),(-4,8,160),(-9,-4,96),(3,-9,192))):
            world=bytearray(1024)
            struct.pack_into("<I",world,112,160)
            struct.pack_into("<I",world,128,768)
            struct.pack_into("<II",world,196,1,320)
            world[320+12+4]=1
            struct.pack_into("<h",world,320+134+4,1)
            struct.pack_into("<H",world,768+72+2*(3*6+2),0xf301)
            assemble_map(world,[Room(1,0,2,1,turn,2,-1)],(120,0,0))
            self.assertEqual(struct.unpack_from("<II",world,112),(0,0))
            self.assertEqual(struct.unpack_from("<hhHH",world,1024),(1-x-13,1-y+6,3,3))
            self.assertEqual(struct.unpack_from("<H",world,1040)[0],0x301|flags)

    def test_update_stages(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp).resolve()
            host,donor=base/"rta.iso",base/"con.iso"
            host.touch()
            donor.touch()
            old,stage,next_stage=[base/".updates"/(c*32) for c in "abc"]
            for path in (base,old,stage,next_stage):
                path.mkdir(parents=True,exist_ok=True)
                (path/"project.json").write_text('{"projectId":"test"}')
            index=dict(profile="con-us",digest=cache.discs.PROFILES["con-us"][3])
            shared=base/".rta-build/con-assets"
            def pack(iso,source,folder,*,reuse,**kwargs):
                for name in set(cache.REQUIRED)-reuse:
                    (folder/name).write_bytes(b"new")
            def read(**kwargs):
                return cache.prepare(base,host,"rta",**kwargs)
            with patch.object(cache.discs,"load",return_value=(donor,index)), \
                    patch.object(con_entry_assets,"prepare",side_effect=pack) as builder, \
                    patch.multiple(cache,ROOT=stage,INSTALL=base,CACHE=shared):
                with patch.object(cache,"CACHE",old/"engine/build/con-assets"):
                    original=read(build=True)
                builder.reset_mock()
                (old/"project.json").write_text("{}")
                self.assertFalse(cache.can_adapt(base,host,"rta"))
                (old/"project.json").write_bytes((base/"project.json").read_bytes())
                self.assertTrue(selection.previously_built("con-us",cache.discs.stamp(donor)))
                self.assertTrue(cache.can_adapt(base,host,"rta"))
                self.assertIsNone(read())  # Read-only launcher probes cannot publish.
                self.assertFalse(shared.exists())
                with patch.object(cache.os,"link",side_effect=OSError("unsupported")):
                    migrated=read(adapt=True)
                self.assertTrue(migrated.is_relative_to(shared))
                self.assertTrue(original.is_dir())
                for name in cache.REQUIRED:
                    self.assertEqual((migrated/name).read_bytes(),(original/name).read_bytes())
                old.rename(base/"retired")
                with patch.object(cache,"ROOT",next_stage):
                    self.assertEqual(read(),migrated)
                    self.assertEqual(read(build=True),migrated)
                builder.assert_not_called()
                with patch.dict(cache.REVISIONS,music=2):
                    self.assertTrue(cache.can_adapt(base,host,"rta"))
                    with patch.object(con_entry_assets,"prepare",side_effect=OSError("interrupted")):
                        with self.assertRaises(OSError):
                            read(adapt=True)
                    self.assertEqual(cache.current(migrated.parent),migrated)
                    updated=read(adapt=True)
                    self.assertTrue(builder.call_args.kwargs["audio_only"])
                    self.assertEqual(set(cache.REQUIRED)-{"music.bin"},builder.call_args.kwargs["reuse"])
                    self.assertEqual(read(),updated)
                    (updated/"entry.bin").unlink()
                    self.assertFalse(cache.can_adapt(base,host,"rta"))
                    self.assertIsNone(read(adapt=True))
                    read(build=True)
                    self.assertEqual(builder.call_args.kwargs["reuse"],{"kelethin.caq","speech.bin","music.bin"})

    def test_switch_published_editions(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp).resolve()
            host=root/"rta.iso"
            host.write_bytes(b"host")
            profiles={"con-us":(2,None,None,"us",None),"con-eu":(3,None,None,"eu",None)}
            discs=cache.discs
            def pack(iso,source,folder,**kwargs):
                for name in cache.REQUIRED:
                    (folder/name).write_bytes(b"example")
            with patch.object(cache,"CACHE",root/"assets"), patch.object(discs,"PROFILES",profiles), \
                    patch.object(con_entry_assets,"prepare",side_effect=pack) as builder, \
                    patch.object(discs.audit.disc,"Image") as image, patch.object(discs,"index_disc") as survey:
                paths={}
                folders={}
                # Simulate a pre-upgrade installation with just one active registration.
                for profile,spec in profiles.items():
                    path=paths[profile]=root/(profile+".iso")
                    path.write_bytes(bytes(spec[0]))
                    index=dict(schema=discs.SCHEMA,profile=profile,digest=spec[3],campaign="con")
                    payload=json.dumps(index).encode()
                    discs.atomic(discs.cache_path(root,profile),payload)
                    record=dict(schema=discs.SCHEMA,path=str(path),profile=profile,stamp=discs.stamp(path),
                                checksum=hashlib.sha256(payload).hexdigest())
                    discs.atomic(root/"con.json",json.dumps(record).encode())
                    folders[profile]=cache.prepare(root,host,"rta",build=True)
                    if profile=="con-us":
                        survey.return_value=index
                for profile in ("con-us","con-eu","con-us","con-eu"):
                    selection.select(root,paths[profile])
                    self.assertEqual(discs.load(root)[0],paths[profile])
                    self.assertEqual((root/"selected.path").read_text(),str(paths[profile]))
                    self.assertEqual(cache.prepare(root,host,"rta"),folders[profile])
                self.assertEqual(builder.call_count,2)
                self.assertEqual(survey.call_count,1)
                self.assertEqual(image.call_count,1)
                (root/"con.json").unlink()
                selection.select(root,paths["con-eu"])
                self.assertEqual(cache.prepare(root,host,"rta"),folders["con-eu"])
                changed=root/"other.iso"
                changed.write_bytes(b"xx")
                selection.select(root,changed)
                self.assertNotEqual(discs.load(root)[0],changed)
                discs.cache_path(root,"con-us").write_bytes(b"bad")
                selection.select(root,paths["con-us"])
                self.assertEqual(discs.load(root)[0],paths["con-eu"])
                self.assertEqual(builder.call_count,2)

    def test_incremental_builds(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            host=root/"rta.iso"
            donor=root/"con.iso"
            host.touch()
            donor.touch()
            index=dict(profile="con-us",digest="test")
            def pack(iso,source,folder,*,reuse,audio_only,**kwargs):
                self.assertEqual(set(cache.inventory(folder)),reuse)
                for name in cache.REQUIRED:
                    if name not in reuse:
                        (folder/name).write_bytes(b"packed")
            def read(**kwargs):
                return cache.prepare(root,host,"rta",**kwargs)
            with patch.object(cache,"CACHE",root/"assets"), patch.object(cache,"SCRIPTS",root), \
                    patch.object(cache.discs,"load",return_value=(donor,index)), \
                    patch.object(con_entry_assets,"prepare",side_effect=pack) as builder:
                first=read(build=True)
                (root/"con_story.py").write_text("# runtime-only change")
                self.assertEqual(read(build=True),first)
                self.assertEqual(builder.call_count,1)
                (root/"language.txt").write_text("fr")
                why=[]
                self.assertIsNone(read(explain=why.append))
                self.assertIn("language",why[0])
                second=read(build=True)
                self.assertEqual(builder.call_args.kwargs["reuse"],{"kelethin.caq","speech.bin","music.bin"})
                # An existing 0.4.0 cache has neither a music revision nor a bank.
                manifest=second/"manifest.json"
                old=json.loads(manifest.read_bytes())
                del old["inputs"]["revisions"]["music"],old["files"]["music.bin"]
                (second/"music.bin").unlink()
                manifest.write_text(json.dumps(old))
                self.assertIsNone(read())
                second=read(build=True)
                self.assertTrue(builder.call_args.kwargs["audio_only"])
                self.assertEqual(builder.call_args.kwargs["reuse"],set(cache.REQUIRED)-{"music.bin"})
                (second/"speech.bin").unlink()
                read(build=True)
                self.assertTrue(builder.call_args.kwargs["audio_only"])
                self.assertEqual(builder.call_args.kwargs["reuse"],set(cache.REQUIRED)-{"speech.bin"})
                with patch.dict(cache.REVISIONS,terrain=2):
                    read(build=True)
                    self.assertEqual(builder.call_args.kwargs["reuse"],{"speech.bin","music.bin"})
                read(build=True,clean=True)
                self.assertFalse(builder.call_args.kwargs["reuse"])
                self.assertFalse(builder.call_args.kwargs["audio_only"])
                folder=read()
                manifest=folder/"manifest.json"
                info=json.loads(manifest.read_bytes())
                del info["inputs"]["revisions"]
                info["inputs"]["builder"]="unknown"
                manifest.write_text(json.dumps(info))
                self.assertIsNone(read())
                read(build=True)
                self.assertFalse(builder.call_args.kwargs["reuse"])

    def test_automatic_host_switch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            donor=root/"donor.iso"
            donor.touch()
            hosts={"rta":root/"usa.iso","rta-eu-101":root/"eu.iso"}
            for host in hosts.values():host.touch()
            index=dict(profile="con-us",digest="test")
            def read(game,**opts):
                return cache.prepare(root,hosts[game],game,**opts)
            shared=(set(cache.REQUIRED)-cache.HOST_FILES)|{"talk.bin","background-hub.car"}
            regional=cache.HOST_FILES|{"bust-hub.lmp"}
            def pack(iso,source,folder,*,reuse,host_source,**kwargs):
                if host_source is not None:
                    self.assertEqual(shared,reuse)
                for name in (shared|regional)-reuse:
                    (folder/name).write_bytes(iso.name.encode() if name in regional else b"shared")
            with patch.object(cache,"CACHE",root/"assets"), patch.object(cache.discs,"load",return_value=(donor,index)), \
                    patch.object(con_entry_assets,"prepare",side_effect=pack) as builder:
                self.assertIsNone(read("rta",adapt=True))
                us=read("rta",build=True)
                self.assertIsNone(read("rta-eu-101"))
                self.assertTrue(cache.can_adapt(root,hosts["rta-eu-101"],"rta-eu-101"))
                (root/"language.txt").write_text("fr")
                self.assertIsNone(read("rta-eu-101",adapt=True))
                (root/"language.txt").write_text("en")
                with patch.dict(cache.REVISIONS,speech=9):
                    self.assertIsNone(read("rta-eu-101",adapt=True))
                with patch.object(cache.os,"link",side_effect=OSError("unsupported")):
                    eu=read("rta-eu-101",adapt=True)
                self.assertTrue(builder.call_args.kwargs["host_source"])
                for name in shared:
                    self.assertEqual((us/name).read_bytes(),(eu/name).read_bytes())
                for name in regional:
                    self.assertNotEqual((us/name).read_bytes(),(eu/name).read_bytes())
                for _ in range(2):
                    self.assertEqual(us,read("rta",adapt=True))
                    self.assertEqual(eu,read("rta-eu-101",adapt=True))
                self.assertEqual(builder.call_count,2)
                (eu/"entry.bin").unlink()
                self.assertIsNone(read("rta-eu-101",adapt=True))
                self.assertEqual(us,read("rta"))
                self.assertEqual(builder.call_count,2)

    def test_publish(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            host=root/"rta.iso"
            donor=root/"con.iso"
            host.write_bytes(b"host")
            donor.write_bytes(b"source")
            index=dict(profile="con-us",digest="test")
            def pack(iso,source,folder,**kwargs):
                for name in cache.REQUIRED:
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
