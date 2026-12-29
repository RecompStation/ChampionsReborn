using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    void SavedFilterMenu(ContextMenu menu){
        string prefix=page+"/";
        menu.Items.Add(new Separator());
        var saveFilter=new MenuItem{Header="Save this search…",IsEnabled=filters.Count>0 || Search.Text!=""};
        saveFilter.Click+=(_,_)=>Run(()=>{
            var name=Ask("Save this search","Name",Search.Text);
            if(string.IsNullOrWhiteSpace(name))return;
            string key=prefix+name.Trim();
            if(library.Saved.ContainsKey(key) && !Confirm("Replace the saved search "+name+"?"))return;
            library.Saved[key]=new(filters){["query"]=Search.Text};
            library.Save();Refresh(false);
        });
        menu.Items.Add(saveFilter);
        var clear=new MenuItem{Header="Delete saved search"};
        foreach(var (key,settings) in library.Saved.Where(f=>f.Key.StartsWith(prefix) && f.Value!=null).OrderBy(f=>f.Key)){
            var title=key[prefix.Length..];
            var apply=new MenuItem{Header=title};
            apply.Click+=(_,_)=>{
                filters.Clear();
                foreach(var (field,value) in settings)if(field!="query")filters[field]=value;
                updating=true;
                try{Search.Text=settings.GetValueOrDefault("query","");}finally{updating=false;}
                Refresh();
            };
            menu.Items.Add(apply);
            var remove=new MenuItem{Header=title};
            remove.Click+=(_,_)=>{
                if(!Confirm("Delete saved search "+title+"?"))return;
                library.Saved.Remove(key);library.Save();Refresh(false);
            };
            clear.Items.Add(remove);
        }
        if(clear.HasItems)menu.Items.Add(clear);
    }

    const string CurrentSource="Open pack", OriginalSource="Original game", CommandSource="Editor";
    sealed record LibraryEntry(string Category,string Id,string Name,string Detail,string Source=CurrentSource,
        string Kind="",string Basis="",ImageSource? Icon=null,AssetChoice? Asset=null,
        string Description="",Action? Invoke=null,string ActionLabel="Open"){
        public bool Local=>Source==CurrentSource;
        public bool Editable=>Local && Category!="Actions";
    }
    IEnumerable<LibraryEntry> LibraryRecords(JsonObject pack,string source,string folder){
        foreach(var item in pack["definitions"]!.AsArray().OfType<JsonObject>().Where(x=>x["type"]!=null)){
            string id=item["id"]!.ToString(),kind=item["type"]!.ToString(),basis=item["base"]!.ToString();
            yield return new("Items",id,ItemTitle(item),Pretty(item["rarity"]!.ToString())+" · "+basis,source,kind,basis,
                Description:Pretty(kind)+" · "+(item["price"]==null?"Game price":item["price"]+" gold"));
        }
        foreach(var (key,value) in pack["sets"]?.AsObject()??new JsonObject())
            yield return new("Sets",key,value?["displayName"]?.ToString()??Pretty(key),"Equipment set",source);
        foreach(var (key,value) in pack["assets"]?.AsObject()??new JsonObject()){
            var data=value!.AsObject();
            yield return AssetEntry(new(key,data,source==CurrentSource?AssetFolder(data):folder,source!=CurrentSource),source);
        }
        foreach(string field in new[]{"skills","classes","specializations"}){
            foreach(var data in (pack[field]?.AsArray()??new JsonArray()).OfType<JsonObject>()){
                string id=data["id"]!.ToString(),name=data["displayName"]!.ToString();
                if(field=="skills"){
                    string type=SkillType(data);
                    string basis=type=="Summon"?"pet:"+(data["companions"]?[0]?["creature"]??data["native"]):
                        type=="Passive"?"":"skill:"+(data["animation"]?.ToString()??"default");
                    string icon=data["icon"]?.ToString()??"0";
                    if(icon=="0")icon=SkillIconId(data).ToString();
                    yield return new("Skills",id,name,type+" · Level "+data["level"],source,type,basis,
                        SkillImage(catalog["skillIcons"]?[icon]),Description:"Ranks: "+data["maxRank"]);
                }else if(field=="classes"){
                    yield return new("Classes",id,name,"Custom class",source);
                    yield return new("Trees",id,name+" tree","Class tree",source);
                }else yield return new("Trees",id,name+" tree","Specialization · "+Pretty(data["class"]!.ToString()),source);
            }
        }
        foreach(string key in source==CurrentSource?Keys("shops"):pack["merchants"]?.AsObject().Select(k=>k.Key)??[])
            yield return new("Shops",key,key=="hub"?"Firiona":Pretty(key),(pack["merchants"]?[key]?.AsArray().Count??0)+" offers",source);
    }
    LibraryEntry AssetEntry(AssetChoice asset,string source){
        string kind=asset.Asset["kind"]!.ToString();
        return new("Assets",asset.Key,Pretty(asset.Key),Pretty(kind),source,kind,Asset:asset);
    }
    IEnumerable<LibraryEntry> EquipmentEntries(string kind){
        foreach(string basis in Bases(kind)){
            string description=catalog["armor"]?[basis] is JsonObject armor?
                armor["slot"]+" · "+armor["tier"]+" · "+Pretty(armor["source"]!.ToString()):Pretty(kind);
            yield return new("Equipment",basis,Pretty(basis),description,OriginalSource,kind,basis,
                Invoke:()=>CreateItemWizard(kind,basis),ActionLabel:"Create variation");
        }
    }
    IEnumerable<LibraryEntry> LibraryIndex(){
        foreach(var item in LibraryRecords(doc,CurrentSource,""))yield return item;
        if(!IsCheck){
            foreach(var root in new[]{"Base","Reborn","Official","Expansions"}){
                string directory=Pack.At("Content/"+root);
                if(!Directory.Exists(directory) || !Regular(directory))continue;
                string[] folders=root is "Base" or "Reborn"?[directory]:Directory.GetDirectories(directory);
                foreach(string folder in folders){
                    var file=Path.Combine(folder,"manifest.json");
                    if(!File.Exists(file) || !Regular(folder) || !Regular(file) || file.Equals(path,StringComparison.OrdinalIgnoreCase))continue;
                    LibraryEntry[] records;
                    try{
                        var other=Pack.Read(file);
                        string id=other["id"]!.ToString();
                        if(id==Id)continue;
                        records=LibraryRecords(other,"Pack · "+id,folder).ToArray();
                    }catch(Exception e) when(e is IOException or UnauthorizedAccessException or InvalidDataException or
                        System.Text.Json.JsonException or InvalidOperationException or NullReferenceException or ArgumentException){
                        continue; // Other packs in progress should not prevent editing this one.
                    }
                    foreach(var record in records)yield return record;
                }
            }
        }
        foreach(var job in NativeJobs){
            yield return new("Classes",job,JobTitle(job),"Original class");
            yield return new("Trees",job,JobTitle(job)+" tree","Class tree");
            foreach(var node in catalog["skillTrees"]![job]!.AsArray().OfType<JsonArray>()){
                var meta=node[6]!;
                yield return new("Skills",job+"/"+meta["ref"],node[5]!.ToString(),JobTitle(job)+" · Level "+meta["level"],
                    OriginalSource,JobTitle(job),Icon:SkillImage(catalog["skillIcons"]?[meta["spell"]!.ToString()]),
                    Description:meta["description"]?.ToString()??"",
                    Invoke:()=>Navigate("Trees",job),ActionLabel:"View class tree");
            }
        }
        foreach(var family in catalog["bases"]!.AsObject())
            foreach(var entry in EquipmentEntries(family.Key))yield return entry;
        var races=new[]{"Barbarian","Wood Elf","High Elf","Erudite","Dark Elf","Vah Shir","Iksar"};
        int i=0;
        foreach(string code in "bm bf wem wef hem hef em ef dem def vm im".Split(' ')){
            string name=races[i<10?i/2:i-5]+(i<10?(i%2==0?" · Male":" · Female"):"");
            yield return new("Characters",code,name,"Character model",OriginalSource,Basis:"character:"+code);
            ++i;
        }
        foreach(var id in CreatureIds())
            yield return new("Companions",id.ToString(),Creature(id),"Creature model",OriginalSource,Basis:"pet:"+id);
        foreach(var (key,icon) in catalog["skillIcons"]!.AsObject())
            yield return new("Icons",key,IconLabel(icon!["name"]!.ToString()),"Skill icon",OriginalSource,Icon:SkillImage(icon));
        foreach(string anim in new[]{"attack","block","evade","slam","cast"})
            yield return new("Animations",anim,Pretty(anim),"Character motion",OriginalSource,Basis:"skill:"+anim);
        foreach(var (name,action) in new (string,Action)[]{
            ("Create item",()=>CreateItemWizard()),("Create skill",AddSkill),("Create class",()=>NewClass()),
            ("Create specialization",()=>NewSpecialization(page switch{
                "Trees" when selected!=""=>TreeClass(selected),"Classes" when selected!=""=>selected,_=>JobKeys.First()})),
            ("Create shop offer",CreateOffer),("Create equipment set",AddSet),("Bulk edit items",()=>BulkEdit()),
            ("Generate equipment set",GenerateSet),("Import asset",()=>NewAsset()),("Create particle effect",()=>NewAsset(true)),
            ("Open test packs",()=>Navigate("Test packs")),("Check pack",()=>Navigate("Problems")),("Open pack settings",()=>Navigate("Pack"))})
            yield return new("Actions",name,name,"Command",CommandSource,Invoke:action,ActionLabel:"Run");
    }
    IEnumerable<int> CreatureIds()=>new[]{11,90}.Concat(Enumerable.Range(101,catalog["creaturePreviews"]!.AsArray().Count));
    void OpenLibrary()=>OpenLibrary(false);
    void OpenLibrary(bool grid)=>BrowseLibrary("Content browser",LibraryIndex().ToArray(),grid);
    string? PickLibraryBase(string family,string current){
        string? result=null;
        BrowseLibrary("Choose "+Pretty(family),EquipmentEntries(family).ToArray(),true,current,choice=>result=choice.Id);
        return result;
    }
    void ChooseGalleryOption(ComboBox box,LibraryEntry[] entries,string title){
        if(entries.Length==0)return;
        var button=Btn("Browse…",()=>{
            string current=entries.ElementAtOrDefault(box.SelectedIndex)?.Id??"";
            BrowseLibrary(title,entries,true,current,choice=>box.SelectedIndex=Array.IndexOf(entries,choice));
        });
        button.Padding=new Thickness(6,4,6,4);
        button.Margin=new Thickness(0,4,0,0);
        button.ToolTip=title;
        button.SetBinding(IsEnabledProperty,new System.Windows.Data.Binding("IsEnabled"){Source=box});
        box.Tag=button;
    }
    void AssetGallery(ComboBox box,Dictionary<string,AssetChoice> entries,string slot){
        var companions=CreatureIds().ToDictionary(Creature,id=>id);
        var rows=box.Items.Cast<string>().Select(label=>{
            if(entries.TryGetValue(label,out var a))return AssetEntry(a,a.External?"Pack · "+a.Key.Split('.')[0]:CurrentSource) with {Id=label};
            string basis=slot=="companion" && companions.TryGetValue(label,out int pet)?"pet:"+pet:
                slot=="animation"?"skill:"+label.ToLowerInvariant():"";
            return new LibraryEntry("Defaults",label,label,"Use original setting",OriginalSource,Basis:basis);
        }).ToArray();
        ChooseGalleryOption(box,rows,"Choose "+Pretty(slot));
    }
    void CheckLibrary(Action<FrameworkElement> inspect){
        var before=doc.ToJsonString();
        var entries=LibraryIndex().ToArray();
        BrowseLibrary("Content browser",entries,false,inspect:inspect);
        if(PickLibraryBase("weapon","shortsword")!="shortsword")throw new Exception("Invalid gallery selection");
        if(entries.Count(x=>x.Category=="Items" && x.Editable)!=Items.Count() ||
           entries.Count(x=>x.Category=="Characters")!=12 || entries.Count(x=>x.Category=="Companions")!=38 ||
           !entries.Any(x=>x.Id=="shortsword" && x.Invoke!=null && !x.Editable) ||
           !entries.Any(x=>x.Category=="Skills" && x.Source==OriginalSource) ||
           !entries.Any(x=>x.Category=="Actions" && x.Name=="Create skill") || doc.ToJsonString()!=before)
            throw new Exception("Incomplete content browser or browsing changed the pack");
    }
}
