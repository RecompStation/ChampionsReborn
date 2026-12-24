using System;
using System.IO;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace RebornEditor;

public partial class Editor
{
    sealed record AssetChoice(string Key,JsonObject Asset,string Folder,bool External)
    {
        public string Label=>External?Key+"  (copy from pack)":Key;
    }
    List<AssetChoice>? choices;
    IEnumerable<AssetChoice> AvailableAssets(string kinds)
    {
        choices??=DiscoverAssets();
        var types=kinds.Split(' ');
        return choices.Where(x=>types.Contains(x.Asset["kind"]?.ToString()));
    }
    static bool Regular(string entry)=>!File.GetAttributes(entry).HasFlag(FileAttributes.ReparsePoint);
    List<AssetChoice> DiscoverAssets()
    {
        var result=new List<AssetChoice>();
        foreach(var (key,value) in AssetLibrary)
            if(value is JsonObject a)result.Add(new(key,a,AssetFolder(a),false));
        foreach(var relative in new[]{"Content/Base","Content/Reborn","Content/Official","Content/Expansions"}){
            string root=Pack.At(relative);
            string[] folders;
            try{
                if(!Directory.Exists(root) || !Regular(root))continue;
                folders=relative is "Content/Base" or "Content/Reborn"?[root]:Directory.GetDirectories(root);
            }catch(Exception e) when(e is IOException or UnauthorizedAccessException){continue;}
            foreach(string folder in folders.Order()){
                string file=Path.Combine(folder,"manifest.json");
                try{
                    if(!Regular(folder) || !File.Exists(file) || !Regular(file) ||
                       string.Equals(file,path,StringComparison.OrdinalIgnoreCase))continue;
                    var other=Pack.Read(file);
                    string prefix=other["id"]!.ToString()+".";
                    if(prefix==Id+"." || other["assets"] is not JsonObject assets)continue;
                    foreach(var (key,value) in assets)
                        if(value is JsonObject a && key.StartsWith(prefix,StringComparison.Ordinal) &&
                           !result.Any(x=>x.Key==key))result.Add(new(key,a,folder,true));
                }catch(Exception e) when(e is IOException or UnauthorizedAccessException or InvalidDataException
                    or System.Text.Json.JsonException or InvalidOperationException or NullReferenceException){
                    // An incomplete neighboring pack must not block editing the current one.
                }
            }
        }
        return result;
    }
    ImageSource? AssetThumbnail(AssetChoice entry)
    {
        try{
            var file=entry.Asset["file"]?.ToString()??"";
            if(!System.Text.RegularExpressions.Regex.IsMatch(file,@"\A[a-f0-9]{64}\.png\z"))return null;
            var dir=Path.Combine(entry.Folder,"Assets");
            var src=Path.Combine(dir,file);
            if(!Regular(dir)||!Regular(src)||new FileInfo(src).Length>16<<20)return null;
            using var stream=File.OpenRead(src);
            var image=new BitmapImage();
            image.BeginInit();image.CacheOption=BitmapCacheOption.OnLoad;image.DecodePixelWidth=32;
            image.StreamSource=stream;image.EndInit();image.Freeze();
            return image;
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException or NotSupportedException or ArgumentException){return null;}
    }
    void StageExternal(JsonObject a,string folder)
    {
        Pack.Compiler("asset",Pack.Print(new JsonObject{["asset"]=a.DeepClone(),["folder"]=folder}));
        if(a["file"] is not JsonNode file)return;
        Directory.CreateDirectory(Path.Combine(stage,"Assets"));
        var dst=Path.Combine(stage,"Assets",file.ToString());
        if(!File.Exists(dst))File.Copy(Path.Combine(folder,"Assets",file.ToString()),dst);
    }
    string LocalAsset(AssetChoice entry)
    {
        if(!entry.External)return entry.Key;
        var a=entry.Asset;
        foreach(var pair in AssetLibrary)
            if(JsonNode.DeepEquals(pair.Value,a))return pair.Key;
        if(AssetLibrary.Count>=256)throw new InvalidDataException("The pack already contains 256 assets.");
        StageExternal(a,entry.Folder);
        string stem=entry.Key.Split('.').Last();
        if(!System.Text.RegularExpressions.Regex.IsMatch(stem,@"\A[a-z][a-z0-9_]*\z"))stem="imported";
        stem=stem[..Math.Min(23,stem.Length)];
        if(Items.Concat(Classes).Concat(Skills).Any(x=>x["id"]?.ToString()==Id+"."+stem))stem+="_art";
        string key=Id+"."+stem;
        for(int n=2;AssetLibrary.ContainsKey(key);n++)key=Id+"."+stem+"_"+n;
        doc["assets"]??=new JsonObject();
        AssetLibrary[key]=a.DeepClone();
        return key;
    }
    void BindAsset(string target,string slot,AssetChoice? choice)
    {
        if(choice!=null){
            string local=LocalAsset(choice);
            doc["bindings"]??=new JsonObject();
            Links[target]??=new JsonObject();
            Links[target]![slot]=local;
        }else if(Links[target] is JsonObject map){
            map.Remove(slot);
            if(map.Count==0)Links.Remove(target);
            if(Links.Count==0)doc.Remove("bindings");
        }
    }
}
