using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    JsonObject[] Classes=>doc["classes"]?.AsArray().Select(x=>x!.AsObject()).ToArray()??[];
    IEnumerable<JsonObject> AllClasses=>Classes.Concat(catalog["packs"]!.AsObject().Where(p=>p.Key!=Id)
        .SelectMany(p=>p.Value?["classes"]?.AsArray().Select(x=>x!.AsObject())??[]));
    string BaseJob(string job)=>AllClasses.FirstOrDefault(c=>c["id"]!.ToString()==job)?["base"]?.ToString()??job;

    JsonObject DefaultClass(string job){
        int index=Array.IndexOf(NativeJobs,job);
        var stats=catalog["baseStats"]![index]!;
        var c=new JsonObject{["displayName"]=JobTitle(job),["description"]="",["enabled"]=1,["races"]=4095,
            ["points"]=20,["gold"]=500,["equipment"]=index};
        foreach(var (k,i) in new[]{"strength","intelligence","dexterity","stamina"}.Select((k,i)=>(k,i)))
            c[k]=stats[i]!.DeepClone();
        return c;
    }
    void AddClass(string name,string job,string template,JsonObject? source=null,string? sourceTree=null){
        Pack.CheckId(name);
        string key=Id+"."+name;
        int slot=Enumerable.Range(8,(int)catalog["classEnd"]!-8).FirstOrDefault(i=>!AllClasses.Any(c=>c["slot"]!.ToString()==i.ToString()));
        if(slot==0 || TreeKeys.Contains(key))throw new InvalidOperationException("Choose a unique class ID and a free class slot.");
        var c=source?.DeepClone().AsObject()??DefaultClass(job);
        c["id"]=key;c["slot"]=slot;c["base"]=job;c["displayName"]=Pretty(name).Replace('_',' ');
        if(source==null)switch(template){
            case "Melee fighter":c["damage"]=8;c["healthGrowth"]=3;break;
            case "Ranged fighter":c["critical"]=5;break;
            case "Spellcaster":c["manaGrowth"]=4;c["mana"]=20;break;
            case "Hybrid":if(job=="warrior")c["weapon"]=15;c["manaGrowth"]=2;c["damage"]=5;break;
            case "Summoner":c["mana"]=40;c["regen"]=10;break;
            case "Support":c["healing"]=15;break;
        }
        (doc["classes"]??=new JsonArray()).AsArray().Add(c);
        if(sourceTree!=null){
            if(doc["skillTrees"]?[sourceTree] is JsonObject tree)
                (doc["skillTrees"]??=new JsonObject()).AsObject()[key]=tree.DeepClone();
            foreach(var skill in Skills.Where(s=>Assigned(s).Contains(sourceTree) && !Assigned(s).Contains(key)))
                SetAssignments(skill,Assigned(skill).Append(key));
        }
        if(template=="Minimal (one root)"){
            var edits=new JsonObject();
            for(int i=1;i<catalog["skillTrees"]![job]!.AsArray().Count;i++)edits["n"+i]=new JsonObject{{"removed",true}};
            (doc["skillTrees"]??=new JsonObject()).AsObject()[key]=edits;
        }
        Navigate("Classes",key);
    }
    void NewClass(JsonObject? source=null,string? sourceTree=null){
        var templates=new[]{"Melee fighter","Ranged fighter","Spellcaster","Hybrid","Summoner","Support","Minimal (one root)"};
        var bases=new[]{"warrior","ranger","wizard","warrior","shaman","cleric","warrior"};
        var parent=Choice(NativeJobs,sourceTree==null?"warrior":BaseJob(sourceTree));
        var preset=Choice(templates,templates[0],s=>parent.SelectedItem=bases[Array.IndexOf(templates,s)]);
        string? id=sourceTree==null?Ask("New class","Local ID","new_class",Field("Template",preset),Field("Compatibility class",parent)):
            Ask("Duplicate class","Local ID","new_class");
        if(id!=null)AddClass(id,(string)parent.SelectedItem,sourceTree==null?(string)preset.SelectedItem:"Copy",source,sourceTree);
    }
    void ClassForm(){
        var key=selected;
        bool native=NativeJobs.Contains(key);
        var c=native?doc["classOverrides"]?[key]?.AsObject():Classes.First(o=>o["id"]!.ToString()==key);
        Heading(native?JobTitle(key):c!["displayName"]!.ToString(),Btn("Duplicate",()=>NewClass(c,key)),Btn("Edit tree",()=>Navigate("Trees",key),true));
        var specs=Specializations.Where(s=>s["class"]!.ToString()==key).ToArray();
        if(specs.Length>0){
            var links=new WrapPanel();
            foreach(var spec in specs)links.Children.Add(Btn(spec["displayName"]!.ToString(),()=>Navigate("Trees",spec["id"]!.ToString())));
            Card("Specializations").Children.Add(links);
        }
        if(c==null){
            Hint("Original class · Overrides are off. Duplicate to create an independent class or enable settings for this class.");
            Form.Children.Add(Btn("Enable original class override",()=>{
                (doc["classOverrides"]??=new JsonObject()).AsObject()[key]=DefaultClass(key);Changed();Draw(false);
            }));return;
        }
        string job=BaseJob(key);
        Hint(native?"Original class override · Changes apply to this pack.":key+"   ·   Slot "+c["slot"]+"   ·   "+JobTitle(job)+" compatibility and combat animations");
        var profile=Card("Character creation");
        FrameworkElement EditText(string field,string label,int length){
            var input=new TextBox{Text=c[field]?.ToString()??"",MaxLength=length,TextWrapping=TextWrapping.Wrap};
            input.TextChanged+=(_,_)=>{c[field]=input.Text;Changed();};
            return Field(label,input);
        }
        Line(profile,EditText("displayName","Display name",22),Field("Class icon",IconPicker(c)));
        profile.Children.Add(EditText("description","Description",150));
        var active=new CheckBox{Content="Available in character creation",IsChecked=c["enabled"]?.ToString()!="0",Margin=new Thickness(4,10,4,4)};
        active.Click+=(_,_)=>{c["enabled"]=active.IsChecked==true?1:0;Changed();};
        profile.Children.Add(active);
        var races=new WrapPanel();
        var models=new[]{"Barbarian","Wood Elf","High Elf","Erudite","Dark Elf","Vah Shir","Iksar"};
        for(int i=0;i<7;i++){
            int mask=i<5?3<<(2*i):1<<(i+5);
            var flag=new CheckBox{Margin=new Thickness(4,7,8,4),Content=models[i],IsChecked=((c["races"]?.GetValue<int>()??4095)&mask)!=0};
            flag.Click+=(_,_)=>{
                int before=c["races"]?.GetValue<int>()??4095;
                c["races"]=flag.IsChecked==true?before|mask:before&~mask;Changed();
            };
            races.Children.Add(flag);
        }
        profile.Children.Add(races);
        var values=Card("Starting attributes and progression");
        FrameworkElement Num(string id,string label,int fallback=0){
            if(c[id]!=null)return Number(c,id,label);
            var box=new TextBox{Text=fallback.ToString()};
            box.TextChanged+=(_,_)=>{if(int.TryParse(box.Text,out int n))c[id]=n;else c[id]=box.Text;Changed();};
            return Field(label,box);
        }
        var stats=catalog["baseStats"]![Array.IndexOf(NativeJobs,job)]!;
        Line(values,Num("strength","Strength",(int)stats[0]!),Num("intelligence","Intelligence",(int)stats[1]!),
            Num("dexterity","Dexterity",(int)stats[2]!),Num("stamina","Stamina",(int)stats[3]!));
        Line(values,Num("points","Points to allocate",20),Num("skillPoints","Starting skill points"),Num("extraSkills","Extra skill points / level"));
        Line(values,Num("health","Bonus HP"),Num("healthGrowth","Bonus HP / level"),Num("mana","Bonus mana"),Num("manaGrowth","Bonus mana / level"));
        var bonus=Card("Innate bonuses");
        Line(bonus,Num("damage","Weapon damage %"),Num("critical","Critical chance %"),Num("healing","Healing received %"),Num("regen","Regeneration %"));
        var gear=Card("Equipment and starting inventory");
        int eq=c["equipment"]?.GetValue<int>()??Array.IndexOf(NativeJobs,job);
        Line(gear,Field("Equipment permissions",Choice(NativeJobs,NativeJobs[eq],s=>{c["equipment"]=Array.IndexOf(NativeJobs,s);Changed();})),Num("gold","Starting gold",500));
        var customGear=Items.Concat(catalog["packs"]!.AsObject().Where(p=>p.Key!=Id)
            .SelectMany(p=>p.Value?["gear"]?.AsArray().OfType<JsonObject>()??[])).ToArray();
        FrameworkElement Kit(string field,string title){
            var choices=new Dictionary<string,int>{{"Class default",0}};
            if(field!="weapon")choices.Add("Unequipped",608);
            foreach(var (id,name) in catalog["startGear"]![field]!.AsObject()){
                int number=int.Parse(id);
                string label=name!.ToString();
                var tier=catalog["armor"]?[label];
                if(tier!=null)label=$"{tier["tier"]} · {label}";
                choices[label]=number;
            }
            var bases=catalog["startGear"]![field]!.AsObject().Select(p=>p.Value!.ToString()).ToHashSet();
            var variants=new Dictionary<string,string>();
            foreach(var item in customGear.Where(x=>bases.Contains(x["base"]?.ToString()??""))){
                string id=item["id"]!.ToString();
                variants[$"{ItemTitle(item)}  /  {id}"]=id;
            }
            string current=c[field]?.ToString()??"0";
            string? chosen=choices.FirstOrDefault(p=>p.Value.ToString()==current).Key ??
                variants.FirstOrDefault(p=>p.Value==current).Key;
            if(chosen==null){
                chosen="Missing or incompatible  /  "+current;
                variants[chosen]=current;
            }
            var picker=Choice(choices.Keys.Take(field=="weapon"?1:2).Concat(variants.Keys.Order())
                .Concat(choices.Keys.Skip(field=="weapon"?1:2)),chosen,s=>{
                if(variants.TryGetValue(s,out var uid)){
                    RequireItemPack(uid);
                    c[field]=uid;
                }else if(choices[s]==0)c.Remove(field);
                else c[field]=choices[s];
                Changed();
            });
            picker.IsTextSearchEnabled=true;
            picker.MaxDropDownHeight=340;
            return Field(title,picker);
        }
        Line(gear,Kit("weapon","Weapon"),Kit("shield","Shield"));
        Line(gear,Kit("chest","Chest"),Kit("leggings","Leggings"));
        Line(gear,Kit("helmet","Head"),Kit("gloves","Gloves"),Kit("boots","Boots"));
        gear.Children.Add(Text("Custom items show their pack ID. Selecting one from another pack adds a dependency. A bow includes arrows. Shields require a one-handed weapon. Changes apply to new characters.",13));
        Line(gear,Num("potions","Healing potions (0 = default)"),Num("manaPotions","Mana potions (0 = default)"));
        var spells=new Dictionary<string,int>{{"Native defaults",0}};
        foreach(var node in TreeNodes(key).Values){
            if(node.Key.StartsWith("s")){
                if(node.Data["level"]?.ToString()=="1")spells[node.Name+" · "+node.Key]=int.Parse(node.Key[1..]);
            }
            else {
                var row=node.Key.StartsWith("n")?catalog["skillTrees"]![job]![int.Parse(node.Key[1..])]!.AsArray():
                    OriginalSkills().First(v=>v[6]!["ref"]!.ToString()==node.Key[1..]);
                if((int)row[1]! ==1 && (int)row[6]!["level"]! ==1)spells[node.Name+" · "+node.Key]=(int)row[0]!;
            }
        }
        int starter=c["starter"]?.GetValue<int>()??0;
        gear.Children.Add(Field("Additional starting skill",Choice(spells.Keys,spells.FirstOrDefault(p=>p.Value==starter).Key??"Missing skill",s=>{c["starter"]=spells[s];Changed();})));
        if(native)Form.Children.Add(Btn("Disable override",()=>{
            Links.Remove(key);doc["classOverrides"]!.AsObject().Remove(key);Changed();Refresh(false);
        }));
        else Form.Children.Add(Btn("Delete class",()=>{
            if(AllSpecializations.Any(s=>s["class"]!.ToString()==key))
                throw new InvalidOperationException("Move or delete this class’s specializations first.");
            int slot=c["slot"]!.GetValue<int>();
            var restricted=Items.FirstOrDefault(x=>slot<16?((x["classMask"]?.GetValue<int>()??0)&(1<<slot))!=0:x["classSlots"]?.AsArray().Any(v=>(int)v! ==slot)==true);
            if(restricted!=null)throw new InvalidOperationException($"Remove this class from {ItemTitle(restricted)} before deleting it.");
            if(!Confirm("Delete "+key+" and its tree? Saves using this class need the previous pack."))return;
            foreach(var skill in Skills.Where(s=>s["tree"]!.ToString()!="all" && Assigned(s).Contains(key)))
                SetAssignments(skill,Assigned(skill).Where(k=>k!=key));
            doc["skillTrees"]?.AsObject().Remove(key);Links.Remove(key);doc["classes"]!.AsArray().Remove(c);Navigate("Classes");
        }));
    }
}
