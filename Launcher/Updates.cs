using System.Diagnostics;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

partial class Champions {
    const string LauncherFile="ChampionsReborn.exe";
    const string Asset="Champions-Setup.zip";
    static readonly DirectoryInfo here=new(AppContext.BaseDirectory);
    static readonly string install=here.Parent?.Name==".updates" ? here.Parent.Parent!.FullName : here.FullName;
    static readonly string updates=Path.Combine(install,".updates"), current=Path.Combine(updates,"current"),
        automatic=Path.Combine(install,".auto-update");
    static readonly Regex tagFormat=new(@"^v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$",RegexOptions.CultureInvariant);
    static string LocalTag(string dir)=>"v"+File.ReadAllText(Path.Combine(dir,"VERSION")).Trim();
    static bool Checkout=>Directory.Exists(Path.Combine(install,".git")) || File.Exists(Path.Combine(install,".git"));
    static async Task CleanupUpdates(){
        if(instance!=1 || Checkout || !Directory.Exists(updates))return;
        try{
            // Old launchers hold these slots through game exit, too.
            for(int n=2;n<=MaxInstances;n++){
                if(Mutex.TryOpenExisting(@"Local\RTAChampionsLauncher"+n,out var other)){
                    other.Dispose();
                    return;
                }
            }
            if(ProjectSettings.UpdateSource(install,home)==null)return;
            var python=Path.Combine(engine,@"tools\portable\python\python.exe");
            if(!File.Exists(python))return;
            var start=new ProcessStartInfo(python){UseShellExecute=false,CreateNoWindow=true};
            foreach(var arg in new[]{"-I","-B",Path.Combine(engine,"scripts","update_cleanup.py")})
                start.ArgumentList.Add(arg);
            using var job=Process.Start(start);
            if(job!=null)await job.WaitForExitAsync();
        }catch(Exception ex) when(ex is IOException or UnauthorizedAccessException or System.ComponentModel.Win32Exception){
            Debug.WriteLine(ex);
        }
    }
    static bool Redirect(string[] args){
        if(here.Parent?.Name==".updates" || !File.Exists(current))return false;
        string id=File.ReadAllText(current).Trim();
        if(!Guid.TryParseExact(id,"N",out _))return false;
        if(ProjectSettings.UpdateSource(install,Path.Combine(updates,id))==null)return false;
        string path=Path.Combine(updates,id,LauncherFile);
        // Allow rollback to a stage installed before the launcher rename.
        if(!File.Exists(path))path=Path.Combine(updates,id,"Champions.exe");
        if(!File.Exists(path))return false;
        var p=new ProcessStartInfo(path){UseShellExecute=false};
        foreach(string arg in args)p.ArgumentList.Add(arg);
        Process.Start(p);
        return true;
    }
    Label? versionLine;
    Button? discLaunch;
    string? requiredVersion;
    string updateNote="";
    string VersionText()=>updateNote;
    void SetRelease(string? tag,string note="Up to date"){
        requiredVersion=tag;
        updateNote=tag==null?note:$"Update required  {tag}";
        if(versionLine is {IsDisposed:false})versionLine.Text=VersionText();
        if(onHome)status.Text="";
        RefreshLaunchButtons();
    }
    void RefreshLaunchButtons(){
        bool ready=Ready();
        bool update=requiredVersion!=null;
        if(discLaunch is {IsDisposed:false}){
            discLaunch.Text=update?"Update":"Play";
            discLaunch.Enabled=update?profile!=null:ready;
        }
        if(launch is not {IsDisposed:false})return;
        bool setup=!ready && (!update || profile==null);
        launch.Text=setup?"Set up discs":update?"Update":"▶    Play";
        launch.AccessibleName=setup?"Set up discs":update?"Update":"Play";
        readiness.Text=setup?"Disc setup required":update
            ?instance==1?$"●   Update required  /  {requiredVersion}":"Update required in the first window"
            :$"●   Ready to play    /    {profile!.label}";
        readiness.ForeColor=setup||update?gold:Color.FromArgb(180,239,207);
    }
    async Task LaunchOrUpdate(){
        if(busy)return;
        if(requiredVersion!=null && profile!=null){
            if(instance==1)await CheckUpdate(false);
            else status.Text="Update in the first launcher window, then reopen this one.";
        }else if(!Ready())ShowPage(0);
        else await Run();
    }
    void UpdateControls(){
        Btn(page,394,354,185,"Check for updates",async ()=>await CheckUpdate(false));

        var auto=Add(page,new BrassCheck{Checked=File.Exists(automatic)},590,354,155,38,"Auto-update");
        auto.Enabled=ProjectSettings.UpdateSource(install,home)!=null;
        auto.Click+=(_,_)=>{
            try{
                if(auto.Checked)File.WriteAllText(automatic,"on");
                else File.Delete(automatic);
            }catch(Exception e){auto.Checked=File.Exists(automatic);Error(e);}
        };
    }
    internal static (string Tag, string Hash)? SelectRelease(JsonElement release,string local){
        string tag=release.GetProperty("tag_name").GetString()??"";
        if(release.GetProperty("draft").GetBoolean() || release.GetProperty("prerelease").GetBoolean() ||
            !tagFormat.IsMatch(tag) || Version.Parse(tag[1..])<=Version.Parse(local[1..]))return null;
        foreach(var item in release.GetProperty("assets").EnumerateArray()){
            if(item.GetProperty("name").GetString()!=Asset)continue;
            var digest=item.TryGetProperty("digest",out var d)?d.GetString():null;
            if(digest==null || !Regex.IsMatch(digest,"^sha256:[0-9a-fA-F]{64}$"))
                throw new Exception("The release has no valid SHA-256 digest.");
            return (tag,digest[7..]);
        }
        throw new Exception("The latest release has no Windows setup package.");
    }
    Task CheckUpdate(bool auto,bool checkOnly=false)=>Work(async ()=>{
        bool checkedRelease=false;
        try{
            if(Checkout){status.Text="Update this development checkout with Git.";return;}
            if(ProjectSettings.UpdateSource(install,home) is not {} project){
                status.Text="Updates disabled. Check project.json.";return;
            }
            string repo=project.Repository;
            status.Text="Checking GitHub for updates...";
            using var http=new HttpClient{Timeout=TimeSpan.FromSeconds(12),MaxResponseContentBufferSize=96*1024*1024};
            http.DefaultRequestHeaders.UserAgent.ParseAdd("ChampionsReborn-Launcher/1");
            using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(6));
            using var response=await http.GetAsync($"https://api.github.com/repos/{repo}/releases/latest",timeout.Token);
            if((int)response.StatusCode==404){SetRelease(null,"");status.Text="No public release found. You can still play offline.";return;}
            response.EnsureSuccessStatusCode();
            using var doc=JsonDocument.Parse(await response.Content.ReadAsByteArrayAsync());
            var release=SelectRelease(doc.RootElement,LocalTag(home));
            checkedRelease=true;
            if(release==null){SetRelease(null);status.Text=checkOnly?"":"No newer stable version available.";return;}
            var (tag,digest)=release.Value;
            SetRelease(tag);
            status.Text=$"Update to {tag} to play.";
            if(checkOnly)return;
            if(profile==null || !Unchanged(verified,iso)){status.Text+=" Choose your ISO first.";return;}
            if(!auto && MessageBox.Show(this,$"Download {tag} from {repo}, rebuild from your ISO and restart? The previous build will remain on disk.",
                "Champions update",MessageBoxButtons.YesNo)!=DialogResult.Yes)return;
            status.Text=$"Downloading {tag}...";
            var bytes=await http.GetByteArrayAsync($"https://github.com/{repo}/releases/download/{tag}/{Asset}");
            if(!Convert.ToHexString(SHA256.HashData(bytes)).Equals(digest,StringComparison.OrdinalIgnoreCase))
                throw new Exception("Update checksum mismatch.");
            var id=Guid.NewGuid().ToString("N");
            var stage=Path.Combine(updates,id);
            Directory.CreateDirectory(stage);
            File.WriteAllText(Path.Combine(stage,".pending"),here.Parent?.Name==".updates" ? here.Name : "-");
            await Task.Run(()=>{
                using var zip=new ZipArchive(new MemoryStream(bytes));
                if(zip.Entries.Sum(e=>e.Length)>512L*1024*1024)throw new InvalidDataException("Setup too large.");
                zip.ExtractToDirectory(stage);
                if(ProjectSettings.UpdateSource(install,stage)!=project)throw new InvalidDataException("Setup belongs to another project or update source.");
                if(LocalTag(stage)!=tag || !File.Exists(Path.Combine(stage,LauncherFile)))
                    throw new InvalidDataException("Setup does not match release.");
            });
            await BuildAt(stage);
            if(!File.Exists(profile.Exe(stage)))throw new Exception("Incomplete build.");
            // The new launcher restores its selection from the staged folder.
            SaveDisc(Path.Combine(stage,"disc.path"),verified!);
            if(ProjectSettings.UpdateSource(install,stage)!=project)throw new InvalidDataException("Project changed during update.");
            File.Move(Path.Combine(stage,".pending"),Path.Combine(stage,".previous"));
            var next=current+"."+id;
            File.WriteAllText(next,id);
            var start=new ProcessStartInfo(Path.Combine(stage,LauncherFile)){UseShellExecute=false};
            start.ArgumentList.Add("--updated");
            start.ArgumentList.Add(Environment.ProcessId.ToString());
            File.Move(next,current,true);
            try{Process.Start(start);}
            catch{
                if(here.Parent?.Name==".updates")File.WriteAllText(current,here.Name);
                else File.Delete(current);
                throw;
            }
            busy=false;
            Close();
        }catch(Exception e) when(!checkedRelease && e is HttpRequestException or OperationCanceledException){
            SetRelease(null,"");
            status.Text="Update service unavailable. You can still play.";
        }catch(Exception e) when(auto || checkOnly){status.Text="Update skipped. "+e.Message;}
    });
}
