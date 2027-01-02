"""Champions accounts, served at /accounts behind the HTTPS gateway."""
import contextlib
import hashlib
import html
import json
import os
import re
import secrets
import shutil
import sqlite3
import time
import urllib.parse as url
import urllib.request as http
from http.cookies import SimpleCookie
from pathlib import Path

LIMIT = 32 * 1024**2
KEEP = 20
PREFIX = "/accounts"
SCHEMA = """
CREATE TABLE IF NOT EXISTS users(id TEXT PRIMARY KEY, discord TEXT UNIQUE, recovery TEXT UNIQUE);
CREATE TABLE IF NOT EXISTS devices(token TEXT PRIMARY KEY, owner TEXT, created INTEGER, expires INTEGER);
CREATE TABLE IF NOT EXISTS grants(key TEXT PRIMARY KEY, challenge TEXT, discord TEXT, expires INTEGER);
CREATE TABLE IF NOT EXISTS grant_names(key TEXT PRIMARY KEY, display_name TEXT);
CREATE TRIGGER IF NOT EXISTS clear_grant_name AFTER DELETE ON grants
BEGIN DELETE FROM grant_names WHERE key=OLD.key; END;
CREATE TABLE IF NOT EXISTS versions(id INTEGER PRIMARY KEY AUTOINCREMENT, owner TEXT,
    created INTEGER, digest TEXT, data BLOB);
CREATE INDEX IF NOT EXISTS history ON versions(owner,id);
CREATE TABLE IF NOT EXISTS limits(client TEXT PRIMARY KEY, count INTEGER, expires INTEGER);
"""


def digest(value):
    return hashlib.sha256(value.encode() if isinstance(value, str) else value).hexdigest()


def token():
    return secrets.token_urlsafe(32)


class Error(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status


def check(ok, message="Invalid request.", status="400 Bad Request"):
    if not ok:
        raise Error(status, message)


def discord_user(config, code):
    # Only the server sees the app secret. No Discord tokens are persisted.
    body = url.urlencode(dict(client_id=config["DISCORD_CLIENT_ID"],
                              client_secret=config["DISCORD_CLIENT_SECRET"],
                              grant_type="authorization_code", code=code,
                              redirect_uri=config["ACCOUNT_ORIGIN"]+PREFIX+"/callback")).encode()
    agent="ChampionsReborn/1.0 (+"+config["ACCOUNT_ORIGIN"]+PREFIX+"/health)"
    exchange=http.Request("https://discord.com/api/oauth2/token",body,headers={"User-Agent":agent})
    with http.urlopen(exchange,timeout=10) as r:
        access = json.load(r)["access_token"]
    req = http.Request("https://discord.com/api/v10/users/@me",
                       headers={"Authorization":"Bearer "+access,"User-Agent":agent})
    with http.urlopen(req, timeout=10) as r:
        user = json.load(r)
    check(re.fullmatch("[0-9]{1,20}", user["id"]))
    return user["id"], (user.get("global_name") or "").strip() or user["username"]


def page(title, text):
    return ("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
            "<title>Champions Reborn</title><style>body{background:#151d20;color:#f2ead7;"
            "max-width:34rem;margin:12vh auto;padding:2rem;font:1.15rem/1.6 Georgia}"
            "h1,strong{color:#ffdc83}code{font-size:1.4rem}</style><strong>CHAMPIONS REBORN</strong>"
            "<h1>"+title+"</h1>"+text).encode()


class Service:
    def __init__(self, config, identity=discord_user):
        self.config, self.identity = config, identity
        self.db = Path(config["ACCOUNT_DB"])
        check(re.fullmatch(r"https://[A-Za-z0-9.-]+",config["ACCOUNT_ORIGIN"]))
        check(config["DISCORD_CLIENT_ID"].isdigit() and config["DISCORD_CLIENT_SECRET"])
        with contextlib.closing(sqlite3.connect(self.db)) as db:
            db.executescript(SCHEMA)

    @contextlib.contextmanager
    def transaction(self):
        with contextlib.closing(sqlite3.connect(self.db, timeout=8)) as db, db:
            db.execute("BEGIN IMMEDIATE")
            yield db

    def __call__(self, env, start):
        status = "200 OK"
        headers = [("Cache-Control","no-store"),("Referrer-Policy","no-referrer"),
                   ("X-Content-Type-Options","nosniff"),
                   ("Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'")]
        mime = "application/json"
        try:
            result = self.route(env, headers)
            if isinstance(result, bytes):
                mime = "text/html; charset=utf-8"
            if any(k=="Location" for k,v in headers):
                status = "302 Found"
        except Error as e:
            status, result = e.status, {"error":str(e)}
        except Exception:
            # Never include OAuth codes, query strings, user data or request bodies in logs.
            status, result = "503 Service Unavailable", {"error":"Account service unavailable. Retry later."}
        body = result if isinstance(result,bytes) else json.dumps(result,separators=(",",":")).encode()
        start(status, headers+[("Content-Type",mime),("Content-Length",str(len(body)))])
        return [body]

    def route(self, env, headers):
        method = env["REQUEST_METHOD"]
        path = env["PATH_INFO"]
        if path==PREFIX+"/health":
            return {"service":"Champions accounts","version":1}
        check(path.startswith(PREFIX+"/"))
        path = path[len(PREFIX):]
        now = int(time.time())
        # The gateway overwrites this header. There is no public container port.
        ip = env.get("HTTP_X_CHAMPIONS_IP") or env.get("REMOTE_ADDR","")
        with self.transaction() as db:
            for table in ("limits","grants","devices"):
                db.execute("DELETE FROM "+table+" WHERE expires<=?",(now,))
            client = digest(ip+(":login" if path in ("/link","/callback","/exchange","/recover") else ":api"))
            db.execute("INSERT INTO limits VALUES (?,1,?) ON CONFLICT(client) DO UPDATE SET count=count+1",
                       (client,now+60))
            check(db.execute("SELECT count FROM limits WHERE client=?",(client,)).fetchone()[0]
                  <= (30 if path in ("/link","/callback","/exchange","/recover") else 240),
                  "Too many requests. Wait a minute.","429 Too Many Requests")
        if method=="GET" and path in ("/link","/callback"):
            query = url.parse_qs(env.get("QUERY_STRING",""),max_num_fields=12)
            if path=="/link":
                challenge = query.get("challenge",[""])[0]
                check(re.fullmatch("[0-9a-f]{64}",challenge))
                # Optional desktop return. Never accept an arbitrary redirect URL.
                port=query.get("port",[""])[0]
                if port:
                    check(re.fullmatch("[1-9][0-9]{3,4}",port) and 1024<=int(port)<=65535)
                    challenge+=":"+port
                state, cookie = token(), token()
                with self.transaction() as db:
                    db.execute("INSERT INTO grants VALUES (?,?,NULL,?)",(digest(state+cookie),challenge,now+300))
                args = url.urlencode(dict(client_id=self.config["DISCORD_CLIENT_ID"],scope="identify",
                    response_type="code",redirect_uri=self.config["ACCOUNT_ORIGIN"]+PREFIX+"/callback",
                    state=state,prompt="consent"))
                headers.extend([("Location","https://discord.com/oauth2/authorize?"+args),
                    ("Set-Cookie","__Host-champions="+cookie+"; Path=/; Secure; HttpOnly; SameSite=Lax; Max-Age=300")])
                return b""
            cookies = SimpleCookie(env.get("HTTP_COOKIE",""))
            check("__Host-champions" in cookies and "state" in query,"Expired link. Start again in the launcher.")
            key = digest(query["state"][0]+cookies["__Host-champions"].value)
            with self.transaction() as db:
                grant = db.execute("SELECT challenge FROM grants WHERE key=? AND discord IS NULL AND expires>?",(key,now)).fetchone()
                check(grant,"Expired link. Start again in the launcher.")
                db.execute("DELETE FROM grants WHERE key=?",(key,))
            headers.append(("Set-Cookie","__Host-champions=; Path=/; Secure; HttpOnly; SameSite=Lax; Max-Age=0"))
            challenge,_,port=grant[0].partition(":")
            def desktop(result):
                headers.append(("Location","http://127.0.0.1:"+port+"/champions/"+challenge+"/"+result))
                return b""
            if "code" not in query:
                if port:
                    return desktop("cancel")
                return page("Link cancelled","Return to the launcher to try again.")
            discord, name = self.identity(self.config,query["code"][0])
            short = secrets.token_hex(8)
            with self.transaction() as db:
                db.execute("INSERT INTO grants VALUES (?,?,?,?)",(digest(short),challenge,discord,now+300))
                db.execute("INSERT INTO grant_names VALUES (?,?)",(digest(short),name))
            if port:
                return desktop(short)
            return page("Finish linking "+html.escape(name),
                "Enter this one-time code in the launcher on the device that started the link."
                "<p><code>"+short+"</code></p>Expires in five minutes. Never send this code to anyone.")
        check(method=="POST" and env.get("CONTENT_TYPE")=="application/json")
        size = int(env.get("CONTENT_LENGTH") or 0)
        check(0<size<=(LIMIT+4096 if path=="/upload" else 4096))
        auth = env.get("HTTP_AUTHORIZATION","")
        if path!="/exchange":
            check(auth.startswith("Bearer "),"Link Discord first.","401 Unauthorized")
            with self.transaction() as db:
                self.device(db,auth,now)
        try:
            data = json.loads(env["wsgi.input"].read(size))
            check(isinstance(data,dict))
        except (ValueError,RecursionError):
            raise Error("400 Bad Request","Invalid JSON.")
        with self.transaction() as db:
            if path=="/exchange":
                code, verifier = data.get("code",""),data.get("verifier","")
                check(isinstance(code,str) and isinstance(verifier,str))
                row = db.execute("SELECT discord,display_name FROM grants LEFT JOIN grant_names USING(key) WHERE key=? AND challenge=? AND expires>? AND discord IS NOT NULL",
                                 (digest(code),digest(verifier),now)).fetchone()
                check(row,"Code expired or issued for a different launcher.")
                db.execute("DELETE FROM grants WHERE key=?",(digest(code),))
                db.execute("INSERT OR IGNORE INTO users VALUES (?,?,NULL)",(token(),row[0]))
                owner = db.execute("SELECT id FROM users WHERE discord=?",(row[0],)).fetchone()[0]
                return dict(self.issue(db,owner,row[0],now),display_name=row[1])
            owner, created, discord = self.device(db,auth,now)
            if path=="/unlink":
                db.execute("DELETE FROM devices WHERE token=?",(digest(auth[7:]),))
                return {"ok":True}
            if path in ("/recovery-key","/recover"):
                check(now-created<=600,"Sign in again before changing recovery settings.")
                if path=="/recovery-key":
                    recovery = token()
                    db.execute("UPDATE users SET recovery=? WHERE id=?",(digest(recovery),owner))
                    return {"recovery":recovery}
                old = db.execute("SELECT id FROM users WHERE recovery=?",(digest(data.get("key","")),)).fetchone()
                check(old and old[0]!=owner,"Invalid recovery key or already linked.")
                check(not db.execute("SELECT 1 FROM versions WHERE owner=?",(owner,)).fetchone(),
                      "Recovery requires a new Discord login without cloud progress.")
                db.execute("DELETE FROM devices WHERE owner IN (?,?)",(owner,old[0]))
                db.execute("DELETE FROM users WHERE id=?",(owner,))
                db.execute("UPDATE users SET discord=?,recovery=NULL WHERE id=?",(discord,old[0]))
                return self.issue(db,old[0],discord,now)
            if path=="/history":
                rows=db.execute("SELECT id,created,digest,length(data) FROM versions WHERE owner=? ORDER BY id DESC",(owner,))
                return {"versions":[dict(id=i,created=t,digest=d,size=s) for i,t,d,s in rows]}
            if path=="/download":
                row=db.execute("SELECT data,digest FROM versions WHERE owner=? AND id=?",(owner,data.get("id"))).fetchone()
                check(row,"Backup not found.","404 Not Found")
                check(digest(row[0])==row[1],"Backup failed integrity check.")
                return {"snapshot":json.loads(row[0]),"digest":row[1]}
            check(path=="/upload")
            snap=data.get("snapshot")
            check(isinstance(snap,dict) and snap.get("schema")==1 and isinstance(snap.get("book"),dict))
            raw=json.dumps(snap,sort_keys=True,separators=(",",":")).encode()
            check(len(raw)<=LIMIT,"Snapshot too large.")
            last=db.execute("SELECT id,digest FROM versions WHERE owner=? ORDER BY id DESC LIMIT 1",(owner,)).fetchone()
            if last and last[1]==digest(raw):
                return {"id":last[0]}
            check(data.get("base")== (last[0] if last else 0),"Cloud changed. Compare versions again.","409 Conflict")
            check(shutil.disk_usage(self.db.parent).free>1024**3,"Server storage low.","507 Insufficient Storage")
            key=db.execute("INSERT INTO versions(owner,created,digest,data) VALUES(?,?,?,?)",
                           (owner,now,digest(raw),raw)).lastrowid
            db.execute("DELETE FROM versions WHERE owner=? AND id NOT IN (SELECT id FROM versions WHERE owner=? ORDER BY id DESC LIMIT ?)",
                       (owner,owner,KEEP))
            return {"id":key}

    @staticmethod
    def device(db,auth,now):
        row=db.execute("SELECT owner,created,discord FROM devices JOIN users ON users.id=devices.owner "
                       "WHERE token=? AND expires>?",(digest(auth[7:]),now)).fetchone()
        check(row,"Session expired. Link Discord again.","401 Unauthorized")
        return row

    @staticmethod
    def issue(db,owner,discord,now):
        secret=token()
        db.execute("INSERT INTO devices VALUES (?,?,?,?)",(digest(secret),owner,now,now+30*86400))
        return {"account":owner,"discord":discord,"token":secret}


def create():
    return Service(os.environ)
