using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    sealed record LibraryRow(string id, string label);
    sealed record LibraryView(string version, LibraryRow[] runs);

    static Form LibraryDialog(string title, Size initial, Size minimum, Control content, params Button[] actions){
        var dialog=new Form();
        dialog.SuspendLayout();
        dialog.Text="Champions Reborn  |  "+title;
        dialog.StartPosition=FormStartPosition.CenterParent;
        dialog.FormBorderStyle=FormBorderStyle.Sizable;
        dialog.MinimizeBox=false;
        dialog.BackColor=slate;
        dialog.ForeColor=gold;
        dialog.AutoScaleDimensions=new SizeF(96,96);
        dialog.AutoScaleMode=AutoScaleMode.Dpi;
        dialog.ClientSize=initial;
        dialog.MinimumSize=minimum+(dialog.Size-dialog.ClientSize);
        dialog.Padding=new Padding(18);
        var footer=new TableLayoutPanel{Dock=DockStyle.Bottom,AutoSize=true,ColumnCount=actions.Length,
            AutoSizeMode=AutoSizeMode.GrowAndShrink,RowCount=1,Padding=new Padding(0,12,0,0)};
        footer.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        foreach(var button in actions){
            footer.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100f/actions.Length));
            button.FlatStyle=FlatStyle.Flat;
            button.Dock=DockStyle.Fill;
            button.AutoSize=true;
            button.MinimumSize=new Size(0,40);
            footer.Controls.Add(button);
        }
        content.Dock=DockStyle.Fill;
        dialog.Controls.Add(content);
        dialog.Controls.Add(footer);
        dialog.ResumeLayout(true);
        return dialog;
    }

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
        var content=new TableLayoutPanel{ColumnCount=1,RowCount=3};
        content.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        content.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        content.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        content.RowStyles.Add(new RowStyle(SizeType.AutoSize));
        content.Controls.Add(new Label{AutoSize=true,Margin=new Padding(3,0,3,10),
            Text="Return to Arms   /   Choose a character and campaign"});
        var list=new ListBox{Dock=DockStyle.Fill,IntegralHeight=false,BackColor=ink,ForeColor=gold,
            DisplayMember="label",DataSource=view.runs,HorizontalScrollbar=true};
        content.Controls.Add(list);
        content.Controls.Add(new Label{AutoSize=true,Margin=new Padding(3,10,3,0),
            Text="Continue prepares the party for Load Saved Game. Create opens an empty card.\nFor New Campaign or Duplicate, choose Import in character creation or the lobby.\nDuplicate makes an independent character. Other saves remain in Characters."});
        var actions=new List<Button>();
        foreach(var (title,command) in new[]{("Continue Campaign","continue"),("New Campaign","new"),
                ("Create Character","create"),("Duplicate Character","duplicate")}){
            actions.Add(new Button{Text=title,Tag=command,DialogResult=DialogResult.OK,
                Enabled=command=="create" || view.runs.Length>0});
        }
        using var dialog=LibraryDialog("Characters",new Size(760,420),new Size(680,300),content,actions.ToArray());
        string? action=null;
        foreach(var button in actions)button.Click+=(_,_)=>action=(string?)button.Tag;
        if(dialog.ShowDialog(this)!=DialogResult.OK || action==null)return false;
        var updated=await InvokeLibrary(action,(list.SelectedItem as LibraryRow)?.id??"",view.version);
        using var result=JsonDocument.Parse(updated);
        game.Environment["RTA_LIBRARY_BASE"]=result.RootElement.GetProperty("version").GetString();
        return true;
    }
}
