using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    sealed record LibraryRow(string id, string label);
    sealed record LibraryView(string version, LibraryRow[] runs);

    async Task<bool> PrepareLibrary(ProcessStartInfo game, string path, bool choose){
        game.Environment["RTA_LIBRARY_GAME"]=profile!.game;
        game.Environment["RTA_LIBRARY_SESSION"]=Guid.NewGuid().ToString("N");
        if(instance!=1){
            game.Environment["RTA_LIBRARY_BASE"]="";
            return true;
        }
        async Task<string> InvokeLibrary(params string[] args){
            var start=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            foreach(var arg in new[]{"-I","-B","-S",Path.Combine(engine,"scripts","rta_library.py"),path})
                start.ArgumentList.Add(arg);
            foreach(var arg in args)start.ArgumentList.Add(arg);
            foreach(var key in new[]{"RTA_CONTENT_HASH","RTA_CONTENT_V1"})
                start.Environment[key]=game.Environment[key];
            using var process=Process.Start(start)!;
            var errors=process.StandardError.ReadToEndAsync();
            var result=await process.StandardOutput.ReadToEndAsync();
            await process.WaitForExitAsync();
            if(process.ExitCode!=0)throw new InvalidDataException((await errors).Trim());
            return result.Trim();
        }
        if(!choose){
            game.Environment["RTA_LIBRARY_BASE"]=await InvokeLibrary();
            return true;
        }
        var view=JsonSerializer.Deserialize<LibraryView>(await InvokeLibrary("list"))!;
        using var dialog=new Form{Text="Champions Reborn  |  Characters",StartPosition=FormStartPosition.CenterParent,
            ClientSize=new Size(720,370),FormBorderStyle=FormBorderStyle.FixedDialog,MaximizeBox=false,MinimizeBox=false,
            BackColor=slate,ForeColor=gold,AutoScaleMode=AutoScaleMode.Dpi};
        dialog.Controls.Add(new Label{Text="Return to Arms   /   Choose a character and campaign",Bounds=new Rectangle(18,16,670,24)});
        var list=new ListBox{Bounds=new Rectangle(18,44,684,196),BackColor=ink,ForeColor=gold,
            DisplayMember="label",DataSource=view.runs,HorizontalScrollbar=true};
        dialog.Controls.Add(list);
        dialog.Controls.Add(new Label{Bounds=new Rectangle(18,246,685,60),
            Text="Continue prepares the party for Load Saved Game. Create opens an empty card.\nFor New Campaign or Duplicate, choose Import in character creation or the lobby.\nDuplicate makes an independent character. Other saves remain in Characters."});
        string? action=null;
        int x=18;
        foreach(var (title,command) in new[]{("Continue Campaign","continue"),("New Campaign","new"),
                ("Create Character","create"),("Duplicate Character","duplicate")}){
            var button=new Button{Text=title,Bounds=new Rectangle(x,315,165,38),ForeColor=gold,
                FlatStyle=FlatStyle.Flat,Enabled=command=="create" || view.runs.Length>0};
            button.Click+=(_,_)=>{action=command;dialog.DialogResult=DialogResult.OK;};
            dialog.Controls.Add(button);
            x+=173;
        }
        if(dialog.ShowDialog(this)!=DialogResult.OK || action==null)return false;
        var updated=await InvokeLibrary(action,(list.SelectedItem as LibraryRow)?.id??"",view.version);
        using var result=JsonDocument.Parse(updated);
        game.Environment["RTA_LIBRARY_BASE"]=result.RootElement.GetProperty("version").GetString();
        return true;
    }
}
