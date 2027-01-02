using System.Drawing.Drawing2D;

partial class Champions {
    const int HomePage=9;
    readonly string installedVersion=LocalTag(home);
    readonly Bitmap shield=LoadArtwork("Shield");
    readonly GlassPanel workspace=new(){AutoScroll=true,BackColor=Color.Transparent};
    readonly GlassPanel contentPanel=new(){BackColor=Color.Transparent};
    readonly List<Button> navigation=new();
    bool onHome;
    int Px(int units)=>(int)Math.Round(units*DeviceDpi/96d);
    static readonly string[] ModeNames=["Fullscreen","Borderless Fullscreen","Borderless Windowed","Windowed"];
    static string[] ResolutionNames=>resolutions.Select(p=>$"{p.W} × {p.H}").ToArray();
    static string[] RateNames=>RenderRates.Select(hz=>hz==0?"Original timing":hz==-1?"Uncapped":$"{hz} FPS").ToArray();

    readonly List<(Label Label,BrassCombo Selector)> quick=new();
    Button launch=null!,screens=null!,discord=null!,cloudHome=null!;
    Label readiness=null!;
    void BuildHome(){
        readiness=TextAt(page,0,0,360,"",11);
        launch=Btn(page,0,0,200,"",async ()=>await LaunchOrUpdate(),true);
        launch.Font=new Font("Segoe UI",14,FontStyle.Bold);
        RefreshLaunchButtons();
        screens=Btn(page,0,0,170,"Screenshots  (F12)",OpenScreenshots);
        Hint(screens,"Open screenshots folder. Press F12 in game to save a PNG.");
        cloudHome=Btn(page,0,0,210,CloudCaption(),CloudPanel);
        cloudHome.Enabled=instance==1;
        cloudHome.AccessibleName="Discord account and cloud saves";
        Hint(cloudHome,instance==1?"Sign in with Discord and manage cloud saves.":"Cloud saves are available in the first launcher.");
        discord=Btn(page,0,0,125,"Community",()=>System.Diagnostics.Process.Start(
            new System.Diagnostics.ProcessStartInfo("https://discord.gg/bpEzrgAEjr"){UseShellExecute=true}));
        BuildAutoUpdate();
        quick.Clear();
        void Selector(string name,string[] choices,int index,Func<int,Settings> change){
            var label=TextAt(page,0,0,180,name,10,true);
            var box=new BrassCombo{AccessibleName=name};
            Choice(box,0,0,220,choices,index);
            quick.Add((label,box));
            box.SelectionChangeCommitted+=(_,_)=>{
                try{
                    Save(change(box.SelectedIndex));
                    index=box.SelectedIndex;
                    activeView.Source=PageSource(HomePage);
                }catch(Exception ex){box.SelectedIndex=index;Error(ex);}
            };
        }
        Selector("Display mode",ModeNames,Array.IndexOf(WindowModes,DisplayMode(settings)),
            i=>WithMode(settings,WindowModes[i]));
        Selector("Window resolution",ResolutionNames,Array.IndexOf(resolutions,(settings.WidthPx,settings.HeightPx)),
            i=>settings with{WidthPx=resolutions[i].W,HeightPx=resolutions[i].H});
        Selector("Frame rate",RateNames,Array.IndexOf(RenderRates,settings.RenderHz),
            i=>settings with{RenderHz=RenderRates[i]});
    }
    void OpenScreenshots(){
        var folder=Directory.CreateDirectory(Path.Combine(saveRoot,"Screenshots"));
        System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(folder.FullName){UseShellExecute=true});
    }

    void CheckHome(string folder){
        var original=ClientSize;
        ShowPage(HomePage);
        CloudPanel(folder);
        SetRelease("v1.10.0");
        ShowPage(0);
        if(page.Controls.Cast<Control>().Any(c=>c.Text is "Play" or "Update" or "Screenshots (F12)" or "Check for updates" or "Auto-update"))
            throw new InvalidOperationException("Unexpected Home controls on Discs.");
        ShowPage(HomePage);
        if(launch.Text!="Update" || !readiness.Text.Contains("v1.10.0"))throw new InvalidOperationException("Missing update prompt.");
        using(var preview=new Bitmap(Width,Height)){
            DrawToBitmap(preview,new Rectangle(Point.Empty,Size));
            preview.Save(Path.Combine(folder,"update-preview.png"));
        }
        SetRelease(null);
        if(Ready() && launch.AccessibleName!="Play")throw new InvalidOperationException("Play was not restored.");
        foreach(var (width,height) in new[]{(1080,720),(810,610),(420,530),(720,530),(800,530)}){
            ClientSize=new Size(Px(width),Px(height));
            Application.DoEvents();
            foreach(var button in navigation.Append(news)){
                if(!ClientRectangle.Contains(button.Bounds) || button.Bottom>HeaderHeight ||
                   navigation.Any(other=>other!=button && other.Bounds.IntersectsWith(button.Bounds)))
                    throw new InvalidOperationException($"Header layout at {width}: {button.Text}");
            }
            foreach(Control field in page.Controls){
                if(!page.ClientRectangle.Contains(field.Bounds) ||
                   page.Controls.Cast<Control>().Any(c=>c!=field && c.Bounds.IntersectsWith(field.Bounds)))
                    throw new InvalidOperationException($"Home layout at {width}: {field.Text}");
            }
            using var shot=new Bitmap(Width,Height);
            DrawToBitmap(shot,new Rectangle(Point.Empty,Size));
            shot.Save(Path.Combine(folder,$"home-{width}.png"));
            if(width==420){
                foreach(int n in new[]{0,1,2,4,5,6,7,8}){
                    ShowPage(n);
                    Application.DoEvents();
                    workspace.AutoScrollPosition=new Point(contentPanel.Width,contentPanel.Height);
                    if(contentPanel.Right>workspace.ClientSize.Width || contentPanel.Bottom>workspace.ClientSize.Height)
                        throw new InvalidOperationException($"Unreachable controls on page {n}");
                }
                ShowPage(HomePage);
            }
        }
        foreach(int n in new[]{1,2,4,5,7,8}){
            ShowPage(n);
            foreach(int h in new[]{530,900,610,720}){
                ClientSize=new Size(Px(1080),Px(h));
                Application.DoEvents();
                int last=page.Controls.Cast<Control>().Max(c=>c.Bottom);
                if(rail.Visible!=(last>viewport.Height) || (h==900 && rail.Visible) ||
                   actionsBar.Bottom>workspace.ClientSize.Height || workspace.VerticalScroll.Visible ||
                   viewport.Bottom>actionsBar.Top || page.Top>0 || (last<=viewport.Height && page.Top!=0))
                    throw new InvalidOperationException($"Option sizing on page {n} at {h}: {last}/{viewport.Height}");
                rail.MoveTo(int.MaxValue);
                if(last+page.Top>viewport.Height)throw new InvalidOperationException("Unreachable option");
            }
        }
        var saved=settings;
        settings=settings with{RenderHz=-1,WidthPx=3840,HeightPx=2160,WindowMode=2};
        ShowPage(1);
        ShowPage(HomePage);
        if(quick[0].Selector.Text!="Borderless Windowed" || quick[1].Selector.Text!="3840 × 2160" ||
           quick[2].Selector.Text!="Uncapped")throw new InvalidOperationException("Quick settings were stale.");
        settings=saved;
        ClientSize=original;
        ShowPage(0);
    }

    bool SplitHeader=>ClientSize.Width<Px(800);
    int HeaderHeight=>Px(SplitHeader?112:70);
    bool Stacked=>ClientSize.Width<Px(720);
    int QuickTop=>ClientSize.Height-Px(Stacked?164:121);
    int Inset=>Math.Clamp(ClientSize.Width/20,Px(16),Px(95));
    void LayoutLauncher(){
        if(navigation.Count!=4 || WindowState==FormWindowState.Minimized)return;
        int w=ClientSize.Width,h=ClientSize.Height;
        news.SetBounds(w-Px(142),Px(16),Px(128),Px(38));
        int tabWidth=SplitHeader?(w-Px(23))/4:Math.Min(Px(108),(news.Left-Px(320))/4);
        int start=SplitHeader?Px(14):news.Left-4*tabWidth;
        for(int i=0;i<navigation.Count;i++)
            navigation[i].SetBounds(start+i*tabWidth,Px(SplitHeader?64:16),tabWidth-Px(5),Px(38));
        int footer=Px(onHome?36:47);
        status.SetBounds(Inset,h-footer,w-2*Inset,footer);
        if(onHome){
            page.SetBounds(0,HeaderHeight,w,status.Top-HeaderHeight);
            int top=QuickTop-page.Top;
            int y=(top+Px(62))/2;
            readiness.SetBounds(Inset,y-Px(23),w-2*Inset,Px(25));
            int available=w-2*Inset-Px(Stacked?10:30);
            int playWidth=Math.Min(Px(206),available*(Stacked?39:27)/100);
            int cloudWidth=Math.Min(Px(225),Stacked?available-playWidth:available*33/100);
            int shotsWidth=Math.Min(Px(181),available*22/100);
            launch.SetBounds(Inset,y+Px(12),playWidth,Px(50));
            cloudHome.SetBounds(launch.Right+Px(10),launch.Top,cloudWidth,launch.Height);
            int below=Math.Min(launch.Bottom+Px(8),top-Px(31));
            autoUpdate.SetBounds(Inset,below,Px(Stacked?130:155),Px(30));
            screens.Text=Stacked||shotsWidth<Px(165)?"Screenshots":"Screenshots  (F12)";
            if(Stacked){
                int half=(w-Inset-autoUpdate.Right-Px(12))/2;
                screens.SetBounds(autoUpdate.Right+Px(6),below,half,Px(30));
                discord.SetBounds(screens.Right+Px(6),below,half,Px(30));
            }else{
                screens.SetBounds(cloudHome.Right+Px(10),launch.Top,shotsWidth,launch.Height);
                discord.SetBounds(screens.Right+Px(10),launch.Top,Math.Min(Px(125),available-playWidth-cloudWidth-shotsWidth),launch.Height);
            }
            int col=Math.Min(Px(330),(w-2*Inset+Px(18))/3);
            for(int i=0;i<quick.Count;i++){
                var (label,box)=quick[i];
                if(Stacked){
                    int row=top+Px(14+38*i);
                    label.SetBounds(Inset,row+Px(3),Px(148),Px(26));
                    box.SetBounds(Inset+Px(150),row,w-2*Inset-Px(150),Px(32));
                }else{
                    label.SetBounds(Inset+col*i,top+Px(16),col-Px(18),Px(24));
                    box.SetBounds(label.Left,label.Bottom,label.Width,Px(32));
                }
            }
        }else if(optionsOpen){
            int width=w-Px(24),height=status.Top-HeaderHeight-Px(24);
            workspace.SetBounds(Px(12),HeaderHeight+Px(12),width,height);
            // Allow horizontal panning on narrow displays. Only the settings
            // body scrolls vertically, so tabs and Apply stay within reach.
            int span=Math.Max(Px(760),width);
            if(span>width)height-=SystemInformation.HorizontalScrollBarHeight;
            int left=Math.Max(0,(span-Px(760))/2);
            int offset=Math.Clamp(-workspace.AutoScrollPosition.X,0,span-width);
            contentPanel.SetBounds(-offset,0,span,height);
            for(int i=0;i<categories.Count;i++)
                categories[i].SetBounds(i*span/categories.Count,0,span/categories.Count-Px(5),Px(38));
            actionsBar.SetBounds(left,height-Px(43),Px(748),Px(43));
            int available=actionsBar.Top-Px(64);
            int content=page.Controls.Cast<Control>().Max(c=>c.Bottom);
            viewport.SetBounds(left,Px(54),Px(745),available);
            page.Height=Math.Max(content,available);
            rail.SetBounds(span-Px(15),viewport.Top,Px(14),available);
            rail.Configure(content,available,switching);
            rail.Visible=rail.Maximum>0;
        }else{
            int panelHeight=Px(onThemes?425:330);
            int width=Math.Min(w-Px(16),Px(780));
            int height=Math.Min(status.Top-HeaderHeight-Px(10),Px(445));
            workspace.SetBounds((w-width)/2,HeaderHeight+(status.Top-HeaderHeight-height)/2,width,height);
            var scroll=workspace.AutoScrollPosition;
            contentPanel.SetBounds(scroll.X+Math.Max(0,(workspace.ClientSize.Width-Px(760))/2),
                scroll.Y+Math.Max(0,(workspace.ClientSize.Height-panelHeight)/2),Px(760),panelHeight);
            viewport.SetBounds(0,0,Px(752),panelHeight);
        }
        foreach(var display in Controls.OfType<BuildProgress>())LayoutProgress(display);
    }
    void LayoutProgress(BuildProgress display){
        int w=Math.Min(Px(752),ClientSize.Width-Px(16));
        int h=Math.Min(w*425/752,status.Top-HeaderHeight);
        display.SetBounds((ClientSize.Width-w)/2,HeaderHeight+(status.Top-HeaderHeight-h)/2,w,h);
    }
    void ShowProgress(BuildProgress display){
        LayoutProgress(display);
        Controls.Add(display);
        display.BringToFront();
    }

    void DrawScene(Graphics g){
        int w=ClientSize.Width,h=ClientSize.Height;
        g.Clear(ink);
        painting??=LoadArtwork(artFiles[scene]+(HasPortrait?"Hero":""));
        var background=onThemes && HasPortrait?(landscape??=LoadArtwork(artFiles[scene])):painting;
        float size=Math.Max(w,h)+16;
        float x=(w-size)*.68f-8-5*drift,y=-8-3*tilt;
        if(HasPortrait && onHome){
            // Each theme has a different focal point. Anchor the portrait in the
            // right third while keeping tall helmets clear of the navigation.
            var (focus,crown)=scene switch {
                0=>(.30f,.042f),1=>(.44f,.15f),2=>(.48f,.023f),
                3=>(.42f,.086f),4=>(.34f,.009f),_=>(.40f,0f)
            };
            float heroHeight=QuickTop-HeaderHeight;
            size=Math.Clamp(w*.88f,heroHeight*1.28f,heroHeight*2.05f);
            x=Math.Min(-8,w*.27f-size*focus)-5*drift;
            y=HeaderHeight-5-size*crown*.80f-3*tilt;
            g.TranslateTransform(w,0);
            g.ScaleTransform(-1,1);
            g.DrawImage(background,x,y,size,size);
            float fade=Math.Min(w*.28f,size*.35f);
            using var edge=new LinearGradientBrush(new RectangleF(x+size-fade-1,0,fade+2,h),Color.Transparent,ink,0f);
            g.FillRectangle(edge,x+size-fade,0,fade,h);
            g.ResetTransform();
        }else{
            g.DrawImage(background,x,y,size,size);
        }
        using var veil=new LinearGradientBrush(new Rectangle(-1,0,w+2,h),
            Color.FromArgb(226,9,9,15),Color.FromArgb(15,9,9,15),0f);
        g.FillRectangle(veil,ClientRectangle);
        g.ScaleTransform(w/810f,h/755f);
        DrawParticles(g);
        g.ResetTransform();
        using var panel=new SolidBrush(Color.FromArgb(222,15,15,21));
        using var trim=new Pen(Color.FromArgb(95,gold));
        g.FillRectangle(panel,0,0,w,HeaderHeight);
        g.DrawLine(trim,0,HeaderHeight-1,w,HeaderHeight-1);
        g.DrawImage(shield,Px(13),Px(11),Px(48),Px(48));
        const string title="CHAMPIONS REBORN";
        using var brand=new Font("Segoe UI",w<Px(480)?9:11,FontStyle.Bold);
        using var version=new Font("Segoe UI",9);
        float brandX=Px(70);
        g.DrawString(title,brand,Brushes.Wheat,brandX,(Px(70)-brand.GetHeight(g))/2);
        float versionX=brandX+g.MeasureString(title,brand).Width+Px(6);
        g.DrawString(installedVersion,version,Brushes.LightGray,versionX,(Px(70)-version.GetHeight(g))/2);
        if(onHome){
            int center=(HeaderHeight+QuickTop+Px(62))/2;
            int width=Math.Min(Math.Min(w/2,Px(565)),(center-HeaderHeight-Px(38))*3);
            g.DrawImage(logo,Inset,center-Px(34)-width/3,width,width/3);
            g.FillRectangle(panel,0,QuickTop,w,h-QuickTop);
            g.DrawLine(trim,0,QuickTop,w,QuickTop);
        }else{
            g.FillRectangle(panel,0,HeaderHeight,w,h-HeaderHeight);
            if(onThemes){
                int left=workspace.Left+contentPanel.Left+Px(335),top=workspace.Top+contentPanel.Top;
                g.SetClip(workspace.Bounds);
                g.DrawImage(painting,left,top,Px(420),Px(420));
                g.FillRectangle(panel,left,top+Px(385),Px(420),Px(35));
                g.DrawString(HasPortrait?portraits[scene]:namesOfThemes[scene],Font,Brushes.Wheat,left+Px(10),top+Px(392));
                g.ResetClip();
            }
        }
        if(!onHome && status.Text.Length>0)g.DrawLine(trim,0,status.Top,w,status.Top);
    }
}
