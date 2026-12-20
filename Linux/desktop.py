"""Desktop front end for the same Linux build and play commands as the CLI."""
import os
import re
from collections import deque
from pathlib import Path
import queue
import subprocess
import sys
import threading
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

BG, PANEL, INK, GOLD = "#202b32", "#324853", "#f3f5f4", "#ffda95"
KEYS = {
    "left_up":"W", "left_down":"S", "left_left":"A", "left_right":"D",
    "cross":"Space, Enter, Keypad Enter", "circle":"E, Middle Mouse",
    "square":"Left Mouse", "triangle":"Right Mouse", "l1":"Left Shift, Mouse X2",
    "r1":"F", "l2":"Q", "r2":"R", "start":"Esc", "select":"Tab, Backspace",
    "l3":"X", "r3":"C", "chat":"F6",
}
ACTIONS = ("Cross","Circle","Square","Triangle","L1","R1","L3","R3")


def key_map(path):
    values = KEYS.copy()
    if path.is_file():
        for line in path.read_text().splitlines():
            key, sep, value = line.partition("=")
            if sep and key.strip() in values:
                values[key.strip()] = value.strip()
    return values


def write_keys(path, values):
    lines = path.read_text().splitlines() if path.is_file() else []
    lines = [s for s in lines if s.partition("=")[0].strip() not in values]
    for k, v in values.items():
        lines.append(f"{k} = {v.strip() or 'none'}")
    tmp = path.with_suffix(".tmp")
    tmp.write_text("\n".join(lines)+"\n")
    tmp.replace(path)


class Desktop:
    def __init__(self, root, app, number, lock):
        self.root, self.app, self.number, self.lock = root, app, number, lock
        self.data = app.DATA if number==1 else app.DATA/"Instances"/str(number)
        self.data.mkdir(parents=True, exist_ok=True)
        self.busy = False
        self.messages = queue.SimpleQueue()
        self.actions = []
        self.log = self.data/"launcher.log"
        if root.winfo_screenheight()<=900:
            root.tk.call("tk","scaling",min(1.35,float(root.tk.call("tk","scaling"))))
        root.title("Champions Reborn" + (f"  |  Instance {number}" if number!=1 else ""))
        root.configure(bg=BG)
        root.protocol("WM_DELETE_WINDOW",self.close)
        root.report_callback_exception = lambda kind, error, trace: messagebox.showerror(
            "Champions Reborn",str(error),parent=root)
        style = ttk.Style(root)
        style.theme_use("clam")
        style.configure(".",background=BG,foreground=INK,font=("DejaVu Sans",10))
        style.configure("TNotebook",borderwidth=0)
        style.configure("TNotebook.Tab",padding=(22,9),background=PANEL)
        style.map("TNotebook.Tab",background=[("selected",GOLD)],foreground=[("selected",BG)])
        style.configure("TButton",background=PANEL,padding=(14,9),borderwidth=0)
        style.map("TButton",background=[("active","#46616d")],foreground=[("disabled","#89969c")])
        style.configure("Gold.TButton",background=GOLD,foreground=BG)
        style.map("Gold.TButton",background=[("active","#ffe8bc")])
        style.map("TCheckbutton",background=[("active",BG)])
        for widget in ("TEntry","TCombobox"):
            style.configure(widget,fieldbackground=PANEL,padding=5,arrowcolor=INK)
            style.map(widget,fieldbackground=[("readonly",PANEL)],foreground=[("readonly",INK)])
        root.option_add("*TCombobox*Listbox.background",PANEL)
        root.option_add("*TCombobox*Listbox.foreground",INK)
        style.configure("TProgressbar",background=GOLD,troughcolor=PANEL)
        top = ttk.Frame(root,padding=(22,16))
        top.pack(fill="x")
        ttk.Label(top,text="CHAMPIONS   /   RETURN TO ARMS",foreground=GOLD,
                  font=("DejaVu Sans",16,"bold")).pack(side="left")
        ttk.Label(top,text="RecompEngine  |  v"+(app.ROOT/"VERSION").read_text().strip()).pack(side="right")
        self.book = ttk.Notebook(root)
        self.book.pack(padx=20,fill="both",expand=True)
        self.status = tk.StringVar(value="Ready" if number==1 else "Temporary saves in this instance")
        self.bar = ttk.Progressbar(root,mode="indeterminate",length=200)
        self.bar.pack(fill="x",padx=22,pady=(6,0))
        ttk.Label(root,textvariable=self.status,anchor="w",width=1).pack(fill="x",padx=22,pady=10)
        self.path = tk.StringVar(value=app.DISC.read_text().strip() if app.DISC.exists() else "")
        self.profile = tk.StringVar()
        self.play_page()
        self.display_page()
        self.visual_page()
        self.controls_page()
        self.online_page()
        self.saves_page()
        self.refresh()
        root.bind("<Return>",lambda e:self.launch() if self.book.index("current")==0 and
                  isinstance(e.widget,(tk.Tk,ttk.Entry)) else None)
        root.update_idletasks()
        w,h=max(790,root.winfo_reqwidth()),max(510,root.winfo_reqheight())
        root.geometry(f"{w}x{h}+{max(0,(root.winfo_screenwidth()-w)//2)}+{max(0,(root.winfo_screenheight()-h)//2)}")

    def page(self,name,title):
        page = ttk.Frame(self.book,padding=(4,14))
        self.book.add(page,text=name)
        ttk.Label(page,text=title,foreground=GOLD,font=("DejaVu Sans",13,"bold")).pack(anchor="w",pady=(0,10))
        return page

    def row(self,parent):
        row = ttk.Frame(parent)
        row.pack(fill="x",pady=5)
        return row

    def button(self,row,text,action,gold=False):
        b=ttk.Button(row,text=text,command=action,style="Gold.TButton" if gold else "TButton")
        b.pack(side="left",padx=(0,10))
        self.actions.append(b)
        return b

    def choose(self):
        folder=self.app.ROOT/"isos"
        name=filedialog.askopenfilename(parent=self.root,title="Choose your game ISO",
            initialdir=str(folder if folder.is_dir() else Path.home()),
            filetypes=[("Disc image","*.iso *.ISO"),("All files","*")])
        if name:
            self.path.set(name)
            self.refresh()
        return bool(name)

    def play_page(self):
        p=self.page("Play","Game disc")
        row=self.row(p)
        self.disc=ttk.Entry(row,textvariable=self.path,width=32)
        self.disc.pack(side="left",fill="x",expand=True,padx=(0,10))
        self.disc.bind("<FocusOut>",lambda e:self.refresh())
        self.button(row,"Choose ISO…",self.choose)
        ttk.Label(p,textvariable=self.profile).pack(anchor="w",pady=6)
        ttk.Label(p,text="The first build uses your ISO and can take several minutes. Keep the ISO available.").pack(anchor="w",pady=6)
        row=self.row(p)
        self.button(row,"Play",self.launch,True)
        self.resume=self.button(row,"Resume latest",lambda:self.launch("--resume"))
        if self.number==1:
            self.button(row,"Rebuild",lambda:self.launch("--build-only","--rebuild"))
            self.button(row,"Check for updates",lambda:self.launch("--update"))
            base=self.app.ROOT
            if base.parent.name==".updates":
                base=base.parent.parent
            self.auto=tk.BooleanVar(value=(base/".auto-update").exists())
            check=ttk.Checkbutton(p,text="Automatically install stable updates before play",
                variable=self.auto,command=lambda:self.start(["--auto-update","on" if self.auto.get() else "off"]))
            check.pack(anchor="w",pady=7)
            self.actions.append(check)
        ttk.Label(p,text="F1   Controls       F5   Quick save       F8   Quick load       F11   Fullscreen",foreground=GOLD).pack(anchor="w",pady=12)

    def display_page(self):
        p=self.page("Display","Display settings")
        m,a,s,f=self.app.display_settings(self.data)
        self.choices=[]
        for name,values,index in [("Window resolution",self.app.MODES,m),("Aspect ratio",self.app.RATIOS,a),
                                  ("Internal resolution",["1×   Original","2×","3×","4×"],s-1)]:
            row=self.row(p)
            ttk.Label(row,text=name,width=23).pack(side="left")
            box=ttk.Combobox(row,state="readonly",values=values)
            box.current(index)
            box.pack(side="left")
            self.choices.append(box)
        self.full=tk.BooleanVar(value=bool(f))
        ttk.Checkbutton(p,text="Borderless fullscreen",variable=self.full).pack(anchor="w",pady=10)
        self.rate_row=ttk.Frame(p)
        ttk.Label(self.rate_row,text="Frame rate (next launch)").pack(side="left")
        self.rate=ttk.Combobox(self.rate_row,width=18,state="readonly",
            values=["Original timing" if not hz else f"{hz} FPS" for hz in self.app.RENDER_RATES])
        self.rate.current(self.app.RENDER_RATES.index(self.app.render_hz(self.data)))
        self.rate.pack(side="left",padx=8)
        def apply():
            (self.data/"render-hz.txt").write_text(str(self.app.RENDER_RATES[self.rate.current()]))
            m,a,s=[box.current() for box in self.choices]
            (self.data/"display.txt").write_text(f"{m} {a} {s+1} {int(self.full.get())}")
            self.status.set("Display settings saved")
        def reset():
            for box,index in zip(self.choices,(2,1,1)):
                box.current(index)
            self.full.set(False)
            self.rate.current(0)
            apply()
        row=self.row(p)
        self.button(row,"Apply display",apply,True)
        self.button(row,"Reset defaults",reset)

    def load_visual(self):
        flag=self.data/"full-content.txt"
        self.full_content.set(flag.is_file() and flag.read_text().strip()=="1")
        flags=self.app.visual_settings(self.data)
        self.render_mode.current(int(bool(flags&self.app.NATIVE_MODE)))
        self.graphics_api.current(self.app.graphics_api(self.data))
        self.visual_flags=flags
        self.hud_scale.current(((flags>>23)&7)%6)
        self.ui_quality.current(2 if (flags>>21)&3==3 else (flags>>19)&1)
        self.quality.current(int(bool(flags&32768)))
        self.lighting.current(2 if flags&2048 else (flags>>1)&1)
        self.shadows.current(int(bool(flags&(4096|262144))))
        for flag,var in self.visual.items():
            var.set(bool(flags&flag))
        self.refresh_mode()

    def refresh_mode(self):
        native=self.render_mode.current()==1
        if native:
            self.rate_row.pack(fill="x")
        else:
            self.rate_row.pack_forget()
        self.visual_boxes[8].configure(text="Colour grading" if native else "Colour boost")
        self.visual_boxes[128].configure(text="Soft bloom" if native else "Bloom")
        for widget in self.hybrid_rows+self.native_rows:
            widget.pack_forget()
        for widget in (self.native_rows if native else self.hybrid_rows):
            widget.pack(fill="x")
        for flag in (1,512,4,131072):
            self.visual_boxes[flag].configure(state="normal" if native==(flag==131072) else "disabled")

    def visual_page(self):
        p=self.page("Visual","Visual settings")
        row=self.row(p)
        ttk.Label(row,text="Rendering Mode").pack(side="left")
        self.render_mode=ttk.Combobox(row,width=23,state="readonly",values=("Original","Reborn Renderer"))
        self.render_mode.pack(side="left",padx=12)
        self.render_mode.bind("<<ComboboxSelected>>",lambda _:self.refresh_mode())
        ttk.Label(row,text="Graphics API").pack(side="left")
        self.graphics_api=ttk.Combobox(row,width=11,state="readonly",values=("Automatic","Vulkan"))
        self.graphics_api.pack(side="left",padx=8)
        ttk.Label(row,text="Apply on next launch").pack(side="left")
        row=self.row(p)
        def choice(label,values):
            ttk.Label(row,text=label).pack(side="left")
            box=ttk.Combobox(row,width=10,state="readonly",values=values)
            box.pack(side="left",padx=6)
            return box
        self.quality=choice("Effects quality",("High","Low"))
        self.lighting=choice("Lighting",("Original","Enhanced","Dynamic"))
        self.shadows=choice("Shadows",("Original","Enhanced"))
        options=[(16,"Anti-aliasing"),(131072,"Anisotropic filtering (Reborn Renderer)"),
                 (8,"Colour boost"),(32,"HD texture packs (restart)"),
                 (64,"Ambient Occlusion"),(128,"Bloom"),(8192,"Reflections"),(256,"Distance haze"),
                 (1024,"Native animation")]
        hybrid_options=[(1,"Native character meshes (Original)"),(512,"Enhanced geometry"),(4,"Contact shadows (Original)")]
        self.visual={}
        self.visual_boxes={}
        hybrid=ttk.Frame(p)
        for parent,group in ((p,options),(hybrid,hybrid_options)):
            for i,(flag,label) in enumerate(group):
                if i%2==0:
                    row=self.row(parent)
                self.visual[flag]=tk.BooleanVar()
                box=ttk.Checkbutton(row,text=label,variable=self.visual[flag],width=34)
                box.pack(side="left")
                self.visual_boxes[flag]=box
        hybrid.pack(fill="x")
        self.hybrid_rows=[self.visual_boxes[f].master for f in (1,4)]
        extra=ttk.Frame(p)
        extra.pack(fill="x")
        self.native_rows=[]
        for i,(flag,label) in enumerate([(1<<26,"Normal mapping"),(1<<27,"PBR materials"),
                                          (1<<29,"HD UI textures"),(1<<30,"Enhanced water")]):
            if i%2==0:
                row=ttk.Frame(extra)
                self.native_rows.append(row)
            self.visual[flag]=tk.BooleanVar()
            ttk.Checkbutton(row,text=label,variable=self.visual[flag],width=34).pack(side="left")
        row=ttk.Frame(extra)
        self.native_rows.append(row)
        self.hud_scale=choice("UI scale",("100%","110%","125%","150%","75%","90%"))
        self.ui_quality=choice("UI quality",("Original","Enhanced","HD"))
        self.full_content=tk.BooleanVar()
        ttk.Checkbutton(p,text="Cache large textures on rebuild (requires 10 GiB free)",
                        variable=self.full_content).pack(anchor="w")
        self.load_visual()
        ttk.Label(p,text=str(self.data/"Textures"),wraplength=680).pack(anchor="w")
        def apply():
            bits=sum(flag for flag,v in self.visual.items() if v.get())
            bits|=self.hud_scale.current()<<23
            bits|=(0,(1<<19)|(2<<21)|(1<<20),(1<<19)|(3<<21)|(1<<28))[self.ui_quality.current()]
            bits|=self.quality.current()*32768 | self.shadows.current()*4096
            bits|=(0,2,2048|(self.visual_flags&2))[self.lighting.current()]
            self.visual_flags=bits
            if self.render_mode.current()==1:
                bits|=self.app.NATIVE_MODE
            (self.data/"visual.txt").write_text(str(bits))
            (self.data/"graphics-api.txt").write_text(str(self.graphics_api.current()))
            (self.data/"full-content.txt").write_text(str(int(self.full_content.get())))
            if bits&32:
                (self.data/"Textures").mkdir(exist_ok=True)
            self.status.set("Visual settings saved")
        def reset():
            self.full_content.set(False)
            self.render_mode.current(0)
            self.graphics_api.current(0)
            self.refresh_mode()
            for box in (self.quality,self.lighting,self.shadows,self.hud_scale,self.ui_quality):
                box.current(0)
            for flag,var in self.visual.items():
                var.set(flag==16)
            apply()
        row=self.row(p)
        self.button(row,"Apply visual",apply,True)
        self.button(row,"Reset defaults",reset)
        row=self.row(p)
        asset=ttk.Combobox(row,width=44,values=("world/hub","world/blood1","world/airarena",
            "barrel.lmp/barrel","ant.lmp/ant@ant.lmp/attack1","wcache/bow/1",
            "eqcache/bm_lethbody/11@ragnar2.lmp/b_idlea"))
        asset.current(0)
        asset.pack(side="left",padx=(0,10))
        def preview():
            if Path(self.path.get()).expanduser().is_file() or self.choose():
                self.start(["--asset-preview",str(Path(self.path.get()).expanduser().resolve()),asset.get()])
        self.button(row,"Preview asset",preview)

    def online_page(self):
        p=self.page("Online","Online settings")
        path=self.data/"keys.ini"
        self.profile=tk.StringVar(value=self.app.profile_name(self.data))
        self.chat_key=tk.StringVar(value=key_map(path)["chat"])
        for label,var in (("Profile name",self.profile),("Chat key",self.chat_key)):
            row=self.row(p)
            ttk.Label(row,text=label,width=20).pack(side="left")
            ttk.Entry(row,textvariable=var,width=28).pack(side="left")
        row=self.row(p)
        ttk.Label(row,text="Controller chat",width=20).pack(side="left")
        self.chat=ttk.Combobox(row,values=("Off",)+tuple("Select + "+k for k in ("A","B","X","Y","LB","RB","LS","RS")),
                               state="readonly",width=25)
        self.chat.current(self.app.chat_pad(self.data))
        self.chat.pack(side="left")
        self.confirm_campaign=tk.BooleanVar(value=self.app.confirm_campaign(self.data))
        ttk.Checkbutton(p,text="Confirm campaign downloads",variable=self.confirm_campaign).pack(anchor="w",pady=5)
        ttk.Label(p,text="Lobby names are unverified. Use 1-10 letters, digits, spaces, underscores or hyphens.").pack(anchor="w",pady=10)
        def apply():
            name=self.profile.get().strip()
            if not re.fullmatch(r"[a-zA-Z0-9 _-]{1,10}",name):
                raise ValueError("Enter 1-10 letters (A-Z), digits, spaces, underscores or hyphens.")
            write_keys(path,{"chat":self.chat_key.get()})
            (self.data/"profile-name.txt").write_text(name)
            (self.data/"chat-pad.txt").write_text(str(self.chat.current()))
            (self.data/"confirm-campaign.txt").write_text("1" if self.confirm_campaign.get() else "0")
            self.status.set("Online settings saved")
        def reset():
            self.profile.set("Player")
            self.chat_key.set(KEYS["chat"])
            self.chat.current(4)
            self.confirm_campaign.set(False)
        row=self.row(p)
        self.button(row,"Apply online",apply,True)
        self.button(row,"Reset defaults",reset)

    def controls_page(self):
        p=self.page("Controls","Keyboard and controller")
        path=self.data/"keys.ini"
        fields={k:tk.StringVar(value=v) for k,v in key_map(path).items() if k!="chat"}
        self.fields=fields
        grid=self.row(p)
        for i,(k,v) in enumerate(fields.items()):
            col=2*(i//9)
            ttk.Label(grid,text=k.replace("_"," ").title()).grid(row=i%9,column=col,sticky="w",padx=(0,6))
            ttk.Entry(grid,width=17,textvariable=v).grid(row=i%9,column=col+1,padx=(0,14),pady=1)
        buttons=[]
        for i,(label,index) in enumerate(zip(("A","B","X","Y","LB","RB","LS","RS"),self.app.pad_settings(self.data))):
            ttk.Label(grid,text=label).grid(row=i,column=4,padx=6)
            b=ttk.Combobox(grid,values=ACTIONS,state="readonly",width=10)
            b.current(int(index))
            b.grid(row=i,column=5)
            buttons.append(b)
        ttk.Label(p,text="Separate key names with commas. Use each controller action once.").pack(anchor="w",pady=5)
        options=self.row(p)
        mixed=tk.BooleanVar(value=(self.data/"mixed-input").is_file())
        trace=tk.BooleanVar(value=(self.data/"trace-controller").is_file())
        ttk.Checkbutton(options,text="Mix keyboard and mouse with gamepad",variable=mixed).pack(side="left")
        ttk.Checkbutton(options,text="Log controller input",variable=trace).pack(side="left",padx=12)
        def apply():
            pad="".join(str(b.current()) for b in buttons)
            if len(set(pad))!=8:
                raise ValueError("Assign each controller action once.")
            write_keys(path,{k:v.get() for k,v in fields.items()})
            (self.data/"buttons.txt").write_text(pad)
            (self.data/"glyphs.txt").write_text(("playstation","xbox")[self.glyphs.current()])
            for name,option in (("mixed-input",mixed),("trace-controller",trace)):
                flag=self.data/name
                if option.get():
                    flag.touch()
                else:
                    flag.unlink(missing_ok=True)
            self.status.set("Controls saved")
        def reset():
            for k,v in fields.items():
                v.set(KEYS[k])
            self.glyphs.current(0)
            mixed.set(False)
            trace.set(False)
            for i,b in enumerate(buttons):
                b.current(i)
            apply()
        row=self.row(p)
        self.button(row,"Apply controls",apply,True)
        self.button(row,"Reset defaults",reset)
        ttk.Label(row,text="Button icons").pack(side="left",padx=10)
        self.glyphs=ttk.Combobox(row,values=("PlayStation","Xbox"),state="readonly",width=14)
        self.glyphs.current(int(self.app.glyph_settings(self.data)=="xbox"))
        self.glyphs.pack(side="left")

    def saves_page(self):
        p=self.page("Saves","Quick saves")
        self.list=tk.Listbox(p,bg=PANEL,fg=INK,selectbackground=GOLD,selectforeground=BG,
            height=7,relief="flat",font=("DejaVu Sans",11),exportselection=False)
        self.list.pack(fill="both",expand=True)
        ttk.Label(p,text="In-game progress is stored separately for each disc edition.").pack(anchor="w",pady=10)
        row=self.row(p)
        def load():
            selected=self.list.curselection()
            if selected:
                self.launch("--snapshot",str(self.states[selected[0]]))
        self.load=self.button(row,"Load selected",load,True)
        self.button(row,"Open save folder",lambda:subprocess.Popen(["xdg-open",str(self.folder if self.folder.exists() else self.data)]))

    def refresh(self):
        path=Path(self.path.get()).expanduser()
        profile=None
        if path.is_file():
            matches=[p for p in self.app.rta_profile.catalog() if p["size"]==path.stat().st_size]
            if len(matches)==1:
                profile=matches[0]
        self.profile.set("ISO: "+profile["label"]+"   ·   Verification runs when you press Play" if profile else "Choose a supported USA v2.00 or Europe v1.01 ISO.")
        suffix=Path("Profiles")/profile["id"] if profile and profile["game"]!="rta" else Path()
        self.folder=self.app.SAVES/suffix
        self.states=sorted((self.data/"Saves"/suffix/"states").glob("quick_*.state"),
                           key=lambda f:f.stat().st_mtime_ns,reverse=True) if profile else []
        self.list.delete(0,"end")
        for state in self.states:
            self.list.insert("end",state.name)
        if self.states:
            self.list.selection_set(0)
        else:
            self.list.insert("end","No quick saves found")
        for b in (self.load,self.resume):
            b.configure(state="normal" if self.states and not self.busy else "disabled")

    def launch(self,*args):
        if self.busy:
            return
        if not Path(self.path.get()).expanduser().is_file() and not self.choose():
            return
        self.start([str(Path(self.path.get()).expanduser().resolve()),*args])

    def start(self,args):
        if self.busy:
            return
        self.busy=True
        self.status.set("Checking for updates…" if "--update" in args else "Preparing Champions…")
        for b in self.actions:
            b.configure(state="disabled")
        self.disc.configure(state="disabled")
        self.bar.start(16)
        threading.Thread(target=self.worker,args=(args,),daemon=True).start()
        self.root.after(70,self.poll)

    def worker(self,args):
        env=dict(os.environ,RTA_LAUNCH_SLOT=str(self.number),PYTHONUNBUFFERED="1")
        if args[:1]==["--asset-preview"]:
            command=[sys.executable,"-B","-u",str(self.app.ROOT/"engine/scripts/rta_assets.py"),"--",*args[1:]]
        else:
            command=[sys.executable,"-u",str(self.app.ROOT/"Linux/launcher.py"),*args]
        try:
            with self.log.open("w",encoding="utf-8") as log, subprocess.Popen(
                    command,stdin=self.lock,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                    text=True,errors="replace",env=env,cwd=self.app.ROOT) as job:
                playing=False
                tail=deque(maxlen=20)
                for line in job.stdout:
                    line=line.strip()
                    if playing:
                        if line:
                            tail.append(line)
                        continue
                    if not line:
                        continue
                    log.write(line+"\n")
                    log.flush()
                    playing=line=="Starting game..."
                    self.messages.put(line)
                code=job.wait()
                if code and playing:
                    log.writelines(s+"\n" for s in tail)
                    self.messages.put(f"Game exited with code {code}. "+(tail[-1] if tail else ""))
                self.messages.put(code)
        except OSError as exc:
            self.messages.put(str(exc))
            self.messages.put(1)

    def poll(self):
        for _ in range(500):
            try:
                line=self.messages.get_nowait()
            except queue.Empty:
                break
            if isinstance(line,int):
                self.busy=False
                self.bar.stop()
                self.root.deiconify()
                for b in self.actions:
                    b.configure(state="normal")
                self.disc.configure(state="normal")
                self.refresh()
                self.load_visual()
                self.glyphs.current(int(self.app.glyph_settings(self.data)=="xbox"))
                if line:
                    messagebox.showerror("Champions Reborn",f"{self.status.get()}\n\nSetup log: {self.log}",parent=self.root)
                    self.status.set("Could not complete the operation")
                elif self.status.get()=="Starting game...":
                    self.status.set("Ready")
                    self.confirm_campaign.set(self.app.confirm_campaign(self.data))
                    self.profile.set(self.app.profile_name(self.data))
                    self.chat.current(self.app.chat_pad(self.data))
                    for k,v in key_map(self.data/"keys.ini").items():
                        (self.chat_key if k=="chat" else self.fields[k]).set(v)
                    mode,aspect,scale,full=self.app.display_settings(self.data)
                    for box,index in zip(self.choices,(mode,aspect,scale-1)):
                        box.current(index)
                    self.full.set(bool(full))
                elif self.status.get().startswith("Installed "):
                    messagebox.showinfo("Champions Reborn","Update installed. Reopen Champions.sh to use it.",parent=self.root)
                    self.root.destroy()
                return
            self.status.set(line[:150])
            if line=="Starting game...":
                self.root.withdraw()
        self.root.after(70,self.poll)

    def close(self):
        if self.busy:
            messagebox.showinfo("Champions Reborn","Please wait for setup to finish before closing.",parent=self.root)
        else:
            self.root.destroy()


def show(app,number,lock):
    root=tk.Tk()
    Desktop(root,app,number,lock)
    root.mainloop()
    return 0
