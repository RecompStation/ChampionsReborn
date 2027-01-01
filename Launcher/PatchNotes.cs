using System.Diagnostics;
using System.Text.Json;

partial class Champions {
    const string NotesSite="https://recompstation.github.io/ChampionsReborn/patch-notes";
    static readonly string NotesDir=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"ChampionsReborn");
    static readonly string NotesCache=Path.Combine(NotesDir,"patch-notes.json"), NotesSeen=Path.Combine(NotesDir,"notes-read.txt");
    record NoteSection(string Category,string[] Items);
    record Patch(string Version,string Date,NoteSection[] Sections);
    record Feed(int Schema,Patch[] Releases);
    Button news=null!;
    Patch[] patches=[];
    string notesStatus="Checking for release notes…";
    event Action? NotesChanged;

    static Patch[] ParseNotes(byte[] data){
        var feed=JsonSerializer.Deserialize<Feed>(data,JsonSerializerOptions.Web);
        if(feed is not {Schema:1,Releases.Length:>0} || feed.Releases.Any(p=>
            p==null || !tagFormat.IsMatch("v"+p.Version) || !Version.TryParse(p.Version,out _) ||
            p.Sections==null || p.Sections.Any(s=>s?.Category==null || s.Items==null || s.Items.Any(i=>i==null))))
            throw new InvalidDataException("Invalid patch notes");
        return feed.Releases;
    }
    static void StoreNotes(string path,byte[] bytes){
        string temp=path+Guid.NewGuid().ToString("N");
        try{
            Directory.CreateDirectory(NotesDir);
            File.WriteAllBytes(temp,bytes);
            File.Move(temp,path,true);
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException){Debug.WriteLine(e);}
    }
    void UpdateNews(){
        bool unread=patches.Length>0;
        try{if(unread && File.Exists(NotesSeen))unread=File.ReadAllText(NotesSeen)!=patches[0].Version;}
        catch(Exception e) when(e is IOException or UnauthorizedAccessException){Debug.WriteLine(e);}
        news.Text=unread?"●  What's new":"What's new";
        news.ForeColor=unread?gold:Color.White;
    }
    async Task RefreshNotes(){
        var project=Checkout?ProjectSettings.Read(home):ProjectSettings.UpdateSource(install,home);
        if(project?.Repository!="RecompStation/ChampionsReborn"){
            notesStatus="Online patch notes disabled for this installation.";
            return;
        }
        const int limit=4*1024*1024;
        try{
            if(File.Exists(NotesCache) && new FileInfo(NotesCache).Length<=limit){
                patches=ParseNotes(File.ReadAllBytes(NotesCache));
                UpdateNews();
            }
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException or JsonException or InvalidDataException){Debug.WriteLine(e);}
        try{
            using var client=new HttpClient{Timeout=TimeSpan.FromSeconds(8),MaxResponseContentBufferSize=limit};
            var data=await client.GetByteArrayAsync(NotesSite+".json");
            if(IsDisposed)return;
            patches=ParseNotes(data);
            StoreNotes(NotesCache,data);
            notesStatus="";
        }catch(Exception e) when(e is HttpRequestException or OperationCanceledException or JsonException or InvalidDataException){
            notesStatus=patches.Length>0?"Offline • Saved copy":"Patch notes unavailable. Check your connection and reopen the launcher.";
        }
        if(IsDisposed)return;
        UpdateNews();
        NotesChanged?.Invoke();
    }
    void ShowNotes(){
        using var dialog=new Form{Text="Champions Reborn  •  What's new",BackColor=ink,ForeColor=Color.White,
            StartPosition=FormStartPosition.CenterParent,MinimizeBox=false,ShowInTaskbar=false,Icon=Icon};
        var area=Screen.FromControl(this).WorkingArea;
        dialog.ClientSize=new Size(Math.Min(Px(680),area.Width-Px(30)),Math.Min(Px(620),area.Height-Px(70)));
        dialog.MinimumSize=new Size(Px(365),Px(310));
        int w=dialog.ClientSize.Width,h=dialog.ClientSize.Height;
        string local=LocalTag(home)[1..];
        TextAt(dialog,18,10,320,"What's new",18,true,40);
        var filter=new BrassCombo{AccessibleName="Versions"};
        Choice(filter,18,58,250,["Recent releases","Since v"+local],0,dialog);
        var viewer=new RichTextBox{BackColor=ink,ForeColor=Color.WhiteSmoke,BorderStyle=BorderStyle.None,
            ReadOnly=true,DetectUrls=false,AccessibleName="Patch notes",Font=new Font("Segoe UI",11),
            Anchor=AnchorStyles.Top|AnchorStyles.Bottom|AnchorStyles.Left|AnchorStyles.Right};
        viewer.SetBounds(Px(18),Px(105),w-Px(36),h-Px(165));
        dialog.Controls.Add(viewer);
        var all=Btn(dialog,18,0,166,"All patch notes",()=>Process.Start(new ProcessStartInfo(NotesSite+".html"){UseShellExecute=true}));
        all.Top=h-Px(50);
        all.Anchor=AnchorStyles.Bottom|AnchorStyles.Left;
        var close=Btn(dialog,0,0,100,"Close",dialog.Close,true);
        close.Location=new Point(w-Px(118),all.Top);
        close.Anchor=AnchorStyles.Bottom|AnchorStyles.Right;
        dialog.CancelButton=close;
        using var bold=new Font("Segoe UI",11,FontStyle.Bold);
        using var title=new Font("Georgia",14,FontStyle.Bold);
        void Write(string line,Color color,Font font){
            viewer.SelectionStart=viewer.TextLength;
            viewer.SelectionFont=font;
            viewer.SelectionColor=color;
            viewer.AppendText(line+"\n");
        }
        void RenderNotes(){
            viewer.Clear();
            if(notesStatus!="")Write(notesStatus+"\n",Color.Silver,bold);
            var shown=filter.SelectedIndex==1?patches.Where(p=>Version.Parse(p.Version)>Version.Parse(local)):patches.Take(5);
            if(patches.Length>0 && !shown.Any())Write("No newer releases than v"+local+".",gold,bold);
            foreach(var patch in shown){
                Write("v"+patch.Version+"    ·    "+patch.Date,gold,title);
                foreach(var section in patch.Sections){
                    var color=section.Category switch{
                        "New Features"=>Color.LightGreen,"Improvements"=>Color.LightSkyBlue,
                        "Bug Fixes"=>Color.SandyBrown,"Multiplayer"=>Color.Plum,
                        "Important Notices"=>Color.LightCoral,_=>Color.Silver};
                    Write(section.Category,color,bold);
                    foreach(var item in section.Items)Write("•  "+item+"\n",Color.WhiteSmoke,viewer.Font);
                }
            }
            viewer.Select(0,0);
            viewer.ScrollToCaret();
            if(shown.Any() && shown.First()==patches[0]){
                StoreNotes(NotesSeen,System.Text.Encoding.UTF8.GetBytes(patches[0].Version));
                UpdateNews();
            }
        }
        filter.SelectedIndexChanged+=(_,_)=>RenderNotes();
        NotesChanged+=RenderNotes;
        try{RenderNotes();dialog.ShowDialog(this);}
        finally{NotesChanged-=RenderNotes;}
    }
}
