using System.Diagnostics;
using System.Text.Json;

record Settings(int Height=1, int Scale=0, bool Full=false, string Pad="01234567",int Aspect=0,int WidthPx=0,int HeightPx=0,int ChatPad=4,string ProfileName="Player",bool ConfirmCampaignDownloads=false,bool NativeMesh=false,int Visual=-1,bool FullContent=false,int Theme=0,bool ShuffleThemes=false,bool ShowCharacters=true,int GraphicsApi=0,int RenderHz=0,int Tone=-1,int Geometry=0,bool ShowFps=false,int ShadowQuality=2,bool GroundDetails=false,bool LootBeams=false,int WindowMode=-1);
partial class Champions : Form, IMessageFilter {
    static readonly string home=AppContext.BaseDirectory, engine=Path.Combine(home,"engine"),
        disc=Path.Combine(home,"disc.path"),
        primaryRoot=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),"Saved Games","Champions - Return to Arms");
    const int MaxInstances=OnlineRoom.MaxSeats;
    static int instance=1;
    static string saveRoot=>instance==1 ? primaryRoot : Path.Combine(primaryRoot,"Instances",instance.ToString());
    static string prefs=>Path.Combine(saveRoot,"settings.json");
    static string keys=>Path.Combine(saveRoot,"keys.ini");
    static string suffix=>instance==1 ? "" : $" - Instance {instance}";

    // Keep the handle open until the launcher and its game have both closed.
    static Mutex ReserveInstance(bool check){
        string name=check ? @"Local\RTAChampionsLauncherCheck" : @"Local\RTAChampionsLauncher";
        for(int n=1;n<=MaxInstances;n++){
            var slot=new Mutex(false,n==1 ? name : name+n,out bool created);
            if(created){instance=n;return slot;}
            slot.Dispose();

        }
        throw new InvalidOperationException("Eight Champions instances are already open.");
    }
    static void CheckSlots(){
        // The caller already holds diagnostic slot 1.
        var roots=new HashSet<string>{saveRoot};
        using var second=ReserveInstance(true);
        roots.Add(saveRoot);
        using var third=ReserveInstance(true);
        roots.Add(saveRoot);
        using var fourth=ReserveInstance(true);
        roots.Add(saveRoot);
        using var fifth=ReserveInstance(true);
        roots.Add(saveRoot);
        using var sixth=ReserveInstance(true);
        roots.Add(saveRoot);
        using var seventh=ReserveInstance(true);
        roots.Add(saveRoot);
        using var eighth=ReserveInstance(true);
        roots.Add(saveRoot);
        if(roots.Count!=MaxInstances)throw new Exception("Duplicate instance folders");
        try{
            using var extra=ReserveInstance(true);
            throw new Exception("Expected eight slots");
        }catch(InvalidOperationException){ }
        second.Dispose();
        using var reused=ReserveInstance(true);
        if(instance!=2)throw new Exception("Slot was not reused");
        instance=1;
    }
    static FileStream UseBuild(bool writing){
        try{
            return File.Open(Path.Combine(home,".build.lock"),FileMode.OpenOrCreate,
                FileAccess.ReadWrite,writing ? FileShare.None : FileShare.ReadWrite);
        }catch(IOException ex){
            throw new IOException("The build is in use. Wait for the build to finish or close running games before rebuilding.",ex);
        }
    }
    static readonly Color ink=Color.FromArgb(12,19,28), gold=Color.FromArgb(242,207,147), slate=Color.FromArgb(48,41,39);
    readonly Label status=new();
    readonly BrassCombo height=new(),scale=new(),aspect=new();
    static readonly (int W,int H)[][] sizes=[
        [(640,480),(960,720),(1280,960),(1440,1080),(1920,1440),(2880,2160)],
        [(960,540),(1280,720),(1600,900),(1920,1080),(2560,1440),(3840,2160)],
        [(1024,640),(1280,800),(1440,900),(1680,1050),(1920,1200),(2560,1600)],
        [(1280,540),(1680,720),(2100,900),(2560,1080),(3440,1440),(3840,1600),(5120,2160)]
    ];
    static readonly (int W,int H)[] resolutions=sizes.SelectMany(row=>row)
        .Concat([(3840,1080),(5120,1440),(7680,2160)]).OrderBy(p=>p.Item1).ThenBy(p=>p.Item2).ToArray();
    static readonly string[] ratios=["4:3","16:9","16:10","21:9","32:9"];
    // Preserve the old Full boolean for existing settings and older launchers.
    static readonly int[] WindowModes=[3,1,2,0];
    static int DisplayMode(Settings s)=>s.WindowMode is >=0 and <=3?s.WindowMode:s.Full?1:0;
    static Settings WithMode(Settings s,int mode)=>s with{WindowMode=mode,Full=mode is 1 or 3};
    readonly ComboBox[] pads=Enumerable.Range(0,8).Select(_=>new BrassCombo()).ToArray();
    Button? recording;
    string previous="";
    bool append;
    readonly GlassPanel viewport=new();
    readonly ScrollRail rail=new();
    readonly List<Button> categories=new();
    int lastOption=1;
    bool optionsOpen;
    string iso="";
    bool busy;
    static readonly string[] actions={"Cross","Circle","Square","Triangle","L1","R1","L3","R3"};
    static readonly Dictionary<string,string> defaults=new(){
        ["left_up"]="W",["left_down"]="S",["left_left"]="A",["left_right"]="D",
        ["cross"]="Space, Enter, Keypad Enter",["circle"]="E, Middle Mouse",["square"]="Left Mouse",["triangle"]="Right Mouse",
        ["l1"]="Left Shift, Mouse X2",["r1"]="F",["l2"]="Q",["r2"]="R",
        ["start"]="Esc",["select"]="Tab, Backspace",["l3"]="X",["r3"]="C",["chat"]="F6"};
    [STAThread] static int Main(string[] args){
        if(args.Length==1 && args[0]=="--check-development")return GameLink.GameplayHash==null?0:1;
        if(args.Length==2 && args[0]=="--check-content")return GameLink.GameplayHash==args[1]?0:1;
        ApplicationConfiguration.Initialize();
        var checkFolder=Directory.GetCurrentDirectory();
        try{
            Directory.SetCurrentDirectory(home);
            if(args.Length==2 && args[0]=="--updated" && int.TryParse(args[1],out var pid)){
                try{using var parent=Process.GetProcessById(pid);parent.WaitForExit(10000);}catch(ArgumentException){}
            }
            if(!args.Contains("--check") && Redirect(args))return 0;
            bool check=args.Contains("--check");
            using var slot=ReserveInstance(check);
            if(check){
                if(instance!=1)throw new Exception("Launcher check already running.");
                CheckSlots();
                if(StartupScene(JsonSerializer.Deserialize<Settings>("{}")!)!=0)return 12;
                for(int i=0;i<namesOfThemes.Length;i++){
                    var saved=new Settings(Theme:themeIds[i]);
                    if(StartupScene(JsonSerializer.Deserialize<Settings>(JsonSerializer.Serialize(saved))!)!=i)return 13;
                    if((uint)StartupScene(saved with{ShuffleThemes=true})>=namesOfThemes.Length)return 14;
                }
            }
            if(!check)Directory.CreateDirectory(saveRoot);
            using var form=new Champions();
            if(check){
                var target=args.SkipWhile(a=>a!="--check").Skip(1).FirstOrDefault()??form.iso;
                var selected=form.InspectDisc(target);
                // Simulate a staged update without changing the player's selection.
                var stage=Directory.CreateTempSubdirectory("ChampionsDisc-");
                var selection=Path.Combine(stage.FullName,"disc.path");
                try{
                    SaveDisc(selection,selected);
                    if(form.CachedDisc(selection,File.ReadAllText(selection))!=selected ||
                       form.CachedDisc(selection,target+".other")!=null)return 15;
                    File.WriteAllText(selection+".json",JsonSerializer.Serialize(selected with{Modified=0}));
                    if(form.CachedDisc(selection,target)!=null)return 15;
                }finally{
                    File.Delete(selection+".json");
                    File.Delete(selection);
                    stage.Delete();
                }
                form.Activate(selected);
                bool PickersMatch(bool ready){
                    var pickers=form.page.Controls.OfType<Button>().Where(b=>b.Text=="Choose ISO").OrderBy(b=>b.Top).ToArray();
                    return pickers.Length==2 && pickers[0].Enabled && pickers[1].Enabled==ready;
                }
                form.verified=null;
                form.ShowPage(0);
                if(!PickersMatch(false))return 24;
                form.Activate(selected);
                if(form.Ready() && form.conIso.Length!=0 && form.conIso==RegisteredIso())
                    form.campaign=Task.Run(()=>form.CampaignTool()).GetAwaiter().GetResult();
                form.ShowPage(0);
                if(!PickersMatch(form.Ready()))return 24;
                using(var progress=new BuildProgress{Size=new Size(752,425)}){
                    progress.Report("53|26|Compiling game   107/205   ~18s left in stage");
                    using var preview=new Bitmap(progress.Width,progress.Height);
                    progress.DrawToBitmap(preview,progress.ClientRectangle);
                    preview.Save(Path.Combine(checkFolder,"build-progress.png"));
                }
                using(var progress=new BuildProgress(true){Size=new Size(752,425)}){
                    progress.Report("55|CON|Area 31 of 60  /  desert");
                    using var preview=new Bitmap(752,425);
                    progress.DrawToBitmap(preview,progress.ClientRectangle);
                    preview.Save(Path.Combine(checkFolder,"con-progress.png"));
                }
                using var fixture=JsonDocument.Parse("""{"tag_name":"v1.10.0","draft":false,"prerelease":false,"assets":[{"name":"Champions-Setup-Linux.tar.gz"},{"name":"Champions-Setup.zip","digest":"sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}]}""");
                if(SelectRelease(fixture.RootElement,"v1.9.0")?.Tag!="v1.10.0" ||
                    SelectRelease(fixture.RootElement,"v1.10.0")!=null)return 9;
                if(DisplayMode(JsonSerializer.Deserialize<Settings>("{\"Full\":true}")!)!=1 ||
                   DisplayMode(new Settings())!=0 || DisplayUpdate("[rta-full] 4",form.settings)!=null)return 8;
                foreach(int id in WindowModes){
                    var applied=DisplayUpdate($"[rta-display] 0 0 1 {id}",form.settings);
                    if(applied==null || DisplayMode(applied)!=id || applied.Full!=(id is 1 or 3) ||
                       DisplayUpdate($"[rta-full] {id}",form.settings)?.WindowMode!=id)return 8;
                }
                var sample=DisplayUpdate($"[rta-display] {Array.IndexOf(resolutions,(3840,2160))} 1 4 1",form.settings);
                if(sample is not {WidthPx:3840,HeightPx:2160,Aspect:1,Scale:3,Full:true} ||
                    sample.Pad!=form.settings.Pad || DisplayUpdate("[rta-display] -1 0 4 0",sample)!=null)return 8;
                form.Opacity=0;form.ShowInTaskbar=false;form.Show();
                foreach(var control in form.PrepareTabs())_=control.Handle;
                if(args.Contains("--tab-timing")){
                    Application.DoEvents();
                    var results=new List<string>{"pass,page,build,paint"};
                    for(int pass=0;pass<7;pass++){
                        foreach(int id in new[]{1,2,4,7,5,8,1,6,0}){
                            var timer=Stopwatch.StartNew();
                            form.ShowPage(id);
                            double build=timer.Elapsed.TotalMilliseconds;
                            Application.DoEvents();
                            double paint=timer.Elapsed.TotalMilliseconds-build;
                            results.Add(FormattableString.Invariant($"{pass},{id},{build:F2},{paint:F2}"));
                        }
                    }
                    File.WriteAllLines("tab-timing.csv",results);
                    return 0;
                }
                // Switching away discards edits without destroying an unchanged page.
                form.ShowPage(2);
                var cross=form.bindings["cross"];
                var oldKey=cross.Text;
                cross.Text="test";
                form.ShowPage(4);
                if(!form.bindings.ContainsKey("chat") || form.bindings.ContainsKey("cross"))return 20;
                form.ShowPage(2);
                if(form.bindings["cross"]!=cross || cross.Text!=oldKey)return 21;
                form.ShowPage(5);
                var contrastChoice=form.page.Controls.OfType<ComboBox>().Single(c=>c.Items.Contains("Contrast Level: Level 5"));
                int savedLevel=contrastChoice.SelectedIndex;
                contrastChoice.SelectedIndex=(savedLevel+1)%6;
                form.ShowPage(1);
                form.ShowPage(5);
                if(contrastChoice.IsDisposed || contrastChoice.SelectedIndex!=savedLevel)return 22;
                var savedSettings=form.settings;
                form.settings=savedSettings with{Tone=64|(((savedLevel+1)%6)<<3)};
                form.ShowPage(5);
                if(!contrastChoice.IsDisposed || form.page.Controls.OfType<ComboBox>().Single(c=>c.Items.Contains("Contrast Level: Level 5")).SelectedIndex!=(savedLevel+1)%6)return 23;
                form.settings=savedSettings;
                var online=DisplayUpdate("[rta-online] 6 Test One",sample);
                if(online is not {ProfileName:"Test One",ChatPad:6,Scale:3,Full:true} ||
                   DisplayUpdate("[rta-online] 9 Invalid",sample)!=null ||
                   DisplayUpdate("[rta-confirm-campaign] 1",online) is not {ConfirmCampaignDownloads:true,ProfileName:"Test One"} ||
                   DisplayUpdate("[rta-confirm-campaign] 0",online) is not {ConfirmCampaignDownloads:false} ||
                   DisplayUpdate("[rta-confirm-campaign] 2",online)!=null ||
                   DisplayUpdate("[rta-scale] 2",online) is not {Scale:1,ChatPad:6} ||
                   DisplayUpdate("[rta-full] 0",online) is not {Full:false,ProfileName:"Test One"})return 10;
                if(DisplayUpdate("[rta-loot-beams] 1",sample) is not {LootBeams:true} ||
                   DisplayUpdate("[rta-loot-beams] 2",sample)!=null ||
                   DisplayUpdate("[rta-ground-details] 1",sample) is not {GroundDetails:true} ||
                   DisplayUpdate("[rta-ground-details] 2",sample)!=null ||
                   DisplayUpdate("[rta-fps] 1",sample) is not {ShowFps:true} ||
                   DisplayUpdate("[rta-fps] 2",sample)!=null ||
                   DisplayUpdate("[rta-hz] 144",sample) is not {RenderHz:144} ||
                   DisplayUpdate("[rta-hz] -1",sample) is not {RenderHz:-1} ||
                   DisplayUpdate("[rta-hz] 61",sample)!=null)return 19;
                if(ToneLevels(new Settings(Visual:8))!=1 || ToneLevels(new Settings(Visual:16))!=0 ||
                   DisplayUpdate("[rta-tone] 15",sample) is not {Tone:15} ||
                   ToneLevels(new Settings(Tone:15))!=27 || ToneLevels(new Settings(Tone:109))!=45 ||
                   DisplayUpdate("[rta-shadow-quality] 3",sample) is not {ShadowQuality:3} ||
                   DisplayUpdate("[rta-shadow-quality] 4",sample)!=null ||
                   DisplayUpdate("[rta-geometry] 3",sample) is not {Geometry:3} ||
                   DisplayUpdate("[rta-geometry] 4",sample)!=null ||
                   DisplayUpdate("[rta-tone] 109",sample) is not {Tone:109} ||
                   DisplayUpdate("[rta-tone] 70",sample)!=null || DisplayUpdate("[rta-tone] 16",sample)!=null)return 19;
                if(DisplayUpdate("[rta-api] 2",sample) is not {GraphicsApi:2} ||
                   DisplayUpdate("[rta-api] 3",sample)!=null)return 18;
                if(RendererFlags(17,false)!=(17|NativeMode) || RendererFlags(17|NativeMode,true)!=17 ||
                   DisplayUpdate("[rta-visual] 65535",sample) is not {Visual:131071} ||
                   DisplayUpdate("[rta-visual] 65536",sample) is not {Visual:NativeMode} ||
                   DisplayUpdate("[rta-visual] 2147483647",sample) is not {Visual:VisualMask} ||
                   DisplayUpdate("[rta-visual] 2147483648",sample)!=null)return 11;
                foreach(int i in new[]{0,1,2,4,7,5,8,6}){
                    form.ShowPage(i);
                    if(i==2){
                        var b=form.bindings["cross"];
                        string original=b.Text;
                        bool SendScan(int scan){
                            var msg=Message.Create(b.Handle,0x100,IntPtr.Zero,(IntPtr)(scan<<16));
                            return form.PreFilterMessage(ref msg);
                        }
                        b.PerformClick();
                        if(!SendScan(63)||b.Text!="F5")return 5;
                        b.PerformClick();
                        if(!SendScan(66)||b.Text!="F8")return 5;
                        b.PerformClick();
                        if(!SendScan(59)||form.recording!=b||!SendScan(16)||b.Text!="Q")return 5;
                        form.BeginCapture(b,true);
                        if(!SendScan(0x11c)||b.Text!="Q, Keypad Enter")return 6;
                        b.PerformClick();form.EndCapture();
                        if(b.Text!="Q, Keypad Enter")return 7;
                        b.Text=original;
                    }
                    if(i==1){
                        form.height.SelectedIndex=Array.IndexOf(resolutions,(3840,2160));
                        for(int a=0;a<ratios.Length;a++){
                            form.aspect.SelectedIndex=a;
                            if(form.height.Text!="3840 \u00D7 2160")return 4;
                        }
                        form.aspect.SelectedIndex=1;
                    }
                    void CheckEdges(){
                        foreach(var panel in new[]{form.page,form.actionsBar}){
                            var controls=panel.Controls.Cast<Control>().Where(c=>c.Visible).ToArray();
                            foreach(var field in controls.Where(c=>c is ComboBox or TextBox or Button))
                                if(field.Left<0 || field.Right>panel.ClientSize.Width ||
                                   controls.Any(c=>c!=field && c.Bounds.IntersectsWith(field.Bounds)))
                                    throw new InvalidOperationException($"Overlapping field on page {i} at {field.Location}");
                        }
                    }
                    void CheckRepaint(){
                        int invalidations=0;
                        void Count(object? sender,InvalidateEventArgs e)=>invalidations++;
                        var icons=form.actionsBar.Controls.OfType<BrassCombo>().FirstOrDefault();
                        if(icons!=null)icons.Invalidated+=Count;
                        form.redraw();
                        if(icons!=null)icons.Invalidated-=Count;
                        if(invalidations!=0)throw new InvalidOperationException("Animation repainted the icon selector.");
                        var frame=(Bitmap)form.BackgroundImage!;
                        foreach(var box in form.page.Controls.OfType<BrassCheck>().Where(c=>c.Visible)){
                            using var image=new Bitmap(box.Width,box.Height);
                            box.DrawToBitmap(image,box.ClientRectangle);
                            var origin=form.PointToClient(box.PointToScreen(Point.Empty));
                            for(int x=box.Width/3;x<box.Width;x+=11){
                                if(origin.Y+1>=frame.Height)continue;
                                if(image.GetPixel(x,1)!=frame.GetPixel(origin.X+x,origin.Y+1))
                                    throw new InvalidOperationException("Incorrect background on "+box.Text);
                            }
                        }
                    }
                    CheckRepaint();
                    if(form.optionsOpen){
                        foreach(var combo in form.page.Controls.OfType<BrassCombo>().Where(c=>c.Visible)){
                            combo.Refresh();
                            combo.Invalidate();
                            combo.Update();
                        }
                        CheckEdges();
                        if(form.categories.Count(b=>b.Visible)!=6 || !form.actionsBar.Visible)return 15;
                        form.rail.MoveTo(int.MaxValue);
                        CheckRepaint();
                        if(form.page.Controls.Cast<Control>().Any(c=>c.Bottom+form.page.Top>form.viewport.Height))return 16;
                        form.rail.MoveTo(0);
                    }
                    Application.DoEvents();
                    using var shot=new Bitmap(form.Width,form.Height);
                    form.DrawToBitmap(shot,form.Bounds with { X=0,Y=0 });
                    shot.Save(Path.Combine(checkFolder,$"screen-{i}.png"));
                    if(i==1 && !form.page.Controls.OfType<ComboBox>().Any(c=>c.Visible && c.Items.Contains("Uncapped")))return 17;
                    if(i==5){
                        var choices=form.page.Controls.OfType<ComboBox>();
                        if(choices.Any(c=>c.Items.Contains("Reborn Renderer")) ||
                           !choices.Any(c=>c.Visible && c.Items.Contains("UI scale: 150%")) ||
                           !choices.Any(c=>c.Visible && c.Items.Contains("Geometry smoothing: High")))return 17;
                    }
                    if(i==6){
                        for(int theme=0;theme<namesOfThemes.Length;theme++){
                            foreach(bool visible in new[]{false,true}){
                                form.settings=form.settings with{ShowCharacters=visible};
                                form.DisposePainting();
                                form.SetScene(theme);
                                form.ShowPage(6);
                                if(!form.page.Controls.OfType<Button>().Any(b=>b.Text==namesOfThemes[theme] && b.BackColor==gold))return 11;
                                form.DrawToBitmap(shot,form.Bounds with {X=0,Y=0});
                                shot.Save(Path.Combine(checkFolder,$"theme-{theme}-{visible}.png"));
                                if(visible){
                                    form.ShowPage(0);
                                    form.DrawToBitmap(shot,form.Bounds with {X=0,Y=0});
                                    shot.Save(Path.Combine(checkFolder,$"play-{theme}.png"));
                                }
                            }
                        }
                    }
                }
                return form.Ready() ? 0:1;
            }
            form.Shown+=async (_,_)=>{form.WarmTabs();await form.StartLauncher(args);};
            Application.Run(form);
            return 0;
        }catch(Exception e){if(args.Contains("--check")) File.WriteAllText(Path.Combine(checkFolder,"check-error.log"),e.ToString());else MessageBox.Show(e.Message,"Champions");return 1;}
    }
    T Add<T>(Control parent,T c,int x,int y,int w,int h,string text="") where T:Control{
        int D(int v)=>(int)Math.Round(v*DeviceDpi/96d);
        if(c is ComboBox list){
            list.FlatStyle=FlatStyle.Flat;
            list.BackColor=slate;
            list.ForeColor=Color.Wheat;
            if(list.DrawMode==DrawMode.Normal){
                list.DrawMode=DrawMode.OwnerDrawFixed;
                list.ItemHeight=Font.Height+4;
                list.DrawItem+=(_,e)=>{
                    if(e.Index<0 || e.Index>=list.Items.Count)return;
                    bool highlight=e.State.HasFlag(DrawItemState.Selected) && !e.State.HasFlag(DrawItemState.ComboBoxEdit);
                    using var fill=new SolidBrush(highlight?Color.FromArgb(105,28,25):slate);
                    e.Graphics.FillRectangle(fill,e.Bounds);
                    TextRenderer.DrawText(e.Graphics,list.GetItemText(list.Items[e.Index]),list.Font,e.Bounds,
                        list.Enabled?Color.Wheat:Color.Silver,TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine|
                        TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix);
                    e.DrawFocusRectangle();
                };
            }
        }
        if(c is Label)c.BackColor=Color.Transparent;
        c.SetBounds(D(x),D(y),D(w),D(h)); c.Text=text;parent.Controls.Add(c);return c;
    }
    Label TextAt(Control parent,int x,int y,int w,string text,int size=10,bool accent=false,int labelHeight=30)=>
        Add(parent,new Label{UseMnemonic=false,TextAlign=size>=15?ContentAlignment.MiddleLeft:ContentAlignment.TopLeft,Font=new Font(accent && size>=11?"Georgia":"Segoe UI",size,accent?FontStyle.Bold:FontStyle.Regular),ForeColor=accent?gold:ForeColor,AutoEllipsis=true},x,y,w,labelHeight,text);
    Button Btn(Control parent,int x,int y,int w,string name,Action fn,bool accent=false){
        var b=Add(parent,new MenuButton{Font=new Font("Georgia",parent==this?9.5f:10,FontStyle.Bold),FlatStyle=FlatStyle.Flat,BackColor=accent?gold:slate,ForeColor=accent?ink:Color.White,Cursor=Cursors.Hand},x,y,w,38,name);
        b.Click+=(_,_)=>{try{fn();}catch(Exception e){Error(e);}};return b;
    }
    void Error(Exception e)=>MessageBox.Show(this,e.Message,"Champions",MessageBoxButtons.OK,MessageBoxIcon.Warning);
    void Choice(ComboBox c,int x,int y,int w,string[] options,int index,Control? host=null){
        Add(host??page,c,x,y,w,32);c.DropDownStyle=ComboBoxStyle.DropDownList;
        c.Items.Clear(); c.Items.AddRange(options); c.SelectedIndex=Math.Clamp(index,0,options.Length-1);
    }
    bool Ready()=>profile!=null&&Unchanged(verified,iso)&&File.Exists(exe)&&File.Exists(Path.Combine(engine,@"tools\portable\python\python.exe"));
    Settings settings=new();
    Champions(){
        Text="Champions Reborn"+suffix; Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        Font=new Font("Segoe UI",10);BackColor=ink;ForeColor=Color.FromArgb(237,230,217);StartPosition=FormStartPosition.CenterScreen;
        int extra=Math.Clamp(Screen.FromControl(this).WorkingArea.Height*96/DeviceDpi-662,0,100);
        FormBorderStyle=FormBorderStyle.FixedSingle;MaximizeBox=false;ClientSize=new Size(810*DeviceDpi/96,(610+extra)*DeviceDpi/96);
        AutoScaleMode=AutoScaleMode.None;
        if(File.Exists(prefs)) settings=JsonSerializer.Deserialize<Settings>(File.ReadAllText(prefs))??new();
        // Migrate the renderer bit in memory. Persist it with the next normal save.
        settings=settings with{Visual=VisualFlags(settings)|NativeMode,NativeMesh=false};
        RestoreProfile();
        RestoreCampaign();
        DoubleBuffered=true;
        tabs.Add(0,activeView);
        scene=StartupScene(settings);
        StartScene();
        Btn(this,30,68+extra,112,"Play",()=>ShowPage(0)).Tag=0;
        Btn(this,150,68+extra,112,"Options",()=>ShowPage(lastOption)).Tag=3;
        Btn(this,270,68+extra,112,"Themes",()=>ShowPage(6)).Tag=6;
        Add(this,new Label{Font=new Font("Segoe UI",10,FontStyle.Bold),ForeColor=gold,
            TextAlign=ContentAlignment.MiddleCenter},386,65+extra,123,44,"RecompEngine\n"+LocalTag(home));
        foreach(var (id,title) in new[]{(1,"Display"),(2,"Controls"),(4,"Online"),(7,"Gameplay"),(5,"Visuals"),(8,"Import")}){
            var category=Btn(this,30+categories.Count*125,126+extra,120,title,()=>ShowPage(id));
            category.Tag=id;
            categories.Add(category);
        }
        viewport.BackColor=Color.Transparent;
        Add(this,viewport,30,122+extra,752,425);
        Add(viewport,page,0,0,752,425);
        Add(this,rail,775,178+extra,14,308);
        Add(this,actionsBar,30,499+extra,748,43);
        rail.Scrolled=value=>page.Top=-value;

        Application.AddMessageFilter(this);
        Disposed+=(_,_)=>Application.RemoveMessageFilter(this);
        Add(this,status,30,558+extra,750,44);status.ForeColor=gold;
        FormClosing+=(_,e)=>{if(busy){e.Cancel=true;status.Text="Wait for the build or close the game first.";}};
        if(!resolutions.Contains((settings.WidthPx,settings.HeightPx))){
            var row=sizes[Math.Clamp(settings.Aspect,0,sizes.Length-1)];
            var old=row[Math.Clamp(settings.Height,0,row.Length-1)];
            settings=settings with{WidthPx=old.W,HeightPx=old.H};
        }
        ShowPage(0);
    }
    // Keep one control tree per tab, owned and disposed by the form.
    sealed class TabView {
        public readonly GlassPanel Body=new(){BackColor=Color.Transparent,Visible=false};
        public readonly GlassPanel Actions=new(){BackColor=Color.Transparent,Visible=false};
        public readonly Dictionary<string,Button> Bindings=new();
        public object? Source;
        public readonly List<Action> Restore=new();
        public void Remember(){
            foreach(Control c in Body.Controls.Cast<Control>().Concat(Actions.Controls.Cast<Control>())){
                if(c is ComboBox list){
                    int index=list.SelectedIndex;
                    Restore.Add(()=>{if(list.SelectedIndex!=index)list.SelectedIndex=index;});
                }else if(c is CheckBox check){
                    bool value=check.Checked;
                    Restore.Add(()=>check.Checked=value);
                }else if(c is TextBox || c is Button button && Bindings.ContainsValue(button)){
                    string value=c.Text;
                    Restore.Add(()=>{if(c.Text!=value)c.Text=value;});
                }
            }
        }
    }
    readonly Dictionary<int,TabView> tabs=new();
    TabView activeView=new();
    Panel page=>activeView.Body;
    GlassPanel actionsBar=>activeView.Actions;
    Dictionary<string,Button> bindings=>activeView.Bindings;
    bool switching;
    void ShowPage(int n){
        switching=true;
        SuspendLayout();
        viewport.SuspendLayout();
        try{SwitchTab(n);}
        finally{
            viewport.ResumeLayout(false);
            ResumeLayout(false);
            switching=false;
        }
    }
    TabView ViewFor(int n){
        if(tabs.TryGetValue(n,out var view))return view;
        view=new TabView();
        Add(viewport,view.Body,0,0,752,425);
        Controls.Add(view.Actions);
        view.Actions.Bounds=tabs[0].Actions.Bounds;
        tabs.Add(n,view);
        return view;
    }
    // Construct the hidden panels on the UI thread. Yield between groups
    // of native handles so input and painting take priority.
    IEnumerable<Control> PrepareTabs(){
        foreach(int n in new[]{1,5,2,4,7,8}){
            if(tabs.ContainsKey(n))continue;
            var previousView=activeView;
            var view=ViewFor(n);
            try{
                activeView=view;
                Populate(n);
            }catch(Exception e) when(e is IOException or UnauthorizedAccessException){
                // Locked settings can be retried when the page is opened.
                continue;
            }finally{activeView=previousView;}
            foreach(var control in view.Body.Controls.Cast<Control>().Concat(view.Actions.Controls.Cast<Control>()).ToArray())
                yield return control;
        }
    }
    void WarmTabs(){
        var pending=PrepareTabs().GetEnumerator();
        var timer=new System.Windows.Forms.Timer{Interval=16};
        timer.Tick+=(_,_)=>{
            if(busy || switching || WindowState!=FormWindowState.Normal)return;
            var slice=Stopwatch.StartNew();
            do{
                if(!pending.MoveNext()){
                    timer.Stop();
                    pending.Dispose();
                    return;
                }
                var c=pending.Current;
                if(!c.IsDisposed && !c.IsHandleCreated)_=c.Handle;
            }while(slice.ElapsedMilliseconds<5);
        };
        Disposed+=(_,_)=>{timer.Dispose();pending.Dispose();};
        timer.Start();
    }
    void SwitchTab(int n){
        EndCapture();
        bool wasOptions=optionsOpen;
        bool wasThemes=onThemes;
        bool hadStatus=!string.IsNullOrWhiteSpace(status.Text);
        page.Visible=actionsBar.Visible=false;
        onThemes=n==6;
        optionsOpen=n is 1 or 2 or 4 or 5 or 7 or 8;
        if(optionsOpen)lastOption=n;
        int D(int v)=>(int)Math.Round(v*DeviceDpi/96d);
        viewport.SetBounds(D(30),status.Top-D(optionsOpen?380:436),D(optionsOpen?745:752),D(optionsOpen?308:425));
        activeView=ViewFor(n);
        page.Top=0;
        rail.Visible=false;
        foreach(var tab in Controls.OfType<Button>()){
            bool sub=categories.Contains(tab);
            if(sub)tab.Visible=optionsOpen;
            bool active=Equals(tab.Tag,sub?n:optionsOpen?3:n);
            tab.ForeColor=active?gold:Color.Gainsboro;
            tab.BackColor=active?Color.FromArgb(105,28,25):Color.FromArgb(34,28,26);
            tab.FlatAppearance.BorderColor=active?gold:Color.FromArgb(105,81,54);
        }
        status.Text="";
        Populate(n);
        if(n==0 && !Ready())status.Text=instance==1?"Choose your Return To Arms ISO, then select Build.":"Build this ISO in the first launcher, then reopen this window.";
        if(wasOptions!=optionsOpen || wasThemes!=onThemes || hadStatus || status.Text.Length!=0)redraw();
        page.Visible=true;
        actionsBar.Visible=optionsOpen;
        if(optionsOpen){
            int content=page.Controls.Cast<Control>().Max(c=>c.Bottom)+D(10);
            rail.Configure(content,viewport.Height);
            rail.Visible=rail.Maximum>0;
        }
    }
    // Only rebuild when inputs used by this particular page have changed.
    object PageSource(int n)=>n switch {
        0=>(DeviceDpi,iso,profile,Ready(),conIso,campaign,language,File.Exists(conIso),File.Exists(iso),File.Exists(exe),File.Exists(automatic)),
        1=>(DeviceDpi,settings.Aspect,settings.WidthPx,settings.HeightPx,settings.Scale,DisplayMode(settings),settings.ShowFps,settings.RenderHz),
        2=>(DeviceDpi,settings.Pad,File.GetLastWriteTimeUtc(keys)),
        4=>(DeviceDpi,settings.ProfileName,settings.ChatPad,settings.ConfirmCampaignDownloads,File.GetLastWriteTimeUtc(keys)),
        5=>(DeviceDpi,VisualFlags(settings),ToneLevels(settings),settings.ShadowQuality,settings.Geometry,settings.GraphicsApi,settings.FullContent),
        7=>(DeviceDpi,settings.GroundDetails,settings.LootBeams),
        8=>(DeviceDpi,profile,iso,Ready()),
        6=>(DeviceDpi,scene,settings.ShowCharacters,settings.ShuffleThemes),
        _=>throw new ArgumentOutOfRangeException(nameof(n))
    };
    void Populate(int n){
        var source=PageSource(n);
        if(Equals(activeView.Source,source)){
            // Match the previous discard-on-navigation behavior.
            foreach(var restore in activeView.Restore)restore();
        }else{
            activeView.Source=null;
            activeView.Restore.Clear();
            page.SuspendLayout();
            actionsBar.SuspendLayout();
            try{
                BuildPage(n);
                if(n is 1 or 2 or 4 or 5 or 7)activeView.Remember();
                activeView.Source=source;
            }finally{
                page.ResumeLayout(false);
                actionsBar.ResumeLayout(false);
            }
        }
    }
    void BuildPage(int n){
        foreach(Control c in actionsBar.Controls.Cast<Control>().ToArray())c.Dispose();
        foreach(Control child in page.Controls.Cast<Control>().ToArray()){
            page.Controls.Remove(child);
            if(child!=height&&child!=aspect&&child!=scale&&!pads.Contains(child))child.Dispose();
        }
        if(n==0){
            DiscControls();
        }else if(n==1){
            TextAt(page,0,8,700,"Display",15,true);
            TextAt(page,0,69,230,"Aspect ratio",11,true);
            TextAt(page,250,69,230,"Window resolution",11,true);
            TextAt(page,500,69,245,"Internal resolution",11,true);
            Choice(height,250,103,225,resolutions.Select(p=>$"{p.W} \u00D7 {p.H}").ToArray(),Array.IndexOf(resolutions,(settings.WidthPx,settings.HeightPx)));
            Choice(aspect,0,103,225,ratios,settings.Aspect);
            Choice(scale,500,103,225,["1\u00D7   Original","2\u00D7","3\u00D7","4\u00D7"],settings.Scale);
            var windowMode=new BrassCombo();
            TextAt(page,0,166,220,"Display mode",11,true);
            Choice(windowMode,227,163,225,["Fullscreen","Borderless Fullscreen","Borderless Windowed","Windowed"],Array.IndexOf(WindowModes,DisplayMode(settings)));
            var fps=Add(page,new BrassCheck(),500,166,225,34,"FPS Counter");
            fps.Checked=settings.ShowFps;
            var rate=new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList};
            int selected=Math.Max(0,Array.IndexOf(RenderRates,settings.RenderHz));
            TextAt(page,0,205,220,"Frame rate",11,true);
            Choice(rate,227,202,225,RenderRates.Select(hz=>hz==0?"Original timing":hz==-1?"Uncapped":$"{hz} FPS").ToArray(),selected);
            TextAt(page,465,205,263,"Restart required",10,true);
            TextAt(page,0,244,738,"Aspect ratio shapes the picture inside the window. Black bars fill unused space.");
            Hint(height,"Set the size of the game window in pixels.");
            Hint(scale,"Higher resolutions sharpen the 3D scene and use more GPU power.");
            Hint(aspect,"Choose the shape of the game picture inside the window.");
            Hint(windowMode,"Choose a framed window, a borderless window or fullscreen.");
            Hint(rate,"Higher targets smooth motion and require more GPU power. Restart to apply.");
            Hint(fps,"Show frames per second in the corner of the game.");
            TextAt(actionsBar,0,8,720,"Changes save automatically for the next launch.",10,true);
            void StoreDisplay(object? sender,EventArgs e){
                try{Save(WithMode(settings,WindowModes[windowMode.SelectedIndex]) with{Aspect=aspect.SelectedIndex,ShowFps=fps.Checked,RenderHz=RenderRates[rate.SelectedIndex],WidthPx=resolutions[height.SelectedIndex].W,HeightPx=resolutions[height.SelectedIndex].H,Scale=scale.SelectedIndex});}
                catch(Exception ex){Error(ex);}
            }
            // The three display selectors are reused across page rebuilds.
            foreach(var box in new ComboBox[]{height,aspect,scale,windowMode,rate})
                box.SelectionChangeCommitted+=StoreDisplay;
            windowMode.Disposed+=(_,_)=>{
                foreach(var box in new ComboBox[]{height,aspect,scale})box.SelectionChangeCommitted-=StoreDisplay;
            };
            fps.Click+=StoreDisplay;
        }else if(n==2) ControlsPage();
        else if(n==4) OnlinePage();
        else if(n==5) VisualPage();
        else if(n==6) ThemePage();
        else if(n==7) GameplayPage();
        else if(n==8) ImportPage();
        if(n is 1 or 2 or 4 or 5 or 7 or 8){
            foreach(Control child in page.Controls){
                child.Enter-=RevealSetting;
                child.Enter+=RevealSetting;
            }
        }
    }
    void RevealSetting(object? sender,EventArgs e){
        if(!optionsOpen || sender is not Control c)return;
        if(c.Top<rail.Value)rail.MoveTo(c.Top);
        else if(c.Bottom>rail.Value+viewport.Height)rail.MoveTo(c.Bottom-viewport.Height+4);
    }
    static readonly int[] RenderRates=[0,90,120,144,165,240,-1];
    static Settings? DisplayUpdate(string message,Settings current){
        var parts=message.Split(' ',3);
        if(parts.Length>=2 && int.TryParse(parts[1],out int value)){
            if(parts[0]=="[rta-loot-beams]" && parts.Length==2 && value is 0 or 1)
                return current with{LootBeams=value==1};
            if(parts[0]=="[rta-ground-details]" && parts.Length==2 && value is 0 or 1)
                return current with{GroundDetails=value==1};
            if(parts[0]=="[rta-fps]" && parts.Length==2 && value is 0 or 1)
                return current with{ShowFps=value==1};
            if(parts[0]=="[rta-hz]" && parts.Length==2 && RenderRates.Contains(value))
                return current with{RenderHz=value};
            if(parts[0]=="[rta-shadow-quality]" && parts.Length==2 && value is >=1 and <=3)
                return current with{ShadowQuality=value};
            if(parts[0]=="[rta-geometry]" && parts.Length==2 && value is >=0 and <=3)
                return current with{Geometry=value};
            if(parts[0]=="[rta-tone]" && parts.Length==2 && ValidTone(value))
                return current with{Tone=value};
            if(parts[0]=="[rta-api]" && parts.Length==2 && value is >=0 and <=2)
                return current with{GraphicsApi=value};
            if(parts[0]=="[rta-visual]" && parts.Length==2 && value is >=0 and <=VisualMask)
                return current with{Visual=value|NativeMode,NativeMesh=false};
            if(parts[0]=="[rta-confirm-campaign]" && parts.Length==2 && value is 0 or 1)
                return current with{ConfirmCampaignDownloads=value==1};
            if(parts[0]=="[rta-online]" && parts.Length==3 && value is >=0 and <=8 && OnlineRoom.ValidName(parts[2]))
                return current with{ChatPad=value,ProfileName=parts[2]};
            if(parts[0]=="[rta-scale]" && value is >=1 and <=4)return current with{Scale=value-1};
            if(parts[0]=="[rta-full]" && parts.Length==2 && value is >=0 and <=3)return WithMode(current,value);
        }
        var fields=message.Split(' ');
        if(fields.Length!=5 || fields[0]!="[rta-display]" ||
           !int.TryParse(fields[1],out int mode) || (uint)mode>=resolutions.Length ||
           !int.TryParse(fields[2],out int aspectId) || (uint)aspectId>=ratios.Length ||
           !int.TryParse(fields[3],out int factor) || factor<1 || factor>4 || fields[4] is not ("0" or "1" or "2" or "3"))return null;
        return WithMode(current,fields[4][0]-'0') with{WidthPx=resolutions[mode].W,HeightPx=resolutions[mode].H,
            Aspect=aspectId,Scale=factor-1};
    }
    void Save(Settings s){
        File.WriteAllText(prefs+".tmp",JsonSerializer.Serialize(s));File.Move(prefs+".tmp",prefs,true);
        settings=s;status.Text="Settings saved for the next launch.";
    }
    // Physical Windows scan codes match the game's US-layout key names.
    static string? KeyName(int sc) => sc switch {
        >=2 and <=11 => "1234567890"[sc-2].ToString(),
        >=16 and <=25 => "QWERTYUIOP"[sc-16].ToString(),
        >=30 and <=38 => "ASDFGHJKL"[sc-30].ToString(),
        >=44 and <=50 => "ZXCVBNM"[sc-44].ToString(),
        >=59 and <=68 => "F"+(sc-58), 87=>"F11",88=>"F12",
        1=>"Esc",12=>"Minus",13=>"Plus",14=>"Backspace",15=>"Tab",28=>"Enter",
        29=>"Left Ctrl",39=>"Semicolon",42=>"Left Shift",51=>"Comma",52=>"Period",
        54=>"Right Shift",56=>"Left Alt",57=>"Space",58=>"CapsLock",
        0x11c=>"Keypad Enter",0x11d=>"Right Ctrl",0x138=>"Right Alt",
        0x147=>"Home",0x148=>"Up",0x149=>"PageUp",0x14b=>"Left",0x14d=>"Right",
        0x14f=>"End",0x150=>"Down",0x151=>"PageDown",0x152=>"Insert",0x153=>"Delete",
        >=71 and <=82 when sc!=74 && sc!=78 => "Keypad "+"789 456 1230"[sc-71],
        _=>null
    };
    void BeginCapture(Button b,bool add){
        EndCapture();
        b.Focus();
        previous=b.Text;append=add;recording=b;
        b.BackColor=gold;b.ForeColor=ink;b.Text="Press a key\u2026";
        status.Text="Press a key or use a mouse button or wheel over the highlighted button. Click elsewhere to cancel.";

    }
    void EndCapture(string? value=null){
        if(recording is not Button b)return;

        recording=null;
        if(value!=null && append && previous!="" && previous!="none")
            value=string.Join(", ",previous.Split(',',StringSplitOptions.TrimEntries).Append(value).Distinct(StringComparer.OrdinalIgnoreCase));
        b.Text=value??previous;b.BackColor=slate;b.ForeColor=Color.White;
        status.Text=value==null?"":"Apply to save your changes.";
    }
    protected override void OnDeactivate(EventArgs e){EndCapture();base.OnDeactivate(e);}
    protected override bool ProcessCmdKey(ref Message msg,Keys keyData){
        if(ActiveControl is Button b && bindings.ContainsValue(b) &&
           (keyData is Keys.Enter or Keys.Space or Keys.Tab) && (msg.LParam.ToInt64() & (1L<<30))!=0)return true;
        if(optionsOpen && recording==null && (keyData is Keys.PageDown or Keys.PageUp) &&
           !page.Controls.OfType<ComboBox>().Any(c=>c.DroppedDown)){
            rail.MoveTo(rail.Value+(keyData==Keys.PageDown?viewport.Height:-viewport.Height));
            return true;
        }
        return base.ProcessCmdKey(ref msg,keyData);
    }
    public bool PreFilterMessage(ref Message m){
        if(m.Msg==0x20a && recording==null && optionsOpen && Visible &&
           (viewport.Bounds.Contains(PointToClient(MousePosition)) || rail.Bounds.Contains(PointToClient(MousePosition))) &&
           Control.FromHandle(m.HWnd)?.FindForm()==this && !page.Controls.OfType<ComboBox>().Any(c=>c.DroppedDown)){
            rail.MoveTo(rail.Value-(short)(m.WParam.ToInt64()>>16)*DeviceDpi/192);
            return true;
        }
        if(recording is not Button b)return false;
        if(m.Msg is 0x100 or 0x104){ // WM_KEYDOWN / WM_SYSKEYDOWN, before Tab and Enter navigation
            if((m.LParam.ToInt64() & (1L<<30))!=0)return true;
            var key=KeyName((int)(m.LParam.ToInt64()>>16)&511);
            if(key is null or "F1" or "F2" or "F9" or "F11")
                status.Text="That key is reserved or unsupported. Try another key or click away to cancel.";
            else EndCapture(key);
            return true;
        }
        string? mouse=m.Msg switch {
            0x201 or 0x203=>"Left Mouse",0x204 or 0x206=>"Right Mouse",0x207 or 0x209=>"Middle Mouse",
            0x20b or 0x20d=>(m.WParam.ToInt64()>>16)==1?"Mouse X1":"Mouse X2",
            0x20a=>(short)(m.WParam.ToInt64()>>16)>0?"Wheel Up":"Wheel Down",_=>null
        };
        if(mouse==null)return false;
        if(!b.ClientRectangle.Contains(b.PointToClient(Cursor.Position))){EndCapture();return false;}
        EndCapture(mouse);
        return true;
    }
    void BindingFields(bool online){
        bindings.Clear();
        var map=new Dictionary<string,string>(defaults);
        if(File.Exists(keys))foreach(var l in File.ReadLines(keys)){
            var f=l.Split('=',2);if(f.Length==2&&map.ContainsKey(f[0].Trim()))map[f[0].Trim()]=f[1].Trim();
        }
        int i=0;
        foreach(var (name,value) in map){
            if((name=="chat")!=online)continue;
            int x=i/9*246,y=online?152:36+i%9*30;
            TextAt(page,x,y,74,online?"Chat key":name.Replace('_',' '),9,labelHeight:26);
            var b=bindings[name]=Add(page,new MenuButton{Font=new Font("Segoe UI",9),FlatStyle=FlatStyle.Flat,
                AutoEllipsis=true,UseMnemonic=false,Cursor=Cursors.Hand,BackColor=slate,ForeColor=Color.White},x+79,y,159,28,value);
            b.FlatAppearance.BorderColor=Color.FromArgb(130,99,66);
            b.Click+=(_,_)=>BeginCapture(b,false);
            b.MouseDown+=(_,e)=>{
                if(e.Button==MouseButtons.Right)BeginCapture(b,true);
                if(e.Button==MouseButtons.Middle){b.Text="none";status.Text="Apply to save your changes.";}
            };
            i++;
        }
    }
    void SaveBindings(){
            var lines=File.Exists(keys)?File.ReadAllLines(keys).ToList():new List<string>();
            foreach(var (k,t) in bindings){
                lines.RemoveAll(l=>l.Split('=')[0].Trim()==k);
                lines.Add(k+" = "+(t.Text.Trim()==""?"none":t.Text.Trim()));
            }
            File.WriteAllLines(keys+".tmp",lines);File.Move(keys+".tmp",keys,true);
    }
    const int NativeMode=GameLink.RebornRenderer, VisualMask=int.MaxValue;
    static bool ValidTone(int value)=>value is >=0 and <=15 || (value is >=64 and <=109 && (value&7)<=5);
    static int ToneLevels(Settings s){
        if(!ValidTone(s.Tone))return (VisualFlags(s)>>3)&1;
        // Bit 6 marks three-bit fields. Older profiles packed two bits per setting.
        return s.Tone<16 ? (s.Tone&3)|((s.Tone>>2)<<3) : s.Tone-64;
    }
    static bool DevOriginal=>Environment.GetEnvironmentVariable("CHAMPIONS_DEV_ORIGINAL")=="1";
    static int RendererFlags(int flags,bool original)=>original?flags&~NativeMode:flags|NativeMode;
    static int VisualFlags(Settings s){
        if(s.Visual is >=0 and <=VisualMask)return s.Visual;
        if(s.NativeMesh)return 17;
        string keys=Path.Combine(saveRoot,"keys.ini");
        if(File.Exists(keys)){
            foreach(var line in File.ReadLines(keys)){
                var pair=line.Split('#')[0].Split('=',2);
                if(pair.Length==2 && pair[0].Trim()=="look" && pair[1].Trim() is "crisp" or "soft" or "sharp")return 0;
            }
        }
        return 16;
    }
    static void Hint(Control control,string description){
        var tip=new ToolTip{ShowAlways=true,AutoPopDelay=10000};
        tip.SetToolTip(control,description);
        control.AccessibleDescription=description;
        control.Disposed+=(_,_)=>tip.Dispose();
    }
    void VisualPage(){
        TextAt(page,0,4,137,"Graphics API",12,true);
        var api=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},145,1,210,32);
        TextAt(page,367,5,340,"Restart required",10,true);
        api.Items.AddRange(["Automatic","Vulkan","Direct3D 12"]);
        api.SelectedIndex=settings.GraphicsApi is >=0 and <=2?settings.GraphicsApi:0;
        int flags=VisualFlags(settings);
        ComboBox Choice(string label,int x,int width,string[] choices,int value){
            TextAt(page,x,35,width,label,labelHeight:21);
            var box=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},x,60,width,30);
            box.Items.AddRange(choices);
            box.SelectedIndex=value;
            return box;
        }
        var quality=Choice("Effects quality",0,220,["High","Low"],(flags&32768)!=0?1:0);
        var lighting=Choice("Lighting",245,220,["Original","Enhanced","Dynamic"],(flags&2048)!=0?2:flags>>1&1);
        int shadowLevel=settings.ShadowQuality is >=1 and <=3?settings.ShadowQuality:2;
        var shadows=Choice("Shadows",490,220,["Original","Low","Medium","High"],(flags&(4096|262144))!=0?shadowLevel:0);
        var tone=ToneLevels(settings);
        ComboBox Level(string label,int x,int value){
            var box=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},x,93,343,28);
            foreach(var level in new[]{"Off","Level 1","Level 2","Level 3","Level 4","Level 5"})box.Items.Add(label+": "+level);
            box.SelectedIndex=value;
            return box;
        }
        var boost=Level("Color Boost Level",0,tone&7);
        var contrast=Level("Contrast Level",367,tone>>3);
        (int flag,string label)[] options=[
            (16,"Anti-aliasing"),(131072,"Anisotropic filtering"),
            (32,"HD texture packs (restart)"),
            (64,"Ambient Occlusion"),(128,"Soft bloom"),(8192,"Reflections"),(256,"Distance haze"),
            (1024,"Dynamic Animations")];
        var checks=new Dictionary<int,CheckBox>();
        for(int i=0;i<options.Length;i++){
            var (flag,label)=options[i];
            var box=Add(page,new BrassCheck(),(i%2)*367,121+(i/2)*25,360,25,label);
            box.Checked=(flags&flag)!=0;
            checks[flag]=box;
        }
        void NativeCheck(int flag,int x,int width,string label){
            var box=Add(page,new BrassCheck(),x,221,width,25,label);
            box.Checked=(flags&flag)!=0;
            checks[flag]=box;
        }
        NativeCheck(1<<26,0,177,"Normal mapping");
        NativeCheck(1<<27,177,190,"PBR materials");
        NativeCheck(1<<29,367,161,"HD UI textures");
        NativeCheck(1<<30,528,200,"Enhanced water");
        var zoom=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},0,249,182,28);
        zoom.Items.AddRange(["UI scale: 100%","UI scale: 110%","UI scale: 125%","UI scale: 150%","UI scale: 75%","UI scale: 90%"]);
        zoom.SelectedIndex=((flags>>23)&7)%6;
        var filter=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},197,249,200,28);
        filter.Items.AddRange(["UI quality: Original","UI quality: Enhanced","UI quality: HD"]);
        filter.SelectedIndex=((flags>>21)&3)==3?2:(flags>>19)&1;
        var geometry=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList},412,249,298,28);
        foreach(var value in new[]{"Off","Low","Medium","High"})geometry.Items.Add("Geometry smoothing: "+value);
        geometry.SelectedIndex=settings.Geometry is >=0 and <=3?settings.Geometry:0;
        var full=Add(page,new BrassCheck(),0,278,485,25,"Cache large textures on rebuild (requires 10 GiB free)");
        full.Checked=settings.FullContent;
        foreach(var (flag,box) in checks)Hint(box,flag switch{
            16=>"Smooth jagged edges on characters and scenery.",
            32=>"Load installed HD texture packs next time the game starts.",
            64=>"Add soft shadows in corners and where objects meet.",
            128=>"Add a soft glow around bright lights.",
            256=>"Soften distant scenery with mist.",
            1024=>"Adjust feet to uneven ground and animate tails on supported characters.",
            8192=>"Reflect visible scenery on glossy surfaces and supported water.",
            131072=>"Keep ground textures sharp when viewed at an angle.",
            67108864=>"Show small bumps as light moves across textured surfaces.",
            134217728=>"Give rough and metallic surfaces different highlights.",
            536870912=>"Use installed replacement artwork for menus and the HUD.",
            1073741824=>"Add water refraction and shoreline effects where supported.",
            _=>box.Text
        });
        checks[32].ForeColor=gold;
        Hint(api,"Automatic chooses a graphics backend for your device. Restart to switch.");
        Hint(quality,"Low reduces the cost of reflections, shadows and other effects.");
        Hint(lighting,"Enhanced adjusts world lighting. Dynamic adds nearby lights.");
        Hint(shadows,"Higher settings show detailed shadows farther from the camera.");
        Hint(boost,"Each level increases color saturation by 10%.");
        Hint(contrast,"Each level increases contrast by 10%.");
        Hint(zoom,"Resize supported menus and HUD elements.");
        Hint(filter,"Sharpen text, icons and panels at display resolution.");
        Hint(geometry,"Round out character outlines in close-ups. Higher levels draw more triangles.");
        Hint(full,"Use extra disk space to reduce texture streaming. Takes effect after rebuilding.");
        var preset=new BrassCombo();
        this.Choice(preset,0,4,220,["Choose preset","Performance","Balanced","Quality"],0,actionsBar);
        Hint(preset,"Set effects, lighting, shadows and model detail together. Keeps texture packs, UI, colors and display settings.");
        void StoreVisual(){
            int bits=NativeMode|(flags&(1|4|512)); // Keep legacy comparison settings.
            foreach(var (flag,box) in checks)if(box.Checked)bits|=flag;
            if(boost.SelectedIndex>0)bits|=8;
            bits|=zoom.SelectedIndex<<23;
            bits|=filter.SelectedIndex switch {
                1=>(1<<19)|(2<<21)|(1<<20),
                2=>(1<<19)|(3<<21)|(1<<28),
                _=>0
            };
            if(quality.SelectedIndex==1)bits|=32768;
            if(shadows.SelectedIndex>0)bits|=4096;
            if(shadows.SelectedIndex>0)shadowLevel=shadows.SelectedIndex;
            bits|=lighting.SelectedIndex switch{1=>2,2=>2048|(flags&2),_=>0};
            flags=bits;
            Save(settings with{Visual=bits,ShadowQuality=shadowLevel,Geometry=geometry.SelectedIndex,Tone=64|boost.SelectedIndex|(contrast.SelectedIndex<<3),GraphicsApi=api.SelectedIndex,NativeMesh=false,FullContent=full.Checked});
        }
        void Changed(object? sender,EventArgs e){
            try{
                if(sender==preset && preset.SelectedIndex==0)return;
                if(sender==preset){
                    int level=preset.SelectedIndex;
                    quality.SelectedIndex=level==1?1:0;
                    lighting.SelectedIndex=level-1;
                    shadows.SelectedIndex=level==1?0:level;
                    geometry.SelectedIndex=level==3?2:0;
                    foreach(var (flag,box) in checks){
                        if(flag is 32 or 536870912)continue;
                        box.Checked=flag==16 || level==3 || (level==2 && flag is 131072 or 128 or 1024);
                    }
                }
                StoreVisual();
                if(sender==preset)status.Text=$"{preset.Text} preset saved.";
                preset.SelectedIndex=0;
                if(sender==api || sender==checks[32])status.Text="Saved. Restart the game to apply.";
                if(sender==full)status.Text="Saved. Rebuild the game to change the texture cache.";
            }catch(Exception ex){Error(ex);}
        }
        foreach(var box in page.Controls.OfType<ComboBox>())box.SelectionChangeCommitted+=Changed;
        foreach(var box in page.Controls.OfType<CheckBox>())box.Click+=Changed;
        preset.SelectionChangeCommitted+=Changed;
        Btn(actionsBar,233,2,200,"Reset defaults",()=>{
            api.SelectedIndex=0;
            shadowLevel=2;
            flags=NativeMode|16;
            geometry.SelectedIndex=boost.SelectedIndex=contrast.SelectedIndex=zoom.SelectedIndex=filter.SelectedIndex=quality.SelectedIndex=lighting.SelectedIndex=shadows.SelectedIndex=0;
            foreach(var (flag,box) in checks)box.Checked=flag==16;
            full.Checked=false;
            Save(settings with{Visual=flags,ShadowQuality=2,Geometry=0,Tone=0,GraphicsApi=0,NativeMesh=false,FullContent=false});
        });
        Btn(actionsBar,446,2,275,"Open Textures folder",()=>{
            var folder=Directory.CreateDirectory(Path.Combine(saveRoot,"Textures"));
            System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(folder.FullName){UseShellExecute=true});
        });
    }
    void GameplayPage(){
        TextAt(page,0,4,730,"Gameplay settings",15,true);
        var ground=Add(page,new BrassCheck(),0,46,675,36,"Ground Item Tooltips");
        ground.Checked=settings.GroundDetails;
        ground.CheckedChanged+=(_,_)=>Save(settings with{GroundDetails=ground.Checked});
        var beams=Add(page,new BrassCheck(),0,88,675,36,"Loot Beams");
        beams.Checked=settings.LootBeams;
        beams.CheckedChanged+=(_,_)=>Save(settings with{LootBeams=beams.Checked});
        TextAt(page,0,141,735,"Reborn content packs",13,true);
        TextAt(page,0,188,735,"Online play requires matching official packs.",11);
        TextAt(page,0,229,735,"Modified packs run offline with separate saves.",11);
        TextAt(page,0,293,735,"Repair restores the bundled packs and backs up local changes.",10);
        Btn(actionsBar,0,2,255,"Repair content packs",async ()=>await RepairContent()).Enabled=instance==1;
    }
    Task RepairContent()=>Work(async ()=>{
        var python=Path.Combine(engine,@"tools\portable\python\python.exe");
        if(!File.Exists(python))throw new InvalidOperationException("Build the game once to install the content repair tools.");
        const string title="Repair content packs";
        if(MessageBox.Show(this,"Restore the Reborn content for this version? Changed files and local test expansions will be backed up. Saves will stay untouched.",
            title,MessageBoxButtons.YesNo,MessageBoxIcon.Question)!=DialogResult.Yes)return;
        using var guard=UseBuild(true);
        status.Text="Checking content packsâ€¦";
        var start=new ProcessStartInfo(python){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,
            StandardOutputEncoding=System.Text.Encoding.UTF8,StandardErrorEncoding=System.Text.Encoding.UTF8};
        foreach(var arg in new[]{"-I","-B","-X","utf8",Path.Combine(engine,"scripts","rta_content.py"),
                "--repair",Path.Combine(home,"Content")})start.ArgumentList.Add(arg);
        if(GameLink.GameplayHash!=null)start.ArgumentList.Add(GameLink.GameplayHash);
        using var job=Process.Start(start) ?? throw new InvalidOperationException("Could not start content repair.");
        var error=job.StandardError.ReadToEndAsync();
        var message=(await job.StandardOutput.ReadToEndAsync()).Trim();
        await job.WaitForExitAsync();
        if(job.ExitCode!=0)throw new InvalidOperationException((await error).Trim());
        status.Text=message.Split('\n')[0].Trim();
        MessageBox.Show(this,message,title,MessageBoxButtons.OK,MessageBoxIcon.Information);
    });
    void OnlinePage(){
        TextAt(page,0,4,730,"Online settings",15,true);
        TextAt(page,0,49,146,"Profile name",11);
        var profile=Add(page,new TextBox{BackColor=slate,ForeColor=Color.White,MaxLength=10},152,48,204,32,settings.ProfileName);
        TextAt(page,0,88,740,"Lobby names are unverified. Use 1-10 letters, digits, spaces, underscores or hyphens.",10);
        BindingFields(true);
        TextAt(page,0,195,740,"Click to replace the chat key, right-click to add, middle-click to clear.",10);
        TextAt(page,340,152,154,"Controller chat",9);
        var chatPad=new BrassCombo();
        Choice(chatPad,500,152,210,new[]{"Off","Select + A","Select + B","Select + X","Select + Y",
            "Select + LB","Select + RB","Select + LS","Select + RS"},settings.ChatPad);
        var confirm=new BrassCombo();
        TextAt(page,0,250,315,"Confirm campaign downloads",11);
        Choice(confirm,340,250,150,new[]{"Off","On"},settings.ConfirmCampaignDownloads?1:0);
        Btn(actionsBar,0,2,190,"Apply online",()=>{
            string name=profile.Text.Trim();
            if(!OnlineRoom.ValidName(name))throw new Exception("Enter 1-10 letters (A-Z), digits, spaces, underscores or hyphens.");
            SaveBindings();
            Save(settings with{ProfileName=name,ChatPad=chatPad.SelectedIndex,ConfirmCampaignDownloads=confirm.SelectedIndex==1});
        });
        Btn(actionsBar,200,2,190,"Reset defaults",()=>{profile.Text="Player";chatPad.SelectedIndex=4;confirm.SelectedIndex=0;bindings["chat"].Text=defaults["chat"];});
    }
    void ControlsPage(){
        TextAt(page,0,4,460,"Keyboard & mouse",12,true);
        TextAt(page,508,4,230,"Controller",12,true);
        BindingFields(false);
        string[] labels={"A / Cross","B / Circle","X / Square","Y / Triangle","LB / L1","RB / R1","LS / L3","RS / R3"};
        for(int i=0;i<8;i++){
            TextAt(page,508,36+i*30,96,labels[i],9);
            Choice(pads[i],610,36+i*30,132,actions,settings.Pad[i]-'0');
        }
        TextAt(page,0,328,748,"Click to replace, right-click to add, middle-click to clear. Assign each controller action once.",9);
        Btn(actionsBar,0,2,190,"Apply controls",()=>{
            string pad=string.Concat(pads.Select(p=>p.SelectedIndex));
            if(pad.Distinct().Count()!=8)throw new Exception("Assign each controller action once.");
            SaveBindings();Save(settings with{Pad=pad});
        },true);
        Btn(actionsBar,200,2,190,"Reset defaults",()=>{foreach(var (k,t) in bindings)t.Text=defaults[k];for(int j=0;j<8;j++)pads[j].SelectedIndex=j;});
    }
    async Task Work(Func<Task> task){
        if(busy)return;
        busy=true;foreach(Control c in Controls)c.Enabled=c==status;
        try{await task();}catch(Exception e){status.Text="Operation failed.";Error(e);}
        finally{busy=false;foreach(Control c in Controls)c.Enabled=true;}
    }
    async Task SelectIso(){
        using var pick=new OpenFileDialog{Filter="PlayStation 2 image (*.iso)|*.iso",RestoreDirectory=true};
        if(Directory.Exists(Path.Combine(home,"isos")))pick.InitialDirectory=Path.Combine(home,"isos");
        if(pick.ShowDialog(this)!=DialogResult.OK)return;
        await Work(async ()=>{
            status.Text="Checking disc SHA-256\u2026";
            Remember(await Task.Run(()=>InspectDisc(pick.FileName)));
            await RefreshCampaign();
            ShowPage(0);
        });
    }
    Task Build(bool clean=false)=>Work(async ()=>{
        if(clean && MessageBox.Show(this,"Build from scratch using your ISO? This takes longer and keeps your saves.",
            "Clean rebuild",MessageBoxButtons.YesNo)!=DialogResult.Yes)return;
        using var guard=UseBuild(true);
        await BuildAt(home,clean);
        if(!Ready())throw new Exception("Build incomplete. See launcher-build.log.");
        await RefreshCampaign(locked:true);
        ShowPage(0);status.Text="Build finished. Ready to play.";
    });
    sealed class BuildProgress : Panel {
        readonly Stopwatch clock=Stopwatch.StartNew();
        readonly (int Start,string Name)[] stages={
            (1,"Verify disc and check build cache"),(10,"Prepare tools and asset index"),
            (15,"Translate game code"),(22,"Compile engine and game"),(80,"Install game and prepare assets")};
        int percent;
        string detail="Preparing build tools...";
        readonly bool con;
        public BuildProgress(bool con=false){
            this.con=con;
            if(con)stages=[(1,"Verify disc and check build cache"),(11,"Read world index"),
                (15,"Build starting areas"),(25,"Build campaign areas"),(85,"Pack audio and verify files")];
            DoubleBuffered=true;
            BackColor=ink;
        }
        public void Report(string line){
            var parts=line.Split('|',3);
            if(parts.Length!=3 || !int.TryParse(parts[0],out int value) || value<percent || value>100)return;
            percent=value;
            detail=parts[2];
            Invalidate();
        }
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;
            g.ScaleTransform(Width/752f,Height/425f);
            using var title=new Font("Georgia",28,FontStyle.Bold,GraphicsUnit.Pixel);
            using var body=new Font("Segoe UI",19,FontStyle.Regular,GraphicsUnit.Pixel);
            using var accent=new SolidBrush(gold);
            g.DrawString(con?"Building Champions of Norrath":"Building Champions Reborn",title,accent,32,26);
            g.DrawString($"{percent}%",title,accent,622,26);
            for(int i=0;i<stages.Length;i++){
                bool done=percent>=(i+1<stages.Length?stages[i+1].Start:100);
                bool active=!done && percent>=stages[i].Start;
                var brush=active?accent:done?Brushes.WhiteSmoke:Brushes.DarkGray;
                g.DrawString(done?"Done":active?"Now":$"{i+1:00}",body,brush,34,92+i*41);
                g.DrawString(stages[i].Name,body,brush,130,92+i*41);
            }
            g.FillRectangle(Brushes.DarkSlateGray,36,316,680,8);
            g.FillRectangle(accent,36,316,680*percent/100,8);
            g.DrawString(detail,body,accent,33,350);
            var t=clock.Elapsed;
            g.DrawString($"Elapsed {(int)t.TotalMinutes}:{t.Seconds:00}",body,Brushes.WhiteSmoke,570,350);
        }
    }
    async Task BuildAt(string folder,bool clean=false){
        status.Text="Preparing build\u2026";
        int D(int v)=>(int)Math.Round(v*DeviceDpi/96d);
        using var display=new BuildProgress{Bounds=new Rectangle(D(30),status.Top-D(436),D(752),D(425))};
        Controls.Add(display);
        display.BringToFront();
        using var ticker=new System.Windows.Forms.Timer{Interval=1000};
        ticker.Tick+=(_,_)=>display.Invalidate();
        ticker.Start();
        var p=new ProcessStartInfo(Path.Combine(Environment.SystemDirectory,@"WindowsPowerShell\v1.0\powershell.exe")){
            CreateNoWindow=true,UseShellExecute=false,RedirectStandardOutput=true,RedirectStandardError=true,WorkingDirectory=folder};
        foreach(var arg in new[]{"-NoProfile","-ExecutionPolicy","Bypass","-File",Path.Combine(folder,"Build-RTA.ps1"),"-Iso",iso})p.ArgumentList.Add(arg);
        using var proc=new Process{StartInfo=p};
        p.Environment["RTA_FULL_CONTENT"]=settings.FullContent?"1":"0";
        if(clean)p.ArgumentList.Add("-Clean");
        using var log=new StreamWriter(Path.Combine(home,"launcher-build.log")){AutoFlush=true};
        void Record(object sender,DataReceivedEventArgs e){
            if(string.IsNullOrWhiteSpace(e.Data))return;
            lock(log)log.WriteLine(e.Data);
            const string prefix="[build-progress] ";
            if(e.Data.StartsWith(prefix,StringComparison.Ordinal))
                BeginInvoke(()=>{if(!display.IsDisposed){
                    display.Report(e.Data[prefix.Length..]);
                    status.Text="Build details are recorded in launcher-build.log";
                }});
        }
        proc.OutputDataReceived+=Record;proc.ErrorDataReceived+=Record;
        proc.Start();proc.BeginOutputReadLine();proc.BeginErrorReadLine();await proc.WaitForExitAsync();
        if(proc.ExitCode!=0)throw new Exception("Build failed. See launcher-build.log in the launcher folder.");
    }
    sealed class TemporarySaves : IDisposable {
        readonly DirectoryInfo folder=Directory.CreateTempSubdirectory("ChampionsSession-");
        public string Root=>folder.FullName;
        public void Dispose(){
            try{folder.Delete(true);}
            catch(IOException){}
            catch(UnauthorizedAccessException){}
        }
    }

    static bool HasRunnerMarker(string file,ReadOnlySpan<byte> marker){
        using var stream=File.OpenRead(file);
        byte[] block=new byte[128*1024];
        int keep=0;
        int count;
        while((count=stream.Read(block.AsSpan(keep)))>0){
            int size=keep+count;
            if(block.AsSpan(0,size).IndexOf(marker)>=0)return true;
            keep=Math.Min(size,marker.Length-1);
            Array.Copy(block,size-keep,block,0,keep);
        }
        return false;
    }

    Task Run()=>Work(async ()=>{
        if(!DevOriginal && campaign?.folder==null && conIso.Length!=0)await RefreshCampaign();
        using var guard=UseBuild(false);
        if(!Ready())throw new Exception("Choose a disc and build the game first.");
        var p=new ProcessStartInfo(exe){WorkingDirectory=engine,UseShellExecute=false,CreateNoWindow=true};
        // Never inherit a test launch or grant write access to a secondary window.
        foreach(var key in new[]{"RTA_FIFTH_PROTOTYPE","RTA_FIFTH_SCRIPT","RTA_FIVE_NATIVE_TEST",
                                 "RTA_NATIVE_FIVE","RTA_NATIVE_PARTY","RTA_NATIVE_PARTY_SAVES","RTA_LOBBY_LIBRARY"})
            p.Environment.Remove(key);
        bool writable=instance==1;
        var progress=Path.Combine(primaryRoot,"Reborn","Universal");
        bool allowRooms=profile!.Enhanced && !DevOriginal;
        {
            if(!profile!.Enhanced)throw new Exception("Reborn gameplay requires US 2.00 or EU 1.01.");
            var compile=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            foreach(var arg in new[]{"-I","-B",Path.Combine(engine,"scripts","rta_content.py"),
                    Path.Combine(home,"Content"),profile.game,progress,exe})compile.ArgumentList.Add(arg);
            if(GameLink.GameplayHash!=null)compile.ArgumentList.Add(GameLink.GameplayHash);
            using var compiler=Process.Start(compile)!;
            var error=compiler.StandardError.ReadToEndAsync();
            var result=(await compiler.StandardOutput.ReadToEndAsync()).Trim().Split(' ');
            await compiler.WaitForExitAsync();
            if(compiler.ExitCode!=0 || result.Length is not (3 or 4))throw new Exception("Reborn gameplay: "+await error);
            p.Environment.Remove("RTA_ITEM_NAMES");
            if(result.Length==4)p.Environment["RTA_ITEM_NAMES"]=result[3];
            p.Environment["RTA_CONTENT_HASH"]=result[0];
            p.Environment["RTA_CONTENT_V1"]=result[1];
            if(!GameLink.ApprovedContent(p.Environment,null))
                throw new InvalidDataException("Invalid Reborn gameplay data. Restore the setup files.");
            if(result[2]=="modified"){
                if(MessageBox.Show(this,"Modified Reborn content detected. Play offline with separate saves?",
                    "Champions Reborn",MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
                progress=Path.Combine(primaryRoot,"Reborn","Modified",result[0],"Universal");
                allowRooms=false;
            }else if(result[2]!="official" || !GameLink.ApprovedContent(p.Environment,GameLink.GameplayHash))
                throw new InvalidDataException("Reborn content and launcher versions differ. Restore the matching setup files.");
        }
        bool online=allowRooms && ProjectSettings.Read(install)!=null && ProjectSettings.Endpoint(install).Length>0;
        if(online && !await Task.Run(()=>HasRunnerMarker(exe,"RTA_NATIVE_PARTY_SAVES"u8)))
            throw new InvalidOperationException("Rebuild Return to Arms in the first launcher window to update multiplayer.");
        bool campaignReady=await MountCampaign(p);
        if(campaignReady && writable){
            p.Environment["RTA_CON_LIBRARY"]=Path.GetFullPath(progress);
            p.Environment["RTA_CON_CHECKPOINTS"]="1";
            p.Environment["RTA_CON_ROUTE_CHECKPOINTS"]="1";
        }
        await PrepareLibrary(p,progress);
        Directory.CreateDirectory(progress);
        using var scratch=online && !writable?new TemporarySaves():null;
        var session=scratch?.Root ?? (instance==1 ? progress : Directory.CreateDirectory(saves).FullName);
        p.Environment["RTA_READONLY"]=writable?"0":"1";
        foreach(var arg in new[]{"--disc",iso,DisplayMode(settings) is 1 or 3?"--fullscreen":"--window","--game-dir",Path.Combine(engine,"games",profile!.game),"--quick-dir",scratch?.Root ?? saves,"--no-record","--memcard",Path.Combine(session,"session")})p.ArgumentList.Add(arg);
        if(scratch!=null)p.Environment["RTA_LOBBY_LIBRARY"]=Path.GetFullPath(progress);
        p.Environment["RTA_SAVES"]=scratch?.Root ?? progress;
        p.Environment["PS2_KEYS"]=keys;
        p.Environment["RTA_ASPECT"]=ratios[settings.Aspect];
        p.Environment["RTA_MODES"]=string.Join(",",resolutions.Select(r=>$"{r.W}x{r.H}"));
        p.Environment["RTA_FULL"]=DisplayMode(settings).ToString();
        if(settings.Aspect!=0)p.ArgumentList.Add("--widescreen");
        p.Environment["RTA_WIDTH"]=settings.WidthPx.ToString();
        p.Environment["RTA_HEIGHT"]=settings.HeightPx.ToString();
        p.Environment["RTA_CONFIRM_CAMPAIGN"]=settings.ConfirmCampaignDownloads?"1":"0";
        p.Environment["RTA_PROFILE_NAME"]=settings.ProfileName;
        p.Environment["RTA_CHAT_PAD"]=settings.ChatPad.ToString();
        p.Environment["RTA_PAD"]=settings.Pad;p.Environment["PS2_SCALE"]=(settings.Scale+1).ToString();
        p.Environment["RTA_TEXT"]="1";
        int visual=RendererFlags(VisualFlags(settings),DevOriginal);
        if(!DevOriginal)p.Environment.Remove("RTA_NATIVE_SCENE");
        p.Environment["RTA_VISUAL"]=visual.ToString();
        p.Environment["RTA_SHADOW_QUALITY"]=(settings.ShadowQuality is >=1 and <=3?settings.ShadowQuality:2).ToString();
        p.Environment["RTA_GEOMETRY"]=settings.Geometry.ToString();
        p.Environment["RTA_TONE"]=(64+ToneLevels(settings)).ToString();
        p.Environment["RTA_LOOT_BEAMS"]=settings.LootBeams?"1":"0";
        p.Environment["RTA_GROUND_DETAILS"]=settings.GroundDetails?"1":"0";
        p.Environment["RTA_FPS"]=settings.ShowFps?"1":"0";
        p.Environment["RTA_RENDER_HZ"]=(RenderRates.Contains(settings.RenderHz)?settings.RenderHz:0).ToString();
        p.Environment["RTA_GRAPHICS_API"]=settings.GraphicsApi switch {1=>"1",2=>"2",_=>"0"};
        p.Environment.TryAdd("RTA_UI_DIR",Path.Combine(saveRoot,"Textures","UI"));
        if(p.Environment.TryGetValue("RTA_TERRAIN_PASS",out var pass) && pass=="native-only")
            p.Environment.Remove("RTA_TERRAIN_PASS");
        string index=Path.Combine(saveRoot,"Textures","textures_index.tsv");
        if((visual&32)!=0)p.Environment.TryAdd("RTA_MATERIAL_DIR",Path.Combine(saveRoot,"Textures"));
        if((visual&32)!=0 && File.Exists(index))p.Environment.TryAdd("PS2_TEX_OVERRIDE_DIR",index);
        p.Environment["RTA_INSTANCE"]=instance.ToString();
        p.Environment["PS2_WINDOW_TITLE"]="Champions Reborn"+suffix+(writable?"":" (temporary saves)");
        status.Text="Game running\u2026";
        p.RedirectStandardError=true;
        bool saveError=false;
        p.Environment.Remove("RTA_ROOM_PIPE");
        p.Environment.Remove("RTA_ROOM_CONFIGURED");
        if(!allowRooms){
            p.Environment.Remove("RTA_ROOM_URL");
            p.Environment.Remove("RTA_CON_ONLINE");
            p.Environment.Remove("RTA_CON_OVERLAY");
        }
        using var link=allowRooms ? new GameLink(p,install,game:profile.game) : null;
        using var networkLog=new StreamWriter(Path.Combine(saveRoot,"room.log"),append:true){AutoFlush=true};
        networkLog.WriteLine($"[room] {DateTimeOffset.Now:O} instance={instance} service={(online?"configured":"offline")} read only={!writable}");
        networkLog.WriteLine($"[room] renderer={((int.Parse(p.Environment["RTA_VISUAL"]!)&NativeMode)!=0?"Reborn":"Original")}");
        using var proc=Process.Start(p)!;WindowState=FormWindowState.Minimized;
        proc.ErrorDataReceived+=(_,e)=>{
            if(e.Data is string detail && detail.StartsWith("[room]")){
                try{networkLog.WriteLine(detail);}catch(IOException){}
            }
            if(e.Data is string msg && msg.StartsWith("[rta-")){
                BeginInvoke(()=>{try{
                    if(DisplayUpdate(msg,settings) is Settings update)Save(update);
                }catch(Exception ex){Error(ex);}});
            }
            if(!saveError && e.Data is string line && (line.StartsWith("[rta] Save folder") ||
                line.StartsWith("[mc] cannot write") || line.StartsWith("[mc] folder save failed") ||
                line.StartsWith("[campaign] card switch failed"))){
                saveError=true;
                BeginInvoke(()=>MessageBox.Show("Progress may not be saved. Check folder permissions and free space before quitting.","Champions",MessageBoxButtons.OK,MessageBoxIcon.Warning));
            }
        };
        proc.BeginErrorReadLine();
        await proc.WaitForExitAsync();
        WindowState=FormWindowState.Normal;
        ShowPage(0);
        if(proc.ExitCode!=0)throw new Exception("The game stopped unexpectedly. Check the logs in the game folder.");
    });
}


partial class Champions {
    sealed class GlassPanel : Panel {
        public GlassPanel(){ DoubleBuffered=true; }
        protected override void OnPaintBackground(PaintEventArgs e){
            if(FindForm() is not Champions form || form.BackgroundImage is not Bitmap frame){
                base.OnPaintBackground(e);
                return;
            }
            var source=e.ClipRectangle;
            for(Control? c=this;c!=form && c!=null;c=c.Parent)source.Offset(c.Location);
            e.Graphics.DrawImage(frame,e.ClipRectangle,source,GraphicsUnit.Pixel);
        }
    }
    float drift,tilt,phase;
    protected override void OnPaintBackground(PaintEventArgs e){
        if(BackgroundImage is not Bitmap frame){base.OnPaintBackground(e);return;}
        var area=Rectangle.Intersect(ClientRectangle,e.ClipRectangle);
        if(!area.IsEmpty)e.Graphics.DrawImage(frame,area,area,GraphicsUnit.Pixel);
    }
    void StartScene(){
        var clock=new System.Windows.Forms.Timer{Interval=40};
        BackgroundImageLayout=ImageLayout.None;
        void Render(){
            if(ClientSize.Width<=0 || ClientSize.Height<=0)return;
            if(BackgroundImage?.Size!=ClientSize){
                var old=BackgroundImage;
                BackgroundImage=new Bitmap(ClientSize.Width,ClientSize.Height,System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
                old?.Dispose();
            }
            using(var g=Graphics.FromImage(BackgroundImage))DrawScene(g);
            Invalidate();
            viewport.Invalidate();
            // Leave native inputs alone during animation. Invalidate(true)
            // would repaint all controls on every frame.
            void RefreshPanel(Panel panel){
                panel.Invalidate();
                foreach(Control child in panel.Controls)
                    if(child.Visible && (child is BrassCheck || child.BackColor.A<255))
                        child.Invalidate();
            }
            RefreshPanel(page);
            if(actionsBar.Visible)RefreshPanel(actionsBar);
            status.Invalidate();
        }
        redraw=Render;
        clock.Tick+=(_,_)=>{
            if(WindowState!=FormWindowState.Normal || !ContainsFocus)return;
            drift+=(Math.Clamp(2f*PointToClient(MousePosition).X/ClientSize.Width-1,-1,1)-drift)*.09f;
            tilt+=(Math.Clamp(2f*PointToClient(MousePosition).Y/ClientSize.Height-1,-1,1)-tilt)*.09f;
            phase=(phase+.45f)%180;
            Render();
        };
        status.TextChanged+=(_,_)=>{if(!switching)Render();};
        ClientSizeChanged+=(_,_)=>Render();
        Disposed+=(_,_)=>{clock.Dispose();DisposePainting();logo.Dispose();BackgroundImage?.Dispose();};
        Render();
        clock.Enabled=!Environment.GetCommandLineArgs().Contains("--check") && SystemInformation.UIEffectsEnabled && SystemInformation.IsMenuAnimationEnabled;
    }
    void DrawScene(Graphics g){
        float Width=ClientSize.Width,Height=ClientSize.Height;
        g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
        float scale=Width/810f;
        g.ScaleTransform(scale,scale);
        float h=Height/scale;
        float header=h-548;
        float offset=(header-162)/2;
        g.TranslateTransform(0,offset);
        DrawLandscape(g);

        using var veil=new System.Drawing.Drawing2D.LinearGradientBrush(new Rectangle(-1,0,560,820),Color.FromArgb(175,8,14,25),Color.FromArgb(0,8,14,25),0f);
        g.FillRectangle(veil,0,0,558,820);

        DrawParticles(g);
        g.TranslateTransform(0,-offset);
        using var trim=new Pen(Color.FromArgb(210,212,170,102));
        void PanelFrame(float y,float height,int width=778){
            using var paint=new System.Drawing.Drawing2D.LinearGradientBrush(new RectangleF(15,y,780,height),Color.FromArgb(185,12,9,13),Color.FromArgb(onThemes && height>100?8:142,12,9,13),0f);
            g.FillRectangle(paint,16,y,width,height);
            g.DrawRectangle(Pens.Black,15,y-1,width+2,height+2);
            g.DrawRectangle(trim,16,y,width,height);
            g.DrawRectangle(Pens.DarkGoldenrod,19,y+3,width-6,height-6);
            foreach(int x in new[]{16,16+width})
                foreach(float cy in new[]{y,y+height})
                    g.FillPolygon(Brushes.BurlyWood,new PointF[]{new(x-4,cy),new(x,cy-4),new(x+4,cy),new(x,cy+4)});
        }
        PanelFrame(header,50,502);
        PanelFrame(header+57,437);
        if(optionsOpen)g.DrawLine(trim,30,header+430,777,header+430);
        if(onThemes && painting!=null){
            float x=354-3*drift,y=header+65-2*tilt;
            g.DrawImage(painting,x,y,420,420);
            g.DrawRectangle(trim,x,y,420,420);
            using var caption=new Font("Georgia",16,FontStyle.Bold,GraphicsUnit.Pixel);
            using var band=new SolidBrush(Color.FromArgb(175,ink));
            g.FillRectangle(band,x+1,y+385,418,34);
            g.DrawString(HasPortrait?portraits[scene]:namesOfThemes[scene],caption,Brushes.Wheat,x+12,y+392);
        }
        if(!string.IsNullOrWhiteSpace(status.Text))PanelFrame(header+495,49);
        float width=Math.Min(362,header*3);
        if(width>0){
            g.InterpolationMode=System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
            g.DrawImage(logo,202-width/2,(header-width/3)/2,width,width/3);
        }
    }
}

partial class Champions {
    static readonly string[] namesOfThemes=["Burning Forest of Faydwer","Hall of Champions","Plane of War","Plane of Disease","Plane of Fear","Plane of Hate"];
    // Preserve saved IDs after retiring theme 3.
    static readonly int[] themeIds=[0,1,2,4,5,6];
    static int StartupScene(Settings s)=>s.ShuffleThemes?Random.Shared.Next(namesOfThemes.Length):Math.Max(0,Array.IndexOf(themeIds,s.Theme));
    int scene;
    bool onThemes;
    Action redraw=()=>{};
    Bitmap? painting,landscape;
    static readonly string[] artFiles=["Faydwer","Hall","War","Disease","Fear","Hate"];
    static readonly string[] portraits=["Firiona Vie","Mithaniel Marr","Rallos Zek","Bertoxxulous","Cazic-Thule","Innoruuk"];
    bool HasPortrait=>settings.ShowCharacters;
    void DisposePainting(){
        painting?.Dispose();
        painting=null;
        landscape?.Dispose();
        landscape=null;
    }
    void SetScene(int index){
        if(scene!=index){scene=index;DisposePainting();}
        redraw();
    }
    void ThemePage(){
        TextAt(page,10,10,310,"Launcher theme",15,true);
        for(int i=0;i<namesOfThemes.Length;i++){
            int index=i;
            Btn(page,10,48+49*i,273,namesOfThemes[i],()=>{
                Save(settings with{Theme=themeIds[index],ShuffleThemes=false});
                SetScene(index);
                ShowPage(6);
                status.Text=namesOfThemes[index]+" selected.";
            },scene==index);
        }
        var shuffle=Add(page,new BrassCheck{Checked=settings.ShuffleThemes},10,384,292,32,"Randomise theme on startup");
        shuffle.CheckedChanged+=(_,_)=>{
            if(shuffle.Checked==settings.ShuffleThemes)return;
            try{
                Save(settings with{ShuffleThemes=shuffle.Checked});
                if(!shuffle.Checked){
                    SetScene(StartupScene(settings));
                    ShowPage(6);
                }
                status.Text=settings.ShuffleThemes?"A random theme will be chosen at each launch.":namesOfThemes[scene]+" selected.";
            }catch(Exception e){shuffle.Checked=settings.ShuffleThemes;Error(e);}
        };
        var characters=Add(page,new BrassCheck{Checked=settings.ShowCharacters},10,349,285,32,"Show characters");
        characters.CheckedChanged+=(_,_)=>{
            if(characters.Checked==settings.ShowCharacters)return;
            try{
                Save(settings with{ShowCharacters=characters.Checked});
                DisposePainting();
                redraw();
                status.Text=characters.Checked?"Characters enabled where available.":"Showing scenery only.";
            }catch(Exception e){characters.Checked=settings.ShowCharacters;Error(e);}
        };
    }
    readonly Bitmap logo=LoadArtwork("Logo");
    static Bitmap LoadArtwork(string stem){
        string name="Scenery."+stem+".png";
        using var data=typeof(Champions).Assembly.GetManifestResourceStream(name)
            ?? throw new InvalidDataException("Missing artwork: "+name);
        using var original=new Bitmap(data);
        return original.Clone(new Rectangle(0,0,original.Width,original.Height),
            System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
    }
    void DrawLandscape(Graphics g){
        Bitmap LoadArt(string suffix)=>LoadArtwork(artFiles[scene]+suffix);
        painting??=LoadArt(HasPortrait?"Hero":"");
        if(onThemes || !HasPortrait){
            var background=HasPortrait?(landscape??=LoadArt("")):painting;
            g.DrawImage(background,-9-5*drift,-10-3*tilt,828,828);
            if(onThemes){
                using var shade=new SolidBrush(Color.FromArgb(125,ink));
                g.FillRectangle(shade,0,0,810,780);
            }
            return;
        }
        // Size the figure against the whole window. Leave the right of the tab row
        // open for tall headgear, with a safety limit for short displays.
        float height=ClientSize.Height*810f/ClientSize.Width;
        float header=height-548;
        float offset=(header-162)/2;
        var (center,crown,chin,scale)=scene switch{
            0=>(.30f,.042f,.208f,1f),
            1=>(.44f,.150f,.374f,1.10f),
            2=>(.48f,.023f,.196f,1f),
            3=>(.42f,.086f,.224f,1.05f),
            4=>(.34f,.009f,.355f,1f),
            _=>(.40f,0f,.161f,1f)
        };
        // Use the extra space below the spikes on Fear, keeping the face above the frame.
        float margin=scene==4?4:10;
        float size=Math.Min(height*scale,(header+(scene==4?52:38))/(chin-crown));
        float left=602-size*center-6*drift;
        float top=margin-offset-size*crown-3*tilt;
        g.Clear(ink);
        g.DrawImage(painting,left,top,size,size);
        using var upper=new System.Drawing.Drawing2D.LinearGradientBrush(new RectangleF(0,top-1,810,10),ink,Color.Transparent,90f);
        g.FillRectangle(upper,0,top-1,810,9);
        float edge=Math.Min(140,size*.26f);
        using var right=new System.Drawing.Drawing2D.LinearGradientBrush(new RectangleF(left+size-edge,0,edge+1,800),Color.Transparent,ink,0f);
        g.FillRectangle(right,left+size-edge,0,edge,800);
        using var fade=new System.Drawing.Drawing2D.LinearGradientBrush(new RectangleF(left-1,0,edge+1,800),ink,Color.Transparent,0f);
        g.FillRectangle(fade,left-1,0,edge,800);
        using var floor=new System.Drawing.Drawing2D.LinearGradientBrush(new RectangleF(0,top+size-edge-1,810,edge+2),Color.Transparent,ink,90f);
        g.FillRectangle(floor,0,top+size-edge,810,edge);
    }
    void DrawParticles(Graphics g){
        // Only weather and fine embers move independently of solid objects.
        if(scene==3)return;
        var rng=new Random(19);

        using var brush=new SolidBrush(Color.White);
        for(int i=0;i<21;i++){
            float t=(phase+i*43)%180;
            float x=rng.Next(810)+9*MathF.Sin(t*.06f+i)-9*drift;
            float y=755-t*4.2f;
            float size=.7f+i%3*.53f;
            brush.Color=Color.FromArgb((int)(145*MathF.Sin(t*MathF.PI/180)),
                scene==1?Color.Wheat:Color.Orange);
            g.FillEllipse(brush,x,y,size,size);
        }
    }
}

partial class Champions {
    // Keep native button input, accessibility and keyboard activation.
    sealed class MenuButton : Button {
        bool hover,pressed;
        public MenuButton(){DoubleBuffered=true;}
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);hover=true;Invalidate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);hover=false;Invalidate();}
        protected override void OnMouseDown(MouseEventArgs e){
            pressed=e.Button==MouseButtons.Left;Invalidate();base.OnMouseDown(e);
        }
        protected override void OnMouseCaptureChanged(EventArgs e){
            pressed=false;Invalidate();base.OnMouseCaptureChanged(e);
        }
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;
            float d=DeviceDpi/96f;
            bool compact=Height<33*d,primary=Enabled && BackColor==gold;
            bool selected=Enabled && Tag is int && ForeColor==gold;
            bool hot=Enabled && hover,down=pressed && hot;
            Color top,bottom,edge,letters;
            if(!Enabled){
                top=Color.FromArgb(51,48,48);bottom=Color.FromArgb(28,28,32);
                edge=Color.FromArgb(104,95,82);letters=Color.FromArgb(175,168,155);
            }else if(primary){
                top=hot?Color.LemonChiffon:Color.FromArgb(255,225,155);
                bottom=hot?Color.Goldenrod:Color.FromArgb(181,115,45);
                edge=Color.FromArgb(255,234,169);letters=Color.FromArgb(46,22,9);
            }else{
                top=selected?Color.FromArgb(153,49,36):hot?Color.FromArgb(109,66,39):Color.FromArgb(64,50,43);
                bottom=selected?Color.FromArgb(63,13,22):hot?Color.FromArgb(49,28,22):Color.FromArgb(21,19,23);
                edge=selected||hot?gold:Color.FromArgb(165,126,76);
                letters=selected||hot?Color.LemonChiffon:Color.FromArgb(245,225,191);
            }
            if(down)(top,bottom)=(bottom,top);
            g.Clear(Color.FromArgb(15,12,14));
            g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            float w=Width-1,h=Height-1;
            PointF[] Frame(float n){
                float c=(compact?3:6)*d;
                return [new(n+c,n),new(w-n-c,n),new(w-n,n+c),new(w-n,h-n-c),
                        new(w-n-c,h-n),new(n+c,h-n),new(n,h-n-c),new(n,n+c)];
            }
            using var fill=new System.Drawing.Drawing2D.LinearGradientBrush(ClientRectangle,top,bottom,90f);
            using var border=new Pen(edge,d);
            using var inset=new Pen(Color.FromArgb(primary?155:95,primary?Color.SaddleBrown:edge),Math.Max(1,d*.65f));
            var frame=Frame(d*.65f);
            g.FillPolygon(fill,frame);
            g.DrawPolygon(border,frame);
            if(!compact)g.DrawPolygon(inset,Frame(d*3));
            var flags=TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine|
                TextFormatFlags.NoPrefix|TextFormatFlags.EndEllipsis|TextFormatFlags.NoPadding;
            int span=TextRenderer.MeasureText(g,Text,Font,Size.Empty,flags).Width;
            if(!compact && Enabled && w-span>42*d){
                using var gem=new SolidBrush(primary?Color.SaddleBrown:edge);
                float y=h/2,r=3*d;
                foreach(float x in new[]{11*d,w-11*d}){
                    g.FillPolygon(gem,new PointF[]{new(x-r,y),new(x,y-r*1.35f),new(x+r,y),new(x,y+r*1.35f)});
                    if(primary || selected){
                        float dir=x<w/2?1:-1;
                        g.DrawLine(inset,x+dir*r,y,w/2-dir*(span/2+9*d),y);
                    }
                }
            }
            int pad=(int)(7*d);
            var bounds=new Rectangle(pad,down?(int)d:0,Width-2*pad,Height);
            if(!compact && Enabled){
                var shadow=bounds;shadow.Offset(0,(int)Math.Ceiling(d));
                TextRenderer.DrawText(g,Text,Font,shadow,primary?Color.Wheat:Color.Black,flags);
            }
            TextRenderer.DrawText(g,Text,Font,bounds,letters,flags);
            if(Focused && ShowFocusCues)
                ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(ClientRectangle,-pad,-pad),letters,bottom);
        }
    }
}

partial class Champions {
    sealed class ScrollRail : Control {
        public int Maximum {get;private set;}
        public int Value {get;private set;}
        public Action<int>? Scrolled;
        int grip=-1;
        int ThumbHeight=>Math.Min(Height,Math.Max(Width*3,Height*Height/Math.Max(1,Height+Maximum)));
        int Travel=>Height-ThumbHeight;
        int ThumbTop=>Travel*Value/Math.Max(1,Maximum);
        public ScrollRail(){
            DoubleBuffered=true;
            Cursor=Cursors.Hand;
            TabStop=false;
            AccessibleRole=AccessibleRole.ScrollBar;
            AccessibleName="Options scroll bar";
            BackColor=ink;
        }
        public void Configure(int content,int viewport){
            Maximum=Math.Max(0,content-viewport);
            MoveTo(0);
        }
        public void MoveTo(int position){
            Value=Math.Clamp(position,0,Maximum);
            Scrolled?.Invoke(Value);
            Invalidate();
        }
        protected override void OnMouseDown(MouseEventArgs e){
            base.OnMouseDown(e);
            if(e.Button!=MouseButtons.Left)return;
            if(e.Y<ThumbTop || e.Y>=ThumbTop+ThumbHeight){
                MoveTo(Value+(e.Y<ThumbTop?-Height:Height));
                return;
            }
            grip=e.Y-ThumbTop;
            Capture=true;
            Invalidate();
        }
        protected override void OnMouseMove(MouseEventArgs e){
            base.OnMouseMove(e);
            if(grip>=0 && Capture)MoveTo((e.Y-grip)*Maximum/Math.Max(1,Travel));
        }
        protected override void OnMouseCaptureChanged(EventArgs e){
            base.OnMouseCaptureChanged(e);
            if(!Capture){grip=-1;Invalidate();}
        }
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;
            int x=Width/2,y=ThumbTop,h=ThumbHeight;
            using var bronze=new System.Drawing.Drawing2D.LinearGradientBrush(ClientRectangle,
                Color.FromArgb(108,62,31),grip>=0?Color.LemonChiffon:gold,0f);
            g.DrawLine(Pens.Peru,x,0,x,Height);
            g.FillRectangle(bronze,2,y,Width-4,h);
            g.DrawRectangle(Pens.Wheat,2,y,Width-5,h-1);
            for(int k=-1;k<=1;k++){
                int cy=y+h/2+k*Width;
                g.FillPolygon(Brushes.Maroon,new Point[]{new(x,cy-5),new(x+4,cy),new(x,cy+5),new(x-4,cy)});
            }
        }
    }
}

partial class Champions {
    static readonly Color brass=Color.FromArgb(181,137,79);
    static readonly Color garnet=Color.FromArgb(110,34,27);

    sealed class BrassCheck : CheckBox {
        bool hover;
        public BrassCheck(){
            SetStyle(ControlStyles.UserPaint|ControlStyles.Opaque|ControlStyles.AllPaintingInWmPaint,true);
            FlatStyle=FlatStyle.Flat;
            DoubleBuffered=true;
            Cursor=Cursors.Hand;
        }
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);hover=true;Invalidate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);hover=false;Invalidate();}
        protected override void OnCheckedChanged(EventArgs e){Invalidate();base.OnCheckedChanged(e);}
        protected override void OnPaint(PaintEventArgs e){
            var g=e.Graphics;
            float d=DeviceDpi/96f;
            // A custom CheckBox skips the built-in background painter. Always
            // initialise its buffer from the current scene, including scroll offset.
            g.Clear(ink);
            if(FindForm() is Champions form && form.BackgroundImage is Bitmap frame){
                var source=ClientRectangle;
                for(Control? c=this;c!=null && c!=form;c=c.Parent)
                    source.Offset(c.Location);
                g.DrawImage(frame,ClientRectangle,source,GraphicsUnit.Pixel);
            }
            int side=(int)Math.Round(15*d);
            var box=new Rectangle(1,(Height-side)/2,side,side);
            var rim=!Enabled?Color.DimGray:hover||Focused?Color.LemonChiffon:Checked?gold:brass;
            using var edge=new Pen(rim,d);
            using var fill=new System.Drawing.Drawing2D.LinearGradientBrush(box,
                Checked && Enabled?garnet:slate,ink,90f);
            g.FillRectangle(fill,box);
            g.DrawRectangle(edge,box);
            if(Checked){
                g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                using var tick=new Pen(Enabled?gold:Color.DarkGray,2.1f*d);
                g.DrawLines(tick,new PointF[]{
                    new(box.Left+3*d,box.Top+8*d),new(box.Left+6*d,box.Top+11*d),
                    new(box.Left+12*d,box.Top+4*d)});
            }
            var label=new Rectangle((int)(22*d),0,Width-(int)(22*d),Height);
            TextRenderer.DrawText(g,Text,Font,label,!Enabled?Color.DarkGray:hover?gold:ForeColor,
                TextFormatFlags.VerticalCenter|TextFormatFlags.SingleLine|TextFormatFlags.NoPadding|
                TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix);
            if(Focused && ShowFocusCues)ControlPaint.DrawFocusRectangle(g,label,gold,ink);
        }
    }

    sealed class BrassCombo : ComboBox {
        bool hover;
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);hover=true;Invalidate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);hover=false;Invalidate();}
        protected override void OnDropDown(EventArgs e){base.OnDropDown(e);Invalidate();}
        protected override void OnDropDownClosed(EventArgs e){base.OnDropDownClosed(e);Invalidate();}
        // WM_PAINT has no caller-owned HDC. WinForms can also change the
        // message while processing it, so capture print arguments beforehand.
        protected override void WndProc(ref Message m){
            const int WM_PAINT=0xF, WM_PRINT=0x317, WM_PRINTCLIENT=0x318;
            int message=m.Msg;
            var target=m.WParam;
            base.WndProc(ref m);
            if(message is not (WM_PAINT or WM_PRINT or WM_PRINTCLIENT) ||
                !IsHandleCreated || IsDisposed || Disposing || Width<10 || Height<6)return;
            if(message==WM_PAINT){
                using var surface=CreateGraphics();
                PaintArrow(surface);
                return;
            }
            // Only print messages supply a target. A rejected print context
            // leaves the standard control drawn by the base class intact.
            if(target==IntPtr.Zero)return;
            Graphics print;
            try{print=Graphics.FromHdc(target);}
            catch(System.Runtime.InteropServices.ExternalException){return;}
            catch(ArgumentException){return;}
            using(print)PaintArrow(print);
        }
        void PaintArrow(Graphics g){
            float d=DeviceDpi/96f;
            bool hot=Enabled && (hover || ContainsFocus || DroppedDown);
            int w=Math.Min(Width,(int)Math.Ceiling(20*d));
            var arrow=new Rectangle(Width-w,0,w,Height);
            using var fill=new System.Drawing.Drawing2D.LinearGradientBrush(arrow,
                hot?garnet:Color.FromArgb(81,58,40),ink,90f);
            g.FillRectangle(fill,arrow);
            using var rim=new Pen(!Enabled?Color.DimGray:hot?gold:brass,Math.Max(2,(int)Math.Ceiling(d)));
            rim.Alignment=System.Drawing.Drawing2D.PenAlignment.Inset;
            g.DrawRectangle(rim,0,0,Width,Height);
            g.DrawLine(rim,arrow.Left,0,arrow.Left,Height);
            float x=arrow.Left+w/2f,y=Height/2f,r=4*d;
            float rise=DroppedDown?-r*.6f:r*.6f;
            g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
            using var icon=new SolidBrush(!Enabled?Color.Gray:hot?Color.LemonChiffon:gold);
            g.FillPolygon(icon,new PointF[]{new(x-r,y-rise),new(x+r,y-rise),new(x,y+rise)});
        }
    }
}
