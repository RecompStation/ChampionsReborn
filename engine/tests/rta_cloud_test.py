"""Loopback only. No external network, Discord accounts, personal settings or installed saves."""
import io
import threading
import urllib.request
import os
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path
from urllib.parse import urlparse, parse_qs
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
from rta_library_test import sample, items, lib
import rta_cloud as cloud
sys.path.insert(0,str(cloud.ROOT/"Accounts"))
import service


class Vault:
    value=""
    def secret(self,action,value=""):
        if action=="lookup":return self.value
        self.value=value


class Sync(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home=Path(tmp.name)
        self.service=service.Service(dict(ACCOUNT_DB=self.home/"test.db",ACCOUNT_ORIGIN="https://example.org",
            DISCORD_CLIENT_ID="12",DISCORD_CLIENT_SECRET="fake"),lambda _,code:(code,"<test>"))
        env=patch.dict(os.environ,RTA_LIBRARY_SESSION=lib.identifier(),RTA_LIBRARY_BASE="",RTA_READONLY="0",
                       RTA_LIBRARY_GAME="rta")
        env.start()
        self.addCleanup(env.stop)
        context=lib.gameplay(*cloud.official())
        context.__enter__()
        self.addCleanup(context.__exit__,None,None,None)
        self.a=self.login("win",True,"123")
        self.b=self.login("linux",False,"123")

    def api(self,path,data=None,token="",cookie="",expect=200):
        raw=cloud.encode(data)
        env=dict(REQUEST_METHOD="GET" if data is None else "POST",PATH_INFO="/accounts/"+path.partition("?")[0],
                 QUERY_STRING=path.partition("?")[2],CONTENT_TYPE="application/json",CONTENT_LENGTH=str(len(raw)),
                 HTTP_AUTHORIZATION="Bearer "+token,HTTP_COOKIE=cookie)
        env["wsgi.input"]=io.BytesIO(raw)
        response=[]
        body=b"".join(self.service(env,lambda status,h:response.extend([status,dict(h)])))
        self.assertEqual(str(expect),response[0][:3],body[:100])
        return (response[1],body.decode()) if data is None else json.loads(body)

    def login(self,name,windows,user):
        client=cloud.Client(cloud.Local(self.home/name,windows),self.api,Vault())
        verifier=service.token()
        headers,_=self.api("link?challenge="+service.digest(verifier),expect=302)
        q=parse_qs(urlparse(headers["Location"]).query)
        self.assertEqual(q["scope"],["identify"])
        path="callback?code="+user+"&state="+q["state"][0]
        self.api(path,expect=400)
        cookie=headers["Set-Cookie"].split(";")[0]
        _,page=self.api(path,cookie=cookie)
        self.api(path,cookie=cookie,expect=400)
        code=re.search("<code>(.*?)</code>",page)[1]
        self.api("exchange",dict(code=code,verifier="wrong"),expect=400)
        kwargs=dict(code=code,verifier=verifier)
        client.connect(self.api("exchange",kwargs))
        self.api("exchange",kwargs,expect=400)
        return client

    def test_public_display_name(self):
        for global_name,expected in [("Ren\u00e9 & Co", "Ren\u00e9 & Co"), (None,"ranger")]:
            profile=dict(id="123",username="ranger",global_name=global_name)
            with patch.object(service.http,"urlopen",side_effect=[
                    io.BytesIO(b'{"access_token":"dummy"}'),io.BytesIO(json.dumps(profile).encode())]):
                self.assertEqual(service.discord_user(self.service.config,"code"),("123",expected))
        for client in (self.a,self.b):
            state=client.execute("status",{})
            self.assertEqual(state["display_name"],"<test>")
            self.assertEqual(state["discord"],"<test>")
            client.link.pop("display_name")
            self.assertEqual(client.execute("status",{})["display_name"],"")
        with self.service.transaction() as db:
            self.assertEqual(db.execute("SELECT count(*) FROM grant_names").fetchone()[0],0)

    def test_automatic_browser_return(self):
        client=cloud.Client(cloud.Local(self.home/"fresh",True),self.api,Vault())
        self.api("link?challenge="+service.digest("a")+"&port=1234.example.com",expect=400)
        def browser(address):
            headers,_=self.api("link?"+urlparse(address).query,expect=302)
            state=parse_qs(urlparse(headers["Location"]).query)["state"][0]
            cookie=headers["Set-Cookie"].split(";")[0]
            redirect,_=self.api("callback?state="+state+"&code=987",cookie=cookie,expect=302)
            target=redirect["Location"]
            self.assertEqual(urlparse(target).hostname,"127.0.0.1")
            def visit():
                with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(target,timeout=5) as response:
                    self.assertEqual(response.status,200)
            thread=threading.Thread(target=visit)
            self.addCleanup(thread.join,6)
            thread.start()
            return True
        with patch.object(cloud.webbrowser,"open",side_effect=browser),patch.object(cloud.shutil,"which",return_value="secret-tool"):
            client.execute("signin",{})
        self.assertEqual(client.link["discord"],"987")
        self.assertFalse(client.link["auto"])
        self.assertEqual(client.history(),[])

    def test_consent_and_conflicts(self):
        a,b=self.a,self.b
        cloud.write(a.local.prefs,dict(ProfileName="First"))
        a.execute("start",{})
        self.assertTrue(a.link["auto"])
        self.assertEqual(len(a.history()),1)
        fresh=self.login("clean",False,"123")
        fresh.execute("start",{})
        self.assertTrue(fresh.link["auto"])
        self.assertEqual(fresh.local.preferences()[0],"First")
        cloud.write(b.local.data/"profile-name.txt",b"Existing")
        choice=b.execute("start",{})
        self.assertTrue(choice["choosing"])
        self.assertFalse(b.link["auto"])
        self.assertEqual(b.local.preferences()[0],"Existing")
        cloud.write(a.local.prefs,dict(ProfileName="Next"))
        a.sync("auto",{})
        with self.assertRaises(ValueError):
            b.execute("use-cloud",dict(choice,revision=choice["base"]))
        self.assertFalse(b.link["auto"])
        choice=b.execute("start",{})
        b.execute("use-cloud",dict(choice,revision=choice["base"]))
        self.assertTrue(b.link["auto"])
        self.assertEqual(b.local.preferences()[0],"Next")
        b.execute("disable",{})
        cloud.write(b.local.data/"profile-name.txt",b"Mobile")
        b.execute("use-local",b.execute("start",{}))
        self.assertTrue(b.link["auto"])
        a.sync("preflight",{})
        self.assertEqual(a.local.preferences()[0],"Mobile")

    def test_roundtrip(self):
        from con_slots import SLOTS
        assets=self.home/"assets"
        assets.mkdir()
        (assets/"campaign.txt").write_text("".join(
            f"{slot} {room} 4096 128 1024 1\n" for room,slot in SLOTS.items()))
        a,b=self.a,self.b
        cloud.write(a.local.prefs,dict(ProfileName="Tester",ChatPad=6,Height=2))
        cloud.write(a.local.data/"comfort.ini",b"120 90 -1 0 1 1 0 1 1 1")
        for game,code in lib.REGIONS.items():
            for con in (True,False):
                with self.subTest(game=game,con=con):
                    os.environ.update(RTA_LIBRARY_GAME=game,RTA_CON_ASSETS=str(assets),
                        RTA_CON_LIBRARY=str(a.local.root),RTA_CON_CHECKPOINTS="1",RTA_CON_ROUTE_CHECKPOINTS="1",
                        RTA_LIBRARY_BASE=lib.pointer(a.local.root))
                    lib.save(a.local.root,items(code,[sample()]),con=con)
                    cloud.write(a.local.root/"achievements.json",{"first_blood":"2026-01-02 10:00"})
                    cloud.write(a.local.root/"achievement-title.txt",b"first_blood")
                    a.sync("upload",a.sync("compare",{}))
                    review=b.sync("compare",{})
                    b.sync("download",dict(review,revision=review["base"]))
                    remote=b.local.snapshot()
                    self.assertEqual(a.local.snapshot()["book"],remote["book"])
                    self.assertEqual(remote["title"],"first_blood")
                    self.assertEqual(b.local.preferences(),("Tester",6))
                    self.assertEqual(remote["comfort"],[120,90,-1,0,1,1,0,1,1,1])
                    self.assertNotIn("Height",remote)

    def test_conflicts(self):
        a,b=self.a,self.b
        with self.assertRaises(ValueError):a.execute("enable",{})
        a.sync("upload",a.sync("compare",{}))
        b.sync("upload",b.sync("compare",{}))
        a.execute("enable",{})
        b.execute("enable",{})
        stale=b.sync("compare",{})
        cloud.write(a.local.prefs,dict(ProfileName="A"))
        a.sync("auto",{})
        self.api("upload",dict(base=stale["base"],snapshot=b.local.snapshot()),b.secret,expect=409)
        cloud.write(b.local.data/"profile-name.txt",b"B")
        self.assertIn("Conflict",b.sync("preflight",{}))
        self.assertEqual(b.local.preferences()[0],"B")
        with self.assertRaises(ValueError):b.sync("upload",stale)
        b.sync("download",dict(b.sync("compare",{}),revision=stale["base"]))
        self.assertFalse(b.link["auto"])

    def test_save_while_playing_and_interruption(self):
        a,b=self.a,self.b
        lib.save(a.local.root,items(lib.US,[sample()]))
        a.sync("upload",a.sync("compare",{}))
        review=b.sync("compare",{})
        b.sync("download",dict(review,revision=review["base"]))
        a.execute("enable",{})
        b.execute("enable",{})
        cloud.write(a.local.prefs,dict(ProfileName="Changed",ChatPad=8))
        with lib.locked(a.local.root):
            a.sync("auto",{})
        b.sync("auto",{})
        self.assertEqual(b.local.preferences()[0],"Player")
        b.sync("preflight",{})
        self.assertEqual(b.local.preferences(),("Changed",8))
        original=b.local.snapshot()
        before=lib.pointer(b.local.root)
        changed=dict(original,name="Other")
        with patch.object(cloud.awards,"refresh",side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                b.local.install(changed,original)
        self.assertTrue(b.local.marker.exists())
        with self.assertRaises(ValueError):b.sync("auto",{})
        b.execute("repair",{})
        self.assertEqual(lib.pointer(b.local.root),before)
        self.assertEqual(b.local.snapshot(),original)
        self.assertFalse(b.local.marker.exists())
        with self.assertRaises(ValueError):
            b.local.install(dict(original,chat=12),original)
        self.assertEqual(b.local.snapshot(),original)

    def test_local_undo_offline(self):
        a,b=self.a,self.b
        lib.save(a.local.root,items(lib.US,[sample()]))
        a.sync("upload",a.sync("compare",{}))
        review=b.sync("compare",{})
        b.sync("download",dict(review,revision=review["base"]))
        b.execute("enable",{})
        b.send=None
        b.execute("undo",{})
        self.assertFalse(b.local.snapshot()["book"]["heroes"])
        self.assertFalse(b.link["auto"])
        b.execute("undo",{})
        self.assertTrue(b.local.snapshot()["book"]["heroes"])

    def test_expiry_retention_and_integrity(self):
        a=self.a
        for i in range(22):
            cloud.write(a.local.prefs,dict(ProfileName=f"Hero{i}"))
            a.sync("upload",a.sync("compare",{}))
        self.assertEqual(len(a.history()),20)
        with self.service.transaction() as db:
            db.execute("UPDATE versions SET data=?",(b"corrupt",))
        self.api("download",dict(id=a.history()[0]["id"]),a.secret,expect=400)
        with self.service.transaction() as db:
            db.execute("UPDATE devices SET expires=0")
        self.api("history",{},a.secret,expect=401)

    def test_sessions(self):
        a=self.a
        a.sync("upload",a.sync("compare",{}))
        key=a.api("recovery-key")["recovery"]
        other=self.login("third",True,"888")
        self.api("download",dict(id=a.history()[0]["id"]),other.secret,expect=404)
        other.execute("recover",dict(code=key))
        self.assertEqual(len(other.history()),1)
        self.api("history",{},a.secret,expect=401)
        self.api("recover",dict(key=key),other.secret,expect=400)
        other.execute("unlink",{})
        self.api("history",{},other.secret,expect=401)

    @unittest.skipUnless(os.name=="nt","Windows only")
    def test_dpapi(self):
        vault=cloud.Vault(self.a.local.folder)
        key=service.token()
        vault.secret("store",key)
        self.assertNotIn(key.encode(),(vault.folder/"device.bin").read_bytes())
        self.assertEqual(vault.secret("lookup"),key)
        vault.secret("clear")


if __name__=="__main__":
    unittest.main()
