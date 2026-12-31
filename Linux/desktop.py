"""Desktop front end for the same Linux build and play commands as the CLI."""
import os
import re
from collections import deque
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

from scenery import BG, PANEL, INK, GOLD, SERIF, THEMES, Scenery, styles


def attach_tooltip(widget, text):
    pending = popup = None

    def hide(event):
        nonlocal pending, popup
        if pending is not None:
            widget.after_cancel(pending)
            pending = None
        if popup is not None:
            popup.destroy()
            popup = None

    def show():
        nonlocal pending, popup
        pending = None
        if not widget.winfo_viewable():
            return
        popup = tk.Toplevel(widget)
        popup.withdraw()
        popup.overrideredirect(True)
        tk.Label(popup, text=text, background=PANEL, foreground=INK, justify="left",
                 wraplength=340, padx=10, pady=6, highlightthickness=1,
                 highlightbackground=GOLD).pack()
        popup.update_idletasks()
        x = min(widget.winfo_rootx(), widget.winfo_screenwidth()-popup.winfo_reqwidth())
        y = widget.winfo_rooty()+widget.winfo_height()+3
        if y+popup.winfo_reqheight()>widget.winfo_screenheight():
            y = widget.winfo_rooty()-popup.winfo_reqheight()-3
        popup.geometry(f"+{max(0,x)}+{max(0,y)}")
        popup.deiconify()

    def schedule(event):
        nonlocal pending
        hide(event)
        pending = widget.after(500, show)

    for event in ("<Enter>", "<FocusIn>"):
        widget.bind(event, schedule, add=True)
    for event in ("<Leave>", "<FocusOut>", "<Unmap>", "<Escape>", "<ButtonPress>"):
        widget.bind(event, hide, add=True)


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
        styles(root)
        self.header = h = max(62,min(162,root.winfo_screenheight()-610))
        height = h+548
        root.geometry(f"810x{height}+{max(0,(root.winfo_screenwidth()-810)//2)}+{max(0,(root.winfo_screenheight()-height)//2)}")
        root.resizable(False,False)
        c = self.canvas = tk.Canvas(root,bg=BG,highlightthickness=0)
        c.pack(fill="both",expand=True)
        self.art = Scenery(c,app.ROOT/"Launcher"/"Art",self.data/"theme.json",h)
        self.nav = {}
        self.pages = {}
        self.action_rows = {}
        self.last_option = "Display"
        self.current = None
        self.status = tk.StringVar(value="Ready" if number==1 else "Temporary saves in this instance")
        self.bar = ttk.Progressbar(c,mode="indeterminate")
        self.bar.place(x=32,y=h+531,width=746,height=4)
        self.caption(32,520,self.status,13,GOLD)
        c.create_text(448,h+25,text="RecompEngine\nv"+(app.ROOT/"VERSION").read_text().strip(),
                      justify="center",fill=GOLD,font=("DejaVu Sans",-13,"bold"))
        for i,name in enumerate(("Play","Options","Themes")):
            b = ttk.Button(c,text=name,command=lambda page=name:self.show(page))
            b.place(x=30+i*120,y=h+6,width=112,height=38)
            self.nav[name] = b
        self.categories = ("Display","Controls","Online","Gameplay","Visuals","Import")
        for name in self.categories:
            self.nav[name] = ttk.Button(c,text=name,command=lambda page=name:self.show(page))
        self.path = tk.StringVar(value=app.DISC.read_text().strip() if app.DISC.exists() else "")
        self.disc_label = tk.StringVar()
        self.heading = tk.StringVar()
        self.play_page()
        self.display_page()
        self.visual_page()
        self.controls_page()
        self.online_page()
        self.gameplay_page()
        self.import_page()
        self.theme_page()
        self.refresh()
        self.show("Play")
        root.bind("<Return>",lambda e:self.launch() if self.current=="Play" and
                  isinstance(e.widget,(tk.Tk,ttk.Entry)) else None)
        for event in ("<Button-4>","<Button-5>","<MouseWheel>"):
            root.bind(event,self.scroll)
        root.bind("<FocusIn>",self.reveal,add=True)
        self.startup_update = False
        self.update_checked = bool(os.environ.get("RTA_UPDATED"))
        self.check_on_startup()

    def check_on_startup(self):
        if self.number != 1 or self.update_checked or not self.auto.get():
            return
        iso = Path(self.path.get()).expanduser()
        if not iso.is_file():
            self.status.set("Choose a Return to Arms ISO to enable automatic updates.")
            return
        # Use the normal worker and inherited instance lock. An explicit update
        # exits after checking or building, without starting the game.
        self.startup_update = self.update_checked = True
        self.start([str(iso.resolve()), "--update"])

    def caption(self,x,y,var,size=14,color=INK,tag="footer"):
        item=self.canvas.create_text(x,self.header+y,anchor="w",fill=color,tags=tag,
            text=var.get(),width=748,font=(SERIF if size>14 else "DejaVu Sans",-size,"bold" if size>14 else "normal"))
        var.trace_add("write",lambda *_:self.canvas.itemconfigure(item,text=var.get()))

    def show(self,name):
        if name=="Options":
            name=self.last_option
        options=name in self.categories
        if options:
            self.last_option=name
        if not self.current or (self.current=="Themes")!=(name=="Themes"):
            self.art.draw(name=="Themes")
        if self.current!=name:
            self.root.focus_set()
        self.current=name
        for key,b in self.nav.items():
            active=key==name or (key=="Options" and options)
            b.configure(style="Selected.TButton" if active else "TButton")
            if key in self.categories:
                if options:
                    b.place(x=30+125*self.categories.index(key),y=self.header+64,width=120,height=38)
                else:
                    b.place_forget()
        for key in self.pages:
            self.canvas.itemconfigure(key,state="normal" if name==key else "hidden")

    def scroll(self,event):
        if self.current not in self.categories or isinstance(event.widget,ttk.Combobox):
            return
        view=self.pages[self.current]
        view.yview_scroll(-2 if event.num==4 or event.delta>0 else 2,"units")

    def reveal(self,event):
        view=self.pages.get(self.current)
        if not view or not str(event.widget).startswith(str(view)+"."):
            return
        top=event.widget.winfo_rooty()-view.winfo_rooty()
        bottom=top+event.widget.winfo_height()-view.winfo_height()
        if top<0 or bottom>0:
            height=view.bbox("all")[3]
            view.yview_moveto((view.canvasy(0)+(top if top<0 else bottom))/height)

    def page(self,name,title):
        view=tk.Canvas(self.canvas,bg=BG,highlightthickness=0,yscrollincrement=12)
        self.pages[name]=view
        scroll=ttk.Scrollbar(self.canvas,orient="vertical",command=view.yview)
        self.canvas.create_window(30,self.header+114,anchor="nw",window=view,width=740,height=308,tags=name)
        self.canvas.create_window(772,self.header+114,anchor="nw",window=scroll,width=14,height=308,tags=name)
        view.configure(yscrollcommand=scroll.set)
        page=ttk.Frame(view,padding=(8,4))
        self.action_rows[page]=name
        view.create_window(0,0,anchor="nw",window=page,width=740)
        page.bind("<Configure>",lambda e:view.configure(scrollregion=view.bbox("all")))
        ttk.Label(page,text=title,foreground=GOLD,font=(SERIF,-18,"bold")).pack(anchor="w",pady=(0,8))
        return page

    def actions_row(self,p):
        row=ttk.Frame(self.canvas)
        name=self.action_rows[p]
        self.canvas.create_window(30,self.header+438,anchor="nw",window=row,tags=name)
        return row

    def theme_page(self):
        self.pages["Themes"]=None
        c=self.canvas
        self.theme_buttons=[]
        def change(index=None):
            self.art.save(index)
            self.art.draw(True)
            for i,b in enumerate(self.theme_buttons):
                b.configure(style="Selected.TButton" if i==self.art.scene else "TButton")
            self.status.set("Random theme on startup" if self.art.shuffle.get() else THEMES[self.art.scene][2]+" selected")
        c.create_text(40,self.header+89,text="Launcher theme",font=(SERIF,-19,"bold"),fill=GOLD,anchor="w",tags="Themes")
        for i,theme in enumerate(THEMES):
            b=ttk.Button(c,text=theme[2],command=lambda j=i:change(j),
                         style="Selected.TButton" if i==self.art.scene else "TButton")
            self.theme_buttons.append(b)
            c.create_window(40,self.header+108+i*49,window=b,width=273,height=38,anchor="nw",tags="Themes")
        for i,(text,var) in enumerate((("Show characters",self.art.characters),("Randomise theme on startup",self.art.shuffle))):
            b=ttk.Checkbutton(c,text=text,variable=var,command=change)
            c.create_window(40,self.header+409+i*35,window=b,anchor="nw",height=30,tags="Themes")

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
        name=filedialog.askopenfilename(parent=self.root,title="Choose your game ISO",
            initialdir=str(self.app.INSTALL_ROOT),
            filetypes=[("Disc image","*.iso *.ISO"),("All files","*")])
        if name:
            self.path.set(name)
            self.refresh()
        return bool(name)

    def play_page(self):
        c=self.canvas
        self.pages["Play"]=None
        def place(widget,x,y,w,height=38):
            c.create_window(30+x,self.header+60+y,window=widget,width=w,height=height,anchor="nw",tags="Play")
            return widget
        def action(text,fn,x,y,w,primary=False):
            b=ttk.Button(c,text=text,command=fn,style="Gold.TButton" if primary else "TButton")
            self.actions.append(b)
            return place(b,x,y,w)
        self.caption(30,80,self.heading,18,GOLD,"Play")
        self.caption(30,107,self.disc_label,14,INK,"Play")
        self.disc=place(ttk.Entry(c,textvariable=self.path),0,68,744,32)
        self.disc.bind("<FocusOut>",lambda e:self.refresh())
        action("Choose ISO",self.choose,0,109,165)
        if self.number==1:
            self.build=action("Build game",lambda:self.launch("--build-only","--rebuild"),177,109,165)
            action("Check for updates",lambda:self.launch("--update"),394,354,185)
            base=self.app.INSTALL_ROOT
            self.auto=tk.BooleanVar(value=(base/".auto-update").exists())
            check=ttk.Checkbutton(c,text="Auto-update",variable=self.auto,
                command=lambda:self.start(["--auto-update","on" if self.auto.get() else "off"]))
            from updates import project
            if (project(base) or ("",""))[1] and not (base/".git").exists():
                self.actions.append(place(check,590,354,154))
            else:
                self.auto.set(False)
                place(check,590,354,154)
                check.configure(state="disabled")
            self.clean=action("Clean rebuild",lambda:self.launch("--build-only","--clean-rebuild"),354,109,170)
        action("Open save folder",lambda:subprocess.Popen(["xdg-open",str(self.folder if self.folder.exists() else self.data)]),536,109,208)
        self.con_title=tk.StringVar()
        self.caption(30,239,self.con_title,17,GOLD,"Play")
        self.con_path=tk.StringVar()
        place(ttk.Entry(c,textvariable=self.con_path,state="readonly"),0,199,744,32)
        if self.number==1:
            action("Choose ISO",self.choose_con,0,242,165)
            self.con_build=action("Build",lambda:self.launch("--build-con",self.con_path.get(),*(["--clean-rebuild"] if self.con_ready else [])),177,242,165)
            self.unlink=action("Unlink ISO",lambda:self.start(["--forget-con"]),354,242,170)
            self.language=place(ttk.Combobox(c,state="readonly",values=("English","Français","Deutsch","Español")),536,242,208)
            self.codes=("en","fr","de","es")
            path=self.app.CAMPAIGNS/"language.txt"
            try:
                self.language.current(self.codes.index(path.read_text().strip()))
            except (ValueError,OSError):
                self.language.current(0)
            def set_language(event):
                import rta_campaigns
                rta_campaigns.atomic(path,self.codes[self.language.current()].encode())
                self.refresh()
            self.language.bind("<<ComboboxSelected>>",set_language)
        self.con_hint=c.create_text(30,self.header+370,text="Keep both ISOs available."
                      if self.number==1 else "Temporary saves in this instance. Use the first window to save permanently.",
                      anchor="w",tags="Play",fill=INK,font=("DejaVu Sans",-14))
        action("Play",self.launch,0,354,174,True)
        def native_session():
            dialog=tk.Toplevel(self.root)
            dialog.title("Champions Reborn — Native Party")
            dialog.transient(self.root)
            dialog.configure(bg=BG)
            dialog.resizable(False,False)
            ttk.Label(dialog,text="Choose the same party size and room service as your group. "
                      "If a guest disconnects, you may continue without saving.",wraplength=390).pack(padx=18,pady=16)
            sizes=list(range(5,self.app.MAX_INSTANCES+1))
            labels=[f"{n} players" for n in sizes]
            if self.allow_legacy_five:
                labels.append("5 players (original native prototype)")
            choices=ttk.Combobox(dialog,state="readonly",values=labels)
            choices.pack(fill="x",padx=18)
            choices.current(0)
            save=tk.BooleanVar(dialog,value=False)
            checkbox=ttk.Checkbutton(dialog,text="Allow saving my hero this session (experimental)",variable=save)
            checkbox.pack(anchor="w",padx=18,pady=12)
            warning=tk.StringVar(dialog)
            ttk.Label(dialog,textvariable=warning,wraplength=390).pack(anchor="w",padx=18)
            def explain(*_):
                legacy=choices.current()==len(sizes)
                allowed=self.number==1 and not legacy
                checkbox.configure(state="normal" if allowed else "disabled")
                if not allowed:
                    save.set(False)
                warning.set("The original prototype is read-only." if legacy else
                            "Only the first launcher window on this PC can save." if self.number!=1 else
                            "Saving changes your Universal Saves. Back them up first. Leave unchecked to play without saving.")
            choices.bind("<<ComboboxSelected>>",explain)
            explain()
            def start():
                slot=choices.current()
                flags=["--native-party-saves"] if self.number==1 and save.get() else []
                dialog.destroy()
                if slot==len(sizes):
                    self.launch("--native-five")
                else:
                    self.launch("--native-party",str(sizes[slot]),*flags)
            ttk.Button(dialog,text="Play",command=start,style="Gold.TButton").pack(side="right",padx=16,pady=16)
            ttk.Button(dialog,text="Cancel",command=dialog.destroy).pack(side="right",pady=16)
            dialog.bind("<Escape>",lambda event:dialog.destroy())
            dialog.grab_set()
            choices.focus_set()
        self.native_five=action("Native Party",native_session,186,354,196)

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
        self.fps=tk.BooleanVar(value=self.app.show_fps(self.data))
        ttk.Checkbutton(p,text="FPS Counter",variable=self.fps).pack(anchor="w",pady=4)
        self.rate_row=ttk.Frame(p)
        ttk.Label(self.rate_row,text="Frame rate (next launch)").pack(side="left")
        self.rate=ttk.Combobox(self.rate_row,width=18,state="readonly",
            values=["Original timing" if not hz else f"{hz} FPS" for hz in self.app.RENDER_RATES])
        self.rate.current(self.app.RENDER_RATES.index(self.app.render_hz(self.data)))
        self.rate.pack(side="left",padx=8)
        def apply():
            (self.data/"fps.txt").write_text(str(int(self.fps.get())))
            (self.data/"render-hz.txt").write_text(str(self.app.RENDER_RATES[self.rate.current()]))
            m,a,s=[box.current() for box in self.choices]
            (self.data/"display.txt").write_text(f"{m} {a} {s+1} {int(self.full.get())}")
            self.status.set("Display settings saved")
        def reset():
            for box,index in zip(self.choices,(2,1,1)):
                box.current(index)
            self.full.set(False)
            self.fps.set(False)
            self.rate.current(0)
            apply()
        row=self.actions_row(p)
        self.button(row,"Apply display",apply,True)
        self.button(row,"Reset defaults",reset)

    def load_visual(self):
        flag=self.data/"full-content.txt"
        self.full_content.set(flag.is_file() and flag.read_text().strip()=="1")
        flags=self.app.visual_settings(self.data)
        self.render_mode.current(int(bool(flags&self.app.NATIVE_MODE)))
        self.graphics_api.current(self.app.graphics_api(self.data))
        self.visual_flags=flags
        self.geometry_quality.current(self.app.geometry_settings(self.data))
        tone=self.app.tone_settings(self.data,flags)
        tone=((tone&3)|((tone>>2)<<3)) if tone<16 else tone-64
        self.boost.current(tone&7)
        self.contrast.current(tone>>3)
        self.hud_scale.current(((flags>>23)&7)%6)
        self.ui_quality.current(2 if (flags>>21)&3==3 else (flags>>19)&1)
        self.quality.current(int(bool(flags&32768)))
        self.lighting.current(2 if flags&2048 else (flags>>1)&1)
        self.shadow_level=self.app.shadow_quality(self.data)
        self.shadows.configure(values=("Original","Enhanced"))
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
        if native != (len(self.shadows["values"])==4):
            enabled=self.shadows.current()>0
            if not native and enabled:
                self.shadow_level=self.shadows.current()
            self.shadows.configure(values=("Original","Low","Medium","High") if native else ("Original","Enhanced"))
            self.shadows.current((self.shadow_level if native else 1) if enabled else 0)
        self.visual_boxes[128].configure(text="Soft bloom" if native else "Bloom")
        for widget in self.hybrid_rows+self.native_rows:
            widget.pack_forget()
        for widget in (self.native_rows if native else self.hybrid_rows):
            widget.pack(fill="x")
        for flag in (1,512,4,131072):
            self.visual_boxes[flag].configure(state="normal" if native==(flag==131072) else "disabled")

    def visual_page(self):
        p=self.page("Visuals","Visual settings")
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
        row=self.row(p)
        levels=("Off","Level 1","Level 2","Level 3","Level 4","Level 5")
        self.boost=choice("Color Boost Level",levels)
        self.contrast=choice("Contrast Level",levels)
        options=[(16,"Anti-aliasing"),(131072,"Anisotropic filtering (Reborn Renderer)"),
                 (32,"HD texture packs (restart)"),
                 (64,"Ambient Occlusion"),(128,"Bloom"),(8192,"Reflections"),(256,"Distance haze"),
                 (1024,"Dynamic Animations")]
        hybrid_options=[(1,"Native character meshes (Original)"),(512,"Enhanced geometry"),(4,"Contact shadows (Original)")]
        self.visual={}
        self.visual_boxes={}
        variants=ttk.Frame(p)
        for parent,group in ((p,options),(variants,hybrid_options)):
            for i,(flag,label) in enumerate(group):
                if i%2==0:
                    row=self.row(parent)
                self.visual[flag]=tk.BooleanVar()
                box=ttk.Checkbutton(row,text=label,variable=self.visual[flag],width=34)
                box.pack(side="left")
                self.visual_boxes[flag]=box
                if flag==1024:
                    attach_tooltip(box, "Improves foot placement on uneven terrain and adds natural tail movement to supported characters.")
        variants.pack(fill="x")
        self.hybrid_rows=[self.visual_boxes[f].master for f in (1,4)]
        self.native_rows=[]
        for i,(flag,label) in enumerate([(1<<26,"Normal mapping"),(1<<27,"PBR materials"),
                                          (1<<29,"HD UI textures"),(1<<30,"Enhanced water")]):
            if i%2==0:
                row=ttk.Frame(variants)
                self.native_rows.append(row)
            self.visual[flag]=tk.BooleanVar()
            ttk.Checkbutton(row,text=label,variable=self.visual[flag],width=34).pack(side="left")
        row=ttk.Frame(variants)
        self.native_rows.append(row)
        self.hud_scale=choice("UI scale",("100%","110%","125%","150%","75%","90%"))
        self.ui_quality=choice("UI quality",("Original","Enhanced","HD"))
        row=ttk.Frame(variants)
        self.native_rows.append(row)
        self.geometry_quality=choice("Geometry smoothing",("Off","Low","Medium","High"))
        self.full_content=tk.BooleanVar()
        ttk.Checkbutton(p,text="Cache large textures on rebuild (requires 10 GiB free)",
                        variable=self.full_content).pack(anchor="w")
        self.load_visual()
        ttk.Label(p,text=str(self.data/"Textures"),wraplength=680).pack(anchor="w")
        def apply():
            bits=sum(flag for flag,v in self.visual.items() if v.get())
            (self.data/"geometry.txt").write_text(str(self.geometry_quality.current()))
            tone=64|self.boost.current()|(self.contrast.current()<<3)
            if self.boost.current():
                bits|=8
            (self.data/"tone.txt").write_text(str(tone))
            bits|=self.hud_scale.current()<<23
            bits|=(0,(1<<19)|(2<<21)|(1<<20),(1<<19)|(3<<21)|(1<<28))[self.ui_quality.current()]
            bits|=self.quality.current()*32768
            if self.shadows.current()>0:
                bits|=4096
                if self.render_mode.current()==1:
                    self.shadow_level=self.shadows.current()
            (self.data/"shadow-quality.txt").write_text(str(self.shadow_level))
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
            self.shadow_level=2
            for box in (self.geometry_quality,self.boost,self.contrast,self.quality,self.lighting,self.shadows,self.hud_scale,self.ui_quality):
                box.current(0)
            for flag,var in self.visual.items():
                var.set(flag==16)
            apply()
        row=self.actions_row(p)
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

    def import_page(self):
        p=self.page("Import","Import PCSX2 save")
        self.card_preview=None
        self.card_file=tk.StringVar(value="Choose a .ps2 memory card. The original card and occupied slots stay untouched."
            if self.number==1 else "Use the first launcher window to import progress.")
        self.card_details=tk.StringVar()
        self.card_target=tk.StringVar()
        ttk.Label(p,textvariable=self.card_file,wraplength=710).pack(anchor="w",pady=6)
        self.card_slots=ttk.Combobox(p,state="readonly")
        self.card_slots.pack(fill="x",pady=6)
        self.card_slots.bind("<<ComboboxSelected>>",self.card_selected)
        ttk.Label(p,textvariable=self.card_details,wraplength=710).pack(anchor="w",pady=6)
        ttk.Label(p,textvariable=self.card_target,foreground=GOLD).pack(anchor="w",pady=6)
        row=self.actions_row(p)
        self.card_open=self.button(row,"Choose card…",self.choose_card)
        self.card_import=self.button(row,"Import selected",self.confirm_card,True)
        self.card_selected()

    def card_selected(self,event=None):
        idx=self.card_slots.current()
        row=self.card_preview["slots"][idx] if self.card_preview and idx>=0 else None
        if row:
            self.card_details.set("\n".join(row["heroes"]+[row["error"]]).strip())
        self.card_open.configure(state="normal" if self.number==1 and not self.busy else "disabled")
        self.card_import.configure(state="normal" if row and not row["error"] and not self.busy else "disabled")
        return row

    def choose_card(self):
        if self.busy or self.number!=1:
            return
        path=filedialog.askopenfilename(parent=self.root,title="Choose PCSX2 card",
            filetypes=[("PS2 memory card","*.ps2 *.PS2")])
        if path:
            self.card_path=path
            self.card_file.set(Path(path).name)
            self.read_card()

    def confirm_card(self):
        row=self.card_selected()
        if self.busy or self.number!=1 or not row or row["error"]:
            return
        if messagebox.askyesno("Import PCSX2 save",
                f'Copy {row["title"]} to {self.card_target.get()}?\n\n{self.card_details.get()}',
                default="no",parent=self.root):
            self.read_card(row["key"],self.card_preview["token"])

    def read_card(self,source=None,token=None):
        iso=Path(self.path.get()).expanduser()
        card=self.card_path
        self.card_preview=None
        self.card_slots.set("")
        self.card_slots.configure(values=())
        self.card_details.set("")
        self.card_target.set("")
        self.busy=True
        self.status.set("Rechecking card and saving…" if source else "Checking memory card…")
        for b in self.actions:
            b.configure(state="disabled")
        self.disc.configure(state="disabled")
        if self.number==1:self.language.configure(state="disabled")
        result=queue.Queue()

        def worker():
            try:
                import json
                if not iso.is_file():
                    raise ValueError("Choose and build the matching disc on Play first.")
                profile=self.app.detect(iso,self.data/"disc.profile.json")
                game=profile["game"]
                binary=self.app.ENGINE/"build"/("native-"+game)/"ps2run"
                if not os.access(binary,os.X_OK):
                    raise ValueError("Build the matching disc on Play first.")
                folder=self.app.SAVES
                args=[sys.executable,"-I","-B",self.app.ENGINE/"scripts/rta_pcsx2.py",
                      card,game,folder/"Reborn/Universal",binary]
                if source:
                    args.extend(["--source",source,"--token",token])
                run=subprocess.run(args,capture_output=True,text=True,errors="replace")
                if run.returncode:
                    raise ValueError(run.stderr.strip().split("\n")[-1] or "Could not read card.")
                result.put(json.loads(run.stdout))
            except Exception as exc:
                result.put(exc)

        def finish():
            if result.empty():
                self.root.after(70,finish)
                return
            value=result.get()
            self.busy=False
            for b in self.actions:
                b.configure(state="normal")
            self.disc.configure(state="normal")
            self.refresh()
            if isinstance(value,Exception):
                self.status.set("Import unavailable.")
                messagebox.showerror("Import PCSX2 save",str(value),parent=self.root)
            elif source:
                self.card_details.set("Imported to "+value["destination"]+"\n"+value["nextStep"])
                self.status.set("Import complete. Choose a card to import another slot.")
            else:
                self.card_preview=value
                rows=value["slots"]
                self.card_slots.configure(values=[r["title"] for r in rows])
                self.card_slots.current(next((i for i,r in enumerate(rows) if not r["error"]),0))
                self.card_target.set(value["destination"])
                self.status.set("Select a campaign to import.")
            self.card_selected()
        threading.Thread(target=worker,daemon=True).start()
        self.root.after(70,finish)

    def gameplay_page(self):
        p=self.page("Gameplay","Gameplay settings")
        self.ground_details=tk.BooleanVar(value=self.app.ground_details(self.data))
        ttk.Checkbutton(p,text="Ground Item Tooltips",variable=self.ground_details,
            command=lambda: (self.data/"ground-details.txt").write_text(str(int(self.ground_details.get())))
            ).pack(anchor="w",pady=6)
        self.loot_beams=tk.BooleanVar(value=self.app.loot_beams(self.data))
        ttk.Checkbutton(p,text="Loot Beams",variable=self.loot_beams,
            command=lambda: (self.data/"loot-beams.txt").write_text(str(int(self.loot_beams.get())))
            ).pack(anchor="w",pady=6)
        for label in ("Reborn content packs",
                      "Online play requires matching official packs.",
                      "Modified packs run offline with separate saves.",
                      "Repair restores the bundled packs and backs up local changes."):
            ttk.Label(p,text=label,wraplength=680).pack(anchor="w",pady=8)
        actions=self.actions_row(p)
        self.button(actions,"Repair content packs",self.repair_content)

    def repair_content(self):
        import fcntl
        from contextlib import ExitStack
        import rta_content
        title="Repair content packs"
        if self.busy:
            return
        if self.number!=1:
            messagebox.showinfo(title,"Use the first launcher window to repair content.",parent=self.root)
            return
        if not messagebox.askyesno(title,"Restore the Reborn content for this version? Changed files and local test expansions will be backed up. Saves will stay untouched.",parent=self.root):
            return
        try:
            with ExitStack() as locks:
                for slot in range(2, self.app.MAX_INSTANCES + 1):
                    handle=locks.enter_context((self.app.DATA/f".instance-{slot}.lock").open("a+b"))
                    fcntl.flock(handle,fcntl.LOCK_EX | fcntl.LOCK_NB)
                message=rta_content.repair(self.app.ROOT/"Content")
        except BlockingIOError:
            messagebox.showerror(title,"Close other launcher and game windows first.",parent=self.root)
        except (OSError,ValueError) as exc:
            messagebox.showerror(title,str(exc),parent=self.root)
        else:
            self.status.set(message.splitlines()[0])
            messagebox.showinfo(title,message,parent=self.root)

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
        row=self.actions_row(p)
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
            ttk.Entry(grid,width=16,textvariable=v).grid(row=i%9,column=col+1,padx=(0,14),pady=1,sticky="ew")
        for column in (1,3):
            grid.columnconfigure(column,weight=1)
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
        row=self.actions_row(p)
        self.button(row,"Apply controls",apply,True)
        self.button(row,"Reset defaults",reset)
        ttk.Label(row,text="Button icons").pack(side="left",padx=10)
        self.glyphs=ttk.Combobox(row,values=("PlayStation","Xbox"),state="readonly",width=14)
        self.glyphs.current(int(self.app.glyph_settings(self.data)=="xbox"))
        self.glyphs.pack(side="left")

    def refresh(self):
        path=Path(self.path.get()).expanduser()
        profile=None
        if path.is_file():
            matches=[p for p in self.app.rta_profile.catalog() if p["size"]==path.stat().st_size]
            if len(matches)==1:
                profile=matches[0]
        built=profile and (self.app.ENGINE/"build"/("native-"+profile["game"])/"ps2run").is_file()
        self.allow_legacy_five=built and profile["game"]=="rta"
        self.native_five.configure(state="normal" if built and profile["game"] in ("rta","rta-eu-101") and not self.busy else "disabled")
        self.heading.set("Return To Arms (Required)")
        self.disc_label.set(profile["label"]+("   /   Ready" if built else "   /   Build required") if profile else "Choose a supported USA or Europe ISO.")
        import con_cache,rta_campaigns
        root=self.app.CAMPAIGNS
        selected=root/"selected.path"
        donor=rta_campaigns.registry(root,"rta")["con"]
        con=selected.read_text() if selected.exists() else donor.get("path","")
        self.con_path.set(con)
        ready=False
        reasons=[]
        compatible=False
        if built and con and con==donor.get("path"):
            try:
                ready=bool(con_cache.prepare(root,path,profile["game"],explain=reasons.append))
                compatible=not ready and con_cache.can_adapt(root,path,profile["game"])
            except (ValueError,OSError,KeyError,TypeError) as error:
                reasons.append(str(error))
        self.con_ready=ready
        if self.number==1:
            hint="Keep both ISOs available."
            if built and con and not ready:
                hint=reasons[0] if reasons else "Selected CON ISO has no verified registration."
            if compatible:
                hint="Play will reuse your CON build and prepare any updated files."
            self.canvas.itemconfigure(self.con_hint,text=hint)
        state="Ready" if ready else "Prepare on Play" if compatible else "Not selected" if not con else "Build required" if built else "Build RTA first"
        self.con_title.set("Champions of Norrath (Optional, Extra Content)   /   "+state)
        if self.number==1:
            self.build.configure(text="Rebuild" if built else "Build")
            self.clean.configure(state="normal" if built and not self.busy else "disabled")
            self.con_build.configure(text="Rebuild" if ready else "Build",
                state="normal" if built and Path(con).is_file() and not self.busy else "disabled")
            self.unlink.configure(state="normal" if con and not self.busy else "disabled")
            self.language.configure(state="readonly" if con and not self.busy else "disabled")
        self.folder=self.app.SAVES

    def choose_con(self):
        import fcntl, rta_con_select
        name=filedialog.askopenfilename(parent=self.root,title="Choose Champions of Norrath",
            initialdir=str(self.app.INSTALL_ROOT),filetypes=[("Disc image","*.iso *.ISO")])
        if name:
            root=self.app.CAMPAIGNS
            try:
                root.mkdir(parents=True,exist_ok=True)
                with (root/".assets.lock").open("a+b") as lock:
                    fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
                    rta_con_select.select(root,Path(name))
            except BlockingIOError:
                messagebox.showerror("Champions of Norrath","Close the running game or wait for the build to finish.",parent=self.root)
            except OSError as exc:
                messagebox.showerror("Champions of Norrath",str(exc),parent=self.root)
            self.refresh()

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
        self.build_panel=None
        self.build_started=time.monotonic()
        self.bar.configure(mode="indeterminate")
        self.bar.start(16)
        threading.Thread(target=self.worker,args=(args,),daemon=True).start()
        self.root.after(70,self.poll)

    def worker(self,args):
        env=dict(os.environ,RTA_LAUNCH_SLOT=str(self.number),PYTHONUNBUFFERED="1")
        if self.update_checked:
            # Explicit --update still works. Play should not check a second time.
            env["RTA_UPDATED"]="1"
        if args[:1]==["--asset-preview"]:
            command=[sys.executable,"-B","-u",str(self.app.ROOT/"engine/scripts/rta_assets.py"),"--",*args[1:]]
        else:
            command=[sys.executable,"-u",str(self.app.ROOT/"Linux/launcher.py"),*args]
        try:
            with self.log.open("w",encoding="utf-8") as log, subprocess.Popen(
                    command,stdin=self.lock,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                    text=True,errors="replace",env=env,cwd=self.app.ROOT) as job:
                playing=False
                warned=False
                tail=deque(maxlen=20)
                for line in job.stdout:
                    line=line.strip()
                    if playing:
                        if not warned and line.startswith(("[rta] Save folder", "[mc] cannot write",
                                                           "[mc] folder save failed", "[campaign] card switch failed")):
                            warned=True
                            log.write(line+"\n")
                            log.flush()
                            self.messages.put(("save-warning",line))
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

    def build_progress(self,percent,detail,con=False):
        if self.build_panel is None:
            self.bar.stop()
            self.bar.configure(mode="determinate")
            self.build_panel=tk.Canvas(self.canvas,bg=PANEL,highlightthickness=0)
            self.build_panel.place(x=30,y=self.header+60,width=752,height=425)
            tk.Misc.lift(self.build_panel)
            self.status.set(f"Build details in {self.log.name}")
        self.bar.configure(value=percent)
        c=self.build_panel
        c.delete("all")
        def label(x,y,text,color=GOLD,title=False):
            c.create_text(x,y,text=text,anchor="nw",fill=color,
                          font=(SERIF,-28,"bold") if title else ("sans",-19))
        label(34,26,"Building Champions of Norrath" if con else "Building Champions Reborn",title=True)
        label(622,26,f"{percent}%",title=True)
        stages=((1,"Verify disc and check build cache"),(10,"Prepare tools and asset index"),
                (15,"Translate game code"),(22,"Compile engine and game"),(80,"Install game and prepare assets"))
        if con:
            stages=((1,"Verify disc and check build cache"),(11,"Read world index"),(15,"Build starting areas"),
                    (25,"Build campaign areas"),(85,"Pack audio and verify files"))
        for i,(start,name) in enumerate(stages):
            done=percent>=(stages[i+1][0] if i+1<len(stages) else 100)
            active=not done and percent>=start
            color=GOLD if active else INK if done else "#969696"
            label(34,92+i*41,"Done" if done else "Now" if active else f"{i+1:02}",color)
            label(130,92+i*41,name,color)
        c.create_rectangle(36,316,716,324,fill="#324747",outline="")
        c.create_rectangle(36,316,36+6.8*percent,324,fill=GOLD,outline="")
        label(34,350,detail)
        c.create_text(570,350,anchor="nw",fill=INK,font=("sans",-19),tags="elapsed")

    def reload_game_settings(self):
        self.fps.set(self.app.show_fps(self.data))
        self.rate.current(self.app.RENDER_RATES.index(self.app.render_hz(self.data)))
        self.ground_details.set(self.app.ground_details(self.data))
        self.loot_beams.set(self.app.loot_beams(self.data))
        self.confirm_campaign.set(self.app.confirm_campaign(self.data))
        self.profile.set(self.app.profile_name(self.data))
        self.chat.current(self.app.chat_pad(self.data))
        for k,v in key_map(self.data/"keys.ini").items():
            (self.chat_key if k=="chat" else self.fields[k]).set(v)
        mode,aspect,scale,full=self.app.display_settings(self.data)
        for box,index in zip(self.choices,(mode,aspect,scale-1)):
            box.current(index)
        self.full.set(bool(full))

    def poll(self):
        for _ in range(500):
            try:
                line=self.messages.get_nowait()
            except queue.Empty:
                break
            if isinstance(line,tuple) and line[0]=="save-warning":
                messagebox.showwarning("Champions Reborn",
                    "Progress may not be saved. Check folder permissions and free space before quitting.\n\n"+line[1],
                    parent=self.root)
                continue
            if isinstance(line,str) and line.startswith("Modified Reborn content detected."):
                messagebox.showwarning("Champions Reborn",line,parent=self.root)
            if isinstance(line,int) or line=="Starting game...":
                if self.build_panel is not None:
                    self.build_panel.destroy()
                    self.build_panel=None
            if isinstance(line,int):
                automatic = self.startup_update
                self.startup_update = False
                self.busy=False
                self.bar.stop()
                self.root.deiconify()
                for b in self.actions:
                    b.configure(state="normal")
                self.disc.configure(state="normal")
                self.refresh()
                self.card_selected()
                self.load_visual()
                self.glyphs.current(int(self.app.glyph_settings(self.data)=="xbox"))
                if self.status.get()=="Starting game...":
                    self.reload_game_settings()
                if line and automatic:
                    self.status.set("Auto-update skipped. You can still play or retry with Check for updates.")
                elif line:
                    messagebox.showerror("Champions Reborn",f"{self.status.get()}\n\nSetup log: {self.log}",parent=self.root)
                    self.status.set("Could not complete the operation")
                elif self.status.get()=="Starting game...":
                    self.status.set("Ready")
                elif self.status.get().startswith("Installed "):
                    if automatic:
                        # Re-enter through the original script so its project and
                        # activation checks select the newly installed stage.
                        try:
                            os.execvpe("bash", ["bash", str(self.app.INSTALL_ROOT/"Champions.sh")],
                                       dict(os.environ, RTA_UPDATED="1"))
                        except OSError:
                            pass  # Manual reopen below if the shell is unavailable.
                    messagebox.showinfo("Champions Reborn","Update installed. Reopen Champions.sh to use it.",parent=self.root)
                    self.root.destroy()
                return
            campaign=re.fullmatch(r"(\d+)\|CON\|(.+)",line)
            if campaign:
                self.build_progress(int(campaign[1]),campaign[2],True)
                continue
            match=re.fullmatch(r"\[build-progress\] (\d+)\|\d+\|(.+)",line)
            if match and int(match[1])<=100:
                self.build_progress(int(match[1]),match[2])
                continue
            if self.build_panel is None or not line.startswith(("[build-time]", "==", "[")):
                self.status.set(line[:150])
            if line=="Starting game...":
                self.root.withdraw()
        if self.build_panel is not None:
            minutes,seconds=divmod(int(time.monotonic()-self.build_started),60)
            self.build_panel.itemconfigure("elapsed",text=f"Elapsed {minutes}:{seconds:02}")
        self.root.after(70,self.poll)

    def close(self):
        if self.busy:
            messagebox.showinfo("Champions Reborn","Please wait for setup to finish before closing.",parent=self.root)
        else:
            self.root.destroy()


def show(app,number,lock):
    root=app.window_root()
    Desktop(root,app,number,lock)
    root.mainloop()
    return 0
