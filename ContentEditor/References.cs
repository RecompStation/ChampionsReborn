using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    sealed record RecordUse(string Page,string Key,string Title,string Detail,string PackId,string Focus="");
    static IEnumerable<(string key,JsonObject profile)> ProfilesIn(JsonObject source){
        foreach(var c in source["classes"]?.AsArray().OfType<JsonObject>()??[])
            yield return (c["id"]!.ToString(),c);
        foreach(var (key,c) in source["classOverrides"]?.AsObject()??new JsonObject())
            yield return (key,c!.AsObject());
    }
    static readonly string[] GearFields=["weapon","shield","helmet","chest","gloves","leggings","boots"];
    // Follow typed references, including numeric skill and class slots. Free text
    // containing a matching name or number is not a reference.
    IEnumerable<RecordUse> ReferencesTo(string section,string key)
    {
        var skill=section=="Skills"?Skills.FirstOrDefault(s=>s["id"]?.ToString()==key):null;
        var job=section=="Classes"?Classes.FirstOrDefault(c=>c["id"]?.ToString()==key):null;
        string? slot=skill?["slot"]?.ToString();
        string node="s"+slot;
        if(skill!=null)
            foreach(var tree in Assigned(skill).Intersect(TreeKeys))
                yield return new("Trees",tree,TreeLabel(tree),"Assigned skill",Id,node);
        if(section=="Items" && Items.FirstOrDefault(i=>i["id"]?.ToString()==key)?["set"] is JsonNode set && Sets.Contains(set.ToString()))
            yield return new("Sets",set.ToString(),SetTitle(set.ToString()),"Set membership",Id);
        if(section=="Sets")
            foreach(var i in Items.Where(i=>i["set"]?.ToString()==key))
                yield return new("Items",i["id"]!.ToString(),ItemTitle(i),"Set piece",Id);
        foreach(var (packId,pack) in catalog["packs"]!.AsObject().Where(p=>p.Key!=Id)
            .Select(p=>(p.Key,p.Value!.AsObject())).Prepend((Id,doc))){
            if(job!=null && int.TryParse(job["slot"]?.ToString(),out int index)){
                var gear=packId==Id?Items:pack["gear"]?.AsArray().OfType<JsonObject>()??[];
                foreach(var item in gear){
                    if((index<16 && int.TryParse(item["classMask"]?.ToString(),out var mask) && (mask&(1<<index))!=0) ||
                       item["classSlots"]?.AsArray().Any(n=>n?.ToString()==index.ToString())==true){
                        var id=item["id"]!.ToString();
                        yield return new("Items",id,packId==Id?ItemTitle(item):Pretty(id),"Can equip",packId);
                    }
                }
            }
            if(section=="Items")
                foreach(var (shop,offers) in pack["merchants"]?.AsObject()??new JsonObject()){
                    int count=offers!.AsArray().Count(o=>o?["item"]?.ToString()==key);
                    if(count>0)yield return new("Shops",shop,Pretty(shop),count==1?"Shop offer":$"{count} offers",packId);
                }
            if(section=="Assets")
                foreach(var (target,slots) in pack["bindings"]?.AsObject()??new JsonObject())
                    foreach(var (role,value) in slots!.AsObject().Where(p=>p.Value?.ToString()==key)){
                        string page=pack["skills"]?.AsArray().Any(s=>s?["id"]?.ToString()==target)==true?"Skills":
                            NativeJobs.Contains(target)||ProfilesIn(pack).Any(c=>c.key==target)?"Classes":"Items";
                        yield return new(page,target,Pretty(target),Words(role),packId);
                    }
            if(section=="Items" || slot!=null)
                foreach(var (id,c) in ProfilesIn(pack)){
                    string title=c["displayName"]?.ToString()??Pretty(id);
                    if(section=="Items")
                        foreach(string field in GearFields.Where(k=>c[k]?.ToString()==key))
                            yield return new("Classes",id,title,"Starting "+field,packId);
                    if(slot!=null && c["starter"]?.ToString()==slot)
                        yield return new("Classes",id,title,"Starting skill",packId);
                }
            if(slot!=null)
                foreach(var (tree,edits) in pack["skillTrees"]?.AsObject()??new JsonObject()){
                    var changes=edits!.AsObject();
                    string title=TreeKeys.Contains(tree)?TreeLabel(tree):Pretty(tree);
                    if(changes.ContainsKey(node) && (packId!=Id || !Assigned(skill!).Contains(tree)))
                        yield return new("Trees",tree,title,"Placed skill",packId,node);
                    foreach(var (id,v) in changes)
                        if(ExplicitLinks(v).Contains(node))
                            yield return new("Trees",tree,title,"Required by "+id,packId,id);
                }
            if(section is "Classes" or "Trees"){
                if(section=="Classes")
                    foreach(var spec in pack["specializations"]?.AsArray().OfType<JsonObject>()??[])
                        if(spec["class"]?.ToString()==key)
                            yield return new("Trees",spec["id"]!.ToString(),spec["displayName"]!.ToString(),"Specialization",packId);
                foreach(var s in pack["skills"]?.AsArray().OfType<JsonObject>()??[])
                    if(Assigned(s).Contains(key) && (s["tree"]?.ToString()!="all" || packId==Id))
                        yield return new("Skills",s["id"]!.ToString(),s["displayName"]!.ToString(),"On this tree",packId);
                if(packId!=Id && pack["skillTrees"]?[key]!=null)
                    yield return new("Trees",key,Pretty(key),"Tree edits",packId);
            }
        }
        if(section=="Shops" && doc["merchants"]?[key] is JsonArray lines)
            foreach(var line in lines){
                string item=line!["item"]!.ToString();
                yield return new("Items",item,Pretty(item),"Sold here",item.Split('.')[0]);
            }
    }

    void FindReferences(string section,string key)=>ReferenceDialog(section,key,false,out _);
    bool ReferenceDialog(string section,string key,bool removing,out string replacement)
    {
        replacement="";
        var rows=ReferencesTo(section,key).Distinct().ToArray();
        var body=new StackPanel{Margin=new Thickness(22)};
        var dialog=new Window{Owner=this,Title=removing?"Review removal":"Find references",
            Width=540,SizeToContent=SizeToContent.Height,WindowStartupLocation=WindowStartupLocation.CenterOwner,
            Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush"),Content=body};
        body.Children.Add(Text(EntryName(section,key),23,"#263E46",true));
        body.Children.Add(Text(rows.Length switch{0=>"No links found in this pack or other active packs.",1=>"1 link",_=>$"{rows.Length} links"},14));
        var list=new StackPanel();
        body.Children.Add(new ScrollViewer{Content=list,MaxHeight=Math.Max(135,ActualHeight*.33),
            VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Margin=new Thickness(0,10,0,12)});
        foreach(var use in rows){
            bool local=use.PackId==Id;
            var line=new DockPanel{Margin=new Thickness(0,4,0,4)};
            if(local){
                var open=Btn("Open",()=>{
                    dialog.Close();
                    if(use.Focus!="")treeFocus=use.Focus;
                    OpenTab(use.Page,use.Key);
                });
                DockPanel.SetDock(open,Dock.Right);line.Children.Add(open);
            }
            var labels=new StackPanel();
            labels.Children.Add(Text(use.Title,15,"#263E46",true));
            labels.Children.Add(Text(use.Page+"  ·  "+use.Detail+(local?"":"  ·  "+use.PackId+" (other pack)"),13,"#53666C"));
            line.Children.Add(labels);list.Children.Add(line);
        }
        bool blocked=rows.Any(r=>r.PackId!=Id);
        var options=new List<(string Label,string Key)>{("Remove links","")};
        var actions=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,
            Margin=new Thickness(0,16,0,0)};
        var cancel=Btn(removing?"Cancel":"Close",dialog.Close);
        cancel.IsCancel=true;actions.Children.Add(cancel);
        if(removing && blocked)
            body.Children.Add(Text("Another active pack uses this record. Update its links first.",14,"#A13929"));
        if(removing && !blocked){
            string note=section switch{
                "Items"=>"Shop offers will be removed. Classes will use their default starting gear.",
                "Sets"=>"Pieces will leave the set. Set-rarity items will become rare.",
                "Assets"=>"Links to this asset will be cleared. The source file will stay on disk.",
                "Classes"=>"The class and its tree will be deleted. Existing heroes may need the previous pack.",
                "Trees"=>"The specialization will be deleted. Skills stay in the library. Existing heroes may need the previous pack.",
                _=>"This removes the skill from trees and starting skills. Existing saves may need the previous pack."
            };
            if(rows.Length>0){
                if(section=="Sets")options.AddRange(Sets.Where(s=>s!=key).Select(s=>("Move pieces to "+SetTitle(s)+" · "+s,s)));
                if(section=="Assets")options.AddRange(AssetLibrary.Where(a=>a.Key!=key && a.Value?["kind"]?.ToString()==AssetLibrary[key]?["kind"]?.ToString())
                    .Select(a=>("Use "+a.Key,a.Key)));
                if(section=="Items" && rows.Any(r=>r.Page is "Shops" or "Classes")){
                    var type=Items.Single(i=>i["id"]!.ToString()==key)["type"]!.ToString();
                    options.AddRange(Items.Where(i=>i["id"]!.ToString()!=key && i["type"]?.ToString()==type)
                        .Select(i=>("Use "+ItemTitle(i)+" · "+i["id"],i["id"]!.ToString())));
                }
            }
            if(section=="Skills" && int.TryParse(ObjectAt(section,key)?["slot"]?.ToString(),out var number)
                && (Skills.Any(s=>int.TryParse(s["slot"]?.ToString(),out int n) && n>number) ||
                    OtherPacks.Any(p=>p["skillSlots"]?.AsArray().Any(slot=>(int)slot!>number)==true)))
                note+=$" Skill number {number} must be filled again before play. Later skills will keep their numbers.";
            var selector=Choice(options.Select(o=>o.Label),options[0].Label);
            var description=Text(note,14);
            if(options.Count>1){
                selector.SelectionChanged+=(_,_)=>description.Text=selector.SelectedIndex>0?
                    "Update links in this pack. The replacement keeps its own properties.":note;
                body.Children.Add(Field("What should happen to existing links?",selector));
            }
            body.Children.Add(description);
            var remove=Btn("Delete",()=>dialog.DialogResult=true,true);
            actions.Children.Add(remove);
            body.Children.Add(actions);
            if(dialog.ShowDialog()!=true)return false;
            replacement=options[Math.Max(0,selector.SelectedIndex)].Key;
            return true;
        }
        body.Children.Add(actions);dialog.ShowDialog();return false;
    }

    static void UpdateLinks(JsonObject pack,string section,string key,string replacement)
    {
        if(section=="Sets")
            foreach(var item in pack["definitions"]!.AsArray().OfType<JsonObject>().Where(i=>i["set"]?.ToString()==key)){
                if(replacement!="")item["set"]=replacement;
                else{
                    item.Remove("set");
                    if(item["rarity"]?.ToString()=="set")item["rarity"]="rare";
                }
            }
        if(section=="Items" && replacement!=""){
            Pack.GearRef(pack,key,replacement);
            foreach(var (_,offers) in pack["merchants"]?.AsObject()??new JsonObject())
                foreach(var offer in offers!.AsArray().OfType<JsonObject>().Where(o=>o["item"]?.ToString()==key))
                    offer["item"]=replacement;
        }
        if(section=="Assets" && pack["bindings"] is JsonObject bindings){
            foreach(var (id,slots) in bindings.ToArray()){
                var fields=slots!.AsObject();
                foreach(var role in fields.Where(p=>p.Value?.ToString()==key).Select(p=>p.Key).ToArray())
                    if(replacement!="")fields[role]=replacement;else fields.Remove(role);
                if(fields.Count==0)bindings.Remove(id);
            }
            if(bindings.Count==0)pack.Remove("bindings");
        }
    }

    bool ConfirmRemoval(string section,string key,Action remove)
    {
        if(!ReferenceDialog(section,key,true,out string replacement))return false;
        if(replacement!=""){
            // Validate a private copy before replacing any references in the live pack.
            var trial=doc.DeepClone().AsObject();
            UpdateLinks(trial,section,key,replacement);
            if(section=="Items"){
                var entries=trial["definitions"]!.AsArray();
                entries.Remove(entries.Single(i=>i?["id"]?.ToString()==key));
                trial["bindings"]?.AsObject().Remove(key);
            }else trial[section.ToLowerInvariant()]!.AsObject().Remove(key);
            Pack.Compiler("validate",Pack.Print(trial));
            if(trial["assets"]!=null || trial["bindings"]!=null){
                CopyAssets(Path.Combine(stage,"manifest.json"));
                Pack.Compiler("library",Pack.Print(new JsonObject{["folder"]=stage,["doc"]=trial.DeepClone()}));
            }
        }
        var before=doc.DeepClone().AsObject();
        try{
            UpdateLinks(doc,section,key,replacement);
            remove();
        }catch{
            doc=before;
            Refresh(false);
            throw;
        }
        return true;
    }

    void RemoveSkill(JsonObject skill){
        string key=skill["id"]!.ToString();
        ConfirmRemoval("Skills",key,()=>{
            string slot=skill["slot"]!.ToString();
            foreach(var (_,profile) in ProfilesIn(doc))
                if(profile["starter"]?.ToString()==slot)profile.Remove("starter");
            var placements=doc["skillTrees"]?.AsObject().Select(p=>p.Key).ToArray()??[];
            foreach(var tree in placements)Detach(skill,tree);
            Links.Remove(key);
            doc["skills"]!.AsArray().Remove(skill);
            Navigate("Skills");
        });
    }

    void CheckReferences()
    {
        const string key="reborn.emberfang";
        if(!ReferencesTo("Items",key).Any(u=>u.Page=="Shops" && u.Key=="hub" && u.PackId==Id))
            throw new InvalidOperationException("The shop reference is missing.");
        var trial=doc.DeepClone().AsObject();
        UpdateLinks(trial,"Items",key,"example.other");
        if(trial["merchants"]!["hub"]![0]!["item"]!.ToString()!="example.other" ||
           doc["merchants"]!["hub"]![0]!["item"]!.ToString()!=key)
            throw new InvalidOperationException("Replacing a shop item must only affect the trial copy.");
        trial["bindings"]=new JsonObject{{key,new JsonObject{{"icon","test.icon"}}}};
        UpdateLinks(trial,"Assets","test.icon","test.other");
        if(trial["bindings"]![key]!["icon"]!.ToString()!="test.other")throw new Exception("Asset replacement failed.");
        UpdateLinks(trial,"Assets","test.other","");
        if(trial["bindings"]!=null)throw new Exception("Empty asset binding left behind.");
        var piece=trial["definitions"]![0]!.AsObject();
        piece["set"]="one";piece["rarity"]="set";
        UpdateLinks(trial,"Sets","one","two");
        if(piece["set"]?.ToString()!="two")throw new Exception("Failed to move a set piece.");
        UpdateLinks(trial,"Sets","two","");
        if(piece["set"]!=null || piece["rarity"]?.ToString()!="rare")throw new Exception("Failed to detach a set piece.");
        var rule=GuidedRule("onHurt","explosion","health",45,20,30);
        string text=RuleSummary(rule);
        if(rule["origin"]?.ToString()!="caster" || !text.Contains("45%") || !text.Contains("30%") || !text.Contains("20-damage"))
            throw new Exception("Guided rule and description disagree.");
    }
}
