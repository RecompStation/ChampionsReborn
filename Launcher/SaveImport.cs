using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    sealed record CardSlot(string key,string title,string[] heroes,string error);
    sealed record CardPreview(string token,string destination,CardSlot[] slots,string? generation,string? nextStep);

    async Task<CardPreview> ReadCard(string card,string? source=null,string? token=null){
        if(instance!=1 || !Ready() || profile?.Enhanced!=true)
            throw new InvalidOperationException("Build the matching US or EU disc in the first launcher window.");
        var start=new ProcessStartInfo(Path.Combine(engine,@"tools\portable\python\python.exe")){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true
        };
        foreach(string arg in new[]{"-I","-B",Path.Combine(engine,"scripts","rta_pcsx2.py"),
                card,profile.game,Path.Combine(progressRoot,"Reborn","Progress"),exe})
            start.ArgumentList.Add(arg);
        if(GameLink.GameplayHash is string hash){
            start.ArgumentList.Add("--reference");
            start.ArgumentList.Add(hash);
        }
        if(source!=null){
            start.ArgumentList.Add("--source");
            start.ArgumentList.Add(source);
            start.ArgumentList.Add("--token");
            start.ArgumentList.Add(token!);
        }
        using var process=Process.Start(start)!;
        var errors=process.StandardError.ReadToEndAsync();
        var output=await process.StandardOutput.ReadToEndAsync();
        await process.WaitForExitAsync();
        string error=await errors;
        if(process.ExitCode!=0)
            throw new InvalidOperationException(error.Trim().Split('\n').LastOrDefault() ?? "Card could not be read.");
        return JsonSerializer.Deserialize<CardPreview>(output) ?? throw new InvalidDataException("No preview returned.");
    }

    void ImportPage(){
        const string title="Import PCSX2 save";
        TextAt(page,0,4,730,title,15,true);
        bool ready=instance==1 && Ready() && profile?.Enhanced==true;
        var file=TextAt(page,0,47,730,instance!=1?"Use the first launcher window to import progress.":
            !ready?"Choose and build the matching US or EU disc on Play first.":
            "Choose a .ps2 memory card. The original card and occupied slots stay untouched.");
        var slots=Add(page,new BrassCombo{DropDownStyle=ComboBoxStyle.DropDownList,AccessibleName="Card slot"},0,84,720,32);
        var details=TextAt(page,0,128,730,"",10,false,108);
        var destination=TextAt(page,0,248,730,"",11,true,48);
        CardPreview? preview=null;
        string path="";
        CardSlot? Selected()=>slots.SelectedIndex<0?null:preview?.slots[slots.SelectedIndex];
        void Reset(){
            preview=null;
            slots.Items.Clear();
            details.Text=destination.Text="";
        }
        Btn(actionsBar,0,2,215,"Choose card…",async ()=>{
            using var dialog=new OpenFileDialog{Filter="PCSX2 memory cards (*.ps2)|*.ps2",RestoreDirectory=true};
            if(dialog.ShowDialog(this)!=DialogResult.OK)return;
            await Work(async ()=>{
                Reset();
                path=dialog.FileName;
                file.Text=Path.GetFileName(path);
                status.Text="Checking memory card…";
                preview=await ReadCard(path);
                destination.Text=preview.destination;
                foreach(var row in preview.slots)slots.Items.Add(row.title);
                slots.SelectedIndex=Math.Max(0,Array.FindIndex(preview.slots,s=>s.error.Length==0));
                status.Text="Select a campaign to import.";
            });
        }).Enabled=ready;
        var import=Btn(actionsBar,230,2,220,"Import selected",async ()=>{
            if(Selected() is not {error:""} row || preview==null)return;
            if(MessageBox.Show(this,$"Copy {row.title} to {preview.destination}?\n\n{details.Text}",title,
                MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
            await Work(async ()=>{
                status.Text="Rechecking card and saving…";
                var result=await ReadCard(path,row.key,preview.token);
                if(result.generation==null)throw new InvalidDataException("Import failed.");
                Reset();
                details.Text="Imported "+row.title+"\n"+result.destination+"\n"+result.nextStep;
                status.Text="Import complete. Choose a card to import another slot.";
            });
        },true);
        import.Enabled=false;
        slots.SelectedIndexChanged+=(_,_)=>{
            var row=Selected();
            import.Enabled=row is {error:""};
            details.Text=row==null?"":string.Join("\n",row.heroes.Append(row.error)).Trim();
        };
        slots.TextChanged+=(_,_)=>{if(Selected()==null)import.Enabled=false;};
    }
}
