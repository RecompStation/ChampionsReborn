using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Globalization;
using System.Media;
using System.Security.Cryptography;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Media3D;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Microsoft.Win32;

namespace RebornEditor;

public partial class Editor
{
    readonly string stage=Path.Combine(Path.GetTempPath(),"Reborn-"+Guid.NewGuid().ToString("N"));
    readonly DispatcherTimer clock=new(){Interval=TimeSpan.FromMilliseconds(33)};
    EventHandler? render;
    SoundPlayer? player;
    JsonObject AssetLibrary=>doc["assets"]?.AsObject()??new();
    JsonObject Links=>doc["bindings"]?.AsObject()??new();
    IEnumerable<(string target,string slot)> Uses(string key){
        foreach(var (target,node) in Links)
            foreach(var (slot,value) in node!.AsObject())
                if(value?.ToString()==key)yield return (target,slot);
    }
    static string Extension(string kind)=>kind switch{
        "sound"=>"wav","icon" or "texture" or "portrait"=>"png",_=>"glb"};
    string AssetFolder(JsonObject a){
        if(a["file"] is not JsonNode file)return stage;
        string name=file.ToString();
        if(!System.Text.RegularExpressions.Regex.IsMatch(name,@"^[0-9a-f]{64}\.(png|glb|wav)$"))
            throw new InvalidDataException("Invalid source filename.");
        return File.Exists(Path.Combine(stage,"Assets",name))?stage:Path.GetDirectoryName(path)??stage;
    }
    byte[] Cook(JsonObject a){
        var request=new JsonObject{["asset"]=a.DeepClone(),["folder"]=AssetFolder(a)};
        return Convert.FromBase64String(Pack.Compiler("asset",Pack.Print(request))["compiled"]!.ToString());
    }
    void CopyAssets(string target){
        foreach(var a in AssetLibrary.Select(x=>x.Value!.AsObject())){
            if(a["file"] is not JsonNode f)continue;
            string dir=Path.Combine(Path.GetDirectoryName(target)!,"Assets");
            Directory.CreateDirectory(dir);
            if(File.GetAttributes(dir).HasFlag(FileAttributes.ReparsePoint))throw new IOException("Use a regular Assets folder.");
            string src=Path.Combine(AssetFolder(a),"Assets",f.ToString()),dst=Path.Combine(dir,f.ToString());
            if(!File.Exists(dst))File.Copy(src,dst);
            if(File.GetAttributes(dst).HasFlag(FileAttributes.ReparsePoint) || new FileInfo(dst).Length>16<<20 ||
               Convert.ToHexStringLower(SHA256.HashData(File.ReadAllBytes(dst)))!=f.ToString()[..64])
                throw new IOException("Asset mismatch in "+dst);
        }
    }
    void CheckAssets(){
        if(AssetLibrary.Count==0 && Links.Count==0)return;
        CopyAssets(Path.Combine(stage,"manifest.json"));
        Pack.Compiler("library",Pack.Print(new JsonObject{["folder"]=stage,["doc"]=doc.DeepClone()}));
    }
    bool ImportSource(JsonObject a){
        string ext=Extension(a["kind"]!.ToString());
        var dlg=new OpenFileDialog{Filter=$"{ext.ToUpperInvariant()} file|*.{ext}"};
        if(dlg.ShowDialog(this)!=true)return false;
        if(new FileInfo(dlg.FileName).Length>16<<20)throw new IOException("Use a file up to 16 MiB.");
        byte[] bytes=File.ReadAllBytes(dlg.FileName);
        var name=Convert.ToHexStringLower(SHA256.HashData(bytes))+"."+ext;
        Directory.CreateDirectory(Path.Combine(stage,"Assets"));
        File.WriteAllBytes(Path.Combine(stage,"Assets",name),bytes);
        a["file"]=name;
        Cook(a);
        return true;
    }
    static JsonObject Emitter()=>new(){["color"]="#FF9540",["count"]=16,["size"]=1,["speed"]=4,["life"]=1,["rise"]=2};
    void CopyFromPack(){
        var sources=DiscoverAssets().Where(e=>e.External && e.Asset["kind"]!=null).ToList();
        if(sources.Count==0){FromFile();return;}
        // Retain the file picker for draft packs outside the active library.
        var packs=new ComboBox{ItemsSource=sources.Select(e=>e.Key.Split('.')[0]).Distinct().Order().ToArray(),SelectedIndex=0};
        var list=new ComboBox();
        var preview=new Image{Width=46,Height=46,Margin=new Thickness(0,8,0,0)};
        void LoadList(){
            var pack=(string)packs.SelectedItem;
            list.ItemsSource=sources.Where(e=>e.Key.StartsWith(pack+".",StringComparison.Ordinal))
                .Select(e=>e.Key+"  ·  "+Pretty(e.Asset["kind"]!.ToString())).ToArray();
            list.SelectedIndex=0;
        }
        AssetChoice? Current()=>list.SelectedItem is string label?sources.FirstOrDefault(e=>e.Key==label.Split(' ')[0]):null;
        packs.SelectionChanged+=(_,_)=>LoadList();
        list.SelectionChanged+=(_,_)=>{
            preview.Source=Current() is {} entry?AssetThumbnail(entry):null;
            preview.Visibility=preview.Source==null?Visibility.Collapsed:Visibility.Visible;
        };
        LoadList();
        var external=new Button{Content="Browse for another pack…",Margin=new Thickness(0,8,0,0)};
        bool browse=false;
        external.Click+=(_,_)=>{browse=true;Window.GetWindow(external).DialogResult=false;};
        var name=Ask("Copy from pack","New asset ID","imported_asset",Field("Source pack",packs),Field("Asset",list),preview,external);
        if(browse){FromFile();return;}
        if(name!=null && Current() is {} choice)CopyAsset(name,choice.Asset,choice.Folder);

        void FromFile(){
            var dlg=new OpenFileDialog{Filter="Content pack|manifest.json",InitialDirectory=Pack.At("Content")};
            if(dlg.ShowDialog(this)!=true)return;
            var source=Pack.Read(dlg.FileName);
            if(source["assets"] is not JsonObject entries || entries.Count==0)throw new IOException("No assets in this pack.");
            var assets=Choice(entries.Select(e=>e.Key),entries.First().Key);
            var local=Ask("Copy from pack","New asset ID","imported_asset",Field("Asset",assets));
            if(local!=null)CopyAsset(local,entries[assets.SelectedItem.ToString()!]!.AsObject(),Path.GetDirectoryName(dlg.FileName)!);
        }
    }
    void CopyAsset(string name,JsonObject asset,string folder){
        Pack.CheckId(name);
        string key=Id+"."+name;
        if(AssetLibrary.ContainsKey(key))throw new IOException("Choose a unique asset ID.");
        var a=asset.DeepClone().AsObject();
        StageExternal(a,folder);
        doc["assets"]??=new JsonObject();
        AssetLibrary[key]=a;
        Changed();Navigate("Assets",key);
    }
    void NewAsset(bool effect=false,JsonObject? copy=null){
        var kind=Choice("icon texture portrait weapon shield armor creature sound animation".Split(' '),"icon");
        var id=Ask(copy!=null?"Duplicate variant":effect?"Create particle effect":"Import asset","Local asset ID","new_asset",
            copy!=null||effect?Text("Variants can share a source file."):Field("Type",kind));
        if(id==null)return;
        Pack.CheckId(id);
        string key=Id+"."+id;
        if(AssetLibrary.ContainsKey(key))throw new IOException("Choose a unique asset ID.");
        var a=copy?.DeepClone().AsObject()??new JsonObject{["kind"]=effect?"particle":kind.SelectedItem.ToString()};
        if(copy==null){
            if(effect)a["emitters"]=new JsonArray(Emitter());
            else if(!ImportSource(a))return;
        }
        doc["assets"]??=new JsonObject();
        AssetLibrary[key]=a;
        Changed();Navigate("Assets",key);
    }
    string PreviewSources(string target){
        if(Links[target] is not JsonObject map)return "";
        var request=new JsonObject();
        foreach(var (slot,id) in map){
            if(!slot.StartsWith("model") && !slot.StartsWith("texture") && slot!="companion")continue;
            if(AssetLibrary[id!.ToString()] is not JsonObject a)continue;
            request[slot]=new JsonObject{["folder"]=AssetFolder(a),["asset"]=a.DeepClone()};
        }
        if(request.Count==0)return "";
        Directory.CreateDirectory(stage);
        var text=request.ToJsonString();
        string file=Path.Combine(stage,Convert.ToHexStringLower(SHA256.HashData(System.Text.Encoding.UTF8.GetBytes(text)))+".json");
        File.WriteAllText(file,text);
        return file;
    }
    void AssetLinks(){
        if(!AvailableAssets("texture weapon shield armor creature particle sound animation").Any() && Links[selected]==null)return;
        string target=selected;
        if(page=="Classes" && !Classes.Any(c=>c["id"]!.ToString()==target) && doc["classOverrides"]?[target]==null)return;
        if(page=="Items" && !HasClassFlags(Items.First(i=>i["id"]!.ToString()==target)["type"]!.ToString()))return;
        var panel=Card("Pack assets");
        var shown=new HashSet<string>();
        void Slot(string name,string kinds,string? label=null){
            var options=AvailableAssets(kinds).ToArray();
            if(options.Length==0 && Links[target]?[name]==null)return;
            shown.Add(name);
            panel.Children.Add(Field(label??Pretty(name),Choice(options.Select(x=>x.Label).Prepend("Default"),
                Links[target]?[name]?.ToString()??"Default",value=>Run(()=>{
                    try{BindAsset(target,name,options.FirstOrDefault(x=>x.Label==value));Changed();}
                    finally{Draw(false);}
                }))));
        }
        if(page=="Classes"){shown.Add("portrait");}
        else if(page=="Skills"){
            var skill=Skills.Single(s=>s["id"]!.ToString()==target);
            string type=SkillType(skill);
            shown.Add("icon");
            if(type!="Passive"){
                Slot("cast","particle");Slot("sound","sound","Cast sound");Slot("animation","animation");
            }
            if(type=="Summon"){
                Slot("companion","creature");Slot("texture","texture","Companion texture");
                Slot("arrival","particle");Slot("arrivalSound","sound");
                Slot("departure","particle");Slot("departureSound","sound");
            }
            if(skill["template"]!.ToString()=="fireRing"){
                if(ActionKey(skill) is "bolt" or "chain")Slot("travel","particle");
                Slot("impact","particle");Slot("impactSound","sound");
                Slot("end","particle");Slot("endSound","sound");
            }
        }else{
            var item=Items.First(i=>i["id"]!.ToString()==target);
            string kind=item["type"]!.ToString();
            Slot("model",kind);Slot("texture","texture");
            if(kind=="armor"){
                string[] names={"Barbarian","Wood Elf","High Elf","Erudite","Dark Elf","Vah Shir","Iksar"};
                for(int j=0;j<12;j++){
                    string race=j<10?names[j/2]+(j%2==0?" M":" F"):names[j-5];
                    Slot("model"+j,"armor",race+" model");Slot("texture"+j,"texture",race+" texture");
                }
            }
        }
        foreach(var slot in Links[target]?.AsObject().Select(e=>e.Key).Where(k=>!shown.Contains(k)).ToArray()??[])
            panel.Children.Add(Btn("Clear unused "+slot,()=>{Links[target]!.AsObject().Remove(slot);Changed();Draw(false);}));
        if(page=="Skills" && Links[target] is JsonObject phases && phases.Count>0)
            panel.Children.Add(Btn("Test skill effects",()=>TestEffects(phases),true));
        if(panel.Children.Count==1){Form.Children.Remove(panel.Parent as UIElement);return;}
        panel.Children.Add(Btn("Browse assets",()=>Navigate("Assets")));
    }
    void TestEffects(JsonObject phases){
        JsonObject? Asset(string name)=>phases[name] is JsonNode id?AssetLibrary[id.ToString()]?.AsObject():null;
        CheckAssets();
        var body=new StackPanel{Margin=new Thickness(18)};
        var dialog=new Window{Owner=this,Content=body,Title="Skill effect test",Width=656,SizeToContent=SizeToContent.Height,
            Background=Background,WindowStartupLocation=WindowStartupLocation.CenterOwner,ResizeMode=ResizeMode.NoResize};
        var canvas=new Canvas{Width=610,Height=300,ClipToBounds=true,Background=Ink("#122B36")};
        var elapsed=Text("",15,"#215951",true);
        body.Children.Add(elapsed);body.Children.Add(canvas);
        body.Children.Add(Text("Timing may differ in-game.",13));
        var audio=new CheckBox{Content="Play linked WAV sources",Margin=new Thickness(0,12,0,10)};
        body.Children.Add(audio);
        var dots=new List<(FrameworkElement node,double start,double life,double x,double dx,double dy)>();
        var sounds=new List<(SoundPlayer player,double time)>();
        double N(JsonNode? n)=>n==null?0:double.Parse(n.ToString(),CultureInfo.InvariantCulture);
        double start=N(Asset("animation")?["event"]);
        double duration=start+3;
        void Marker(int x,string name){
            var dot=new System.Windows.Shapes.Ellipse{Width=42,Height=42,Stroke=Ink("#7FAFB6"),StrokeThickness=2};
            Canvas.SetLeft(dot,x-21);Canvas.SetTop(dot,155);canvas.Children.Add(dot);
            var label=Text(name,13,"White",true);
            Canvas.SetLeft(label,x-22);Canvas.SetTop(label,216);canvas.Children.Add(label);
        }
        Marker(100,"Caster");Marker(510,"Target");
        void Event(string phase,double time,double x){
            string sound=phase=="cast"?"sound":phase+"Sound";
            if(Asset(sound) is JsonObject source)
                sounds.Add((new SoundPlayer(Path.Combine(AssetFolder(source),"Assets",source["file"]!.ToString())),time));
            if(Asset(phase)?["emitters"] is not JsonArray emitters)return;
            foreach(var e in emitters){
                var brush=Ink(e!["color"]!.ToString());
                double life=N(e["life"]),size=Math.Clamp(N(e["size"])*6,1,160),count=N(e["count"]);
                duration=Math.Max(duration,time+life);
                for(int j=0;j<count;j++){
                    double angle=Math.PI*2*j/count,speed=N(e["speed"])*23;
                    var dot=new System.Windows.Shapes.Ellipse{Fill=brush,Width=size,Height=size,Visibility=Visibility.Hidden};
                    canvas.Children.Add(dot);
                    dots.Add((dot,time,life,x,speed*Math.Cos(angle),speed*.45*Math.Sin(angle)-N(e["rise"])*23));
                }
            }
        }
        Event("cast",start,100);
        for(int j=1;j<10;j++)Event("travel",start+j*.1,100+41*j);
        Event("arrival",start+.4,510);Event("impact",start+1,510);
        Event("end",start+1.25,510);Event("departure",start+2,510);
        var timer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(33)};
        var watch=new System.Diagnostics.Stopwatch();
        double last=-1;
        void Step(){
            double t=watch.Elapsed.TotalSeconds;
            elapsed.Text=$"{t:0.00} s    /    "+(t<start?"Windup":t<start+1?"Cast and travel":"Impact and recovery");
            foreach(var (node,at,life,x,dx,dy) in dots){
                double age=t-at;
                bool visible=age>=0 && age<life;
                node.Visibility=visible?Visibility.Visible:Visibility.Hidden;
                if(!visible)continue;
                node.Opacity=1-age/life;
                Canvas.SetLeft(node,x+age*dx-node.Width/2);Canvas.SetTop(node,176+age*dy-node.Height/2);
            }
            if(audio.IsChecked==true)foreach(var (sound,at) in sounds)
                if(last<at && t>=at)Run(()=>sound.Play());
            last=t;
            if(t>=duration){timer.Stop();watch.Stop();}
        }
        void Play(){last=-1;watch.Restart();timer.Start();Step();}
        timer.Tick+=(_,_)=>Step();
        Line(body,Btn("Replay",Play,true),Btn("Pause / resume",()=>{
            if(watch.IsRunning){watch.Stop();timer.Stop();}
            else {watch.Start();timer.Start();}
        }),Btn("Close",dialog.Close));
        dialog.Closed+=(_,_)=>{timer.Stop();foreach(var (sound,_) in sounds){sound.Stop();sound.Dispose();}};
        dialog.Loaded+=(_,_)=>Play();dialog.ShowDialog();
    }
    void StopStudio(){
        clock.Stop();
        if(render!=null)clock.Tick-=render;
        render=null;player?.Stop();player?.Dispose();player=null;
        Studio.Children.Clear();Studio.Visibility=Visibility.Collapsed;
    }
    void AssetForm(){
        string key=selected;
        var a=AssetLibrary[key]!.AsObject();
        string kind=a["kind"]!.ToString();
        Heading(Pretty(key)).ToolTip=key;
        var actions=new WrapPanel();Form.Children.Add(actions);
        actions.Children.Add(Btn("Duplicate",()=>NewAsset(false,a)));actions.Children.Add(Btn("Delete",()=>{
            if(Uses(key).Any())throw new IOException("Replace or unlink this asset first.");
            if(Confirm("Remove this entry? Its source file will be retained.")){AssetLibrary.Remove(key);Changed();Navigate("Assets");}
        }));
        Hint(Pretty(kind)+"   ·   "+key);
        if(kind!="particle")actions.Children.Add(Btn("Replace file…",()=>{
            var clone=a.DeepClone().AsObject();
            if(ImportSource(clone)){AssetLibrary[key]=clone;Refresh(false);}
        }));
        var status=Text("",12,"#A04129");
        Studio.Visibility=Visibility.Visible;
        Studio.Children.Add(Text("PREVIEW",15,"#215951",true));
        var view=new Border{Background=Ink("#182C37"),Height=320,Margin=new Thickness(0,12,0,8),ClipToBounds=true};
        Studio.Children.Add(view);Studio.Children.Add(status);
        byte[]? cooked=null;
        void Update(){
            clock.Stop();
            if(render!=null)clock.Tick-=render;
            view.Child=null;
            try{
                cooked??=Cook(a);
                RenderAsset(view,a,cooked);
                status.Foreground=ThemeBrush("SuccessBrush");
                status.Text=kind=="particle"?"Live preview":"Ready";
                status.ToolTip=a["file"]?.ToString();
            }catch(Exception ex){status.Foreground=ThemeBrush("ErrorBrush");status.Text=ex.Message;}
        }
        FrameworkElement Edit(JsonObject obj,string k,string fallback,bool hex=false){
            var box=new TextBox{Text=obj[k]?.ToJsonString().Trim('"')??fallback};
            box.TextChanged+=(_,_)=>{
                if(k=="count" && int.TryParse(box.Text,out var count))obj[k]=count;
                else if(!hex && double.TryParse(box.Text,NumberStyles.Float,CultureInfo.InvariantCulture,out double x)&&double.IsFinite(x))obj[k]=x;
                else obj[k]=box.Text;
                Changed();Update();
            };
            return Field(k switch{"life"=>"Duration (s)","event"=>"Trigger time (s)","count"=>"Particles",
                "gain"=>"Volume","pitch"=>"Pitch (°)","yaw"=>"Yaw (°)","roll"=>"Roll (°)",_=>Pretty(k)},box);
        }
        if(kind=="particle"){
            var arr=a["emitters"]!.AsArray();
            foreach(var node in arr){
                var e=node!.AsObject();var p=Card("Emitter "+(arr.IndexOf(e)+1));
                Line(p,Edit(e,"color","",true),Edit(e,"count","16"),Edit(e,"size","1"));
                Line(p,Edit(e,"speed","4"),Edit(e,"life","1"),Edit(e,"rise","2"));
                if(arr.Count>1)p.Children.Add(Btn("Remove emitter",()=>{arr.Remove(e);Changed();Draw(false);}));
            }
            if(arr.Count<8)Form.Children.Add(Btn("+ Emitter",()=>{arr.Add(Emitter());Changed();Draw(false);}));
        }else if(kind=="sound"){
            Line(Card("Playback"),Edit(a,"gain","1"),Btn("Play source",()=>{
                player?.Dispose();player=new SoundPlayer(Path.Combine(AssetFolder(a),"Assets",a["file"]!.ToString()));player.Play();
            }),Btn("Stop",()=>player?.Stop()));
        }else if(kind=="animation"){
            Line(Card("Cast timeline"),Edit(a,"event","0"));
            Hint("The cast effect and sound start together at this time.");
        }else{
            var p=Card("Appearance");
            Line(p,Edit(a,"tint","#FFFFFF",true));
            if(kind is "weapon" or "armor" or "shield" or "creature"){
                Line(p,Edit(a,"scale","1"),Edit(a,"x","0"),Edit(a,"y","0"),Edit(a,"z","0"));
                Line(p,Edit(a,"pitch","0"),Edit(a,"yaw","0"),Edit(a,"roll","0"));
                Hint("Move the model relative to its attachment point.");
            }
        }
        Update();
        if(kind is not ("icon" or "texture" or "portrait" or "sound")){
            var pause=Btn("Pause / resume",()=>{if(clock.IsEnabled)clock.Stop();else if(render!=null)clock.Start();});
            Line(Studio,pause,Btn("Replay",Update));
        }
        var uses=Card("Used by");
        foreach(var (target,slot) in Uses(key))
            uses.Children.Add(Btn(target+" / "+slot,()=>Navigate(Items.Any(i=>i["id"]!.ToString()==target)?"Items":(Classes.Any(c=>c["id"]!.ToString()==target)||doc["classOverrides"]?[target]!=null)?"Classes":"Skills",target)));
        if(!Uses(key).Any())uses.Children.Add(Text("No links yet. Choose this asset when editing an item, skill or class."));
        else{
            var others=AvailableAssets(kind).Where(p=>p.Key!=key).ToDictionary(p=>p.Label);
            if(others.Count>0){
                var pick=Choice(others.Keys,others.Keys.First());
                Line(uses,Field("Replace all uses with",pick),Btn("Replace",()=>{
                    var replacement=LocalAsset(others[(string)pick.SelectedItem]);
                    foreach(var (target,slot) in Uses(key).ToArray())Links[target]![slot]=replacement;
                    Refresh(false);
                }));
            }
        }
    }

    void RenderAsset(Border view,JsonObject a,byte[] bytes){
        double N(JsonObject o,string key,double fallback=0)=>o[key]==null?fallback:double.Parse(o[key]!.ToString(),CultureInfo.InvariantCulture);
        Color C(JsonObject o,string key)=>(Color)ColorConverter.ConvertFromString(o[key]?.ToString()??"#FFFFFF");
        float F(int i)=>BitConverter.ToSingle(bytes,i);
        int I(int i)=>BitConverter.ToInt32(bytes,i);
        var tint=C(a,"tint");
        void Animate(Action<double> frame){
            frame(.35);
            var time=System.Diagnostics.Stopwatch.StartNew();
            render=(_,_)=>frame(time.Elapsed.TotalSeconds+.35);
            clock.Tick+=render;clock.Start();
        }
        if(bytes[0]<=2){
            int w=I(40),h=I(44);
            var pixels=new byte[w*h*4];
            for(int i=0;i<pixels.Length;i+=4){
                pixels[i]=(byte)(bytes[i+50]*tint.B/255);
                pixels[i+1]=(byte)(bytes[i+49]*tint.G/255);
                pixels[i+2]=(byte)(bytes[i+48]*tint.R/255);
                pixels[i+3]=bytes[i+51];
            }
            view.Child=new Image{Source=BitmapSource.Create(w,h,96,96,PixelFormats.Bgra32,null,pixels,4*w),Margin=new Thickness(15)};
        }else if(bytes[0]==7){
            var canvas=new Canvas();view.Child=canvas;
            var dots=new List<(FrameworkElement dot,double phase,double speed,double life,double rise)>();
            foreach(var node in a["emitters"]!.AsArray()){
                var e=node!.AsObject();var brush=new SolidColorBrush(C(e,"color"));
                double size=Math.Clamp(N(e,"size")*6,1,160);
                int count=(int)Math.Clamp(N(e,"count"),1,64);
                for(int i=0;i<count;i++){
                    var dot=new System.Windows.Shapes.Ellipse{Width=size,Height=size,Fill=brush};
                    canvas.Children.Add(dot);
                    dots.Add((dot,i*2*Math.PI/count,N(e,"speed"),Math.Max(.05,N(e,"life")),N(e,"rise")));
                }
            }
            Animate(t=>{
                foreach(var (dot,angle,speed,life,rise) in dots){
                    double age=t%life;
                    dot.Opacity=1-age/life;
                    Canvas.SetLeft(dot,165+age*speed*23*Math.Cos(angle));
                    Canvas.SetTop(dot,185+age*23*(speed*.45*Math.Sin(angle)-rise));
                }
            });
        }else if(bytes[0]==8){
            view.Child=Text($"  {I(40)} Hz    /    {I(44)} channels",16,"White");
        }else if(bytes[0]==9){
            var canvas=new Canvas();view.Child=canvas;
            double duration=.01;
            for(int i=40;i<bytes.Length;i+=28)duration=Math.Max(duration,F(i+8));
            int row=0;
            for(int i=40;i<bytes.Length;i+=28){
                if(i==40||I(i)!=I(i-28)||I(i+4)!=I(i-24))row++;
                if(row>18)break;
                var mark=new Border{Width=3,Height=9,Background=Ink("#80D7C5")};
                Canvas.SetLeft(mark,10+F(i+8)*310/duration);Canvas.SetTop(mark,row*15);canvas.Children.Add(mark);
            }
            var bar=new Border{Width=2,Height=310,Background=Brushes.Gold};
            canvas.Children.Add(bar);Animate(t=>Canvas.SetLeft(bar,10+t%duration*310/duration));
        }else{
            var mesh=new MeshGeometry3D();
            for(int j=40;j<bytes.Length;j+=24)mesh.Positions.Add(new Point3D(F(j),F(j+4),F(j+8)));
            var box=mesh.Bounds;
            double dist=Math.Max(.01,Math.Max(box.SizeX,Math.Max(box.SizeY,box.SizeZ))*2.2);
            var camera=new PerspectiveCamera(new Point3D(0,0,dist),new Vector3D(0,0,-1),new Vector3D(0,1,0),45){NearPlaneDistance=dist/1000,FarPlaneDistance=dist*100};
            var scene=new Viewport3D{Camera=camera};
            for(int i=0;i<mesh.Positions.Count;i++)mesh.TriangleIndices.Add(i);
            var mat=new DiffuseMaterial(new SolidColorBrush(tint));
            var model=new GeometryModel3D(mesh,mat){BackMaterial=mat};
            var group=new Model3DGroup();
            group.Children.Add(new AmbientLight(Color.FromRgb(85,85,85)));
            group.Children.Add(new DirectionalLight(Colors.White,new Vector3D(-1,-1,-1)));
            group.Children.Add(model);
            var transforms=new Transform3DGroup();
            double scale=N(a,"scale",1);
            transforms.Children.Add(new ScaleTransform3D(scale,scale,scale));
            void Rotate(Vector3D axis,double angle)=>transforms.Children.Add(new RotateTransform3D(new AxisAngleRotation3D(axis,angle)));
            Rotate(new(1,0,0),N(a,"pitch"));Rotate(new(0,1,0),N(a,"yaw"));Rotate(new(0,0,1),N(a,"roll"));
            transforms.Children.Add(new TranslateTransform3D(N(a,"x")-box.X-box.SizeX/2,N(a,"y")-box.Y-box.SizeY/2,N(a,"z")-box.Z-box.SizeZ/2));
            var orbit=new AxisAngleRotation3D(new(0,1,0),0);
            transforms.Children.Add(new RotateTransform3D(orbit));
            model.Transform=transforms;
            scene.Children.Add(new ModelVisual3D{Content=group});
            view.Child=scene;Animate(t=>orbit.Angle=t*25);
        }
    }
}
