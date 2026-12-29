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
    sealed record AssetChoice(string Key,JsonObject Asset,string Folder,bool External,string? AsKind=null)
    {
        public string Label=>Key+(AsKind==null?"":"  (as "+AsKind+")")+(External?"  (copy from pack)":"");
    }
    List<AssetChoice>? choices;
    IEnumerable<AssetChoice> AvailableAssets(string kinds)
    {
        choices??=DiscoverAssets();
        var types=kinds.Split(' ');
        foreach(var entry in choices){
            string? kind=entry.Asset["kind"]?.ToString();
            if(types.Contains(kind))yield return entry;
            else if(kinds is "icon" or "portrait" or "texture" && kind is "icon" or "portrait" or "texture"){
                // PNG roles share a source and tint, but runtime bindings require
                // separate typed records. Model textures have a smaller size limit.
                if(kinds=="texture" && !FitsTexture(entry))continue;
                yield return entry with {AsKind=kinds};
            }
        }
    }
    static bool FitsTexture(AssetChoice entry){
        try{
            string file=entry.Asset["file"]?.ToString()??"";
            if(!System.Text.RegularExpressions.Regex.IsMatch(file,@"\A[a-f0-9]{64}\.png\z"))return false;
            string dir=Path.Combine(entry.Folder,"Assets"),src=Path.Combine(dir,file);
            if(!Regular(dir)||!Regular(src))return false;
            using var stream=File.OpenRead(src);
            Span<byte> header=stackalloc byte[24];
            stream.ReadExactly(header);
            return System.Buffers.Binary.BinaryPrimitives.ReadUInt32BigEndian(header[16..])<=1024 &&
                   System.Buffers.Binary.BinaryPrimitives.ReadUInt32BigEndian(header[20..])<=1024;
        }catch(Exception ex) when(ex is IOException or UnauthorizedAccessException){return false;}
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
            string key=src+"|"+File.GetLastWriteTimeUtc(src).Ticks;
            if(galleryImages.TryGetValue(key,out var cached))return cached;
            using var stream=File.OpenRead(src);
            var image=new BitmapImage();
            image.BeginInit();image.CacheOption=BitmapCacheOption.OnLoad;image.DecodePixelWidth=160;
            image.StreamSource=stream;image.EndInit();
            return CacheImage(key,image);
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
        if(!entry.External && entry.AsKind==null)return entry.Key;
        var a=entry.Asset;
        if(entry.AsKind!=null){
            a=a.DeepClone().AsObject();
            a["kind"]=entry.AsKind;
        }
        foreach(var pair in AssetLibrary)
            if(JsonNode.DeepEquals(pair.Value,a))return pair.Key;
        if(AssetLibrary.Count>=256)throw new InvalidDataException("The pack already contains 256 assets.");
        StageExternal(a,entry.Folder);
        string stem=entry.Key.Split('.').Last();
        if(!System.Text.RegularExpressions.Regex.IsMatch(stem,@"\A[a-z][a-z0-9_]*\z"))stem="imported";
        stem=stem[..Math.Min(23,stem.Length)];
        if(entry.AsKind!=null)stem+="_"+entry.AsKind;
        if(Items.Concat(Classes).Concat(Skills).Any(x=>x["id"]?.ToString()==Id+"."+stem))stem+="_art";
        string key=Id+"."+stem;
        for(int n=2;AssetLibrary.ContainsKey(key);n++)key=Id+"."+stem+"_"+n;
        doc["assets"]??=new JsonObject();
        AssetLibrary[key]=a.DeepClone();
        return key;
    }
    // Native values remain the gameplay fallback when a pack visual is selected.
    System.Windows.Controls.ComboBox ContentChoice(IEnumerable<string> values,string current,Action<string> change,string? slot)
    {
        if(slot==null)return Choice(values,current,change);
        string target=selected;
        string kind=slot switch{
            "companion"=>"creature","animation"=>"animation","impactSound" or "sound"=>"sound",_=>"particle"
        };
        var entries=AvailableAssets(kind).ToDictionary(x=>x.Label);
        if(entries.Count==0 && slot is not ("animation" or "companion"))return Choice(values,current,change);
        string? bound=Links[target]?[slot]?.ToString();
        var box=Choice(values.Concat(entries.Keys),bound!=null && entries.ContainsKey(bound)?bound:current,value=>Run(()=>{
            if(entries.TryGetValue(value,out var entry)){
                try{BindAsset(target,slot,entry);Changed();}
                finally{Draw(false);}
            }else{
                if(bound!=null)BindAsset(target,slot,null);
                change(value);
                if(bound!=null)Draw(false);
            }
        }));
        if(bound!=null)box.ToolTip="Choose a built-in option to unlink this asset. Default: "+current;
        AssetGallery(box,entries,slot);
        return box;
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
