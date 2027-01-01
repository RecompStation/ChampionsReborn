using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

partial class Champions {
    sealed record DiscProfile(string id, string label, string game, string boot, string revision,
        string video, string[] languages, long size, string sha256, string patchSet) {
        public bool Enhanced => patchSet=="enhanced";
        public string Exe(string dir)=>Path.Combine(dir,"engine","build","native-"+game,"ps2run.exe");
    }
    sealed record CheckedDisc(string Path, long Size, long Modified, string Hash);
    readonly DiscProfile[] profiles=LoadProfiles();
    DiscProfile? profile;
    CheckedDisc? verified;
    string exe=>profile?.Exe(home)??"";
    string saves=>profile==null || profile.game=="rta" ? saveRoot : Path.Combine(saveRoot,"Profiles",profile.id);
    string Supported=>string.Join(" or ",profiles.Select(p=>p.label));
    static DiscProfile[] LoadProfiles(){
        var items=JsonSerializer.Deserialize<DiscProfile[]>(File.ReadAllText(Path.Combine(engine,"profiles.json")))!;
        if(items.Length==0 || items.Select(p=>p.id).Distinct().Count()!=items.Length ||
           items.Select(p=>p.game).Distinct().Count()!=items.Length ||
           items.Select(p=>p.sha256).Distinct().Count()!=items.Length ||
           items.Any(p=>!Regex.IsMatch(p.id,@"^[a-z0-9][a-z0-9.-]*$") ||
                !Regex.IsMatch(p.game,@"^rta(-[a-z0-9-]+)?$") || p.size<=0 ||
                !Regex.IsMatch(p.sha256,@"^[A-F0-9]{64}$") ||
                p.patchSet is not ("original" or "enhanced") ||
                (p.game=="rta")!=(p.id=="usa-2.00")))
            throw new InvalidDataException("Invalid disc profile catalog.");
        return items;
    }
    static bool Unchanged(CheckedDisc? saved, string file){
        if(saved==null || saved.Path!=file)return false;
        var info=new FileInfo(file);
        return info.Exists && info.Length==saved.Size && info.LastWriteTimeUtc.Ticks==saved.Modified;
    }
    CheckedDisc InspectDisc(string file){
        var info=new FileInfo(file);
        if(info.Exists && profiles.Any(p=>p.size==info.Length)){
            using var stream=File.OpenRead(file);
            var hash=Convert.ToHexString(SHA256.HashData(stream));
            var result=new CheckedDisc(file,info.Length,info.LastWriteTimeUtc.Ticks,hash);
            if(profiles.Any(p=>p.size==result.Size && p.sha256==hash) && Unchanged(result,file))return result;
        }
        throw new InvalidDataException("Unknown or modified ISO. Select "+Supported+".");
    }
    void Activate(CheckedDisc selected){
        profile=profiles.Single(p=>p.sha256==selected.Hash && p.size==selected.Size);
        iso=selected.Path;
        verified=selected;
    }
    static void SaveDisc(string path,CheckedDisc selected){
        if(!Unchanged(selected,selected.Path))throw new IOException("ISO changed. Please select it again.");
        File.WriteAllText(path,selected.Path);
        File.WriteAllText(path+".json",JsonSerializer.Serialize(selected));
    }
    void Remember(CheckedDisc selected){
        if(instance==1)SaveDisc(disc,selected);
        Activate(selected);
        ShowPage(0);
    }
    void RestoreProfile(){
        if(!File.Exists(disc))return;
        iso=File.ReadAllText(disc).Trim();
        if(!File.Exists(iso) && File.Exists(Path.Combine(home,"isos",Path.GetFileName(iso))))
            iso=Path.Combine(home,"isos",Path.GetFileName(iso));
        if(CachedDisc(disc,iso) is {} selected)Activate(selected);
    }
    CheckedDisc? CachedDisc(string path,string file){
        if(!File.Exists(path+".json"))return null;
        try{
            var saved=JsonSerializer.Deserialize<CheckedDisc>(File.ReadAllText(path+".json"));
            if(saved!=null && Unchanged(saved,file) && profiles.Any(p=>p.sha256==saved.Hash && p.size==saved.Size))return saved;
        }catch(JsonException){ /* Recheck the ISO when the cache is unreadable. */ }
        return null;
    }
    async Task StartLauncher(string[] args){
        if(instance==1 && Directory.Exists(updates))await Work(CleanupUpdates);
        if(profile==null && File.Exists(iso)){
            await Work(async ()=>{
                status.Text="Identifying ISO...";
                Remember(await Task.Run(()=>InspectDisc(iso)));
            });
        }
        if(conIso.Length!=0)await Work(async ()=>{await RefreshCampaign();ShowPage(Ready()?HomePage:0);});
        else if(Ready() && !onHome)ShowPage(HomePage);
        if(ProjectSettings.UpdateSource(install,home)!=null){
            bool auto=instance==1 && args.Length==0 && File.Exists(automatic) && profile!=null;
            await CheckUpdate(auto,checkOnly:!auto);
        }
    }
}
