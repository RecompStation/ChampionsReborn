using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    sealed record CampaignInfo(string profile,string? path,string status,int worlds);

    async Task<CampaignInfo> CampaignStatus(params string[] action){
        var python=Path.Combine(engine,@"tools\portable\python\python.exe");
        if(!File.Exists(python))throw new InvalidOperationException("Build Return to Arms first to install the disc tools.");
        var start=new ProcessStartInfo(python){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts","rta_campaigns.py"),
                Path.Combine(primaryRoot,"Campaigns"),"--host",profile?.game??"rta"})
            start.ArgumentList.Add(arg);
        foreach(var arg in action)start.ArgumentList.Add(arg);
        using var process=Process.Start(start)!;
        var errors=process.StandardError.ReadToEndAsync();
        var result=await process.StandardOutput.ReadToEndAsync();
        await process.WaitForExitAsync();
        if(process.ExitCode!=0)throw new InvalidDataException((await errors).Trim());
        return JsonSerializer.Deserialize<CampaignInfo>(result)!;
    }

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
        using var dialog=LibraryDialog("Game Library",new Size(660,300),new Size(520,220),content,
            new Button{Text=installed?"Change / Verify ISO":"Add CON ISO",DialogResult=DialogResult.Yes},
            new Button{Text="Forget CON ISO",DialogResult=DialogResult.No,Enabled=installed},
            new Button{Text="Close",DialogResult=DialogResult.Cancel});
        switch(dialog.ShowDialog(this)){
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
