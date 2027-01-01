"""Tk presentation for the Champions launcher. Uses only the bundled Tk runtime."""
import json
import math
import random
import sys
import tkinter as tk
from tkinter import ttk

BG, PANEL, INK, GOLD = "#181419", "#302827", "#f5e1bf", "#efc37b"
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


def button_image(root, top, bottom, edge):
    image = tk.PhotoImage(master=root, width=36, height=38)
    for y in range(38):
        cut = max(0, 6-min(y,37-y))
        shade = "#%02x%02x%02x" % tuple((a*(37-y)+b*y)//37 for a,b in zip(top,bottom))
        image.put(edge, to=(cut,y,36-cut,y+1))
        if 0 < y < 37:
            image.put(shade, to=(cut+1,y,35-cut,y+1))
        if 3 <= y <= 34:
            for x in (cut+3,32-cut):
                image.put("#866038", to=(x,y))
    return image


def styles(root):
    style = ttk.Style(root)
    style.theme_use("clam")
    style.configure(".", background=BG, foreground=INK, font=("DejaVu Sans",-13),
                    bordercolor="#88683e", lightcolor=PANEL, darkcolor=BG)
    normal = button_image(root,(64,50,43),(21,19,23),"#a57e4c")
    active = button_image(root,(153,49,36),(63,13,22),GOLD)
    hover = button_image(root,(109,66,39),(49,28,22),GOLD)
    gold = button_image(root,(255,225,155),(181,115,45),"#ffeaa9")
    bright = button_image(root,(255,250,205),(218,165,32),"#ffeaa9")
    dim = button_image(root,(51,48,48),(28,28,32),"#685f52")
    root.button_art = (normal,active,hover,gold,bright,dim)
    for name,base,hot,ink in (("TButton",normal,hover,INK),("Gold.TButton",gold,bright,"#2e1609"),
                              ("Selected.TButton",active,active,"#fffacd")):
        face = name+".face"
        style.element_create(face,"image",base,("disabled",dim),("pressed",active),("active",hot),
                             border=(8,6),sticky="nsew")
        style.layout(name,[(face,{"sticky":"nsew","children":[("Button.focus",{"sticky":"nsew",
                     "children":[("Button.padding",{"sticky":"nsew","children":[("Button.label",{})]})]})]})])
        style.configure(name,font=(SERIF,-13,"bold"),foreground=ink,padding=(5,0),anchor="center",width=0)
        style.map(name,background=[("disabled",BG),("active",BG)],foreground=[("disabled","#afa89b"),("pressed","#fffacd"),("active",ink)])
    style.configure("TCheckbutton",indicatorbackground=PANEL,indicatorforeground=GOLD)
    style.map("TCheckbutton",background=[("active",PANEL)],foreground=[("disabled","#91877b"),("active",GOLD)],
              indicatorbackground=[("selected","#802b21")])
    for widget in ("TEntry","TCombobox"):
        style.configure(widget,fieldbackground=PANEL,padding=4,arrowcolor=GOLD,selectbackground="#703129")
        style.map(widget,fieldbackground=[("readonly",PANEL)],foreground=[("readonly",INK)],
                  background=[("active","#56352b")])
    root.option_add("*TCombobox*Listbox.background",PANEL)
    root.option_add("*TCombobox*Listbox.foreground",INK)
    style.configure("TProgressbar",background=GOLD,troughcolor=PANEL)
    style.configure("Vertical.TScrollbar",background="#a57e4c",troughcolor=PANEL,arrowcolor=BG)


def painting(canvas, path, size, portrait, origin, header, preview):
    # Tk 8.6 only provides integer zoom. Sample the square artwork once at
    # the desired scale and feather the edges of the portrait into the scene.
    src = tk.PhotoImage(master=canvas, file=str(path))
    data = canvas.tk.call(str(src),"data","-format","ppm").split(b"\n",3)[3]
    width = src.width()
    cols = [3*(x*width//size) for x in range(size)]
    result = bytearray()
    for y in range(size):
        offset = 3*width*(y*src.height()//size)
        line = data[offset:offset+3*width]
        result.extend(b"".join(line[x:x+3] for x in cols))
    if portrait:
        edge = min(140,size//4)
        for i in range(edge):
            fade = bytes((v*i+19*(edge-i))//edge for v in range(256))
            for x in (i,size-1-i):
                for channel in range(3):
                    band = slice(3*x+channel,None,3*size)
                    result[band] = result[band].translate(fade)
            band = slice(3*size*(size-i-1),3*size*(size-i))
            result[band] = result[band].translate(fade)
    # Composite the brass frame's tinted glass once per theme. Tk stipples
    # produce a visible dot grid at Deck resolution.
    if header:
        ox,oy = origin
        # Fill the entire viewport so the glass continues past the image edge.
        stride = size*3
        blank = bytes.fromhex("131313")*810
        frame = bytearray(blank*(header+548))
        x0,x1 = max(0,ox),min(810,ox+size)
        for y in range(max(0,oy),min(header+548,oy+size)):
            start = (y-oy)*stride+3*(x0-ox)
            frame[3*(810*y+x0):3*(810*y+x1)] = result[start:start+3*(x1-x0)]
        result = frame
        ox,oy,size = 0,0,810
        def tint(left,top,right,bottom,opacity):
            table = bytes(round(v*(1-opacity)+16*opacity) for v in range(256))
            start,stop = 3*max(0,left-ox),3*min(size,right-ox)
            if stop<=start:
                return
            for y in range(max(0,top-oy),min(size,bottom-oy)):
                base = 3*y*size
                result[base+start:base+stop] = result[base+start:base+stop].translate(table)
        if preview:
            tint(0,0,810,header+548,.45)
        tint(16,header,396,header+50,.68)
        tint(16,header+57,794,header+494,.6)
        tint(16,header+498,794,header+542,.68)
    return tk.PhotoImage(master=canvas,data=f"P6\n{size} {len(result)//(3*size)}\n255\n".encode()+result,format="ppm")


class Scenery:
    def __init__(self, canvas, art, settings, header):
        self.canvas, self.art, self.path, self.header = canvas, art, settings, header
        self.index, shuffle, characters = preferences(settings)
        self.shuffle = tk.BooleanVar(canvas,shuffle)
        self.characters = tk.BooleanVar(canvas,characters)
        self.scene = random.randrange(len(THEMES)) if shuffle else self.index
        self.images = {}
        logo = tk.PhotoImage(master=canvas, file=str(art.parents[1]/"engine/assets/champions-reborn.png"))
        self.logo = logo.subsample(max(math.ceil(logo.width()/362),math.ceil(logo.height()/header)))
        rng = random.Random(19)
        self.sparks = [rng.randrange(810) for _ in range(21)]
        self.phase = 0
        self.canvas.after(60,self.animate)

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
                y = 755-t*4.2
                x += 9*math.sin(t*.06+i)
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

    def draw(self, preview):
        c, h = self.canvas, self.header
        c.delete("art")
        theme = THEMES[self.scene]
        _,stem,title,hero,center,crown,chin,scale = theme
        keep = {}
        def picture(suffix,x,y,size,feather=False):
            key = stem+suffix,size,feather,preview
            photo = self.images.get(key)
            if photo is None:
                photo = painting(c,self.art/(stem+suffix+".png"),size,feather,(x,y),0 if size==420 else h,preview)
            keep[key] = photo
            c.create_image(x if size==420 else 0,y if size==420 else 0,image=photo,anchor="nw",tags="art")
        characters = self.characters.get()
        if preview or not characters:
            picture("",-9,-10,828)
        else:
            fear = stem=="Fear"
            size = round(min((548+h)*scale,(h+(52 if fear else 38))/(chin-crown)))
            picture("Hero",round(602-size*center),round((4 if fear else 10)-size*crown),size,True)
        if self.scene!=3:
            for i in range(len(self.sparks)):
                c.create_oval(-2,-2,-1,-1,fill="#b89870" if self.scene==1 else "#b2692d",
                              outline="",tags=("art",f"spark{i}"))
        def panel(y,height,width=778):
            for inset,color in ((0,"#d4aa66"),(3,"#956a32")):
                c.create_rectangle(16+inset,y+inset,16+width-inset,y+height-inset,outline=color,tags="art")
            for x in (16,width+16):
                for cy in (y,y+height):
                    c.create_polygon(x-4,cy,x,cy-4,x+4,cy,x,cy+4,fill="#deb887",tags="art")
        panel(h,50,380)
        panel(h+57,437)
        panel(h+498,44)
        if preview:
            picture("Hero" if characters else "",354,h+65,420)
            c.create_rectangle(354,h+65,774,h+485,outline=GOLD,tags="art")
            c.create_rectangle(355,h+450,773,h+484,fill=BG,outline="",tags="art")
            c.create_text(367,h+467,anchor="w",text=hero if characters else title,fill=INK,
                          font=(SERIF,-16,"bold"),tags="art")
        self.images = keep
        c.create_image(202,h//2,image=self.logo,tags="art")
        c.tag_lower("art")
