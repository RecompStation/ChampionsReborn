"""Desktop front end for the same Linux build and play commands as the CLI."""
import json
import os
import re
from collections import deque, namedtuple
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time
import webbrowser
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

from scenery import BG, PANEL, INK, GOLD, SERIF, THEMES, Scenery, styles

OptionPage=namedtuple("OptionPage","view body body_id scroll view_id row_id")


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
        from patch_notes import PatchNotes
        sw,sh=root.winfo_screenwidth(),root.winfo_screenheight()
        width,height=min(1080,sw-48),min(720,sh-76)
        root.minsize(420,530)
        root.geometry(f"{width}x{height}+{max(0,(sw-width)//2)}+{max(0,(sh-height)//2)}")
        root.resizable(True,True)
        self.top=tk.Canvas(root,bg=BG,highlightthickness=0)
        self.shield=tk.PhotoImage(master=root,file=str(app.WINDOW_ICON)).subsample(3)
        self.top.create_image(37,35,image=self.shield)
        self.header_line=self.top.create_line(0,0,1,0,fill="#64533d")
        self.brand=self.top.create_text(68,35,text="CHAMPIONS REBORN",anchor="w",fill=GOLD)
        version="v"+(app.ROOT/"VERSION").read_text().strip()
        self.version=self.top.create_text(0,35,text=version,anchor="w",fill=INK,font=("DejaVu Sans",-12))
        self.notes=PatchNotes(root,app,self.top,version)
        self.backplate=tk.Canvas(root,bg=BG,highlightthickness=0)
        self.home=tk.Canvas(root,bg=BG,highlightthickness=0)
        self.art=Scenery(self.home,app.ROOT/"Launcher"/"Art",self.data/"theme.json")
        self.canvas=tk.Canvas(root,bg=BG,highlightthickness=0,xscrollincrement=1,yscrollincrement=1)
        self.xbar=ttk.Scrollbar(root,orient="horizontal",command=self.canvas.xview)
        self.ybar=ttk.Scrollbar(root,command=self.canvas.yview)
        self.canvas.configure(xscrollcommand=self.scrollbar_update(self.xbar),
                              yscrollcommand=self.scrollbar_update(self.ybar))
        self.nav={}
        self.pages={}
        self.action_rows={}
        self.last_option="Display"
        self.current=None
        self.status=tk.StringVar(value="" if number==1 else "Temporary saves in this instance")
        self.footer=ttk.Label(root,textvariable=self.status,foreground=GOLD,font=("DejaVu Sans",-12))
        self.bar=ttk.Progressbar(root,mode="indeterminate")
        self.build_panel=None
        self.main_tabs=("Home","Discs","Options","Themes")
        for name in self.main_tabs:
            self.nav[name]=ttk.Button(self.top,text=name,command=lambda page=name:self.show(page))
        self.categories=("Display","Controls","Online","Gameplay","Visuals","Import")
        self.category_items=[]
        for name in self.categories:
            b=self.nav[name]=ttk.Button(self.canvas,text=name,command=lambda page=name:self.show(page))
            self.category_items.append(self.canvas.create_window(0,0,anchor="nw",window=b,height=38,tags="categories"))

        self.path = tk.StringVar(value=app.DISC.read_text().strip() if app.DISC.exists() else "")
        self.disc_label = tk.StringVar()
        self.heading = tk.StringVar()
        self.discs_page()
        self.display_page()
        self.visual_page()
        self.controls_page()
        self.online_page()
        self.gameplay_page()
        self.import_page()
        self.theme_page()
        self.home_page()
        self.refresh()
        root.bind("<Configure>",self.resize,add=True)
        self.show("Home" if self.built else "Discs")
        root.bind("<Return>",self.enter)
        for event in ("<Button-4>","<Button-5>","<MouseWheel>"):
            root.bind(event,self.scroll)
        root.bind("<FocusIn>",self.reveal,add=True)
        self.startup_update = False
        self.update_checked = bool(os.environ.get("RTA_UPDATED"))
        self.check_on_startup()

    def check_on_startup(self):
        if self.update_checked:
            return
        iso = Path(self.path.get()).expanduser()
        if self.number!=1 or not self.auto.get() or not iso.is_file():
            from updates import project
            base=self.app.INSTALL_ROOT
            if (project(base) or ("",""))[1] and not (base/".git").exists():
                self.update_checked=True
                self.start(["--check-update"])
            return
        # Use the normal worker and inherited instance lock. An explicit update
        # exits after checking or building, without starting the game.
        self.startup_update = self.update_checked = True
        self.start([str(iso.resolve()), "--update"])

    def caption(self,y,var,size=14,color=INK):
        item=self.canvas.create_text(30,y,anchor="w",fill=color,tags="Discs",
            text=var.get(),width=748,font=(SERIF if size>14 else "DejaVu Sans",-size,"bold" if size>14 else "normal"))
        var.trace_add("write",lambda *_:self.canvas.itemconfigure(item,text=var.get()))

    def home_page(self):
        self.ready_text=self.home.create_text(0,0,anchor="w",font=("DejaVu Sans",-14))
        self.primary=ttk.Button(self.home,style="Launch.Gold.TButton",command=self.primary_action)
        self.shots=ttk.Button(self.home,text="Screenshots  (F12)",command=self.open_shots)
        attach_tooltip(self.shots,"Open screenshots folder. Press F12 in game to save a PNG.")
        self.cloud_home=ttk.Button(self.home,style="Cloud.TButton",command=self.cloud_panel)
        if self.number==1:self.actions.append(self.cloud_home)
        else:self.cloud_home.configure(state="disabled")
        attach_tooltip(self.cloud_home,"Discord account and cloud saves in the first launcher window.")
        self.discord=ttk.Button(self.home,text="Community",command=lambda:webbrowser.open("https://discord.gg/bpEzrgAEjr"))
        self.actions.extend((self.primary,self.shots,self.discord))
        from updates import project
        base=self.app.INSTALL_ROOT
        enabled=self.number==1 and (project(base) or ("",""))[1] and not (base/".git").exists()
        self.auto=tk.BooleanVar(value=bool(enabled and (base/".auto-update").exists()))
        self.auto_check=ttk.Checkbutton(self.home,text="Auto-update",variable=self.auto,
            command=lambda:self.start(["--auto-update","on" if self.auto.get() else "off"]))
        if enabled:
            self.actions.append(self.auto_check)
        else:
            self.auto_check.configure(state="disabled")
        self.quick=ttk.Frame(self.root)
        self.quick_line=tk.Frame(self.quick,bg="#64533d")
        self.quick_line.place(x=0,y=0,relwidth=1,height=1)
        self.quick_fields=[]
        # Share Tk variables with Display so resets and game-side changes propagate.
        for label,source in (("Display mode",self.window_mode),("Window resolution",self.choices[0]),("Frame rate",self.rate)):
            var=tk.StringVar(value=source.get())
            source.configure(textvariable=var)
            title=ttk.Label(self.quick,text=label,foreground=GOLD,font=("DejaVu Sans",-13,"bold"))
            box=ttk.Combobox(self.quick,state="readonly",textvariable=var,values=source["values"])
            box.bind("<<ComboboxSelected>>",lambda event:self.save_display())
            self.quick_fields.append((title,box,var))

    def enter(self,event):
        if not self.busy and isinstance(event.widget,(tk.Tk,ttk.Entry)):
            if self.current=="Home":
                self.primary_action()

    def primary_action(self):
        if not self.required_version and not self.built:
            self.show("Discs")
        else:
            self.launch()

    def refresh_home(self):
        if self.required_version:
            text=f"●   Update required  /  {self.required_version}" if self.number==1 else "Update required in the first window"
            button="Update"
        elif self.built:
            text="●   Ready to play    /    "+self.edition
            button="▶    Play"
        else:
            text="Disc setup required"
            button="Set up discs"
        self.home.itemconfigure(self.ready_text,text=text,fill="#b4efcf" if self.built and not self.required_version else GOLD)
        self.primary.configure(text=button)
        caption="Sign in with Discord\nCloud saves"
        folder=self.data/"Cloud"
        try:
            if self.number!=1:
                caption="Cloud saves"
            elif (folder/"link.json").is_file():
                info=json.loads((folder/"link.json").read_bytes())
                caption="Cloud saves  /  "+("On" if info.get("auto") else "Off")
                if (folder/"status.txt").is_file() and (folder/"status.txt").read_text().startswith("Conflict"):
                    caption="Cloud saves  /  Review"
        except (ValueError,OSError,AttributeError):
            caption="Cloud saves"
        self.cloud_home.configure(text=caption)

    def show(self,name):
        if name=="Options":
            name=self.last_option
        options=name in self.categories
        if options:
            self.last_option=name
        if self.current!=name:
            self.root.focus_set()
            if self.current in self.pages:
                self.pages[self.current].scroll.place_forget()
            self.canvas.xview_moveto(0)
            self.canvas.yview_moveto(0)
        self.current=name
        for key,b in self.nav.items():
            active=key==name or (key=="Options" and options)
            b.configure(style="Selected.TButton" if active else "TButton")
        for key in (*self.categories,"Discs","Themes","preview","categories"):
            visible=key==name or (key=="preview" and name=="Themes") or (key=="categories" and options)
            self.canvas.itemconfigure(key,state="normal" if visible else "hidden")
        if name=="Themes":
            self.art.preview(self.canvas)
        if name=="Home":
            self.refresh_home()
        self.layout()

    def resize(self,event):
        if event.widget==self.root:
            self.layout()

    def layout(self):
        w,h=self.root.winfo_width(),self.root.winfo_height()
        if w<420 or h<530:
            return
        split=w<800
        header=112 if split else 70
        inset=max(16,min(95,w//20))
        self.top.place(x=0,y=0,width=w,height=header)
        self.top.coords(self.header_line,0,header-1,w,header-1)
        self.top.itemconfigure(self.brand,font=("DejaVu Sans",-12 if w<480 else -14,"bold"))
        self.top.coords(self.version,self.top.bbox(self.brand)[2]+9,35)
        self.notes.button.place(x=w-142,y=16,width=128,height=38)
        step=(w-23)//4 if split else min(108,(w-462)//4)
        start=14 if split else w-142-step*4
        for i,key in enumerate(self.main_tabs):
            self.nav[key].place(x=start+i*step,y=64 if split else 16,width=step-5,height=38)
        footer=36 if self.current=="Home" else 47
        self.footer.configure(wraplength=w-inset*2)
        self.footer.place(x=inset,y=h-footer,width=w-2*inset,height=footer-3)
        if self.busy:
            self.bar.place(x=inset,y=h-4,width=w-2*inset,height=4)
        else:
            self.bar.place_forget()
        if self.current=="Home":
            for widget in (self.canvas,self.xbar,self.ybar,self.backplate):
                widget.place_forget()
            stacked=w<720
            top=h-(164 if stacked else 121)
            hero=top-header
            self.home.place(x=0,y=header,width=w,height=hero)
            self.art.request(w,hero,inset)
            y=(hero+62)//2
            self.home.coords(self.ready_text,inset,y-12)
            available=w-2*inset-(10 if stacked else 30)
            primary=min(206,available*(39 if stacked else 27)//100)
            cloud=min(225,available-primary if stacked else available*33//100)
            shots=min(181,available*22//100)
            self.primary.place(x=inset,y=y+12,width=primary,height=50)
            self.cloud_home.place(x=inset+primary+10,y=y+12,width=cloud,height=50)
            self.shots.configure(text="Screenshots" if stacked or shots<165 else "Screenshots  (F12)")
            below=min(y+70,hero-31)
            self.auto_check.place(x=inset,y=below,width=130 if stacked else 155,height=30)
            if stacked:
                half=(w-2*inset-142)//2
                self.shots.place(x=inset+136,y=below,width=half,height=30)
                self.discord.place(x=inset+142+half,y=below,width=half,height=30)
            else:
                left=inset+primary+cloud+20
                self.shots.place(x=left,y=y+12,width=shots,height=50)
                self.discord.place(x=left+shots+10,y=y+12,width=min(125,available-primary-cloud-shots),height=50)
            self.quick.place(x=0,y=top,width=w,height=h-footer-top)
            step=min(330,(w-inset*2+18)//3)
            for i,(title,box,_) in enumerate(self.quick_fields):
                if stacked:
                    title.place(x=inset,y=14+38*i,width=150,height=28)
                    box.place(x=inset+150,y=14+38*i,width=w-2*inset-150,height=28)
                else:
                    title.place(x=inset+i*step,y=14,width=step-18,height=24)
                    box.place(x=inset+i*step,y=39,width=step-18,height=30)
        else:
            self.home.place_forget()
            self.quick.place_forget()
            self.layout_workspace(w,h,header,footer)
        if self.build_panel is not None:
            self.build_panel.place(x=0,y=header,width=w,height=h-header-footer)
            tk.Misc.lift(self.build_panel)
            self.paint_progress()

    def layout_workspace(self,w,h,header,footer):
        options=self.current in self.categories
        cw,ch=w-24,h-header-footer-24
        if options:
            view,body,body_id,scroll,view_id,row_id=self.pages[self.current]
            needed=body.winfo_reqheight()
            width=max(740,body.winfo_reqwidth(),self.action_rows[body].winfo_reqwidth()+16)
            overflow=needed>ch-107-(16 if width>cw else 0)
            if overflow:
                cw-=18
        else:
            width=810
            cw=w
        height=0 if options else (330 if self.current=="Discs" else 425)
        # Reserve space only for bars that are actually needed.
        if height>ch:
            cw-=16
        if width>cw:
            ch-=16
            if ch<height<=ch+16:
                cw-=16
        left,top=12 if options else 0,header+12
        if cw<width:
            self.xbar.place(x=left,y=top+ch,width=cw,height=16)
        else:
            self.xbar.place_forget()
        if ch<height:
            self.ybar.place(x=left+cw,y=top,width=16,height=ch)
        else:
            self.ybar.place_forget()
        if not options:
            left+=max(0,(cw-width)//2)
            top+=max(0,(ch-height)//2)
            cw,ch=min(cw,width),min(ch,height)
        self.backplate.place(x=0,y=header,width=w,height=h-header-footer)
        layers=[(self.backplate,0,0),(self.canvas,left,top-header)]
        if options:
            layers.extend([(view,left,top-header+54),(body,left,top-header+54)])
        self.art.workspace(self.backplate,w,h-header-footer,layers,self.current=="Themes")
        self.canvas.place(x=left,y=top,width=cw,height=ch)
        width=max(cw,width)
        self.canvas.configure(scrollregion=(0,0,width,max(ch,height)))
        if not options:
            return
        for i,item in enumerate(self.category_items):
            self.canvas.coords(item,i*width//6,0)
            self.canvas.itemconfigure(item,width=width//6-5)
        available=ch-107
        self.canvas.itemconfigure(view_id,width=width,height=available)
        view.itemconfigure(body_id,width=width)
        view.configure(scrollregion=(0,0,width,max(available,needed)))
        if overflow:
            scroll.place(x=left+cw+3,y=top+54,width=15,height=available)
        else:
            scroll.place_forget()
            view.yview_moveto(0)
        self.canvas.coords(row_id,8,ch-43)
        self.canvas.itemconfigure(row_id,width=width-16,height=43)

    def scrollbar_update(self,bar):
        def update(first,last):
            bar.set(first,last)
            self.art.align_panel()
        return update

    def scroll(self,event):
        if self.current=="Home" or isinstance(event.widget,ttk.Combobox):
            return
        view=self.pages[self.current].view if self.current in self.categories else self.canvas
        if view.yview()!=(0.,1.):
            view.yview_scroll(-36 if event.num==4 or event.delta>0 else 36,"units")

    def reveal(self,event):
        if self.current=="Home" or not str(event.widget).startswith(str(self.canvas)+"."):
            return
        view=self.pages[self.current].view if self.current in self.categories else self.canvas
        x=event.widget.winfo_rootx()-self.canvas.winfo_rootx()
        dx=min(0,x) or max(0,x+event.widget.winfo_width()-self.canvas.winfo_width()+16)
        if dx:
            self.canvas.xview_scroll(dx,"units")
        if view==self.canvas or str(event.widget).startswith(str(view)+"."):
            y=event.widget.winfo_rooty()-view.winfo_rooty()
            dy=min(0,y) or max(0,y+event.widget.winfo_height()-view.winfo_height())
            if dy:
                view.yview_scroll(dy,"units")

    def page(self,name,title):
        view=tk.Canvas(self.canvas,bg=BG,highlightthickness=0,yscrollincrement=1)
        scroll=ttk.Scrollbar(self.root,orient="vertical",command=view.yview)
        view_id=self.canvas.create_window(0,54,anchor="nw",window=view,tags=name)
        view.configure(yscrollcommand=self.scrollbar_update(scroll))
        page=tk.Canvas(view,bg=BG,highlightthickness=0,width=1,height=1)
        body_id=view.create_window(0,0,anchor="nw",window=page)
        row=ttk.Frame(self.canvas)
        row_id=self.canvas.create_window(0,0,anchor="nw",window=row,tags=name)
        self.action_rows[page]=row
        self.pages[name]=OptionPage(view,page,body_id,scroll,view_id,row_id)
        page.bind("<Configure>",lambda e:self.layout() if self.current==name else None)
        ttk.Label(page,text=title,foreground=GOLD,font=(SERIF,-18,"bold")).pack(anchor="w",pady=(0,8))
        return page

    def actions_row(self,p):
        return self.action_rows[p]


    def theme_page(self):
        c=self.canvas
        self.theme_buttons=[]
        def change(index=None):
            self.art.save(index)
            self.art.preview(c)
            self.layout()
            for i,b in enumerate(self.theme_buttons):
                b.configure(style="Selected.TButton" if i==self.art.scene else "TButton")
            self.status.set("Random theme on startup" if self.art.shuffle.get() else THEMES[self.art.scene][2]+" selected")
        c.create_text(40,29,text="Launcher theme",font=(SERIF,-19,"bold"),fill=GOLD,anchor="w",tags="Themes")
        for i,theme in enumerate(THEMES):
            b=ttk.Button(c,text=theme[2],command=lambda j=i:change(j),
                         style="Selected.TButton" if i==self.art.scene else "TButton")
            self.theme_buttons.append(b)
            c.create_window(40,48+i*49,window=b,width=273,height=38,anchor="nw",tags="Themes")
        for i,(text,var) in enumerate((("Show characters",self.art.characters),("Randomise theme on startup",self.art.shuffle))):
            b=ttk.Checkbutton(c,text=text,variable=var,command=change)
            c.create_window(40,349+i*35,window=b,anchor="nw",height=30,tags="Themes")

    def row(self,parent):
        row = ttk.Frame(parent)
        row.pack(anchor="w",pady=3)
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

    def discs_page(self):
        c=self.canvas
        def place(widget,x,y,w,height=38):
            c.create_window(30+x,y,window=widget,width=w,height=height,anchor="nw",tags="Discs")
            return widget
        def action(text,fn,x,y,w):
            b=ttk.Button(c,text=text,command=fn)
            self.actions.append(b)
            return place(b,x,y,w)
        self.caption(20,self.heading,18,GOLD)
        self.caption(47,self.disc_label)
        self.disc=place(ttk.Entry(c,textvariable=self.path),0,68,744,32)
        self.disc.bind("<FocusOut>",lambda e:self.refresh())
        action("Choose ISO",self.choose,0,109,165)
        if self.number==1:
            self.build=action("Build game",lambda:self.launch("--build-only","--rebuild"),177,109,165)
            self.clean=action("Clean rebuild",lambda:self.launch("--build-only","--clean-rebuild"),354,109,170)
        action("Open save folder",lambda:subprocess.Popen(["xdg-open",str(self.folder if self.folder.exists() else self.data)]),536,109,208)
        self.con_title=tk.StringVar()
        self.caption(179,self.con_title,17,GOLD)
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
        self.con_hint=c.create_text(30,310,text="Keep both ISOs available."
                      if self.number==1 else "Temporary saves in this instance. Use the first window to save permanently.",
                      anchor="w",tags="Discs",fill=INK,font=("DejaVu Sans",-14))
        self.required_version=None

    def open_shots(self):
        try:
            folder=self.data/"Screenshots"
            folder.mkdir(parents=True,exist_ok=True)
            subprocess.Popen(["xdg-open",str(folder)])
        except OSError as exc:
            messagebox.showerror("Screenshots",str(exc),parent=self.root)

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
        row=self.row(p)
        ttk.Label(row,text="Display mode",width=23).pack(side="left")
        self.window_modes=list(self.app.WINDOW_MODES)
        self.window_mode=ttk.Combobox(row,state="readonly",width=24,values=list(self.app.WINDOW_MODES.values()))
        self.window_mode.current(self.window_modes.index(f))
        self.window_mode.pack(side="left")
        self.fps=tk.BooleanVar(value=self.app.show_fps(self.data))
        fps_box=ttk.Checkbutton(p,text="FPS Counter",variable=self.fps)
        fps_box.pack(anchor="w",pady=4)
        rate_row=self.row(p)
        ttk.Label(rate_row,text="Frame rate (restart required)",foreground=GOLD).pack(side="left")
        self.rate=ttk.Combobox(rate_row,width=18,state="readonly",
            values=["Original timing" if not hz else "Uncapped" if hz==-1 else f"{hz} FPS" for hz in self.app.RENDER_RATES])
        self.rate.current(self.app.RENDER_RATES.index(self.app.render_hz(self.data)))
        self.rate.pack(side="left",padx=8)
        def apply():
            (self.data/"fps.txt").write_text(str(int(self.fps.get())))
            (self.data/"render-hz.txt").write_text(str(self.app.RENDER_RATES[self.rate.current()]))
            m,a,s=[box.current() for box in self.choices]
            (self.data/"display.txt").write_text(f"{m} {a} {s+1} {self.window_modes[self.window_mode.current()]}")
            self.status.set("Display settings saved")
        def reset():
            for box,index in zip(self.choices,(2,1,1)):
                box.current(index)
            self.window_mode.current(self.window_modes.index(0))
            self.fps.set(False)
            self.rate.current(0)
            apply()
        row=self.actions_row(p)
        for box,tip in zip([*self.choices,self.window_mode,self.rate],(
                "Set the size of the game window in pixels.",
                "Choose the shape of the game picture inside the window.",
                "Higher resolutions sharpen the scene and use more GPU power.",
                "Choose a framed window, a borderless window or fullscreen.",
                "Higher targets smooth motion and require more GPU power. Restart to apply.")):
            attach_tooltip(box,tip)
            box.bind("<<ComboboxSelected>>",lambda event:apply())
        self.save_display=apply
        fps_box.configure(command=apply)
        attach_tooltip(fps_box,"Show frames per second in the corner of the game.")
        ttk.Label(row,text="Changes save automatically for the next launch.").pack(side="right",padx=10)
        self.button(row,"Reset defaults",reset)

    def load_visual(self):
        flag=self.data/"full-content.txt"
        self.full_content.set(flag.is_file() and flag.read_text().strip()=="1")
        flags=self.app.visual_settings(self.data)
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
        self.shadows.current(self.shadow_level if flags&(4096|262144) else 0)
        for flag,var in self.visual.items():
            var.set(bool(flags&flag))

    def visual_page(self):
        p=self.page("Visuals","Visual settings")
        row=self.row(p)
        ttk.Label(row,text="Graphics API").pack(side="left")
        self.graphics_api=ttk.Combobox(row,width=11,state="readonly",values=("Automatic","Vulkan"))
        self.graphics_api.pack(side="left",padx=8)
        ttk.Label(row,text="Restart required",foreground=GOLD).pack(side="left")
        row=self.row(p)
        def choice(label,values):
            ttk.Label(row,text=label).pack(side="left")
            box=ttk.Combobox(row,width=10,state="readonly",values=values)
            box.pack(side="left",padx=6)
            return box
        self.quality=choice("Effects quality",("High","Low"))
        self.lighting=choice("Lighting",("Original","Enhanced","Dynamic"))
        self.shadows=choice("Shadows",("Original","Low","Medium","High"))
        row=self.row(p)
        levels=("Off","Level 1","Level 2","Level 3","Level 4","Level 5")
        self.boost=choice("Color Boost Level",levels)
        self.contrast=choice("Contrast Level",levels)
        options=[(16,"Anti-aliasing"),(131072,"Anisotropic filtering"),
                 (32,"HD texture packs (restart)"),
                 (64,"Ambient Occlusion"),(128,"Soft bloom"),(8192,"Reflections"),(256,"Distance haze"),
                 (1024,"Dynamic Animations"),(1<<26,"Normal mapping"),(1<<27,"PBR materials"),
                 (1<<29,"HD UI textures"),(1<<30,"Enhanced water")]
        tips={
            16:"Smooth jagged edges on characters and scenery.",
            32:"Load installed HD texture packs next time the game starts.",
            64:"Add soft shadows in corners and where objects meet.",
            128:"Add a soft glow around bright lights.",
            256:"Soften distant scenery with mist.",
            1024:"Adjust feet to uneven ground and animate tails on supported characters.",
            8192:"Reflect visible scenery on glossy surfaces and supported water.",
            131072:"Keep ground textures sharp when viewed at an angle.",
            67108864:"Show small bumps as light moves across textured surfaces.",
            134217728:"Give rough and metallic surfaces different highlights.",
            536870912:"Use installed replacement artwork for menus and the HUD.",
            1073741824:"Add water refraction and shoreline effects where supported.",
        }
        boxes={}
        self.visual={}
        grid=self.row(p)
        for flag,label in options:
            self.visual[flag]=tk.BooleanVar()
            box=ttk.Checkbutton(grid,text=label,variable=self.visual[flag])
            boxes[flag]=box
            attach_tooltip(box,tips[flag])
        def arrange(event=None):
            columns=3 if grid.winfo_width()>=880 else 2
            for i,box in enumerate(boxes.values()):
                box.grid(row=i//columns,column=i%columns,sticky="w",pady=3)
            for i in range(3):
                grid.columnconfigure(i,weight=int(i<columns))
        arrange()
        grid.bind("<Configure>",arrange)
        row=self.row(p)
        self.hud_scale=choice("UI scale",("100%","110%","125%","150%","75%","90%"))
        self.ui_quality=choice("UI quality",("Original","Enhanced","HD"))
        row=self.row(p)
        self.geometry_quality=choice("Geometry smoothing",("Off","Low","Medium","High"))
        self.full_content=tk.BooleanVar()
        cache=ttk.Checkbutton(p,text="Cache large textures on rebuild (requires 10 GiB free)",
                              variable=self.full_content)
        cache.pack(anchor="w")
        attach_tooltip(cache,"Use extra disk space to reduce texture streaming. Rebuild to apply.")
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
                self.shadow_level=self.shadows.current()
            (self.data/"shadow-quality.txt").write_text(str(self.shadow_level))
            bits|=(0,2,2048|(self.visual_flags&2))[self.lighting.current()]
            bits|=self.app.NATIVE_MODE|(self.visual_flags&(1|4|512))
            self.visual_flags=bits
            (self.data/"visual.txt").write_text(str(bits))
            (self.data/"graphics-api.txt").write_text(str(self.graphics_api.current()))
            (self.data/"full-content.txt").write_text(str(int(self.full_content.get())))
            if bits&32:
                (self.data/"Textures").mkdir(exist_ok=True)
            self.status.set("Visual settings saved")
        def reset():
            self.full_content.set(False)
            self.visual_flags=0
            self.graphics_api.current(0)
            self.shadow_level=2
            for box in (self.geometry_quality,self.boost,self.contrast,self.quality,self.lighting,self.shadows,self.hud_scale,self.ui_quality):
                box.current(0)
            for flag,var in self.visual.items():
                var.set(flag==16)
            apply()
        row=self.actions_row(p)
        def changed(widget):
            apply()
            if widget in (self.graphics_api,boxes[32]):
                self.status.set("Saved. Restart the game to apply.")
            if widget==cache:
                self.status.set("Saved. Rebuild the game to change the texture cache.")
        for widget in [*boxes.values(),cache]:
            widget.configure(command=lambda w=widget:changed(w))
        for widget,tip in (
            (self.graphics_api,"Automatic chooses a graphics backend for your device. Restart to switch."),
            (self.quality,"Low reduces the cost of reflections, shadows and other effects."),
            (self.lighting,"Enhanced adjusts world lighting. Dynamic adds nearby lights."),
            (self.shadows,"Higher settings show detailed shadows farther from the camera."),
            (self.boost,"Each level increases color saturation by 10%."),
            (self.contrast,"Each level increases contrast by 10%."),
            (self.geometry_quality,"Round out character outlines in close-ups. Higher levels draw more triangles."),
            (self.hud_scale,"Resize supported menus and HUD elements."),
            (self.ui_quality,"Sharpen text, icons and panels at display resolution.")):
            attach_tooltip(widget,tip)
            widget.bind("<<ComboboxSelected>>",lambda event:changed(event.widget))
        preset=ttk.Combobox(row,state="readonly",width=18,values=("Choose preset","Performance","Balanced","Quality"))
        preset.current(0)
        preset.pack(side="left",padx=(0,10))
        attach_tooltip(preset,"Set effects, lighting, shadows and model detail together. Keeps texture packs, UI, colors and display settings.")
        def choose_preset(event):
            level=preset.current()
            if level<=0:
                return
            self.quality.current(int(level==1))
            self.lighting.current(level-1)
            self.shadows.current(0 if level==1 else level)
            self.geometry_quality.current(2 if level==3 else 0)
            for flag,var in self.visual.items():
                if flag not in (32,1<<29):
                    var.set(flag==16 or level==3 or (level==2 and flag in (131072,128,1024)))
            apply()
            self.status.set(f"{preset.get()} preset saved")
            preset.current(0)
        preset.bind("<<ComboboxSelected>>",choose_preset)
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
        for _,box,_ in self.quick_fields:
            box.configure(state="disabled")
        if self.number==1:self.language.configure(state="disabled")
        result=queue.Queue()

        def worker():
            try:
                import json
                if not iso.is_file():
                    raise ValueError("Choose and build the matching disc on Discs first.")
                profile=self.app.detect(iso,self.data/"disc.profile.json")
                game=profile["game"]
                binary=self.app.ENGINE/"build"/("native-"+game)/"ps2run"
                if not os.access(binary,os.X_OK):
                    raise ValueError("Build the matching disc on Discs first.")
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

    def cloud_panel(self):
        if self.busy or self.number!=1:return
        window=tk.Toplevel(self.root,bg=BG)
        window.title("Champions Reborn | Cloud saves")
        window.transient(self.root)
        window.grab_set()
        window.resizable(False,False)
        frame=tk.Frame(window,bg=BG,width=580,height=414)
        frame.pack()
        state,review={},{}
        pending=view=note=key=""
        field=versions=None

        def call(op,data):
            p=subprocess.run([sys.executable,"-I","-B",self.app.ENGINE/"scripts/rta_cloud.py",self.data,op],
                             input=json.dumps(data).encode(),capture_output=True)
            return json.loads(p.stdout)

        def close():
            if pending=="signin":
                threading.Thread(target=call,args=("cancel",{}),daemon=True).start()
            elif not pending:
                window.destroy()
                self.refresh_home()
        window.protocol("WM_DELETE_WINDOW",close)

        def render():
            nonlocal field,versions
            for child in frame.winfo_children():child.destroy()
            field=versions=None
            def label(text,y,size=14,color=INK,bold=False):
                tk.Label(frame,text=text,bg=BG,fg=color,wraplength=524,justify="left",anchor="nw",
                         font=("DejaVu Sans",-size,"bold" if bold else "normal")).place(x=26,y=y,width=528)
            def button(caption,action,column,primary=False,y=346):
                ttk.Button(frame,text=caption,style="Cloud.TButton" if primary else "TButton",
                           command=lambda:invoke(action)).place(x=26+column*179,y=y,width=170,height=40)
            linked=state.get("linked")
            auto=state.get("auto")
            conflict=state.get("conflict")
            label("CHAMPIONS REBORN",22,12,GOLD,True)
            label({"manage":"Manage account","compare":"Cloud backups","choose":"Choose your progress",
                   "manual":"Manual sign-in","recovery":"Account recovery"}.get(view,"Cloud saves"),44,24,INK,True)
            if linked:
                name=state.get("display_name")
                tk.Label(frame,text="Discord  "+name if name else "Discord connected",bg=BG,fg="#c2c3d1",
                         font=("DejaVu Sans",-14),anchor="w").place(x=26,y=88,width=424,height=24)
                tk.Label(frame,text="Sync on" if auto else "Sync off",bg=BG,fg="#c2c3d1",
                         font=("DejaVu Sans",-14),anchor="e").place(x=454,y=88,width=100,height=24)
            else:label("Local play    /    Discord disconnected",88,14,"#c2c3d1")
            if pending:
                label("Approve access in your browser. This window will update automatically."
                      if pending=="signin" else "Checking your account...",146,16)
                if pending=="signin":button("Cancel","cancel",0)
                return
            if view in ("compare","choose"):
                choose=view=="choose"
                label(f"This device has {review['heroes']} characters and {review['worlds']} campaigns. "+
                      ("Choose one complete profile for both devices." if choose else "Select a backup to restore, newest first."),124)
                versions=tk.Listbox(frame,bg=PANEL,fg=INK,exportselection=False,borderwidth=0)
                versions.place(x=26,y=178,width=528,height=86)
                for item in review["versions"]:
                    stamp=time.strftime("%Y-%m-%d %H:%M",time.localtime(item["created"]))
                    versions.insert("end",f"  {stamp}    /    {item['size']:,} bytes    /    #{item['id']}")
                    if choose:break
                button("Use this device" if choose else "Upload local","use-local" if choose else "upload",0,True)
                if versions.size():
                    versions.selection_set(0)
                    button("Use cloud" if choose else "Restore backup","use-cloud" if choose else "download",1)
                button("Back","main",2)
            elif view=="manage":
                button("Cloud backups","compare",0,y=136)
                button("Undo last restore","undo",1,y=136)
                button("Account recovery","recovery",2,y=136)
                button("Sign in again","signin",0,y=191)
                button("Manual sign-in","link",1,y=191)
                button("Sign out","unlink",0)
                button("Back","main",2)
            elif view in ("manual","recovery"):
                manual=view=="manual"
                label("Enter the one-time code from your browser." if manual else
                      "Save this key privately. It disappears when you leave this screen." if key else
                      "Create a key while signed in, or enter a previous key on a new Discord account to recover your saves.",132)
                field=ttk.Entry(frame,show="" if key else "*")
                field.place(x=26,y=202,width=528,height=34)
                if key:
                    field.insert(0,key)
                    field.configure(state="readonly")
                else:
                    button("Finish sign-in" if manual else "Recover account","exchange" if manual else "recover",0,True)
                    if not manual:button("Create key","recovery-key",1)
                button("Back","manage" if linked else "main",2)
            else:
                label("Play across devices" if not linked else "Your saves need review" if conflict else "Automatic sync is on" if auto else
                      "Turn on cloud saves?",131,18,INK,True)
                label("Discord confirms your identity. Sign in to continue on other devices. You can always play offline. Requires secret-tool and an unlocked keyring."
                      if not linked else "Sync characters, campaigns, stats, achievements, titles, online profile and gameplay preferences with our server. Changes upload during play. Newer saves download before play. You choose if copies differ.",170,14,"#c2c3d1")
                button("Discord sign-in" if not linked else "Review copies" if conflict else "Pause sync" if auto else "Turn on cloud saves",
                       "signin" if not linked else "disable" if auto and not conflict else "start",0,True)
                button("Manage" if linked else "Manual sign-in","manage" if linked else "link",1)
                button("Not now" if linked and not auto else "Done","close",2)
            label(note,275,13,GOLD)

        def invoke(action):
            nonlocal pending,view,note,key
            if action in ("close","cancel"):return close()
            if pending:return
            if action in ("main","manage","recovery"):
                view,note,key=action,"",""
                return render()
            args={}
            if action in ("upload","download","use-local","use-cloud"):
                selected=versions.curselection()
                if not selected and action!="upload":return
                args=dict(base=review["base"],local=review["local"])
                if selected:args["revision"]=review["versions"][selected[0]]["id"]
            question={"undo":"Replace local progress with the previous backup and pause sync?",
                      "use-local":"Replace cloud progress with this device's copy and turn on sync?",
                      "use-cloud":"Replace local progress with the latest cloud copy and turn on sync? A local backup will be kept.",
                      "upload":"Use this entire local profile as the latest cloud copy?",
                      "download":"Replace this device's profile with the selected backup?",
                      "unlink":"Disconnect this device and keep both copies?",
                      "recovery-key":"Replace any previous recovery key?",
                      "recover":"Move the saved account to this Discord login and revoke all earlier sessions?"}.get(action)
            if question and not messagebox.askyesno("Cloud saves",question,parent=window,default="no"):return
            if action in ("recover","exchange"):args["code"]=field.get()
            pending,key=action,""
            render()
            result=queue.Queue()
            def worker():
                try:
                    response=call(action,args)
                    result.put((response,response if action=="status" else call("status",{})))
                except Exception:
                    result.put(({"error":"Cloud unavailable. Please retry."},{}))
            def finish():
                nonlocal pending,view,note,key,state,review
                if result.empty():
                    window.after(80,finish)
                    return
                pending=""
                response,current=result.get()
                if "linked" in current:state=current
                note=response.get("error",response.get("message",""))
                if "error" not in response:
                    view="manual" if action=="link" else "main"
                    if "versions" in response:
                        review=response
                        view="choose" if response.get("choosing") else "compare"
                    if "recovery" in response:
                        key=response["recovery"]
                        view="recovery"
                    if action in ("download","undo","use-cloud","start"):
                        self.profile.set(self.app.profile_name(self.data))
                        self.chat.current(self.app.chat_pad(self.data))
                    if action=="status" and current.get("linked") is False:return invoke("signin")
                elif view in ("compare","choose"):view="main"
                render()
            threading.Thread(target=worker,daemon=True).start()
            finish()
        invoke("status")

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
            mixed.set(False)
            trace.set(False)
            for i,b in enumerate(buttons):
                b.current(i)
            apply()
        row=self.actions_row(p)
        self.button(row,"Apply controls",apply,True)
        self.button(row,"Reset defaults",reset)

    def refresh(self):
        for _,box,_ in self.quick_fields:
            box.configure(state="disabled" if self.busy else "readonly")
        path=Path(self.path.get()).expanduser()
        profile=None
        if path.is_file():
            matches=[p for p in self.app.rta_profile.catalog() if p["size"]==path.stat().st_size]
            if len(matches)==1:
                profile=matches[0]
        built=profile and (self.app.ENGINE/"build"/("native-"+profile["game"])/"ps2run").is_file()
        self.built=bool(built)
        self.edition=profile["label"] if profile else ""
        self.refresh_home()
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
        if not args and self.required_version:
            if self.number!=1:
                self.status.set("Update in the first launcher window, then reopen this one.")
                return
            args=("--update",)
        if not Path(self.path.get()).expanduser().is_file() and not self.choose():
            return
        self.start([str(Path(self.path.get()).expanduser().resolve()),*args])

    def start(self,args):
        if self.busy:
            return
        self.busy=True
        self.status.set("Checking for updates…" if "--update" in args or "--check-update" in args else "Preparing Champions…")
        for b in self.actions:
            b.configure(state="disabled")
        self.disc.configure(state="disabled")
        for _,box,_ in self.quick_fields:
            box.configure(state="disabled")
        self.build_panel=None
        self.build_started=time.monotonic()
        self.layout()
        self.bar.configure(mode="indeterminate")
        self.bar.start(16)
        threading.Thread(target=self.worker,args=(args,),daemon=True).start()
        self.root.after(70,self.poll)

    def worker(self,args):
        if args==["--check-update"]:
            from updates import available_release
            try:
                release=available_release(self.app.ROOT,self.app.INSTALL_ROOT)
                self.messages.put(f"Update required: {release[0]}" if release else "No newer stable version available.")
            except (OSError,ValueError,KeyError,TypeError):
                self.messages.put("Update service unavailable. You can still play.")
            finally:
                self.messages.put(0)
            return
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
        self.progress=(percent,detail,con)
        if self.build_panel is None:
            self.bar.stop()
            self.bar.configure(mode="determinate")
            self.build_panel=tk.Canvas(self.root,bg=PANEL,highlightthickness=0)
            self.status.set(f"Build details in {self.log.name}")
            self.layout()
        else:
            self.paint_progress()
        self.bar.configure(value=percent)

    def paint_progress(self):
        percent,detail,con=self.progress
        c=self.build_panel
        w=int(c.place_info()["width"])
        h=int(c.place_info()["height"])
        left=max(12,(w-740)//2)
        width=w-2*left
        y=max(0,(h-400)//2)
        small=w<680
        c.delete("all")
        def label(x,top,text,color=GOLD,title=False):
            size=(17 if small else 26) if title else (13 if small else 18)
            c.create_text(left+x,y+top,text=text,anchor="nw",fill=color,
                          font=(SERIF,-size,"bold") if title else ("sans",-size))
        label(0,18,"Building Champions of Norrath" if con else "Building Champions Reborn",title=True)
        label(width-(55 if small else 90),18,f"{percent}%",title=True)
        stages=((1,"Verify disc and check build cache"),(10,"Prepare tools and asset index"),
                (15,"Translate game code"),(22,"Compile engine and game"),(80,"Install game and prepare assets"))
        if con:
            stages=((1,"Verify disc and check build cache"),(11,"Read world index"),(15,"Build starting areas"),
                    (25,"Build campaign areas"),(85,"Pack audio and verify files"))
        for i,(start,name) in enumerate(stages):
            done=percent>=(stages[i+1][0] if i+1<len(stages) else 100)
            active=not done and percent>=start
            color=GOLD if active else INK if done else "#969696"
            label(0,74+i*37,"Done" if done else "Now" if active else f"{i+1:02}",color)
            label(60,74+i*37,name,color)
        c.create_rectangle(left,y+265,left+width,y+273,fill="#324747",outline="")
        c.create_rectangle(left,y+265,left+width*percent/100,y+273,fill=GOLD,outline="")
        c.create_text(left,y+285,anchor="nw",text=detail,width=width,fill=INK,font=("sans",-14))
        c.create_text(left,y+332,anchor="nw",fill=INK,font=("sans",-14),tags="elapsed")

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
        self.window_mode.current(self.window_modes.index(full))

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
                self.bar.place_forget()
                self.refresh()
                self.card_selected()
                self.load_visual()
                if self.status.get()=="Starting game...":
                    self.reload_game_settings()
                if line and automatic:
                    self.status.set("Installation failed. Select Update to retry." if self.required_version else
                                    "Update service unavailable. You can still play.")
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
            if line in ("No newer stable version available.","Update service unavailable. You can still play."):
                self.required_version=None
            release=re.fullmatch(r"Update required: (v[0-9.]+)",line)
            if release:
                self.required_version=release[1]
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
