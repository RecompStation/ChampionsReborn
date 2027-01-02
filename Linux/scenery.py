"""Tk presentation for the Champions launcher. Uses only the bundled Tk runtime."""
import json
import math
import random
import sys
import tkinter as tk
from tkinter import ttk

BG, PANEL, INK, GOLD = "#100f15", "#302927", "#f5ede2", "#f2cf93"
SERIF = "Georgia" if sys.platform=="win32" else "DejaVu Serif"
# Stable Windows IDs, asset stems, captions and portrait landmarks (centre, crown, chin, scale).
THEMES = (
    (0, "Faydwer", "Burning Forest of Faydwer", "Firiona Vie", .30, .042, .208, 1),
    (1, "Hall", "Hall of Champions", "Mithaniel Marr", .44, .150, .374, 1.10),
    (2, "War", "Plane of War", "Rallos Zek", .48, .023, .196, 1),
    (4, "Disease", "Plane of Disease", "Bertoxxulous", .42, .086, .224, 1.05),
    (5, "Fear", "Plane of Fear", "Cazic-Thule", .34, .009, .355, 1),
    (6, "Hate", "Plane of Hate", "Innoruuk", .40, 0, .161, 1),
)


def preferences(path):
    try:
        data = json.loads(path.read_text())
        if isinstance(data, dict):
            index = next((i for i,t in enumerate(THEMES) if t[0] == data.get("Theme")), 0)
            return index, data.get("ShuffleThemes") is True, data.get("ShowCharacters") is not False
    except (OSError, ValueError):
        pass
    return 0, False, True


def styles(root):
    style=ttk.Style(root)
    style.theme_use("clam")
    style.configure(".",background=BG,foreground=INK,font=("DejaVu Sans",-13),
                    bordercolor="#504942",lightcolor=PANEL,darkcolor=BG)
    for name,base,hot,ink in (("TButton","#1f1d20","#483d33",INK),
                              ("Cloud.TButton","#424bb4","#5865f2","white"),
                              ("Gold.TButton",GOLD,"#ffe4ae","#21170c"),
                              ("Selected.TButton","#3a2f25","#483d33",GOLD)):
        edge=base if name=="Cloud.TButton" else GOLD if name!="TButton" else "#534b45"
        style.configure(name,font=("DejaVu Sans",-13,"bold"),foreground=ink,background=base,
                        padding=(4,2),width=0,anchor="center",bordercolor=edge,borderwidth=1,
                        lightcolor=base,darkcolor=base,relief="flat")
        style.map(name,background=[("disabled",PANEL),("pressed","#725338"),("active",hot)],
                  bordercolor=[("active",GOLD)],foreground=[("disabled","#aaa399"),("pressed","white"),("active",ink)])
    # Clam adds bevels and asymmetric focus padding. Keep native activation
    # and the keyboard focus ring inside a flat, one-pixel frame.
    style.layout("TButton",[("Button.border",{"sticky":"nswe","children":[
        ("Button.focus",{"sticky":"nswe","children":[
            ("Button.padding",{"sticky":"nswe","children":[
                ("Button.label",{"sticky":"nswe"})]})]})]})])
    style.configure("TButton",padding=(4,2),focuscolor=GOLD,focusthickness=1)
    style.configure("TLabel",anchor="w",padding=0)
    style.configure("TCheckbutton",padding=(1,2))
    style.configure("Launch.Gold.TButton",font=("DejaVu Sans",-18,"bold"))
    root.option_add("*TCombobox*Font","{DejaVu Sans} -13")
    root.option_add("*TEntry*Font","{DejaVu Sans} -13")
    style.configure("TCheckbutton",indicatorbackground=PANEL,indicatorforeground=GOLD)
    style.map("TCheckbutton",background=[("active",PANEL)],foreground=[("disabled","#91877b"),("active",GOLD)],
              indicatorbackground=[("selected","#80562b")])
    for widget in ("TEntry","TCombobox"):
        style.configure(widget,fieldbackground=PANEL,padding=4,arrowcolor=GOLD,selectbackground="#58402d")
        style.map(widget,fieldbackground=[("readonly",PANEL)],foreground=[("readonly",INK)],
                  background=[("active","#56352b")])
    root.option_add("*TCombobox*Listbox.background",PANEL)
    root.option_add("*TCombobox*Listbox.foreground",INK)
    style.configure("TProgressbar",background=GOLD,troughcolor=PANEL)
    for direction in ("Horizontal","Vertical"):
        style.configure(direction+".TScrollbar",background="#a57e4c",troughcolor=PANEL,arrowcolor=BG)


def backdrop(canvas,src,width,height,portrait,focus,crown,panel=False):
    # Sample only the visible area. Tk 8.6 supports integer zoom factors only.
    if portrait:
        size=round(max(height*1.28,min(width*.88,height*2.05)))
        left=width-size-min(-8,round(width*.27-size*focus))
        top=-5-round(size*crown*.8)
    else:
        size=max(width,height)
        left=round((width-size)*.68)
        top=0
    pixels=src.tk.call(str(src),"data","-format","ppm").split(b"\n",3)[3]
    stride=src.width()*3
    start=max(0,left)
    cols=[(x-left)*src.width()//size for x in range(start,width)]
    if portrait:
        cols=[src.width()-1-x for x in cols]
    cols=[x*3 for x in cols]
    blank=bytes.fromhex("0c0c12")*start
    data=bytearray()
    previous=-1
    for y in range(height):
        row=(y-top)*src.height()//size
        if row!=previous:
            line=pixels[row*stride:(row+1)*stride]
            scaled=blank+b"".join(line[x:x+3] for x in cols)
            previous=row
        data.extend(scaled)
    # Feather the image edge and leave a quiet dark area behind the title.
    fades={}
    for x in range(start,width):
        alpha=(.11+.83*x/width)*min(1,(x-left)/min(.28*width,.35*size)) if portrait else .11+.83*x/width
        # The Windows workspace adds a translucent ink panel over the scene.
        key=round(alpha*(20 if panel else 128))
        if key not in fades:
            fades[key]=bytes((v*key+12*(128-key))//128 for v in range(256))
        for i in range(3*x,3*x+3):
            data[i::3*width]=data[i::3*width].translate(fades[key])
    return tk.PhotoImage(master=canvas,
                         data=f"P6\n{width} {height}\n255\n".encode()+data,format="ppm")


class Scenery:
    def __init__(self,canvas,art,settings):
        self.canvas,self.art,self.path=canvas,art,settings
        self.index,shuffle,characters=preferences(settings)
        self.shuffle=tk.BooleanVar(canvas,shuffle)
        self.characters=tk.BooleanVar(canvas,characters)
        self.scene=random.randrange(len(THEMES)) if shuffle else self.index
        self.source_key=self.render_key=None
        self.pending=None
        self.panel_key=self.panel_pending=None
        self.layers=[]
        self.logo=tk.PhotoImage(master=canvas,file=str(art.parents[1]/"engine/assets/champions-reborn.png"))
        rng=random.Random(19)
        self.sparks=[rng.randrange(810) for _ in range(21)]
        self.phase=0
        canvas.after(60,self.animate)

    def source(self):
        key=(self.scene,self.characters.get())
        if self.source_key!=key:
            stem=THEMES[self.scene][1]+("Hero" if key[1] else "")
            self.image=tk.PhotoImage(master=self.canvas,file=str(self.art/(stem+".png")))
            self.source_key=key
        return self.image

    def align_panel(self):
        # The nested option body moves with the view's scroll origin.
        dx=dy=0
        for c,x,y in self.layers:
            dx+=c.canvasx(0)
            dy+=c.canvasy(0)
            c.coords("scenery",dx-x,dy-y)

    def workspace(self,outer,width,height,layers,theme_page):
        # Use one image for the margins and the centred scrolling canvas.
        # Crop by shifting the canvas origin so the scene continues across it.
        portrait=self.characters.get() and not theme_page
        key=(width,height,self.scene,portrait)
        self.layers=layers
        def place():
            for c,x,y in layers:
                if c.find_withtag("scenery"):
                    c.itemconfigure("scenery",image=self.panel)
                    c.coords("scenery",-x,-y)
                else:
                    c.create_image(-x,-y,anchor="nw",image=self.panel,tags="scenery")
                    c.tag_lower("scenery")
            self.align_panel()
        if self.panel_pending is not None:
            outer.after_cancel(self.panel_pending)
            self.panel_pending=None
        if self.panel_key==key:
            place()
            return
        def paint():
            self.panel_pending=None
            theme=THEMES[self.scene]
            src=self.source() if portrait==self.characters.get() else tk.PhotoImage(
                master=outer,file=str(self.art/(theme[1]+".png")))
            self.panel=backdrop(outer,src,width,height,False,0,0,panel=True)
            place()
            self.panel_key=key
        self.panel_pending=outer.after(50,paint)

    def preview(self,canvas):
        canvas.delete("preview")
        src=self.source()
        self.thumbnail=src.subsample(3)
        theme=THEMES[self.scene]
        canvas.create_image(365,0,anchor="nw",image=self.thumbnail,tags="preview")
        canvas.create_rectangle(365,382,784,419,fill=BG,outline="",tags="preview")
        canvas.create_text(376,400,text=theme[3 if self.characters.get() else 2],
                           anchor="w",fill=GOLD,font=(SERIF,-15,"bold"),tags="preview")

    def request(self,w,h,inset):
        if self.pending is not None:
            self.canvas.after_cancel(self.pending)
        # Reposition the title immediately while a resize is in progress.
        self.canvas.coords("wordmark",inset,(h+62)//2-34)
        self.pending=self.canvas.after(60,self.draw,w,h,inset)

    def draw(self,w,h,inset):
        self.pending=None
        key=(w,h,self.scene,self.characters.get())
        if self.render_key==key:
            return
        c=self.canvas
        theme=THEMES[self.scene]
        self.background=backdrop(c,self.source(),w,h,self.characters.get(),theme[4],theme[5])
        c.delete("art")
        c.create_image(0,0,anchor="nw",image=self.background,tags="art")
        if self.scene!=3:
            for i in range(len(self.sparks)):
                c.create_oval(-2,-2,-1,-1,fill="#d5a564",outline="",tags=("art",f"spark{i}"))
        center=(h+62)//2
        width=min(w//2,565,(center-38)*3)
        self.wordmark=self.logo.subsample(max(1,math.ceil(self.logo.width()/width)))
        c.create_image(inset,center-34,anchor="sw",image=self.wordmark,tags=("art","wordmark"))
        c.tag_lower("art")
        self.render_key=key


    def animate(self):
        c = self.canvas
        moving = c.winfo_viewable() and self.scene != 3
        if moving:
            try:
                moving = c.focus_displayof() is not None
            except KeyError:
                # Tk owns modal dialogs such as .__tk__messagebox. They have
                # no Python widget for Tkinter to look up. Retry after dismissal.
                moving = False
        if moving:
            self.phase = (self.phase+.8)%180
            for i,x in enumerate(self.sparks):
                t = (self.phase+i*43)%180
                y = c.winfo_height()*(1-t/180)
                x = x*c.winfo_width()/810+9*math.sin(t*.06+i)
                size = .7+i%3*.53
                c.coords(f"spark{i}",x,y,x+size,y+size)
        c.after(60 if moving else 500,self.animate)

    def save(self, index=None):
        if index is not None:
            self.index = self.scene = index
            self.shuffle.set(False)
        elif not self.shuffle.get():
            self.scene = self.index
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps(dict(Theme=THEMES[self.index][0],ShuffleThemes=self.shuffle.get(),
                                       ShowCharacters=self.characters.get())))
        tmp.replace(self.path)
