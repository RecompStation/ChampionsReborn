"""Optional local-device client. Run out of process, never in game or save threads."""
import contextlib
import hashlib
import http.server
import socket
import shutil
import io
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
import webbrowser

sys.path.insert(0,str(Path(__file__).resolve().parent))
import rta_achievements as awards
import rta_library as library
import rta_content as content

ORIGIN = "https://84-8-151-31.sslip.io/accounts"
LIMIT = 32*1024**2
ROOT = Path(__file__).resolve().parents[2]
DEFAULTS = [100,100,-1,0,0,0,1,1,0,0]


def require(test, msg="Invalid snapshot. Local progress was left in place."):
    if not test:
        raise ValueError(msg)


def encode(obj):
    return json.dumps(obj,sort_keys=True,separators=(",",":"),allow_nan=False).encode()


def fingerprint(obj):
    return hashlib.sha256(encode(obj)).hexdigest()


def read(path, default):
    try:
        return json.loads(path.read_bytes(),object_pairs_hook=content.unique)
    except FileNotFoundError:
        return default


def text(path, default=""):
    try:
        return path.read_text(encoding="utf-8").strip()
    except FileNotFoundError:
        return default


def write(path, value):
    path.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
    awards.replace(path,value if isinstance(value,bytes) else encode(value))


def protect(raw, decrypt=False):
    # Bind device credentials to the signed-in Windows user.
    import ctypes as c
    class Blob(c.Structure):
        _fields_=[("length",c.c_uint32),("data",c.c_void_p)]
    buffer=c.create_string_buffer(raw)
    source=Blob(len(raw),c.addressof(buffer))
    output=Blob()
    api=c.windll.crypt32
    op=api.CryptUnprotectData if decrypt else api.CryptProtectData
    if not op(c.byref(source),None,None,None,None,1,c.byref(output)):
        raise ValueError("Windows could not access the linked device. Link Discord again.")
    try:
        return c.string_at(output.data,output.length)
    finally:
        c.windll.kernel32.LocalFree(c.c_void_p(output.data))


class Vault:
    def __init__(self, folder):
        self.folder=folder

    def secret(self, action, value=""):
        if os.name=="nt":
            path=self.folder/"device.bin"
            if action=="clear":
                path.unlink(missing_ok=True)
            elif action=="store":
                write(path,protect(value.encode()))
            else:
                return protect(path.read_bytes(),True).decode()
            return
        args=["secret-tool",action]
        if action=="store":
            args.append("--label=Champions Reborn cloud saves")
        try:
            r=subprocess.run(args+["application","ChampionsReborn","profile",str(self.folder)],
                             input=value.encode(),capture_output=True,timeout=15,check=True)
            return r.stdout.decode().strip()
        except (OSError,subprocess.SubprocessError):
            raise ValueError("Install secret-tool and unlock the desktop keyring to use cloud saves.") from None


class Direct(urllib.request.HTTPRedirectHandler):
    def redirect_request(self,*args):
        raise ValueError("Unexpected account service redirect.")


def request(action, data, token=""):
    body=encode(data)
    require(len(body)<=LIMIT+4096,"Profile exceeds the 32 MiB cloud limit.")
    headers={"Content-Type":"application/json"}
    if token:
        headers["Authorization"]="Bearer "+token
    req=urllib.request.Request(ORIGIN+"/"+action,body,headers)
    try:
        with urllib.request.build_opener(Direct).open(req,timeout=4 if action=="history" else 15) as response:
            raw=response.read(LIMIT+4097)
            require(len(raw)<=LIMIT+4096)
            return json.loads(raw,object_pairs_hook=content.unique)
    except urllib.error.HTTPError as exc:
        if exc.code==401:
            raise ValueError("Session expired. Link Discord again.") from None
        try:
            message=json.loads(exc.read(1024)).get("error")
        except ValueError:
            message=None
        raise ValueError(message or "Account service unavailable. Your local saves remain available.") from None
    except OSError:
        raise ValueError("Cloud unavailable. Keep playing offline and retry later.") from None


def official():
    if content.RELEASE_HASH:
        blob=content.decode_pack((ROOT/"Content/Reborn.pak").read_bytes())
        require(content.gameplay_hash(blob)==content.RELEASE_HASH,"Restore the official gameplay pack first.")
    else:
        blob=content.compile_packs(content.inputs(ROOT/"Content","rta",bundled=True))
    return content.gameplay_hash(blob),content.split_names(blob)[0].decode("ascii")


def validate(snap):
    require(set(snap)=={"schema","book","awards","title","name","comfort","chat"} and snap["schema"]==1)
    require(isinstance(snap["book"],dict) and snap["book"].get("schema")==1)
    require(isinstance(snap["awards"],dict) and all(
        awards.IDENTIFIER.fullmatch(key) and isinstance(stamp,str) and
        re.fullmatch(r"Retroactive|\d{4}-\d\d-\d\d \d\d:\d\d",stamp) for key,stamp in snap["awards"].items()))
    require(not snap["title"] or snap["title"] in snap["awards"])
    require(re.fullmatch("[A-Za-z0-9 _-]{1,10}",snap["name"]) and snap["name"].strip())
    require(type(snap["chat"]) is int and 0<=snap["chat"]<=8)
    p=snap["comfort"]
    require(isinstance(p,list) and len(p)==10 and all(type(n) is int for n in p))
    require(25<=p[0]<=200 and 0<=p[1]<=100 and -1<=p[2]<=2 and all(n in (0,1) for n in p[3:]))
    require(len(encode(snap))<=LIMIT,"Profile exceeds the 32 MiB cloud limit.")


class Local:
    def __init__(self,data,windows):
        self.data=Path(data)
        self.windows=windows
        self.root=(self.data if windows else self.data/"Saves")/"Reborn"/"Universal"
        self.folder=self.data/"Cloud"
        self.folder.mkdir(mode=0o700,parents=True,exist_ok=True)
        self.prefs=self.data/"settings.json"
        self.marker=self.folder/"restore-pending.json"

    def preferences(self):
        if self.windows:
            prefs=read(self.prefs,{})
            return prefs.get("ProfileName","Player"),prefs.get("ChatPad",4)
        return text(self.data/"profile-name.txt","Player"),int(text(self.data/"chat-pad.txt","4"))

    def files(self,snap):
        changes={self.root/"achievements.json":encode(snap["awards"]),
                 self.root/"achievement-title.txt":snap["title"].encode(),
                 self.data/"comfort.ini":(" ".join(map(str,snap["comfort"]))+"\n").encode()}
        if self.windows:
            prefs=read(self.prefs,{})
            prefs.update(ProfileName=snap["name"],ChatPad=snap["chat"])
            changes[self.prefs]=encode(prefs)
        else:
            changes[self.data/"profile-name.txt"]=snap["name"].encode()
            changes[self.data/"chat-pad.txt"]=str(snap["chat"]).encode()
        return changes

    def snapshot(self):
        root=self.root
        version=library.pointer(root)
        if version:
            require(library.intact_generation(root/version),"Save integrity check failed. Use local recovery first.")
        book=library.read(root,version)
        name,chat=self.preferences()
        values=list(map(int,text(self.data/"comfort.ini").split()))
        values+=DEFAULTS[len(values):]
        unlocked=read(root/"achievements.json",{})
        title=text(root/"achievement-title.txt")
        snap=dict(schema=1,book=book,awards=unlocked,title=title if title in unlocked else "",
                  name=name,chat=chat,comfort=values)
        validate(snap)
        return snap

    def install(self,snap,old):
        # Under the library lock. Rebuild the card projection and run the same
        # validators as a normal save before exposing any new generation.
        validate(snap)
        book=snap["book"]
        require(book.get("gameplay",os.environ["RTA_CONTENT_HASH"])==os.environ["RTA_CONTENT_HASH"],
                "Gameplay versions differ. Update both devices and save again before downloading.")
        if "gameplay" not in book:
            require(book==library.empty())
            book["gameplay"]=os.environ["RTA_CONTENT_HASH"]
        # Use the same deterministic settings order for card and library.
        book=json.loads(encode(book))
        items=library.projection(book)
        library.saves.check_slots(None,items)
        library.mc.make_card(time.localtime(),items=items,prefix=True)
        with tempfile.TemporaryDirectory(dir=self.folder) as tmp:
            stage=Path(tmp)/"Universal"
            library.saves.publish(stage,items,library=encode(book))
        backup=self.folder/"backups"
        name=str(time.time_ns())+".json"
        write(backup/name,old)
        changes=self.files(snap)
        previous=library.pointer(self.root)
        write(self.marker,dict(file=name,previous=previous))
        try:
            library.saves.publish(self.root,items,library=encode(book))
            for path,raw in changes.items():
                write(path,raw)
            awards.refresh(self.root,book,retroactive=True)
            self.marker.unlink()
        except Exception:
            self.rollback()
            raise
        with contextlib.suppress(OSError):
            library.saves.rotate(self.root,library.pointer(self.root))
        for path in sorted(backup.glob("*.json"))[:-10]:
            with contextlib.suppress(OSError):
                path.unlink()

    def rollback(self):
        marker=read(self.marker,None)
        if not marker:
            return
        require(re.fullmatch(r"[0-9]{19}\.json",marker["file"]))
        old=read(self.folder/"backups"/marker["file"],None)
        validate(old)
        previous=marker["previous"]
        if previous:
            library.read(self.root,previous)
            write(self.root/"current",previous.encode())
            write(self.root/"last-good",previous.encode())
        else:
            # No pre-existing generation. Publish a valid empty card so a
            # recovered generation cannot accidentally revive the new profile.
            empty=library.empty()
            empty["gameplay"]=os.environ["RTA_CONTENT_HASH"]
            library.saves.publish(self.root,library.projection(empty),library=encode(empty))
        for path,raw in self.files(old).items():
            write(path,raw)
        awards.refresh(self.root,old["book"],retroactive=True)
        self.marker.unlink()


def browser_code(folder,challenge):
    # Only this launcher's verifier can redeem the one-time result.
    prefix="/champions/"+challenge+"/"
    cancel=folder/"cancel-login"
    cancel.unlink(missing_ok=True)
    class Return(http.server.BaseHTTPRequestHandler):
        def log_message(self,*args):
            pass

        def do_GET(self):
            if (self.headers.get("Host")!=host or not self.path.startswith(prefix)
                    or not re.fullmatch("cancel|[a-f0-9]{16}",self.path[len(prefix):])):
                self.send_error(404)
                return
            server.result=self.path[len(prefix):]
            self.send_response(200)
            self.send_header("Content-Type","text/html; charset=utf-8")
            self.send_header("Cache-Control","no-store")
            self.send_header("Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'")
            self.send_header("Referrer-Policy","no-referrer")
            self.end_headers()
            text="Sign-in cancelled" if server.result=="cancel" else "Return to the launcher"
            self.wfile.write(("<!doctype html><title>Champions Reborn</title>"
                "<body style='background:#18171c;color:#ffdb90;text-align:center;margin:20vh auto;font:18px Georgia'>"
                "CHAMPIONS REBORN<h1>"+text+"</h1>You can close this tab.</body>").encode())

    class Loopback(http.server.HTTPServer):
        allow_reuse_address=False
        result=None
        def server_bind(self):
            if hasattr(socket,"SO_EXCLUSIVEADDRUSE"):
                self.socket.setsockopt(socket.SOL_SOCKET,socket.SO_EXCLUSIVEADDRUSE,1)
            super().server_bind()
        def get_request(self):
            connection,address=super().get_request()
            connection.settimeout(2)
            return connection,address

    with Loopback(("127.0.0.1",0),Return) as server:
        server.timeout=0.3
        port=str(server.server_port)
        host="127.0.0.1:"+port
        expiry=time.monotonic()+300
        require(webbrowser.open(ORIGIN+"/link?challenge="+challenge+"&port="+port),
                "Could not open the system browser. Try manual sign-in.")
        while server.result is None:
            require(not cancel.exists(),"Sign-in cancelled.")
            require(time.monotonic()<expiry,"Sign-in expired. Please try again.")
            server.handle_request()
        require(server.result!="cancel" and not cancel.exists(),"Sign-in cancelled.")
        return server.result


class Client:
    def __init__(self,local,transport=request,vault=None):
        self.local=local
        self.send=transport
        self.vault=vault or Vault(local.folder)
        self.path=local.folder/"link.json"
        self.link=read(self.path,{})
        self.secret=None

    def api(self,action,**data):
        require(self.link and self.link["origin"]==ORIGIN,"Link Discord first.")
        if self.secret is None:
            self.secret=self.vault.secret("lookup")
        return self.send(action,data,self.secret)

    def connect(self,result):
        require(re.fullmatch(r"[0-9]{1,20}",result["discord"]))
        require(re.fullmatch(r"[\w-]{43}",result["account"],re.ASCII))
        # Do not let an interrupted switch pair a fresh token with the
        # previous account's automatic upload consent.
        if self.link.get("account")!=result["account"]:
            self.path.unlink(missing_ok=True)
        self.vault.secret("store",result["token"])
        self.secret=result["token"]
        # Recovery keeps the same Discord identity but changes the save owner.
        name=result.get("display_name")
        if not name and self.link.get("discord")==result["discord"]:
            name=self.link.get("display_name")
        if self.link.get("account")!=result["account"]:
            self.link={"account":result["account"],"auto":False}
        self.link.update(origin=ORIGIN,discord=result["discord"],display_name=name)
        write(self.path,self.link)
        return "Discord connected. You can now use cloud saves."

    def history(self):
        return self.api("history")["versions"]

    def sync(self,action,choice):
        loc=self.local
        if action=="auto":
            # Never compete for the game's nonblocking writer lock.
            require(not loc.marker.exists())
            generation=library.pointer(loc.root)
            local=loc.snapshot()
            require(generation==library.pointer(loc.root))
        else:
            with library.locked(loc.root):
                loc.rollback()
                local=loc.snapshot()
        current=fingerprint(local)
        versions=self.history()
        top=versions[0] if versions else None
        remote=top["id"] if top else 0
        same=top and current==top["digest"]
        saved=self.link.get("base")
        local_changed=current!=self.link.get("local")
        remote_changed=remote!=saved
        if same:
            status="Up to date."
        elif saved is None:
            status="Choose which copy to keep. Automatic sync is off."
        elif remote_changed and local_changed:
            status="Conflict. Both copies changed. Choose which to keep."
        elif remote_changed:
            status="Cloud progress changed."
        elif local_changed:
            status="Local progress changed."
        else:
            status="Up to date."
        if action=="compare":
            return dict(message=status,local=current,base=remote,
                        heroes=len(local["book"]["heroes"]),worlds=len(local["book"]["runs"])+len(local["book"].get("con_runs",{})),
                        versions=versions)
        if action in ("auto","preflight"):
            if self.link.get("hadProgress") and not local["book"]["heroes"]:
                return "Local characters missing. Compare saves before uploading."
            if saved is None or (remote_changed and local_changed and not same):
                return status
            if not same and remote_changed and action=="auto":
                return "Cloud changed. Compare saves before uploading."
            if not same and not remote_changed and not local_changed:
                return status
            action="download" if remote_changed else "upload"
            choice={"revision":remote}
        else:
            require(choice.get("base")==remote and choice.get("local")==current,
                    "A save changed during review. Compare again.")
        if action=="download":
            revision=choice.get("revision")
            version=next((v for v in versions if v["id"]==revision),None)
            require(version,"Select an existing cloud backup.")
            data=self.api("download",id=revision)
            snap=data["snapshot"]
            require(fingerprint(snap)==data["digest"]==version["digest"],"Cloud backup integrity check failed.")
            if current!=data["digest"]:
                with library.locked(loc.root):
                    require(fingerprint(loc.snapshot())==current,"Local progress changed. Compare again.")
                    loc.install(snap,local)
                    current=fingerprint(loc.snapshot())
            if revision!=remote:
                # Explicitly require another comparison before promoting a
                # historical save over the newest revision on any device.
                self.link.update(auto=False,base=None,local=None)
                write(self.path,self.link)
                return "Backup restored locally. Automatic sync paused. Compare to upload this version."
            status="Downloaded cloud progress."
        elif action=="upload":
            if not same:
                remote=self.api("upload",base=remote,snapshot=local)["id"]
                status="Uploaded local progress."
            else:
                status="Up to date."
        else:
            raise ValueError("Unknown sync action.")
        self.link.update(base=remote,local=current,
                         hadProgress=bool((snap if action=="download" else local)["book"]["heroes"]))
        write(self.path,self.link)
        return status

    def execute(self,action,args):
        folder=self.local.folder
        if action=="undo":
            with library.gameplay(*official()), library.locked(self.local.root):
                self.local.rollback()
                files=sorted((folder/"backups").glob("*.json"))
                require(files,"No previous local backup on this device.")
                if self.link:
                    self.link.update(auto=False,base=None,local=None)
                    write(self.path,self.link)
                self.local.install(read(files[-1],None),self.local.snapshot())
                message="Previous local profile restored. Compare saves before enabling sync."
                write(folder/"status.txt",message.encode())
                return message
        if action=="repair":
            if self.local.marker.exists():
                with library.gameplay(*official()), library.locked(self.local.root):
                    self.local.rollback()
            return "Recovery complete."
        if action=="status":
            message=text(folder/"status.txt")
            name=self.link.get("display_name") or ""
            # Older launchers read the caption from "discord".
            return dict(linked=bool(self.link),display_name=name,discord=name or "connected",
                        auto=self.link.get("auto",False),message=message,
                        conflict=message.startswith(("Conflict.","Local characters missing.")))
        if action=="signin":
            require(os.name=="nt" or shutil.which("secret-tool"),
                    "Install secret-tool and unlock your desktop keyring to sign in.")
            verifier=secrets.token_urlsafe(32)
            code=browser_code(folder,hashlib.sha256(verifier.encode()).hexdigest())
            result=self.connect(self.send("exchange",dict(code=code,verifier=verifier)))
            (folder/"status.txt").unlink(missing_ok=True)
            return result
        if action=="link":
            verifier=secrets.token_urlsafe(32)
            write(folder/"verification.json",dict(value=verifier,expires=int(time.time())+300))
            link=ORIGIN+"/link?challenge="+hashlib.sha256(verifier.encode()).hexdigest()
            require(webbrowser.open(link),"Could not open the system browser.")
            return "Authorize Discord in the browser, then enter the one-time code here."
        if action=="exchange":
            path=folder/"verification.json"
            verification=read(path,{})
            require(verification.get("expires",0)>time.time(),"Start a new link first.")
            code=args["code"].strip().lower()
            require(re.fullmatch("[a-f0-9]{16}",code),"Enter the 16-character code shown in your browser.")
            message=self.connect(self.send("exchange",dict(code=code,verifier=verification["value"])))
            path.unlink(missing_ok=True)
            (folder/"status.txt").unlink(missing_ok=True)
            return message
        if action=="recover":
            return self.connect(self.api("recover",key=args["code"].strip()))
        if action=="recovery-key":
            return self.api("recovery-key")
        if action=="unlink":
            try:
                self.api("unlink")
            except ValueError as error:
                if not str(error).startswith("Session expired."):
                    raise
            self.vault.secret("clear")
            self.path.unlink()
            (folder/"status.txt").unlink(missing_ok=True)
            return "This device was disconnected. Local and cloud saves are retained."
        if action=="start":
            # User has explicitly consented. Never silently replace different profiles.
            with library.gameplay(*official()):
                review=self.sync("compare",{})
                pristine=dict(schema=1,book=library.empty(),awards={},title="",name="Player",chat=4,comfort=DEFAULTS)
                if review["versions"] and review["local"]==fingerprint(pristine):
                    self.sync("download",dict(review,revision=review["base"]))
                    return self.execute("enable",{})
                if review["versions"] and review["versions"][0]["digest"]!=review["local"]:
                    review["message"]="Your saves differ. Choose which profile to use on both devices."
                    review["choosing"]=True
                    return review
                self.sync("upload",review)
            return self.execute("enable",{})
        if action in ("use-local","use-cloud"):
            with library.gameplay(*official()):
                require(action!="use-cloud" or args.get("revision")==args.get("base"))
                self.sync("upload" if action=="use-local" else "download",args)
            return self.execute("enable",{})
        if action in ("enable","disable"):
            require(self.link,"Link Discord first.")
            require(action=="disable" or self.link.get("base") is not None,"Choose your first sync before enabling automatic sync.")
            self.link["auto"]=action=="enable"
            write(self.path,self.link)
            message="Automatic sync "+("enabled." if self.link["auto"] else "paused.")
            write(folder/"status.txt",message.encode())
            return message
        if action in ("auto","preflight") and not self.link.get("auto"):
            return ""
        with library.gameplay(*official()):
            result=self.sync(action,args)
        if isinstance(result,str):
            write(folder/"status.txt",result.encode())
        return result


def run(local,action,args):
    if action=="cancel":
        write(local.folder/"cancel-login",b"cancel")
        return ""
    if action in ("auto","preflight") and not (local.folder/"link.json").exists():
        return ""
    with library.locked(local.folder):
        try:
            return Client(local).execute(action,args)
        except Exception:
            if action in ("auto","preflight"):
                write(local.folder/"status.txt",b"Sync pending. Open Cloud saves to retry.")
            raise


def watch(local):
    # The parent holds stdin open for exactly the lifetime of the game.
    done=threading.Event()
    def stopped():
        sys.stdin.buffer.read()
        done.set()
    threading.Thread(target=stopped,daemon=True).start()
    if not read(local.folder/"link.json",{}).get("auto"):
        done.wait()
        return
    seen=None
    while True:
        final=done.wait(10)
        try:
            files=[local.root/"current",local.root/"achievements.json",local.root/"achievement-title.txt",
                   local.data/"comfort.ini",local.prefs,local.data/"profile-name.txt",local.data/"chat-pad.txt"]
            stamp=[p.stat().st_mtime_ns if p.exists() else 0 for p in files]
            if stamp!=seen or final:
                run(local,"auto",{})
                seen=stamp
        except Exception:
            seen=None
        if final:
            return


def main():
    local=Local(sys.argv[1],os.name=="nt")
    action=sys.argv[2]
    if action=="watch":
        watch(local)
        return
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            result=run(local,action,json.loads(sys.stdin.buffer.read(4096) or b"{}"))
        print(json.dumps(result if isinstance(result,dict) else dict(message=result)))
    except Exception as exc:
        message=str(exc) if type(exc) is ValueError else "Sync unavailable. Please check the connection and local save library."
        print(json.dumps({"error":message[:300]}))
        sys.exit(1)


if __name__=="__main__":
    main()
