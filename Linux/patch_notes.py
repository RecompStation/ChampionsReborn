"""Release notes shared with the Windows launcher."""
import json
from http.client import HTTPException
import queue
import threading
import tkinter as tk
from tkinter import ttk
import webbrowser

from scenery import BG, INK, GOLD, SERIF
from updates import fetch, project, same_project, version

SITE="https://recompstation.github.io/ChampionsReborn/patch-notes"
LIMIT=4*1024*1024


def parse(data):
    feed=json.loads(data)
    if not isinstance(feed,dict) or feed.get("schema")!=1 or not isinstance(feed.get("releases"),list) or not feed["releases"]:
        raise ValueError("Invalid patch notes")
    for patch in feed["releases"]:
        if not (isinstance(patch,dict) and isinstance(patch.get("version"),str) and version("v"+patch["version"])
                and isinstance(patch.get("date"),str) and isinstance(patch.get("sections"),list)):
            raise ValueError("Invalid release")
        for section in patch["sections"]:
            if not (isinstance(section,dict) and isinstance(section.get("category"),str)
                    and isinstance(section.get("items"),list) and all(isinstance(s,str) for s in section["items"])):
                raise ValueError("Invalid section")
    return feed["releases"]


class PatchNotes:
    def __init__(self,root,app,parent,local):
        self.root,self.local=root,local
        self.button=ttk.Button(parent,text="What's new",command=self.show)
        self.dot=tk.PhotoImage(master=root,width=12,height=8)
        for y,inset in enumerate((2,1,0,0,0,0,1,2)):
            self.dot.put(GOLD,to=(inset,y,8-inset,y+1))
        self.cache=app.DATA/"patch-notes.json"
        self.seen=app.DATA/"notes-read.txt"
        self.patches=[]
        self.dialog=None
        self.message="Online patch notes disabled for this installation."
        base=app.INSTALL_ROOT
        try:
            if project(base)!=("champions-reborn","RecompStation/ChampionsReborn") or not same_project(base,app.ROOT):
                return
        except OSError:
            return
        self.message="Checking for release notes…"
        try:
            if self.cache.stat().st_size<=LIMIT:
                self.patches=parse(self.cache.read_bytes())
                self.badge()
        except (OSError,ValueError,RecursionError):
            pass
        self.result=queue.SimpleQueue()
        threading.Thread(target=self.download,daemon=True).start()
        root.after(120,self.poll)

    def download(self):
        try:
            data=fetch(SITE+".json",LIMIT)
            self.result.put((parse(data),data))
        except (OSError,ValueError,RecursionError,HTTPException):
            self.result.put(None)

    def poll(self):
        try:
            result=self.result.get_nowait()
        except queue.Empty:
            self.root.after(120,self.poll)
            return
        if result:
            self.patches,data=result
            self.store(self.cache,data)
            self.message=""
        else:
            self.message="Offline • Saved copy" if self.patches else "Patch notes unavailable. Check your connection and reopen the launcher."
        self.badge()
        if self.dialog:
            self.render()

    @staticmethod
    def store(path,data):
        from rta_campaigns import atomic
        try:
            atomic(path,data)
        except OSError:
            pass

    def badge(self):
        try:
            seen=self.seen.read_text()
        except (OSError,UnicodeError):
            seen=""
        unread=self.patches and self.patches[0]["version"]!=seen
        self.button.configure(image=self.dot if unread else "",compound="left",
                              style="Selected.TButton" if unread else "TButton")

    def show(self):
        if self.dialog:
            self.dialog.lift()
            return
        d=self.dialog=tk.Toplevel(self.root,bg=BG)
        d.title("Champions Reborn  •  What's new")
        d.transient(self.root)
        d.minsize(365,310)
        w,h=min(680,d.winfo_screenwidth()-30),min(620,d.winfo_screenheight()-70)
        x=max(0,min(d.winfo_screenwidth()-w,self.root.winfo_rootx()+(self.root.winfo_width()-w)//2))
        y=max(0,min(d.winfo_screenheight()-h-40,self.root.winfo_rooty()+(self.root.winfo_height()-h)//2))
        d.geometry(f"{w}x{h}+{x}+{y}")
        def close(event=None):
            self.dialog=None
            d.destroy()
        d.protocol("WM_DELETE_WINDOW",close)
        d.bind("<Escape>",close)
        ttk.Label(d,text="What's new",foreground=GOLD,font=(SERIF,-22,"bold")).pack(anchor="w",padx=18,pady=12)
        self.filter=ttk.Combobox(d,state="readonly",values=("Recent releases","Since "+self.local))
        self.filter.current(0)
        self.filter.pack(anchor="w",padx=18)
        self.filter.bind("<<ComboboxSelected>>",self.render)
        row=ttk.Frame(d)
        row.pack(side="bottom",fill="x",padx=18,pady=(0,12))
        ttk.Button(row,text="All patch notes",command=lambda:webbrowser.open(SITE+".html")).pack(side="left")
        ttk.Button(row,text="Close",command=close).pack(side="right")
        panel=ttk.Frame(d)
        panel.pack(expand=True,fill="both",padx=18,pady=12)
        self.text=tk.Text(panel,wrap="word",bg=BG,fg=INK,relief="flat",font=("DejaVu Sans",-14),
                          highlightthickness=0,padx=6,pady=4,spacing3=5)
        bar=ttk.Scrollbar(panel,command=self.text.yview)
        self.text.configure(yscrollcommand=bar.set)
        bar.pack(side="right",fill="y")
        self.text.pack(expand=True,fill="both")
        self.text.tag_configure("title",foreground=GOLD,font=(SERIF,-18,"bold"))
        self.render()
        d.grab_set()

    def render(self,event=None):
        shown=self.patches[:5] if not self.filter.current() else [
            p for p in self.patches if version("v"+p["version"])>version(self.local)]
        t=self.text
        t.configure(state="normal")
        t.delete("1.0","end")
        if self.message:
            t.insert("end",self.message+"\n\n")
        if self.patches and not shown:
            t.insert("end","No newer releases than "+self.local+".")
        colors={"New Features":"#90ee90","Improvements":"#87cefa","Bug Fixes":"#f4a460",
                "Multiplayer":"#dda0dd","Important Notices":"#f08080"}
        for patch in shown:
            t.insert("end",f"v{patch['version']}    ·    {patch['date']}\n","title")
            for section in patch["sections"]:
                name=section["category"]
                color=colors.get(name,"#cccccc")
                t.tag_configure(color,foreground=color,font=("DejaVu Sans",-14,"bold"))
                t.insert("end",name+"\n",color)
                for item in section["items"]:
                    t.insert("end","•  "+item+"\n")
                t.insert("end","\n")
        t.configure(state="disabled")
        t.yview_moveto(0)
        if shown and shown[0]==self.patches[0]:
            self.store(self.seen,shown[0]["version"].encode())
            self.badge()

