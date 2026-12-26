using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    sealed record CampaignInfo(string profile,string? path,string status,int worlds);

    sealed class CampaignAssets : IDisposable {
        public readonly DirectoryInfo Folder=Directory.CreateTempSubdirectory("Reborn-Assets-");
        public void Dispose(){
            try{Folder.Delete(true);}
            catch(Exception e) when(e is IOException or UnauthorizedAccessException){Debug.WriteLine(e);}
        }
    }

    async Task<CampaignAssets?> PrepareCampaignAssets(ProcessStartInfo game){
        game.Environment.Remove("RTA_CON_ASSETS");
        if(!game.Environment.ContainsKey("RTA_CON_PROFILE"))return null;
        var assets=new CampaignAssets();
        try{
            status.Text="Preparing Kelethin for Campaign...";
            await CampaignTool("con_entry_assets.py",iso,assets.Folder.FullName);
            game.Environment["RTA_CON_ASSETS"]=assets.Folder.FullName;
            return assets;
        }catch(Exception e){
            assets.Dispose();
            MessageBox.Show(this,"Kelethin is unavailable. Return to Arms will still start.\n"+e.Message,
                "Game Library",MessageBoxButtons.OK,MessageBoxIcon.Warning);
            return null;
        }
    }

    async Task<string> CampaignTool(string script,params string[] action){
        var python=Path.Combine(engine,@"tools\portable\python\python.exe");
        if(!File.Exists(python))throw new InvalidOperationException("Build Return to Arms first to install the disc tools.");
        var start=new ProcessStartInfo(python){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        start.Environment["PS2_KEYS"]=keys;
        start.Environment["RTA_PAD"]=settings.Pad;
        start.Environment["RTA_ASPECT"]=ratios[settings.Aspect];
        start.Environment["RTA_WIDTH"]=settings.WidthPx.ToString();
        start.Environment["RTA_HEIGHT"]=settings.HeightPx.ToString();
        start.Environment["RTA_FULL"]=settings.Full?"1":"0";
        start.Environment["PS2_WINDOW_TITLE"]="Champions Reborn - Champions of Norrath";
        foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts",script),
                Path.Combine(primaryRoot,"Campaigns")})
            start.ArgumentList.Add(arg);
        foreach(var arg in action)start.ArgumentList.Add(arg);
        using var process=Process.Start(start)!;
        var errors=process.StandardError.ReadToEndAsync();
        var result=await process.StandardOutput.ReadToEndAsync();
        await process.WaitForExitAsync();
        if(process.ExitCode!=0)throw new InvalidDataException((await errors).Trim());
        return result;
    }

    async Task<CampaignInfo> CampaignStatus(params string[] action)=>
        JsonSerializer.Deserialize<CampaignInfo>(await CampaignTool("rta_campaigns.py",
            ["--host",profile?.game??"rta",..action]))!;

    Task ManageCampaigns()=>Work(async ()=>{
        var donor=await CampaignStatus();
        bool installed=donor.profile.Length>0;
        string region=donor.profile=="con-us"?"USA":"Europe";
        var content=new TableLayoutPanel{AutoScroll=true,ColumnCount=1,RowCount=1};
        content.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        content.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        content.Controls.Add(new Label{Dock=DockStyle.Top,AutoSize=true,UseMnemonic=false,
            Text="Return to Arms   /   "+(profile?.label??"Choose ISO on Play")+"\n\nChampions of Norrath   /   "+
            (installed?region+"   /   "+donor.worlds+" worlds":"Optional USA or Europe ISO")+
            "\n"+donor.status+"\n"+donor.path+"\n\nChanging this disc leaves your Return to Arms selection intact."});
        string languagePath=Path.Combine(primaryRoot,"Campaigns","language.txt");
        string[] codes=["en","fr","de","es"];
        string code=File.Exists(languagePath)?File.ReadAllText(languagePath).Trim():"en";
        var language=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=230};
        language.Items.AddRange(["English","Français","Deutsch","Español"]);
        language.SelectedIndex=Math.Max(0,Array.IndexOf(codes,code));
        if(installed){
            content.Controls.Add(new Label{AutoSize=true,Text="CON subtitles and item names"});
            content.Controls.Add(language);
        }
        using var dialog=LibraryDialog("Game Library",new Size(760,400),new Size(680,240),content,
            new Button{Text=installed?"Change / Verify ISO":"Add CON ISO",DialogResult=DialogResult.Yes},
            new Button{Text="Forget CON ISO",DialogResult=DialogResult.No,Enabled=installed},
            new Button{Text="Close",DialogResult=DialogResult.Cancel});
        var choice=dialog.ShowDialog(this);
        if(installed && codes[language.SelectedIndex]!=code)
            File.WriteAllText(languagePath,codes[language.SelectedIndex]);
        switch(choice){
            case DialogResult.Yes:
                using(var pick=new OpenFileDialog{Title="Choose Champions of Norrath",Filter="PlayStation 2 image (*.iso)|*.iso",RestoreDirectory=true}){
                    if(Directory.Exists(Path.Combine(home,"isos")))pick.InitialDirectory=Path.Combine(home,"isos");
                    if(pick.ShowDialog(this)!=DialogResult.OK)return;
                    status.Text="Verifying CON ISO and indexing both DVD layers…";
                    var result=await CampaignStatus("--register",pick.FileName);
                    status.Text="CON verified. "+result.worlds+" worlds indexed. Gameplay is in development.";
                }
                break;
            case DialogResult.No:
                await CampaignStatus("--remove");
                status.Text="CON unlinked. Your ISO and saved games are unchanged.";
                break;
        }
    });
}
