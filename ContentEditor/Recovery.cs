using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Threading;

namespace RebornEditor;

public partial class Editor
{
    // Each window owns a separate recovery folder. Keep imported assets with
    // the draft so recovering never depends on the lifetime of the temp folder.
    readonly DispatcherTimer draftTimer=new(){Interval=TimeSpan.FromSeconds(2)};
    readonly string session=Guid.NewGuid().ToString("N");
    string? testRecovery;
    string RecoveryRoot=>testRecovery??Path.Combine(EditorHome,"Recovery");
    string DraftHome=>Path.Combine(RecoveryRoot,session);
    string DraftFile=>Path.Combine(DraftHome,"draft.json");
    sealed record Draft(int ProcessId,long Start,string Checkout,string File,byte[]? Original,string Saved,string Document);
    static void AtomicText(string file,string content){
        string tmp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
        try{File.WriteAllText(tmp,content);File.Move(tmp,file,true);}
        finally{if(File.Exists(tmp))File.Delete(tmp);}
    }
    void ResetHistory(string baseline){
        ForgetDraft();
        ClearTabs();
        positions.Clear();selected="";
        history.Clear();future.Clear();last=baseline;
    }
    void ScheduleDraft(){
        if(IsCheck)return;
        if(!Dirty){ForgetDraft();return;}
        if(!draftTimer.IsEnabled)draftTimer.Start();
    }
    void WriteDraft(){
        draftTimer.Stop();
        if((IsCheck && testRecovery==null) || !Dirty)return;
        try{
            Directory.CreateDirectory(DraftHome);
            CopyAssets(DraftFile);
            using var process=Process.GetCurrentProcess();
            AtomicText(DraftFile,JsonSerializer.Serialize(new Draft(process.Id,process.StartTime.ToFileTimeUtc(),
                Pack.Root,path,original,saved,doc.ToJsonString())));
        }catch(Exception ex){
            Message("Could not back up your draft. Save a copy. "+ex.Message,true);
        }
    }
    void ForgetDraft(){
        draftTimer.Stop();
        if(!IsCheck || testRecovery!=null)RemoveDraft(DraftHome);
    }
    void RemoveDraft(string folder){
        try{
            var target=new DirectoryInfo(folder);
            if(!target.Exists || !Guid.TryParseExact(target.Name,"N",out _) ||
               !string.Equals(target.Parent?.FullName,Path.GetFullPath(RecoveryRoot),StringComparison.OrdinalIgnoreCase) ||
               target.Attributes.HasFlag(FileAttributes.ReparsePoint))return;
            File.Delete(Path.Combine(folder,"draft.json"));
            var assets=new DirectoryInfo(Path.Combine(folder,"Assets"));
            if(assets.Exists && !assets.Attributes.HasFlag(FileAttributes.ReparsePoint)){
                foreach(var file in assets.GetFiles())
                    if(System.Text.RegularExpressions.Regex.IsMatch(file.Name,@"^[0-9a-f]{64}\.(png|glb|wav)$"))file.Delete();
                assets.Delete();
            }
            target.Delete();
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException){Message("An older recovery copy is still on disk.",true);}
    }
    static bool InUse(Draft d){
        try{
            using var proc=Process.GetProcessById(d.ProcessId);
            return proc.StartTime.ToFileTimeUtc()==d.Start;
        }catch(ArgumentException){return false;}
        catch(InvalidOperationException){return false;}
        catch(System.ComponentModel.Win32Exception){return true;}
    }
    static bool SourceMatches(Draft draft)=>draft.Original!=null && File.Exists(draft.File) &&
        new FileInfo(draft.File).Length==draft.Original.Length && File.ReadAllBytes(draft.File).SequenceEqual(draft.Original);

    void OfferRecovery(bool manual=false){
        if(IsCheck)return;
        if(Directory.Exists(RecoveryRoot)){
            foreach(var directory in new DirectoryInfo(RecoveryRoot).GetDirectories().OrderByDescending(d=>d.LastWriteTimeUtc)){
                if(!Guid.TryParseExact(directory.Name,"N",out _) || directory.Name==session ||
                   directory.Attributes.HasFlag(FileAttributes.ReparsePoint))continue;
                var file=new FileInfo(Path.Combine(directory.FullName,"draft.json"));
                if(!file.Exists || file.Length>4*1024*1024)continue;
                Draft? draft;
                try{draft=JsonSerializer.Deserialize<Draft>(File.ReadAllText(file.FullName));}
                catch(JsonException){continue;}
                if(draft==null || draft.Checkout!=Pack.Root || InUse(draft))continue;
                var recovered=JsonNode.Parse(draft.Document)!.AsObject();
                var result=MessageBox.Show(this,$"Recover {recovered["id"]} from {file.LastWriteTime:g}?\n\nYes opens the draft. No deletes this backup. Cancel keeps it for later.",
                    "Recover unsaved changes",MessageBoxButton.YesNoCancel,MessageBoxImage.Question,MessageBoxResult.Cancel);
                if(result==MessageBoxResult.Cancel)return;
                if(result==MessageBoxResult.No){RemoveDraft(directory.FullName);continue;}
                if(!Discard())return;
                var assets=Path.Combine(directory.FullName,"Assets");
                if(Directory.Exists(assets)){
                    Directory.CreateDirectory(Path.Combine(stage,"Assets"));
                    foreach(var src in Directory.EnumerateFiles(assets)){
                        string name=Path.GetFileName(src);
                        if(!System.Text.RegularExpressions.Regex.IsMatch(name,@"^[0-9a-f]{64}\.(png|glb|wav)$"))continue;
                        string dst=Path.Combine(stage,"Assets",name);
                        if(!File.Exists(dst))File.Copy(src,dst);
                    }
                }
                bool same=SourceMatches(draft);
                ResetHistory(draft.Document);
                path=same?draft.File:"";original=same?draft.Original:null;saved=same?draft.Saved:"";
                doc=recovered;
                Navigate("Pack");
                WriteDraft();
                if(File.Exists(DraftFile))RemoveDraft(directory.FullName);
                Message(same?"Recovered draft. Review your changes before saving.":"Recovered as a new copy. Choose Save as to keep it.");
                return;
            }
        }
        if(manual)Message("No other drafts are available.");
    }
}
