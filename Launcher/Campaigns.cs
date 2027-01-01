using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    static string campaignRoot=>Path.Combine(primaryRoot,"Campaigns");
    static string selection=>Path.Combine(campaignRoot,"selected.path");
    static string languagePath=>Path.Combine(campaignRoot,"language.txt");
    static readonly string[] languages=["en","fr","de","es"];
    sealed record CampaignBuild(string? folder,string profile,string reason,bool compatible=false);
    string conIso="",language="en";
    CampaignBuild? campaign;

    static string RegisteredIso(){
        try{
            using var data=JsonDocument.Parse(File.ReadAllBytes(Path.Combine(campaignRoot,"con.json")));
            return data.RootElement.GetProperty("path").GetString()??"";
        }catch(Exception e) when(e is IOException or JsonException or KeyNotFoundException or InvalidOperationException or UnauthorizedAccessException){return "";}
    }

    void RestoreCampaign(){
        conIso=File.Exists(selection)?File.ReadAllText(selection).Trim():RegisteredIso();
        if(File.Exists(languagePath))language=File.ReadAllText(languagePath).Trim();
        if(!languages.Contains(language))language="en";
    }

    async Task<CampaignBuild> CampaignTool(BuildProgress? display=null,bool clean=false,bool adapt=false){
        var start=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,
            StandardOutputEncoding=System.Text.Encoding.UTF8,StandardErrorEncoding=System.Text.Encoding.UTF8};
        start.Environment["PYTHONIOENCODING"]="utf-8";
        foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts","con_cache.py"),
                campaignRoot,iso,profile!.game})start.ArgumentList.Add(arg);
        if(adapt)start.ArgumentList.Add("--adapt");
        else if(display!=null){
            start.ArgumentList.Add("--build");
            start.ArgumentList.Add(conIso);
            if(clean)start.ArgumentList.Add("--clean");
        }
        using var process=Process.Start(start)!;
        var errors=process.StandardError.ReadToEndAsync();
        string result="";
        while(await process.StandardOutput.ReadLineAsync() is string line){
            if(line.Contains("|CON|"))display?.Report(line);
            else result=line;
        }
        await process.WaitForExitAsync();
        string message=(await errors).Trim();
        if(process.ExitCode!=0)throw new InvalidDataException(message.Length==0?"CON build failed.":message);
        return JsonSerializer.Deserialize<CampaignBuild>(result)!;
    }

    async Task RefreshCampaign(bool locked=false,bool adapt=true){
        campaign=null;
        if(!Ready() || conIso.Length==0)return;
        if(conIso!=RegisteredIso()){
            campaign=new(null,"","Selected CON ISO has no verified registration.");
            return;
        }
        try{
            campaign=await CampaignTool();
            if(adapt && instance==1 && campaign.compatible){
                using var guard=locked?null:UseBuild(true);
                status.Text="Preparing CON for the selected Return to Arms edition�";
                campaign=await PrepareCampaign(false,true);
                status.Text=campaign.folder!=null?"Champions of Norrath is ready.":campaign.reason;
            }
        }
        catch(Exception e){campaign=new(null,"",e.Message);}
    }

    async Task<bool> MountCampaign(ProcessStartInfo game){
        game.Environment.Remove("RTA_CON_PROFILE");
        game.Environment.Remove("RTA_CON_ASSETS");
        foreach(var key in new[]{"RTA_CON_LIBRARY","RTA_CON_CHECKPOINTS","RTA_CON_ROUTE_CHECKPOINTS",
                                 "RTA_CON_TRAVEL","RTA_CON_TEST_HUB"})
            game.Environment.Remove(key);
        if(DevOriginal){
            game.Environment.Remove("RTA_CON_ROOT");
            game.Environment.Remove("RTA_CON_ENGINE");
            return false;
        }
        game.Environment["RTA_CON_ROOT"]=campaignRoot;
        game.Environment["RTA_CON_ENGINE"]=engine;
        await RefreshCampaign(adapt:false);
        ShowPage(0);
        if(campaign?.folder==null){
            if(conIso.Length!=0)status.Text=campaign?.reason+" Starting Return to Arms only.";
            return false;
        }
        game.Environment["RTA_CON_PROFILE"]=campaign.profile;
        game.Environment["RTA_CON_ASSETS"]=campaign.folder;
        return true;
    }

    async Task SelectCampaign(){
        using var pick=new OpenFileDialog{Title="Choose Champions of Norrath",Filter="PlayStation 2 image (*.iso)|*.iso",RestoreDirectory=true};
        if(Directory.Exists(Path.Combine(home,"isos")))pick.InitialDirectory=Path.Combine(home,"isos");
        if(pick.ShowDialog(this)!=DialogResult.OK)return;
        await Work(async ()=>{
            using var guard=UseBuild(true);
            if(!Ready())throw new InvalidOperationException("Build Return to Arms first to install the tools for Champions of Norrath.");
            status.Text="Checking existing Champions of Norrath builds...";
            var start=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardError=true};
            foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts","rta_con_select.py"),campaignRoot,pick.FileName})
                start.ArgumentList.Add(arg);
            using var process=Process.Start(start)!;
            var errors=process.StandardError.ReadToEndAsync();
            await process.WaitForExitAsync();
            if(process.ExitCode!=0)throw new InvalidDataException((await errors).Trim());
            conIso=File.ReadAllText(selection).Trim();
            await RefreshCampaign(locked:true);
            ShowPage(0);
            status.Text=campaign?.folder!=null?"Champions of Norrath is ready. Select Play.":
                Ready()?campaign?.reason+" Select Build.":"Build Return to Arms first.";
        });
    }

    void ForgetCampaign(){
        using var guard=UseBuild(true);
        File.Delete(Path.Combine(campaignRoot,"con.json"));
        File.Delete(selection);
        campaign=null;
        conIso="";
        ShowPage(0);
        status.Text="CON unlinked. Your ISO, cached files and saves are unchanged.";
    }

    Task BuildCampaign(bool clean=false)=>Work(async ()=>{
        if(!Ready())throw new InvalidOperationException("Build Return to Arms first.");
        using var guard=UseBuild(true);
        status.Text="Building Champions of Norrath…";
        try{
            campaign=await PrepareCampaign(clean,false);
            if(campaign.folder==null)throw new InvalidDataException("No CON build found.");
        }catch{
            await RefreshCampaign(adapt:false);
            throw;
        }finally{ShowPage(0);}
        status.Text="Champions of Norrath is ready. Select Play, then Campaign in game.";
    });

    async Task<CampaignBuild> PrepareCampaign(bool clean,bool adapt){
        int D(int v)=>(int)Math.Round(v*DeviceDpi/96d);
        using var display=new BuildProgress(true){Bounds=new Rectangle(D(30),status.Top-D(436),D(752),D(425))};
        Controls.Add(display);
        display.BringToFront();
        using var ticker=new System.Windows.Forms.Timer{Interval=1000};
        ticker.Tick+=(_,_)=>display.Invalidate();
        ticker.Start();
        try{return await CampaignTool(display,clean,adapt);}
        finally{Controls.Remove(display);}
    }

    void DiscControls(){
        void PathBox(int y,string text)=>Add(page,new TextBox{ReadOnly=true,BackColor=slate,
            ForeColor=Color.White,BorderStyle=BorderStyle.FixedSingle},0,y,744,32,text);
        bool primary=instance==1,selected=conIso.Length!=0,ready=Ready();
        TextAt(page,0,2,440,"Return To Arms (Required)",13,true);
        TextAt(page,445,5,299,profile==null?"Choose USA or Europe":profile.label+(ready?"  /  Ready":"  /  Build required"));
        PathBox(36,iso);
        Btn(page,0,74,174,"Choose ISO",async ()=>await SelectIso());
        Btn(page,186,74,174,File.Exists(exe)?"Rebuild":"Build",async ()=>await Build()).Enabled=primary && profile!=null && File.Exists(iso);
        Btn(page,372,74,174,"Clean rebuild",async ()=>await Build(true)).Enabled=primary && profile!=null && File.Exists(iso) && File.Exists(exe);
        TextAt(page,0,137,560,"Champions of Norrath (Optional, Extra Content)",13,true);
        TextAt(page,564,140,180,!ready?"Build RTA first":!selected?"Not selected":!File.Exists(conIso)?"ISO missing":campaign?.folder!=null?
            (campaign.profile=="con-us"?"USA":"Europe")+"  /  Ready":"Build required");
        PathBox(171,conIso);
        Btn(page,0,209,174,"Choose ISO",async ()=>await SelectCampaign()).Enabled=primary && ready;
        bool canBuild=primary && ready && File.Exists(conIso);
        Btn(page,186,209,174,campaign?.folder!=null?"Rebuild":"Build",async ()=>await BuildCampaign(campaign?.folder!=null)).Enabled=canBuild;
        Btn(page,372,209,174,"Unlink ISO",ForgetCampaign).Enabled=primary && selected;
        var choice=new BrassCombo();
        Choice(choice,558,212,186,["English","Français","Deutsch","Español"],Array.IndexOf(languages,language));
        choice.Enabled=primary && selected;
        choice.SelectionChangeCommitted+=async (_,_)=>await Work(async ()=>{
            using var guard=UseBuild(true);
            Directory.CreateDirectory(campaignRoot);
            File.WriteAllText(languagePath,languages[choice.SelectedIndex]);
            language=languages[choice.SelectedIndex];
            await RefreshCampaign(locked:true);
            ShowPage(0);
            if(campaign?.folder==null)status.Text=campaign?.reason+" Select Build.";
        });
        TextAt(page,0,268,744,!primary?"Shared progress is read only. Save in the first window.":
            !ready?"Build Return to Arms first to unlock Champions of Norrath setup.":
            !selected?"Return to Arms is ready. Add Champions of Norrath at any time.":
            "The language applies to CON subtitles and item names. Keep both ISOs available.");
        TextAt(page,0,297,744,DevOriginal?"Developer mode: Original renderer, offline Return to Arms only.":profile is {Enhanced:false}?"Experimental edition. Original menus and local play only. Saves are separate.":
            selected && campaign?.folder==null?campaign?.reason??"Build Return to Arms first.":"",10,true);
        Btn(page,0,354,174,"Play",async ()=>await Run(),true).Enabled=ready;
        var shots=Btn(page,184,354,200,"Screenshots (F12)",()=>{
            var folder=Directory.CreateDirectory(Path.Combine(saveRoot,"Screenshots"));
            System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(folder.FullName){UseShellExecute=true});
        });
        Hint(shots,"Open screenshots folder. Press F12 in game to save a PNG.");
        versionLine=TextAt(page,0,324,740,VersionText(),11,true,26);
        if(primary)UpdateControls();
    }
}
