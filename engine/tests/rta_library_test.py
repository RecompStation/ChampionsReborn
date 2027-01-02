"""Portable save acceptance checks using only synthetic campaigns and temporary profiles."""
import contextlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
import rta_library as lib
import rta_achievements as achievements
import rta_saves as saves
import mcformat as mc

P = lib.FIRST
DIGEST = lib.sha(b"1|")


def sample(level=18):
    data = bytearray(lib.SIZE)
    data[:3] = b"hub"
    struct.pack_into("<HHH", data, 0x68, lib.HERO, 1, 1)
    struct.pack_into("<I", data, 0x31c, 1)
    data[P:P+4] = b"Aesa"
    data[P+88] = level
    data[P+0x43f0:P+0x43f0+68] = b"\xff"*68
    struct.pack_into("<i", data, P+228, 500)
    struct.pack_into("<HHHH", data, P+0x4b08, 11, 2, 65535, 65535)
    return bytes(data)


def items(code, slots):
    root = "/"+code
    return [("folder", root), ("file", root+root, bytes(760))]+[
        ("file", root+root+"_slot"+str(i), data) for i, data in enumerate(slots)]


class Library(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name).resolve()
        self.root = self.home/"Reborn/Universal"
        env = patch.dict(os.environ, RTA_CONTENT_HASH=DIGEST, RTA_CONTENT_V1="1|",
                         RTA_LIBRARY_GAME="rta", RTA_LIBRARY_SESSION=lib.identifier(),
                         RTA_LIBRARY_BASE="", RTA_READONLY="0")
        env.start()
        self.addCleanup(env.stop)

    def book(self):
        return lib.read(self.root, lib.pointer(self.root))

    def session(self, game="rta"):
        os.environ.update(RTA_LIBRARY_SESSION=lib.identifier(), RTA_LIBRARY_GAME=game,
                          RTA_LIBRARY_BASE=lib.prepare(self.root))

    def test_achievement_backfill(self):
        # Use an isolated editor catalog, including a hidden reward added
        # after the character has already met the goal.
        definition = {"id":"example", "name":"Test hero", "description":"Reach level ten.",
                      "category":"Journey", "enabled":True, "hidden":True, "scope":"character",
                      "match":"all", "class":0, "race":"Barbarian", "points":7,
                      "title":"Glorious", "icon":"shield",
                      "conditions":[{"metric":"level","campaign":"any","difficulty":0,"target":10}]}
        catalog = self.home/"catalog.json"
        def rows():
            lib.world_rows(self.root)
            return [row.split("\t") for row in (self.root/"achievements.tsv").read_text().splitlines()]
        with patch.object(achievements, "CATALOG", catalog):
            catalog.write_text(json.dumps([definition]))
            self.assertFalse(lib.prepare(self.root, launcher=True))
            self.assertEqual(rows()[0], ["example","Hidden Achievement","","","star","0","","0",
                                         "0","","1","","","-1",""])
            self.assertFalse(lib.pointer(self.root))
            version = lib.save(self.root, items(lib.US,[sample()]))
            earned, = rows()
            self.assertEqual(earned[6:9], ["Glorious","10","10"])
            self.assertRegex(earned[9], r"^\d{4}-\d\d-\d\d \d\d:\d\d$")
            title = dict(id="glory", name="The Glorious", position="below")
            linked = dict(definition, title="glory")
            catalog.write_text(json.dumps(dict(titles=[title], achievements=[linked])))
            updated = rows()[0]
            self.assertEqual((updated[6], updated[9], updated[15]), ("The Glorious", earned[9], "below"))
            for titles in ([], [title, title], [dict(title, position="left")]):
                with self.assertRaises(ValueError):
                    achievements.validate(dict(titles=titles, achievements=[linked]))
            added = dict(definition, id="late")
            catalog.write_text(json.dumps([definition, added]))
            self.session("rta-eu-101")
            self.assertEqual(rows()[1][9], "Retroactive")
            self.assertEqual(version, lib.pointer(self.root))
            # A later catalog edit and character deletion cannot revoke an unlock.
            definition["conditions"][0]["target"] = 60
            catalog.write_text(json.dumps([dict(definition,name="Changed")]))
            with lib.locked(self.root):
                lib.commit(self.root, lib.empty(), version)
            self.assertEqual(rows()[0][9], earned[9])
            profile = self.root
            self.root = self.home/"second"/"Universal"
            self.assertEqual(rows()[0][10], "1")
            self.root = profile
            self.session("rta")
            catalog.write_text("not JSON")
            with contextlib.redirect_stderr(io.StringIO()):
                lib.save(self.root, items(lib.US,[sample()]))
            self.assertTrue(self.book()["heroes"])

    def test_achievement_conditions(self):
        a = {"id":"proof", "name":"Test", "category":"Journey","title":"", "icon":"star",
             "scope":"character", "hidden":False, "enabled":True, "class":-1, "race":"",
             "description":"Both campaigns", "points":1, "match":"all",
             "conditions":[dict(metric="completed",target=1,campaign=c,difficulty=3)
                           for c in ("con","rta")]}
        achievements.validate([a])
        for bad in ([a, a], [dict(a,name="bad\tname")], [dict(a,conditions=[])],
                    [dict(a,race="No Such Race")], [dict(a,**{"class":7})]):
            with self.assertRaises(ValueError):
                achievements.validate(bad)
        book = lib.empty()
        for body, tag, campaign in ((8,0x434c5308,"con"),(9,0x53500108,"rta")):
            data = bytearray(sample())
            data[P+84] = body
            struct.pack_into("<I",data,P+19500,tag)
            data[:20] = b"gameComplete".ljust(20,b"\0")
            data[0x6c] = 3
            key = lib.ingest(book, data, campaign=campaign)
            hero, = book["runs"][key]["party"]
            entry = book["heroes"][hero]
            entry["statistics"] = {campaign:dict(kills=10)}
            entry["playtime_ms"] = {campaign:30000}
        roster = achievements.characters(book)
        self.assertEqual(achievements.progress(a, roster)[:2], (1,2))
        a.update(scope="profile", race="Dark Elf")
        a["class"] = 8
        self.assertEqual(achievements.progress(a, roster)[:2], (2,2))
        a["conditions"][0]["difficulty"] = 1
        self.assertEqual(achievements.progress(a, roster)[:2], (1,2))
        a.update(match="any")
        self.assertEqual(achievements.progress(a, roster)[:2], (1,1))
        for metric, target in (("kills",20),("minutes",1)):
            a["conditions"] = [dict(metric=metric,target=target,campaign="any",difficulty=0)]
            self.assertEqual(achievements.progress(a, roster)[:2], (target,target))
            self.assertEqual(achievements.progress(dict(a,race="Wood Elf"), roster)[0], 0)
            self.assertEqual(achievements.progress(dict(a,**{"class":0}), roster)[0], 0)

    def test_class_mastery(self):
        rule = dict(metric="classes_at_80", campaign="any", target=7, difficulty=0)
        item = {"id":"master","name":"Master","category":"Classes","icon":"crown","title":"Master",
                "enabled":True,"description":"Master every class.","points":100,"scope":"profile",
                "match":"all","class":-1,"race":"","hidden":True,"conditions":[rule]}
        achievements.validate([item])
        for invalid in (dict(item, scope="character"), dict(item, conditions=[dict(rule,target=8)])):
            with self.assertRaises(ValueError):
                achievements.validate([invalid])
        roster = [("High Elf", job, level, {"con":{"level":level},"rta":{"level":70}})
                  for job, level in [(0,80),(0,80),(1,79),(8,80),(2,80)]]
        self.assertEqual(achievements.measure(rule, roster), 2)
        self.assertEqual(achievements.measure(dict(rule,campaign="con"), roster), 2)
        self.assertEqual(achievements.measure(dict(rule,campaign="rta"), roster), 0)
        roster[2][3]["rta"]["level"] = 80
        self.assertEqual(achievements.measure(rule, roster), 3)
        roster.extend(("High Elf", j, 80, {}) for j in range(3,7))
        self.assertEqual(achievements.progress(item, roster)[:2], (7,7))

    def test_achievement_legacy_counters(self):
        # The old 23-value receipt and new 32-value receipt can arrive at the
        # same checkpoint. Neither retries nor unplayed copies earn more kills.
        book = lib.empty()
        key = lib.ingest(book,sample())
        hero, = book["runs"][key]["party"]
        legacy = [1,60000,0,100,5,2,450,230]+[0]*15
        current = legacy + [8,33,1]+[0]*6
        for played in (legacy,current,legacy,current):
            lib.record_statistics(book,key,"test",played)
        lib.copy_hero(book,hero)
        stats = book["heroes"][hero]["statistics"]["rta"]
        self.assertEqual((stats["kills"],stats["online_kills"],stats["online_bosses"]),(100,33,1))
        catalog = self.home/"catalog.json"
        catalog.write_text("[]")
        with patch.object(achievements,"CATALOG",catalog):
            lib.commit(self.root,book,"")
        catalog.write_text(json.dumps([{"id":"hunter","name":"Hunter","description":"Kill 100 enemies.",
            "category":"Hunting","icon":"star","title":"","scope":"profile","class":-1,"race":"",
            "match":"all","enabled":True,"hidden":False,"points":5,
            "conditions":[dict(metric="kills",target=100,campaign="any",difficulty=0)]}]))
        with patch.object(achievements,"CATALOG",catalog):
            with patch.dict(os.environ,RTA_READONLY="1"):
                lib.world_rows(self.root)
                self.assertFalse((self.root/"achievements.json").exists())
            lib.world_rows(self.root)
            self.assertEqual(json.loads((self.root/"achievements.json").read_bytes())["hunter"],"Retroactive")
            progress = achievements.measure(dict(metric="kills",campaign="any",target=1000),
                                            achievements.characters(self.book()))
            self.assertEqual(progress,100)

    def test_active_checkpoint(self):
        """Real helper stream. IDs survive reordering, regional changes, and Save As."""
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        os.environ.update(RTA_NATIVE_PARTY="8",RTA_NATIVE_PARTY_SAVES="1",RTA_INSTANCE="1",
                          RTA_SAVES=str(self.root),RTA_CON_LIBRARY=str(self.root),
                          RTA_CON_ASSETS=str(assets),RTA_CON_ROUTE_CHECKPOINTS="1",
                          RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB="")
        def pipe(*args,data=b""):
            return subprocess.check_output([sys.executable,"-I","-B","-S",saves.__file__,*map(str,args),
                                            "--defeats"],input=data)
        def checkpoint(active,level,player=0,source=None):
            header=pipe("active-prefix",int(con),active)
            generation,index,key,empty=struct.unpack("<19si32s?",header[:56])
            self.assertEqual(empty,not self.book()["runs"])
            data=sample(level)
            raw=mc.make_card(time.localtime(),items=items(lib.REGIONS[os.environ["RTA_LIBRARY_GAME"]],[data]))
            args=["store-world"]
            identity=b""
            if player:
                args=["store-native-owner",player,19,int(con)]
                identity=data[P:P+32]+data[P+80:P+88]
            pipe(*args,generation.decode(),index,int(con),1,key.decode(),*([source] if source else []),
                 "--played",1,level*60000,0,level,1,2,300,450,*([0]*15),data=bytes(4)+identity+raw)
            self.assertIn(key.decode(),self.book()["runs"])
            return key.decode()
        for con in (False,True):
            self.session("rta")
            first=checkpoint("-",18)
            self.assertEqual(first,checkpoint(first,19))
            self.assertEqual(self.book()["runs"][first]["played_ms"],19*60000)
            row=lib.world_rows(self.root)[23:215]
            self.assertEqual(int.from_bytes(row[176:179],"little"),19)
            self.assertEqual(int.from_bytes(row[179:182],"little"),19)
            details=pipe("world-overview",0)[23:]
            self.assertEqual(struct.unpack_from("<5Q",details),(19,1,2,300,450))
            self.assertEqual(struct.unpack_from("<QBB",details,40 if con else 98),(19,0,1))
            before=lib.pointer(self.root)
            def preview(key,*tokens):
                return pipe("active-overview",key,int(con),*tokens,"--played",1,21*60000,0,
                            23,1,2,345,490,*([0]*15))[23:]
            live=preview(first,"-","-")
            self.assertEqual(len(live),384)
            self.assertEqual(struct.unpack_from("<5Q",live),(23,1,2,345,490))
            self.assertEqual(struct.unpack_from("<Q",live,40 if con else 98),(21,))
            self.assertEqual(struct.unpack_from("<5Q",live,192),(0,)*5)
            token=self.book()["heroes"][self.book()["runs"][first]["party"][0]]["token"]
            self.assertEqual(preview("-",token),live[:192])
            self.assertEqual(lib.pointer(self.root),before)
            self.assertEqual(pipe("world-overview",0)[23:],details)
            branch=checkpoint("-",20,source=first)
            self.assertEqual(struct.unpack_from("<5Q",pipe("world-overview",0),23),(20,1,2,300,450))
            self.assertEqual(self.book()["runs"][branch]["played_ms"],60000)
            self.assertNotEqual(first,branch)
            book=self.book()
            self.assertEqual(book["runs"][first]["party"],book["runs"][branch]["party"])
            self.assertEqual(lib.worlds(book)[0],branch)
            self.session("rta-eu-101")
            index=lib.worlds(book).index(first)
            header=pipe("world-prefix",lib.pointer(self.root),index,int(con),0,"--binding")
            self.assertEqual(header[23:55].decode(),first)
            for seat in (2,8):
                guest=checkpoint("-",21,seat)
                self.assertEqual(guest,checkpoint(guest,22,seat))
                self.assertEqual(book["runs"][first],self.book()["runs"][first])
            self.assertEqual(first,checkpoint(first,23))
            pipe("finish-statistics",first,int(con),"--played",1,24*60000,1,24,1,2,300,450,*([0]*15))
            self.assertEqual(pipe("world-overview",0)[23+(40 if con else 98)+8],1)
            self.assertEqual(lib.worlds(self.book())[0],first)
            self.assertEqual(self.book()["runs"][branch],book["runs"][branch])
            lib.delete_world(self.root,lib.pointer(self.root),0,con,0,con)
            self.assertNotEqual(first,checkpoint(first,24))
            self.assertEqual(self.book()["runs"][branch],book["runs"][branch])
            with self.assertRaises(ValueError):
                lib.mount_world(self.root,None,-1,not con,True,active=branch,with_binding=True)

    def test_native_party_owner(self):
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        for game,code in lib.REGIONS.items():
            for con in (False,True):
                for player in range(1,9):
                    with self.subTest(game=game,con=con,player=player):
                        self.root=self.home/f"{game}-{con}-{player}"/"Universal"
                        os.environ.update(RTA_NATIVE_PARTY="8",RTA_NATIVE_PARTY_SAVES="1",RTA_INSTANCE="1",
                            RTA_SAVES=str(self.root),RTA_LIBRARY_GAME=game,RTA_CON_LIBRARY=str(self.root),
                            RTA_CON_ASSETS=str(assets),RTA_CON_ROUTE_CHECKPOINTS="1",
                            RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB="")
                        # Keep one unrelated slot, overwrite the other.
                        lib.save(self.root,items(code,[sample(12)]),con=con)
                        lib.save(self.root,items(code,[sample(12),sample(16)]),con=con)
                        before=self.book()
                        first,selected=lib.native_slots(before,con)[:2]
                        identity=sample()[P:P+32]+sample()[P+80:P+88]
                        owner=(player,9,identity)
                        image=bytearray(sample())
                        struct.pack_into("<H",image,0x6a,4)
                        struct.pack_into("<I",image,0x31c,4)
                        for i in range(4):
                            pos=P+i*lib.STRIDE
                            image[pos-14]=i+1
                            image[pos:pos+lib.HERO]=sample()[P:P+lib.HERO]
                            if i!=min(player-1,3):image[pos:pos+4]=b"Peer"
                        def write(data,who=owner,other=sample(12)):
                            # Physical seat 4 hosts the extra players, but the
                            # local statistics always arrive in receipt row 0.
                            played = [1,1000,0,12,3,0,0,0]+[0]*15+[8,12,3]+[0]*6
                            return lib.save(self.root,items(code,[other,bytes(data)]),con=con,
                                            native_owner=who,played=played)
                        if player in (2,3):
                            # Standard room snapshots may contain just the occupied seats.
                            struct.pack_into("<H",image,0x6a,player)
                            struct.pack_into("<I",image,0x31c,player)
                        version=write(image)
                        self.assertEqual(version,write(image))
                        after=self.book()
                        self.assertEqual(lib.native_slots(after,con),lib.native_slots(before,con))
                        self.assertEqual(after["runs"][first],before["runs"][first])
                        self.assertEqual(len(after["heroes"]),3)
                        hero,=after["runs"][selected]["party"]
                        campaign = "con" if con else "rta"
                        stats = after["heroes"][hero]["statistics"][campaign]
                        self.assertEqual((stats["online_kills"],stats["online_bosses"],stats["party_size"]),
                                         (12,3,8))
                        self.assertFalse(any("statistics" in h for key,h in after["heroes"].items()
                                             if key!=hero))
                        restored=lib.con_slot(after,selected) if con else lib.resume(after,selected)
                        self.assertEqual(restored[P-14],min(player,4))
                        self.assertNotIn(b"Peer",restored)
                        # Original online save format carries just the owner.
                        version=write(sample(19))
                        self.assertEqual(self.book()["heroes"][hero]["statistics"][campaign]["online_kills"],12)
                        self.assertEqual(self.book()["runs"][selected]["party"],[hero])
                        self.assertEqual(lib.tagged(self.book()["heroes"][hero])[88],19)
                        with self.assertRaises(ValueError):write(sample(20),(player,9,b"Peer"+identity[4:]))
                        with self.assertRaises(ValueError):write(sample(20),other=sample(21))
                        with self.assertRaises(ValueError):lib.save(self.root,items(code,[sample(20)]),con=con,native_owner=owner)
                        with patch.dict(os.environ,RTA_INSTANCE="2"), self.assertRaises(ValueError):write(sample(20))
                        with patch.dict(os.environ,RTA_READONLY="1"), self.assertRaises(ValueError):write(sample(20))
                        self.assertEqual(version,lib.pointer(self.root))
                        for old,new in ((19,20),(21,20)):
                            lib.save(self.root,items(code,[sample(12),sample(old),sample(new)]),
                                     con=con,native_owner=owner)
                        after=self.book()
                        self.assertEqual(after["runs"][first],before["runs"][first])
                        self.assertEqual(lib.native_slots(after,con)[1],selected)
                        self.assertEqual(after["runs"][selected]["party"],[hero])
                        self.assertEqual(lib.tagged(after["heroes"][hero])[88],21)

    def test_native_party_transfer(self):
        """The exact async helper stream, including identity and defeat bytes."""
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        os.environ.update(RTA_NATIVE_PARTY="8",RTA_NATIVE_PARTY_SAVES="1",RTA_INSTANCE="1",
                          RTA_SAVES=str(self.root),RTA_CON_LIBRARY=str(self.root),
                          RTA_CON_ASSETS=str(assets),RTA_CON_ROUTE_CHECKPOINTS="1",
                          RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB="")
        lib.save(self.root,items(lib.US,[sample()]))
        original=self.book()
        hero,=original["heroes"]
        owner=lib.tagged(original["heroes"][hero])
        identity=owner[:32]+owner[80:88]
        kills=struct.pack("<8sI3f",b"fay1",1,1,2,3)
        def pipe(level,con,player,epoch,completion=b""):
            data=bytearray(sample(level))
            data[P+20:P+32]=owner[20:32]
            raw=mc.make_card(time.localtime(),items=items(lib.REGIONS[os.environ["RTA_LIBRARY_GAME"]],[bytes(data)]))
            subprocess.run([sys.executable,"-I","-B","-S",saves.__file__,"store-native-owner",
                            str(player),str(epoch),str(int(con)),"--defeats"],
                           input=struct.pack("<I",len(kills))+kills+identity+raw+completion,check=True)
        self.session("rta-eu-101")
        pipe(19,True,8,1)
        book=self.book()
        self.assertEqual(book["visible"],original["visible"])
        con_key=book["kelethin_slots"][0]
        self.assertEqual(book["runs"][con_key]["party"],[hero])
        self.assertEqual(lib.resume(book,book["visible"][0])[P+88],19)
        self.session("rta")
        pipe(20,False,5,2)
        book=self.book()
        self.assertEqual(lib.con_slot(book,con_key)[P+88],20)
        self.assertEqual(len(book["heroes"]),1)
        self.assertEqual(len(book["runs"]),2)
        self.assertEqual(book["visible"],original["visible"])
        for run in book["runs"].values():
            self.assertEqual(lib.decode(run["defeats_v1"]),kills)
        self.session("rta-eu-101")
        pipe(21,False,7,3,bytes([8])+bytes(760))
        version=lib.pointer(self.root)
        book=self.book()
        for game,code in lib.REGIONS.items():
            self.session(game)
            for index,key in enumerate(lib.worlds(book)):
                con=book["runs"][key]["campaign"]=="con"
                def load(op,*flags):
                    return subprocess.check_output([sys.executable,"-I","-B","-S",saves.__file__,op,
                        version,str(index),str(int(con)),*flags,"--defeats"])
                expected=lib.con_slot(book,key) if con else lib.resume(book,key)
                prefix=struct.pack("<I",len(kills))+kills
                self.assertEqual(load("lobby-world"),struct.pack("<I",1)+prefix+expected)
                data=load("world-prefix","0")
                self.assertTrue(data.startswith(prefix))
                pages=int.from_bytes(data[len(prefix):len(prefix)+2],"little")
                card=data[len(prefix)+2:]
                self.assertEqual(len(card),pages*mc.RAW_PAGE)
                restored=[]
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertFalse(mc.check_card("native",card.ljust(8650752,b"\xff"),restored))
                settings,slots=lib.split(restored,code)
                self.assertEqual(slots,{0:expected})
                self.assertEqual(slots[0][P+88],21)
                self.assertEqual(slots[0][P+20:P+32],owner[20:32])
                self.assertEqual(len(lib.seats(slots[0])),1)
                self.assertTrue(lib.decode(settings["config"])[0]&8)

    def test_defeats_follow_world(self):
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        os.environ.update(RTA_SAVES=str(self.root),RTA_CON_LIBRARY=str(self.root),
                          RTA_CON_ASSETS=str(assets),RTA_CON_ROUTE_CHECKPOINTS="1",
                          RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB="")
        def pipe(*args,data=b""):
            return subprocess.check_output([sys.executable,"-B",saves.__file__,*args,"--defeats"],input=data)
        for con in (0,1):
            kills=struct.pack("<8sI3f",b"fay1",1,con,3,4)
            with self.assertRaises(ValueError):lib.checked_defeats(kills[:-1])
            with self.assertRaises(ValueError):lib.checked_defeats(kills*2)
            raw=mc.make_card(time.localtime(),items=items(lib.US,[sample(18+con)]))
            pipe("store-world",lib.pointer(self.root) or "0"*19,"-1",str(con),"1",
                 data=struct.pack("<I",len(kills))+kills+raw)
        self.session("rta-eu-101")
        version=lib.pointer(self.root)
        for index,key in enumerate(lib.worlds(self.book())):
            con=int(self.book()["runs"][key]["campaign"]=="con")
            prefix=struct.pack("<I8sI3f",24,b"fay1",1,con,3,4)
            args=(version,str(index),str(con))
            self.assertEqual(pipe("lobby-world",*args),struct.pack("<I",1)+prefix+
                             lib.mount_world(self.root,version,index,con,False,lobby=True))
            self.assertEqual(pipe("world-prefix",*args,"0")[:28],prefix)
            self.assertEqual(pipe("world-prefix",*args,"1")[:4],bytes(4))
        self.assertEqual(len(lib.worlds(self.book())),2)

    def test_import_roster(self):
        book = lib.empty()
        keys = [lib.register(book, sample(i)[P:P+lib.HERO]) for i in range(1,56)]
        book["import"] = keys[-1]
        lib.commit(self.root, book, "")
        version = lib.pointer(self.root)
        for game in ("rta", "rta-eu-101"):
            with patch.dict(os.environ, RTA_LIBRARY_GAME=game):
                rows = lib.import_records(self.root)
                self.assertEqual([r[88] for r in rows], [55]+list(range(1,55)))
                self.assertEqual(len({r[20:32] for r in rows}), 55)
                for r in rows:
                    self.assertEqual(r[36:68], b"None"+bytes(28))
                    self.assertEqual(r[68:], sample(r[88])[P+68:P+lib.HERO])
                self.assertEqual(lib.pointer(self.root), version)

    def test_browser_overwrite_new_hero(self):
        from con_slots import SLOTS
        trial=self.root.parent
        trial.mkdir()
        (trial/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        with patch.dict(os.environ,RTA_CON_ASSETS=str(trial),RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB=""):
            for con in (True,False):
                with self.subTest(con=con):
                    self.session()
                    def write(data,index):
                        version=lib.pointer(self.root) or "0"*19
                        lib.mount_world(self.root,version,index,con,True)
                        lib.save(self.root,items(lib.US,[data]),con=con,mount=(version,index,True))
                    write(sample(),-1)
                    before=self.book()
                    key=lib.worlds(before)[0]
                    hero,=before["runs"][key]["party"]
                    for level in (19,20):
                        write(sample(level),0)
                        after=self.book()
                        self.assertEqual(set(after["runs"]),set(before["runs"]))
                        self.assertEqual(set(after["heroes"]),set(before["heroes"]))
                        self.assertEqual(after["runs"][key]["party"],[hero])
                        self.assertEqual(lib.tagged(after["heroes"][hero])[88],level)
                    self.session()
                    write(sample(2),0)
                    other=self.book()
                    self.assertEqual(set(other["runs"]),set(before["runs"]))
                    self.assertNotEqual(other["runs"][key]["party"],[hero])
                    self.assertEqual(lib.tagged(other["heroes"][hero])[88],20)
                    write(sample(3),-1)
                    self.assertEqual(len(self.book()["runs"]),len(before["runs"])+1)

    def test_route_checkpoints(self):
        from con_slots import LOCATIONS, SLOTS
        trial = self.root.parent
        trial.mkdir()
        manifest = trial/"campaign.txt"
        manifest.write_text("".join(f"{slot} {room} 4096 128 1024 1\n"
                                    for room, slot in SLOTS.items()))
        with patch.dict(os.environ, RTA_CON_ASSETS=str(trial), RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_CON_CHECKPOINTS="1", RTA_CON_TEST_HUB=""):
            self.session()
            self.assertEqual(len(LOCATIONS),65)
            for location, slot in LOCATIONS.items():
                with self.subTest(location=location):
                    data = slot.encode().ljust(20,b"\0")+sample()[20:]
                    lib.save(self.root,items(lib.US,[data]),con=True)
                    book = self.book()
                    key = book["kelethin_slots"][0]
                    self.assertEqual(len(book["heroes"]),1)
                    self.assertEqual(book["runs"][key]["checkpoint"],location)
                    projected = lib.con_slot(book,key)
                    self.assertEqual(lib.area(projected),slot)
                    self.assertEqual(projected[32:P],data[32:P])
            self.session()
            second = b"hub".ljust(20,b"\0")+sample(7)[20:]
            lib.save(self.root,items(lib.US,[projected,second]),con=True)
            book = self.book()
            first, other = book["kelethin_slots"][:2]
            self.assertEqual(first,key)
            self.assertNotEqual(first,other)
            self.assertEqual(book["runs"][other]["checkpoint"],"kelethin")
            self.assertEqual(lib.area(lib.con_slot(book,first)),slot)
            with patch.dict(os.environ,RTA_CON_ROUTE_CHECKPOINTS=""):
                with self.assertRaises(ValueError):
                    lib.check_con_session(book,self.root)
            with self.assertRaises(ValueError):
                lib.save(self.root,items(lib.US,[b"bad".ljust(20,b"\0")+sample()[20:]]),con=True)
            manifest.write_text("")
            with self.assertRaises(ValueError):
                lib.check_con_session(book,self.root)

    def test_guest_checkpoint(self):
        from con_slots import LOCATIONS, SLOTS
        trial=self.root.parent
        trial.mkdir()
        (trial/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        with patch.dict(os.environ,RTA_CON_ASSETS=str(trial),RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB=""):
            lib.save(self.root,items(lib.US,[sample()]),con=True)
            book=self.book()
            key=book["kelethin_slots"][0]
            original=book["runs"][key]
            hero,=original["party"]
            old=lib.con_slot(book,key)
            world=bytearray(old)
            world[:20]=LOCATIONS["beachhub"].encode().ljust(20,b"\0")
            world[0x13418:0x1341c]=b"trip"
            world[P:P+lib.HERO]=bytes(lib.HERO)
            world[P:P+6]=b"Host00"
            world[P+lib.STRIDE-14:P+4*lib.STRIDE-14]=b"!"*(3*lib.STRIDE)
            for seat in (1,2,3):
                struct.pack_into("<H",world,0x6a,seat+1)
                struct.pack_into("<I",world,0x31c,seat+1)
                pos=P+seat*lib.STRIDE
                world[pos-14:pos]=bytes([seat])*14
                world[pos:pos+lib.HERO]=old[P:P+lib.HERO]
                world[pos+88]=25
                struct.pack_into("<3f",world,pos+36,10,20,30)
                index,solo=lib.guest_checkpoint(book,world,seat,hero,1)
                self.assertEqual(index,1)
                self.assertEqual(list(lib.seats(solo)),[P])
                self.assertEqual(solo[P-14:P+lib.HERO],world[pos-14:pos+lib.HERO])
                self.assertEqual(solo[P+lib.HERO:P+lib.HERO+3*lib.STRIDE],bytes(3*lib.STRIDE))
                world[pos:pos+lib.HERO]=bytes(lib.HERO)
            for invalid in (0,1,3,4):
                with self.assertRaises(ValueError):
                    lib.guest_checkpoint(book,world,invalid,hero,1)
            world[pos:pos+lib.HERO]=solo[P:P+lib.HERO]
            with self.assertRaises(ValueError):
                lib.guest_checkpoint(book,world,3,hero,2)
            with self.assertRaises(ValueError):
                lib.guest_checkpoint(dict(book,kelethin_slots=[key]*5),world,3,hero,1)
            self.session("rta-eu-101")
            base=lib.pointer(self.root)
            version,shared,revision=lib.save_guest(self.root,world,3,hero,1,base)
            after=self.book()
            self.assertEqual(list(after["heroes"]),[hero])
            self.assertEqual(after["runs"][key],original)
            copy=after["kelethin_slots"][1]
            self.assertNotEqual(copy,key)
            self.assertEqual(after["runs"][copy]["checkpoint"],"beachhub")
            self.assertEqual(lib.con_slot(after,copy)[0x13418:0x1341c],b"trip")
            self.assertEqual(lib.con_slot(after,key)[P+88],25)
            self.assertEqual(copy,shared)
            with self.assertRaises(ValueError):
                lib.save_guest(self.root,world,3,hero,revision,base,previous=copy)
            with self.assertRaises(ValueError):
                lib.save_guest(self.root,world,3,hero,revision,version,previous=key)
            self.assertEqual(lib.pointer(self.root),version)
            world[0x13418:0x1341c]=b"next"
            _,again,_=lib.save_guest(self.root,world,3,hero,revision,version,previous=copy)
            self.assertEqual(again,copy)
            final=self.book()
            self.assertEqual(final["kelethin_slots"],[key,copy,None,None,None])
            self.assertEqual(final["runs"][key],original)
            self.assertEqual(lib.con_slot(final,copy)[0x13418:0x1341c],b"next")
            # A new character can have the same name as a local one. Bind
            # only its creation seat until it reloads with a Universal tag.
            world[pos+20:pos+32]=bytes(12)
            current=lib.pointer(self.root)
            version,fresh,revision=lib.save_guest(self.root,world,3,None,0,current)
            new_hero,=self.book()["runs"][fresh]["party"]
            self.assertNotEqual(new_hero,hero)
            world[pos+88]=26
            with patch.dict(os.environ,RTA_LIBRARY_SESSION=lib.identifier()):
                with self.assertRaises(ValueError):
                    lib.save_guest(self.root,world,3,new_hero,revision,version,previous=fresh)
            lib.save_guest(self.root,world,3,new_hero,revision,version,previous=fresh)
            updated=self.book()
            self.assertEqual(lib.con_slot(updated,fresh)[P+88],26)
            self.assertEqual(lib.con_slot(updated,copy)[P+88],25)
            self.assertEqual(len(updated["heroes"]),2)
            self.session()
            base=lib.pointer(self.root)
            world[pos:pos+lib.HERO]=lib.con_slot(updated,copy)[P:P+lib.HERO]
            identity=bytes(world[pos:pos+32])
            def write(seat,tag,source=updated):
                # The guest browser may select an occupied slot. It only
                # chooses the source record, never the local destination.
                data=[lib.con_slot(source,k) for k in source["kelethin_slots"] if k]
                data[0]=bytes(world)
                raw=mc.make_card(time.localtime(),items=items(lib.US,data))
                with contextlib.redirect_stderr(io.StringIO()):
                    played = [1,30000,0,11,2,0,0,0]+[0]*15+[4,11,2]+[0]*6
                    return saves.store(self.root,raw,con=True,guest=(seat,tag),played=played)
            with self.assertRaises(ValueError):
                write(2,identity)
            self.assertEqual(lib.pointer(self.root),base)
            saved=write(3,identity)
            self.assertEqual(write(3,identity),saved)
            world[pos+88]=27
            # Lose the writer on either side of the atomic pointer change.
            # Replaying the same card after a lost acknowledgement must not
            # advance the hero a second time or allocate another campaign.
            replace=Path.replace
            def interrupt(source,target):
                if target==self.root/"current":
                    if published:
                        replace(source,target)
                    raise ConnectionAbortedError("guest disconnected")
                return replace(source,target)
            before=self.book()
            for published in (False,True):
                with patch.object(Path,"replace",interrupt), self.assertRaises(ConnectionAbortedError):
                    write(3,identity)
                if not published:
                    self.assertEqual(lib.pointer(self.root),saved)
                    self.assertEqual(self.book(),before)
            committed=lib.pointer(self.root)
            self.assertNotEqual(committed,saved)
            self.assertEqual(write(3,identity),committed)
            guest=self.book()
            self.assertEqual(guest["heroes"][hero]["statistics"]["con"]["online_kills"],11)
            self.assertNotIn("statistics",guest["heroes"][new_hero])
            self.assertEqual(guest["runs"][key],original)
            self.assertEqual(guest["kelethin_slots"][:3],[key,copy,fresh])
            self.assertIsNone(guest["kelethin_slots"][4])
            self.assertEqual(lib.con_slot(guest,guest["kelethin_slots"][3])[P+88],27)
            self.assertEqual(len(guest["heroes"]),2)
            # Leave the room and save in RTA without restarting the process.
            lib.save(self.root,items(lib.US,[sample(7)]))
            self.assertEqual(self.book()["kelethin_slots"],guest["kelethin_slots"])
            self.assertNotIn("guest_write",self.book())
            # Rejoin with the latest hero. A quest change between offer and
            # confirmation belongs to the new shared world only.
            self.session()
            prior=self.book()
            last=prior["kelethin_slots"][3]
            world[pos:pos+lib.HERO]=lib.con_slot(prior,last)[P:P+lib.HERO]
            offered=bytes(world)
            world[0x13418:0x1341c]=b"done"
            saved=write(3,bytes(world[pos:pos+32]),prior)
            joined=self.book()
            self.assertEqual(joined["kelethin_slots"][:4],prior["kelethin_slots"][:4])
            self.assertEqual(joined["runs"][last],prior["runs"][last])
            self.assertEqual(joined["visible"],prior["visible"])
            new=joined["kelethin_slots"][4]
            self.assertEqual(joined["runs"][new]["party"],[hero])
            self.assertEqual(lib.con_slot(joined,new)[0x13418:0x1341c],b"done")
            self.assertNotEqual(offered[0x13418:0x1341c],b"done")
            self.assertEqual(lib.pointer(self.root),saved)

    def test_world_browser(self):
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        with patch.dict(os.environ,RTA_CON_LIBRARY=str(self.root),RTA_CON_ASSETS=str(assets),
                        RTA_CON_ROUTE_CHECKPOINTS="1",RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB=""):
            lib.mount_world(self.root,"0"*19,-1,False,True)
            for n in range(7):
                if n:
                    lib.mount_world(self.root,lib.pointer(self.root),-1,False,True)
                lib.save(self.root,items(lib.US,[sample(n+1)]),mount=(lib.pointer(self.root) or "0"*19,-1,True))
            lib.save(self.root,items(lib.US,[sample(24)]),con=True)
            original=self.book()
            old=lib.pointer(self.root)
            keys=lib.worlds(original)
            self.assertEqual(len(keys),8)
            packet=lib.world_rows(self.root)
            self.assertEqual(len(packet),23+8*192)
            row=packet[23:23+192]
            self.assertEqual(row[0],1)
            self.assertEqual(row[50:70].rstrip(b"\0"),b"Aesa")
            self.assertEqual(row[70:73],bytes([24,0,0]))
            self.assertEqual(row[77:158],bytes(3*27))
            self.assertEqual(row[158],1)
            self.assertRegex(row[159:175],rb"\d{4}-\d{2}-\d{2} \d{2}:\d{2}")
            self.assertEqual(original["runs"][keys[0]]["campaign"],"con")
            # The multiplayer picker filters by campaign, retaining the original
            # generation and index even for worlds outside the card projection.
            for index,key in enumerate(keys):
                con=index==0
                expected=lib.con_slot(original,key) if con else lib.resume(original,key)
                self.assertEqual(lib.mount_world(self.root,old,index,con,False,lobby=True),expected)
                with patch.dict(os.environ,RTA_READONLY="1",RTA_LIBRARY_BASE="",RTA_LIBRARY_SESSION=lib.identifier()):
                    self.assertEqual(lib.mount_world(self.root,old,index,con,False,lobby=True),expected)
                    with self.assertRaises(ValueError):
                        lib.mount_world(self.root,old,index,con,True)
                    with self.assertRaises(ValueError):
                        lib.mount_world(self.root,"0"*19,index,con,False,lobby=True)
                    self.assertEqual(lib.pointer(self.root),old)
            self.assertEqual(self.book(),original)
            with self.assertRaises(ValueError):
                lib.mount_world(self.root,old,7,True,False,lobby=True)
            with self.assertRaises(ValueError):
                lib.mount_world(self.root,"0"*19,0,True,False,lobby=True)
            for index,con in ((0,False),(1,True),(8,False)):
                with self.assertRaises(ValueError):
                    lib.mount_world(self.root,old,index,con,True)
            self.assertEqual(lib.pointer(self.root),old)
            self.session("rta-eu-101")
            lib.mount_world(self.root,old,7,False,False)
            self.assertEqual(lib.pointer(self.root),old)
            updated=bytearray(lib.resume(self.book(),keys[7]))
            updated[P+88]=20
            lib.save(self.root,items(lib.REGIONS["rta-eu-101"],[updated]),mount=(old,7,False))
            with self.assertRaises(ValueError):
                lib.mount_world(self.root,old,0,True,True)
            self.session()
            current=self.book()
            self.assertEqual(lib.resume(current,keys[7])[P+88],20)
            self.assertEqual(set(current["runs"]),set(keys))
            for key in keys[:7]:
                self.assertEqual(current["runs"][key],original["runs"][key])
            lib.mount_world(self.root,lib.pointer(self.root),lib.worlds(current).index(keys[0]),True,False)
            self.assertEqual(lib.con_slot(self.book(),keys[0])[P+88],24)

    def test_delete_import_character(self):
        book=lib.empty()
        first=lib.register(book,sample()[P:P+lib.HERO])
        second=lib.copy_hero(book,first)
        book["import"]=second
        old=lib.commit(self.root,book,"",os.environ["RTA_LIBRARY_SESSION"])
        version,rows=lib.import_records(self.root,browser=True)
        self.assertEqual(version,old.encode())
        self.assertEqual([r[lib.HERO:] for r in rows],[k.encode()+b"\0" for k in (second,first)])
        for env in (dict(RTA_READONLY="1"),dict(RTA_LIBRARY_SESSION=lib.identifier())):
            with patch.dict(os.environ,**env),self.assertRaises(ValueError):
                lib.delete_character(self.root,old,second,False)
        self.assertTrue(lib.delete_character(self.root,old,second,False))
        self.assertNotIn("import",self.book())
        self.assertEqual(list(self.book()["heroes"]),[first])
        with self.assertRaises(ValueError):
            lib.delete_character(self.root,old,first,False)
        self.session("rta-eu-101")
        lib.delete_character(self.root,lib.pointer(self.root),first,True)
        self.assertEqual(lib.import_records(self.root),[])

    def test_import_protects_unmounted_worlds(self):
        book=lib.empty()
        for campaign in ("rta","con"):
            lib.ingest(book,sample(),campaign=campaign)
        old=lib.commit(self.root,book,"",os.environ["RTA_LIBRARY_SESSION"])
        _,rows=lib.import_records(self.root,browser=True)
        self.assertEqual([r[-1] for r in rows],[1,1])
        for key in book["heroes"]:
            with self.assertRaises(ValueError):
                lib.delete_character(self.root,old,key,False)
        self.assertEqual(lib.pointer(self.root),old)
        book["con_runs"]={"route":{"hero":"owner","companions":["guest"]}}
        self.assertTrue({"owner","guest"} <= lib.hero_usage(book)[0])

    def test_delete_world(self):
        lib.save(self.root,items(lib.US,[sample()]))
        old=lib.pointer(self.root)
        original=self.book()
        for index,con,mask in [(-1,False,0),(1,False,0),(0,True,0),(0,False,2),(0,False,-1)]:
            with self.assertRaises(ValueError):
                lib.delete_world(self.root,old,index,con,mask,False)
        for env in (dict(RTA_READONLY="1"),dict(RTA_LIBRARY_SESSION=lib.identifier())):
            with patch.dict(os.environ,**env),self.assertRaises(ValueError):
                lib.delete_world(self.root,old,0,False,0,False)
        self.assertEqual(lib.pointer(self.root),old)
        self.session("rta-eu-101")
        self.assertTrue(lib.delete_world(self.root,old,0,False,0,False))
        self.assertEqual(self.book()["runs"],{})
        self.assertEqual(self.book()["heroes"],original["heroes"])
        self.assertEqual(len(lib.import_records(self.root)),1)
        self.assertEqual(lib.read(self.root,old),original)
        lib.save(self.root,items(lib.EU,[sample()]))
        with self.assertRaises(ValueError):
            lib.delete_world(self.root,old,0,False,1,False)
        lib.delete_world(self.root,lib.pointer(self.root),0,False,1,False)
        lib.save(self.root,items(lib.EU,[]))
        self.assertEqual(self.book()["runs"],{})
        self.assertEqual(self.book()["heroes"],original["heroes"])

    def test_specialization_follows_hero_across_campaigns_and_regions(self):
        book=lib.empty()
        rta=lib.ingest(book,sample(30))
        hero,=book["runs"][rta]["party"]
        imported=bytearray(sample(30))
        imported[P:P+lib.HERO]=lib.import_record(book["heroes"][hero])
        mark=P+saves.CLASS_OFFSET
        struct.pack_into("<I",imported,mark,saves.SPECIALIZATION_TAG|(255<<8))
        con=lib.ingest(book,bytes(imported),campaign="con",layout=lib.CON_LAYOUT)
        lib.commit(self.root,book,"")
        for game in ("rta","rta-eu-101"):
            with patch.dict(os.environ,RTA_LIBRARY_GAME=game):
                saved=self.book()
                self.assertEqual(saves.specialization(lib.import_records(self.root)[0]),255)
                self.assertEqual(saves.specialization(lib.con_slot(saved,con)[P:]),255)
                resumed=bytearray(lib.resume(saved,rta))
                self.assertEqual(saves.specialization(resumed[P:]),255)
                for bad in (0,saves.SPECIALIZATION_TAG|(4<<8)):
                    struct.pack_into("<I",resumed,mark,bad)
                    with self.assertRaisesRegex(ValueError,"Specialization changed"):
                        lib.ingest(saved,bytes(resumed),rta)

    def test_specialization_refunds_preserve_base_and_chosen_ranks(self):
        game=('1|~nova.flame_nova,,0,102,1,10,12,90,35,7,8;'
              'z,5,0,30,,,demo.fire;z,6,0,30,,,demo.frost;'
              't,261,102,40,40,0;t,262,311,40,40,0')
        plan=saves.refund_plan(game,lib.sha(game.encode()))
        card=bytearray(sample(30))
        struct.pack_into("<8H",card,P+0x4b08,60,1,102,3,23,4,65535,65535)
        for slot,kept,points in ((5,102,4),(6,23,3)):
            struct.pack_into("<I",card,P+saves.CLASS_OFFSET,saves.SPECIALIZATION_TAG|(slot<<8))
            repaired=saves.refund_slot(card,plan)
            self.assertEqual(struct.unpack_from("<5H",repaired,P+0x4b08),(60,1,kept,7-points,65535))
            self.assertEqual(struct.unpack_from("<I",repaired,P+232)[0],points)
            self.assertEqual(saves.refund_slot(repaired,plan),repaired)
        card[P+88]=29
        with self.assertRaisesRegex(ValueError,"specialization"):
            saves.refund_slot(card,plan)
        card[P+88]=30
        with self.assertRaisesRegex(ValueError,"specialization"):
            saves.refund_slot(card,{})

    def test_retired_specialization_donor_does_not_credit_class_points(self):
        profile=saves.rta_content.class_row(dict(id="demo.warden",slot=217,base="warrior",
                                                displayName="Warden",points=25)).decode()
        game=f"1|~{profile};z,255,217,30,,,demo.spec;t,217,0,40,40,0;t,511,311,40,40,0"
        previous=game.replace("t,511,311","t,511,231")
        old=lib.sha(previous.encode())
        (self.home/"content.json").write_text(json.dumps({"gameplay":old}))
        with patch.object(saves.rta_content,"RELEASE_HASH","test"), \
             patch.object(saves.rta_content,"OLD_DONORS",{old:saves.rta_content.donor_sources(previous)}):
            plan=saves.refund_plan(game,lib.sha(game.encode()),self.home)
        card=bytearray(sample(30))
        tag=saves.SPECIALIZATION_TAG|(255<<8)|217
        struct.pack_into("<I",card,P+saves.CLASS_OFFSET,tag)
        struct.pack_into("<6H",card,P+0x4b08,60,1,61,3,65535,65535)
        repaired=saves.refund_slot(card,plan)
        self.assertEqual(struct.unpack_from("<3H",repaired,P+0x4b08),(60,1,65535))
        self.assertEqual(struct.unpack_from("<I",repaired,P+232)[0],0)
        self.assertEqual(struct.unpack_from("<I",repaired,P+saves.CLASS_OFFSET)[0],tag)
        self.assertEqual(saves.refund_slot(repaired,plan),repaired)

    def test_delete_party_protects_shared_hero(self):
        slot=bytearray(sample())
        struct.pack_into("<H",slot,0x6a,3)
        struct.pack_into("<I",slot,0x31c,3)
        for i in (1,2):
            pos=P+i*lib.STRIDE
            slot[pos:pos+lib.HERO]=sample(19+i)[P:P+lib.HERO]
        lib.save(self.root,items(lib.US,[slot]))
        book=self.book()
        key=book["visible"][0]
        shared,keep,remove=book["runs"][key]["party"]
        duplicate=lib.copy_hero(book,remove)
        single=bytearray(sample())
        single[P:P+lib.HERO]=lib.tagged(book["heroes"][shared])
        other=lib.ingest(book,single,campaign="con",layout=lib.CON_LAYOUT)
        book["kelethin_slots"]=[other]+[None]*4
        old=lib.commit(self.root,book,lib.pointer(self.root),os.environ["RTA_LIBRARY_SESSION"])
        index=lib.worlds(book).index(key)
        self.assertEqual(lib.world_rows(self.root)[23+192*index+191],6)
        with self.assertRaises(ValueError):
            lib.delete_world(self.root,old,index,False,5,False)
        self.assertEqual(lib.pointer(self.root),old)
        lib.delete_world(self.root,old,index,False,4,False)
        self.assertEqual(set(self.book()["heroes"]),{shared,keep,duplicate})
        self.assertEqual(self.book()["runs"],{other:book["runs"][other]})
        self.assertEqual(lib.world_rows(self.root)[-1],1)
        lib.delete_world(self.root,lib.pointer(self.root),0,True,1,True)
        self.assertEqual(set(self.book()["heroes"]),{keep,duplicate})
        self.assertEqual(self.book()["kelethin_slots"],[None]*5)

    def test_world_party_details(self):
        slot=bytearray(sample())
        struct.pack_into("<H",slot,0x6a,4)
        struct.pack_into("<I",slot,0x31c,4)
        for seat in range(4):
            pos=P+seat*lib.STRIDE
            slot[pos:pos+lib.HERO]=sample(21+seat)[P:P+lib.HERO]
            slot[pos+84]=seat+4
            slot[pos+80]=seat
        lib.save(self.root,items(lib.US,[slot]))
        row=lib.world_rows(self.root)[23:]
        self.assertEqual(len(row),192)
        for seat in range(4):
            offset=50+27*seat
            self.assertEqual(row[offset+20:offset+23],bytes([21+seat,seat+4,seat]))

    def test_import_preserves_existing_copies(self):
        lib.save(self.root,items(lib.US,[sample(24)]))
        before=self.book()
        hero,=before["heroes"].values()
        record=lib.duplicate_import(self.root,hero["token"])
        after=self.book()
        for field in ("runs","visible","import"):
            self.assertEqual(before.get(field),after.get(field))
        key,=after["heroes"].keys()-before["heroes"].keys()
        copy=after["heroes"][key]
        self.assertEqual(record,lib.import_record(copy))
        self.assertNotEqual(copy["token"],hero["token"])
        self.assertEqual(copy["lineage"],hero["lineage"])
        version=lib.pointer(self.root)
        for game in ("rta","rta-eu-101"):
            with patch.dict(os.environ,RTA_LIBRARY_GAME=game):
                self.assertCountEqual(lib.import_records(self.root),[lib.import_record(hero),record])
                self.assertEqual(lib.pointer(self.root),version)
        for k,h in before["heroes"].items():
            self.assertEqual(after["heroes"][k],h)

    def test_permanent_campaign_recovery(self):
        from con_slots import SLOTS, LOCATIONS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        with patch.dict(os.environ,RTA_CON_LIBRARY=str(self.root),RTA_CON_ASSETS=str(assets),
                        RTA_CON_ROUTE_CHECKPOINTS="1",RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB=""):
            self.assertEqual(lib.prepare(self.root,launcher=True),"")
            lib.save(self.root,items(lib.US,[sample()]))
            rta=self.book()["runs"]
            lib.save(self.root,items(lib.US,[sample(2)]),con=True)
            initial=self.book()
            key=initial["kelethin_slots"][0]
            hero,=initial["runs"][key]["party"]
            for i,room in enumerate(("faydark1","beachhub","hate3","hate4")):
                base=lib.pointer(self.root)
                self.session("rta-eu-101" if i%2==0 else "rta")
                data=bytearray(lib.con_slot(self.book(),key))
                data[:20]=LOCATIONS[room].encode().ljust(20,b"\0")
                data[P+88]=3+i
                code=lib.EU if i%2==0 else lib.US
                with self.assertRaises(ValueError):
                    lib.save(self.root,items(code,[]),con=True)
                with self.assertRaises(ValueError):
                    lib.save(self.root,items(code,[bytes(data),sample()]),con=True)
                self.assertEqual(lib.pointer(self.root),base)
                lib.save(self.root,items(code,[bytes(data)]),con=True)
                self.assertEqual((self.root/"previous-good").read_text(),base)
                latest=lib.prepare(self.root,launcher=True)
                self.assertEqual(self.book()["runs"][key]["checkpoint"],room)
                self.assertEqual(self.book()["runs"][key]["party"],[hero])
                for k,v in rta.items():
                    self.assertEqual(self.book()["runs"][k],v)
            with patch.dict(os.environ,RTA_CON_TRAVEL="1"), self.assertRaises(ValueError):
                lib.prepare(self.root,launcher=True)
            self.assertEqual(lib.pointer(self.root),latest)
            (self.root/latest/"library.json").write_bytes(b"{")
            with contextlib.redirect_stderr(io.StringIO()) as notice:
                self.assertEqual(lib.prepare(self.root,launcher=True),base)
            self.assertIn("Recovered",notice.getvalue())
            self.assertEqual(self.book()["runs"][key]["checkpoint"],"hate3")
            self.assertEqual((self.root/latest/"library.json").read_bytes(),b"{")
            self.session()
            lib.save(self.root,items(lib.US,[lib.con_slot(self.book(),key)]),con=True)
            intact=lib.pointer(self.root)
            (self.root/"current").write_bytes(b"bad pointer")
            with contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(lib.prepare(self.root,launcher=True),intact)

    def test_launcher_generation_recovery(self):
        def launch():
            env=os.environ.copy()
            env.pop("RTA_LIBRARY_GAME",None)
            return subprocess.run([sys.executable,"-I","-B","-S",lib.__file__,self.root,"--launcher"],
                                  env=env,capture_output=True,text=True,timeout=30)

        lib.save(self.root,items(lib.US,[sample()]))
        first=lib.pointer(self.root)
        lib.save(self.root,items(lib.US,[sample(23)]))
        latest=lib.pointer(self.root)
        self.assertNotEqual(first,latest)
        (self.root/"current").unlink()
        result=launch()
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(result.stdout.strip(),latest)
        (self.root/latest/"002.sav").write_bytes(b"partial")
        result=launch()
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn("Recovered",result.stderr)
        self.assertEqual(result.stdout.strip(),first)
        (self.root/first/"integrity.json").write_bytes(b"{")
        result=launch()
        self.assertNotEqual(result.returncode,0)
        self.assertIn("No verified backup",result.stderr)
        self.assertEqual(lib.pointer(self.root),first)

    def test_interrupted_act_handoffs(self):
        """Reject a partial destination write without losing the previous world."""
        from con_slots import LOCATIONS, SLOTS
        trial=self.root.parent
        trial.mkdir()
        (trial/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        with patch.dict(os.environ,RTA_CON_ASSETS=str(trial),RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_CON_CHECKPOINTS="1",RTA_CON_TEST_HUB=""):
            lib.save(self.root,items(lib.US,[sample()]),con=True)
            initial=self.book()
            key=initial["kelethin_slots"][0]
            hero,=initial["runs"][key]["party"]
            self.session("rta-eu-101")
            other=bytearray(lib.import_slot(initial,hero))
            other[:20]=b"hub".ljust(20,b"\0")
            other[P+88]=24
            other[0x13418:0x1341c]=b"gate"
            lib.save(self.root,items(lib.EU,[bytes(other)]))
            book=self.book()
            rta=book["visible"][0]
            untouched=book["runs"][rta]
            for i,room in enumerate(lib.CON_HUBS,1):
                self.session("rta" if i%2 else "rta-eu-101")
                code=lib.US if i%2 else lib.EU
                previous=lib.pointer(self.root)
                dest=bytearray(lib.con_slot(book,key))
                dest[:20]=LOCATIONS[room].encode().ljust(20,b"\0")
                dest[0x13418:0x1341c]=struct.pack("<I",i)
                dest[P+88]=24+i
                with self.assertRaises(ValueError):
                    lib.save(self.root,items(code,[bytes(dest[:-1])]),con=True)
                self.assertEqual(lib.pointer(self.root),previous)
                self.assertEqual(self.book(),book)
                lib.save(self.root,items(code,[bytes(dest)]),con=True)
                book=self.book()
                self.assertEqual(book["kelethin_slots"][0],key)
                self.assertEqual(book["runs"][key]["checkpoint"],room)
                self.assertEqual(book["runs"][rta],untouched)
                self.assertEqual(list(book["heroes"]),[hero])
                self.assertEqual(lib.con_slot(book,key)[0x13418:0x1341c],struct.pack("<I",i))
                resumed=lib.resume(book,rta)
                self.assertEqual(resumed[P+88],24+i)
                self.assertEqual(resumed[0x13418:0x1341c],b"gate")

    def test_native_checkpoint_round_trip(self):
        for room in ("", *lib.CON_HUBS):
            with self.subTest(room=room), patch.dict(os.environ,RTA_CON_TEST_HUB=room):
                self.root = self.home/(room or "kelethin")/"Universal"
                self.session()
                self.check_round_trip(room)

    def check_round_trip(self,room):
        # Both host levels are named "hub". Never use that name as identity.
        village = bytearray(sample())
        village[0x13418:0x1341c] = b"wood"
        struct.pack_into("<3f",village,P+36,-1268,615,60)
        first = lib.save(self.root,items(lib.US,[bytes(village)]),con=True)
        book = self.book()
        con = book["kelethin_slots"][0]
        hero, = book["runs"][con]["party"]
        self.assertEqual(book["runs"][con]["checkpoint"],room or "hub")
        if room:
            self.assertEqual(book["runs"][con]["entry"],"savepoint")
            with patch.dict(book["runs"][con],entry="unknown"):
                with self.assertRaises(ValueError):
                    lib.con_slot(book,con)
            self.assertEqual(lib.area(lib.decode(book["runs"][con]["world"],lib.SIZE)),room)
        with patch.dict(os.environ,RTA_CON_TEST_HUB="airhub" if room!="airhub" else "elfhub"):
            with self.assertRaises(ValueError):
                lib.card(self.root,first,True,con=True)
            with self.assertRaises(ValueError):
                lib.save(self.root,items(lib.US,[bytes(village)]),con=True)
            self.assertEqual(lib.pointer(self.root),first)
        self.assertFalse(any(book["visible"]))
        with self.assertRaises(ValueError):
            lib.resume(book,con)
        other = bytearray(lib.import_slot(book,hero))
        other[:20] = b"hub"+bytes(17)
        other[0x13418:0x1341c] = b"gate"
        other[P+88] = 24
        struct.pack_into("<3f",other,P+36,457,94,-49)
        self.session("rta-eu-101")
        lib.save(self.root,items(lib.EU,[bytes(other)]))
        book = self.book()
        rta = book["visible"][0]
        self.assertEqual(list(book["heroes"]),[hero])
        self.assertEqual(book["runs"][rta]["party"],[hero])
        slot = lib.split(lib.projection(book,lib.EU,con=True),lib.EU)[1][0]
        self.assertEqual(slot[P+88],24)
        self.assertEqual(slot[P+36:P+68],village[P+36:P+68])
        self.assertEqual(slot[0x13418:0x1341c],b"wood")
        changed = bytearray(slot)
        changed[P+88] = 25
        lib.save(self.root,items(lib.EU,[bytes(changed)]),con=True)
        restored = lib.resume(self.book(),rta)
        self.assertEqual(restored[0x13418:0x1341c],b"gate")
        self.assertEqual(restored[P+36:P+68],other[P+36:P+68])
        self.assertEqual(restored[P+88],25)
        current = lib.pointer(self.root)
        changed[:20] = b"blood1"+bytes(14)
        with self.assertRaises(ValueError):
            lib.save(self.root,items(lib.EU,[bytes(changed)]),con=True)
        self.assertEqual(lib.pointer(self.root),current)
        dest = self.root.parent/"recovered"/"Universal"
        recovered = lib.read(dest,lib.recover(self.root,first,dest))
        self.assertEqual(lib.con_slot(recovered,con)[P+88],18)
        self.assertEqual(lib.pointer(self.root),current)

    def test_migrate_both_regions_and_legacy(self):
        originals = {}
        for code, path, legacy in lib.sources(self.root):
            with patch.dict(os.environ, RTA_CONTENT_HASH="" if legacy else DIGEST):
                generation = saves.publish(path, items(code, [sample()]*5))
            if legacy:
                (path/generation/"format").unlink()
            originals[path] = (generation, (path/generation/"002.sav").read_bytes())
        self.session()
        first = lib.pointer(self.root)
        book = self.book()
        self.assertEqual(len(book["heroes"]), 20)
        self.assertEqual(len(book["runs"]), 20)
        self.assertEqual(lib.prepare(self.root), first)
        self.assertEqual(len(list((self.root/"Backups").glob("*/*/002.sav"))), 4)
        for path, (generation, raw) in originals.items():
            self.assertEqual(lib.pointer(path), generation)
            self.assertEqual((path/generation/"002.sav").read_bytes(), raw)
        view = lib.manage(self.root, "list")
        last = view["runs"][-1]["id"]
        lib.manage(self.root, "continue", last, first)
        self.assertEqual(self.book()["visible"], [last.split("/")[0]]+[None]*4)
        with self.assertRaisesRegex(ValueError, "changed"):
            lib.manage(self.root, "create", "", first)

    def test_regions_and_manual_transfer(self):
        lib.save(self.root, items(lib.US, [sample()]))
        identity = self.book()["runs"][self.book()["visible"][0]]["party"]
        for turn, game in enumerate(["rta-eu-101", "rta", "rta-eu-101", "rta"]):
            dest = self.home/("portable path "+str(turn))/"Reborn/Universal"
            shutil.copytree(self.root, dest)
            self.root = dest
            self.session(game)
            card = saves.load(dest)
            with contextlib.redirect_stdout(io.StringIO()):
                files = []
                self.assertFalse(mc.check_card("RTA", card, files))
            code = lib.REGIONS[game]
            config, slots = lib.split(files, code)
            data = bytearray(slots[0])
            self.assertEqual(data[P+88], 18+turn)
            data[P+88] += 1
            data[P+0x130+36] = turn+1
            data[P+0x4b08+2] = turn+3
            struct.pack_into("<I", data, P+0x1330, 1)
            struct.pack_into("<I", data, P+0x43f0, 0)
            raw = mc.make_card(time.localtime(), items=items(code, [bytes(data)]))
            with contextlib.redirect_stderr(io.StringIO()):
                saves.store(dest, raw)
            book = self.book()
            self.assertEqual(book["runs"][book["visible"][0]]["party"], identity)
            self.assertEqual(lib.resume(book, book["visible"][0]), data)

    def test_two_unfinished_campaigns(self):
        book = lib.empty()
        con = bytearray(sample())
        con[:8] = b"act3\0\0\0\0"
        con[0x13418:0x1341c] = b"flag"
        con[P+36:P+40] = b"gate"
        struct.pack_into("<I", con, P+0x1330, 3)
        struct.pack_into("<I", con, P+0x130, 564)
        struct.pack_into("<I", con, P+0x130+72, 40)
        struct.pack_into("<i", con, P+0x130+144, -564)
        struct.pack_into("<I", con, P+0x43f0, 1)
        first = lib.ingest(book, bytes(con), campaign="sim", layout="us")
        hero = book["runs"][first]["party"][0]
        rta = bytearray(sample())
        rta[P:P+lib.HERO] = lib.tagged(book["heroes"][hero])
        self.assertEqual(struct.unpack_from("<I", rta, P+0x130)[0], 40)
        self.assertEqual(struct.unpack_from("<I", rta, P+0x43f0)[0], 0)
        self.assertEqual(struct.unpack_from("<i", rta, P+0x130+72)[0], -564)
        # Remove the second shared item, then acquire a different quest item.
        struct.pack_into("<I", rta, P+0x130+72, 565)
        rta[P+36:P+68] = bytes(32)
        rta[P+88] = 27
        rta[P+0x4b08+2] = 5
        struct.pack_into("<I", rta, P+228, 100)
        struct.pack_into("<I", rta, P+0x130, 42)
        second = lib.ingest(book, rta)
        book["visible"][0] = second
        lib.commit(self.root, book, "")
        book = self.book()
        with self.assertRaisesRegex(ValueError, "layout"):
            lib.resume(book, first, "sim", "eu")
        restored = bytearray(lib.resume(book, first, "sim", "us"))
        self.assertEqual(restored[P+88], 27)
        self.assertEqual(restored[P+0x4b08+2], 5)
        self.assertEqual(restored[P+36:P+40], b"gate")
        self.assertEqual(restored[0x13418:0x1341c], b"flag")
        self.assertEqual(struct.unpack_from("<I", restored, P+228)[0], 100)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x130)[0], 564)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x130+72)[0], 42)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x1330)[0], 2)
        self.assertEqual(struct.unpack_from("<I", restored, P+0x43f0)[0], 1)
        restored[P+88] = 35
        lib.ingest(book, restored, first, campaign="sim", layout="us")
        lib.commit(self.root, book, lib.pointer(self.root))
        book = self.book()
        rta[P+88] = 35
        self.assertEqual(lib.resume(book, second), rta)

    def test_failed_commit_stale_and_recovery(self):
        good = lib.save(self.root, items(lib.US, [sample()]))
        with patch.object(Path, "replace", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                lib.save(self.root, items(lib.US, [sample(19)]))
        self.assertEqual(lib.pointer(self.root), good)
        lib.save(self.root, items(lib.US, [sample(19)]))
        self.assertEqual(len(self.book()["heroes"]), 1)
        with patch.dict(os.environ, RTA_LIBRARY_SESSION=lib.identifier(), RTA_LIBRARY_BASE=good):
            with self.assertRaisesRegex(ValueError, "Another session"):
                lib.save(self.root, items(lib.US, [sample()]))
        bad = lib.pointer(self.root)
        (self.root/bad/"library.json").write_bytes(b"broken")
        with self.assertRaises(ValueError):
            lib.prepare(self.root)
        destination = self.home/"restored/Universal"
        with patch.dict(os.environ, clear=True):
            v = saves.recover_copy(self.root, good, destination)
        self.assertEqual(len(lib.read(destination, v)["heroes"]), 1)
        self.assertEqual(lib.pointer(self.root), bad)

    def test_unknown_content_and_schema(self):
        version = lib.save(self.root, items(lib.US, [sample()]))
        with patch.dict(os.environ, RTA_CONTENT_HASH=lib.sha(b"missing")):
            with self.assertRaises(ValueError):
                lib.prepare(self.root)
        path = self.root/version
        data = json.loads((path/"library.json").read_bytes())
        data["schema"] = 99
        payload = json.dumps(data).encode()
        (path/"library.json").write_bytes(payload)
        (path/"library.sha256").write_text(lib.sha(payload))
        with self.assertRaisesRegex(ValueError, "Unsupported"):
            lib.prepare(self.root)
        self.assertEqual(lib.pointer(self.root), version)

    def test_lineage_upgrade_preserves_existing_characters(self):
        lib.save(self.root, items(lib.US, [sample(), sample()]))
        book = self.book()
        card = lib.projection(book)
        for entry in book["heroes"].values():
            entry.pop("lineage")
        payload = json.dumps(book).encode()
        old = saves.publish(self.root, card, library=payload)
        upgraded = lib.prepare(self.root)
        self.assertNotEqual(old, upgraded)
        self.assertEqual(lib.prepare(self.root), upgraded)
        self.assertEqual((self.root/old/"library.json").read_bytes(), payload)
        after = self.book()
        self.assertEqual(lib.projection(after), card)
        self.assertEqual(after["runs"], book["runs"])
        for hero, entry in after["heroes"].items():
            self.assertEqual(entry.pop("lineage"), hero)
            self.assertEqual(entry, book["heroes"][hero])

    def test_lineage_survives_nested_duplicates_and_regional_save(self):
        version = lib.save(self.root, items(lib.US, [sample()]))
        founder = next(iter(self.book()["heroes"]))
        current = founder
        for _ in range(2):
            rows = lib.manage(self.root, "list")["runs"]
            selection = next(r["id"] for r in rows if r["id"].endswith("/"+current))
            version = lib.manage(self.root, "duplicate", selection, version)["version"]
            current = self.book()["import"]
        self.session("rta-eu-101")
        slot = bytearray(lib.import_slot(self.book(), current))
        slot[:12] = b"hub"+bytes(9)
        slot[P+88] = 27
        lib.save(self.root, items(lib.EU, [slot]))
        self.session()
        heroes = self.book()["heroes"]
        self.assertEqual(len(heroes), 3)
        for key, entry in heroes.items():
            self.assertEqual(entry["lineage"], founder)
            self.assertEqual(lib.tagged(entry)[88], 27 if key == current else 18)

    def test_native_roster_activation(self):
        version = lib.save(self.root, items(lib.US, [sample(), sample(25)]))
        (self.root/version/"roster.txt").unlink()
        self.session("rta-eu-101")
        version = lib.pointer(self.root)
        self.assertEqual(len((self.root/version/"roster.txt").read_bytes().splitlines()), 2)
        with patch.dict(os.environ, RTA_READONLY="1"):
            with self.assertRaises(ValueError):
                lib.manage(self.root, "duplicate", 1, version, native=True)
        latest = lib.manage(self.root, "new", 1, version, native=True)["version"]
        with self.assertRaisesRegex(ValueError, "changed"):
            lib.manage(self.root, "duplicate", 1, version, native=True)
        book = self.book()
        self.assertEqual(lib.import_slot(book, book["import"])[P+88], 25)
        data = bytearray(lib.import_slot(book, book["import"]))
        data[:12] = b"hub"+bytes(9)
        data[P+88] += 1
        saved = lib.save(self.root, items(lib.EU, [data]))
        self.assertNotEqual(saved, latest)
        self.assertEqual(len(self.book()["heroes"]), 2)
        self.assertEqual(len(self.book()["runs"]), 3)
        lib.manage(self.root, "continue", 1, saved, native=True)
        self.assertEqual(lib.resume(self.book(), self.book()["visible"][0])[P+88], 26)

    def test_branch_one_party_member(self):
        slot = bytearray(sample())
        struct.pack_into("<H", slot, 0x6a, 2)
        struct.pack_into("<I", slot, 0x31c, 2)
        pos = P+lib.STRIDE
        slot[pos:pos+lib.HERO] = sample(29)[P:P+lib.HERO]
        v = lib.save(self.root, items(lib.US, [slot]))
        book = self.book()
        rows = lib.manage(self.root, "list")["runs"]
        self.assertEqual(len(rows), 2)
        lib.manage(self.root, "duplicate", rows[1]["id"], v)
        after = self.book()
        self.assertEqual(book["runs"], after["runs"])
        self.assertEqual(len(after["heroes"]), 3)
        self.assertEqual(lib.import_slot(after, after["import"])[P+88], 29)

    def test_stale_slot_cannot_undo_gains(self):
        book = lib.empty()
        a = lib.ingest(book, sample())
        b = lib.ingest(book, lib.resume(book, a))
        book["visible"][:2] = [a,b]
        lib.commit(self.root, book, "")
        self.session()
        updated, stale = bytearray(lib.resume(book, a)), bytearray(lib.resume(book, b))
        updated[P+88] = 24
        version = lib.save(self.root, items(lib.US, [updated, stale]))
        stale[0x13418] = 1
        with self.assertRaisesRegex(ValueError, "older character"):
            lib.save(self.root, items(lib.US, [updated, stale]))
        self.assertEqual(lib.pointer(self.root), version)
        self.assertEqual(lib.resume(self.book(), b)[P+88], 24)

    def test_new_create_duplicate(self):
        v = lib.save(self.root, items(lib.US, [sample()]))
        first = self.book()["visible"][0]
        selection = lib.manage(self.root, "list")["runs"][0]["id"]
        lib.manage(self.root, "new", selection, v)
        self.session()
        updated = bytearray(lib.split(lib.projection(self.book()), lib.US)[1][0])
        self.assertEqual(lib.area(updated), "gameComplete")
        updated[P+88] = 21
        updated[:12] = b"abc"+bytes(9)
        v = lib.save(self.root, items(lib.US, [updated]))
        book = self.book()
        self.assertEqual(len(book["runs"]), 2)
        self.assertEqual(len(book["heroes"]), 1)
        self.assertEqual(lib.resume(book, first)[:3], b"hub")
        self.assertEqual(lib.resume(book, first)[P+88], 21)
        v = lib.manage(self.root, "duplicate", selection, v)["version"]
        clone = self.book()["import"]
        self.assertNotIn(clone, book["runs"][first]["party"])
        self.assertEqual(len(self.book()["heroes"]), 2)
        lib.manage(self.root, "create", "", v)
        self.assertFalse(any(self.book()["visible"]))
        self.assertEqual(len(self.book()["runs"]), 2)


if __name__ == "__main__":
    unittest.main()
