using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Controls;
using System.Text.RegularExpressions;

namespace RebornEditor;

public partial class Editor
{
    static string Words(string value)=>Pretty(Regex.Replace(value,"([a-z])([A-Z])","$1 $2"));
    static JsonObject NewEffect()=>new(){
        ["kind"]="damagePercent",["event"]="learned",["amount"]=5,["growth"]=1,
        ["chance"]=100,["below"]=100,["duration"]=180,["radius"]=12
    };
    void CompositeForm(JsonObject skill,string template,Panel? target=null,string? original=null)
    {
        var effects=skill["effects"]?.AsArray();
        var box=target??Card(template=="trait"?"Passive effects":"Additional effects");
        box.Children.Add(Text("Learned effects work even when the skill is off the shortcut bar. Health checks use the owner’s current health.",13));
        var events=catalog["effectEvents"]!.AsArray().Select(v=>v!.ToString()).ToArray();
        var kinds=catalog["effectKinds"]!.AsArray().Select(v=>v!.ToString()).ToArray();
        bool active=template is "fireRing" or "native" or "heal" or "fireWeapons" or "diseaseBolt";
        string[] Events(string kind)=>catalog["effectRules"]![kind]![1]!.AsArray().Select(v=>(int)v!)
            .Where(i=>(i!=5 || template=="fireRing") && (i!=1 && i!=2 || active)).Select(i=>events[i]).ToArray();
        foreach(var node in effects??new JsonArray()){
            var e=node!.AsObject();
            string kind=e["kind"]!.ToString(),trigger=e["event"]!.ToString();
            var available=Events(kind);
            var choose=Choice(kinds.Select(Words),Words(kind),label=>{
                var k=kinds.Single(x=>Words(x)==label);
                e["kind"]=k;e["event"]=Events(k)[0];
                e["amount"]=1;e["growth"]=0;
                e["chance"]=100;e["below"]=100;
                Changed();Draw(false);
            });
            Line(box,Field("Effect",choose),Field("Trigger",Choice(available.Select(Words),Words(trigger),label=>{
                e["event"]=available.Single(x=>Words(x)==label);Changed();Draw(false);
            })));
            if(!available.Contains(trigger))box.Children.Add(Text("Choose a trigger supported by this template.",13,"#943B26"));
            int cap=(int)catalog["effectRules"]![kind]![0]!;
            bool percent=kind is "criticalChance" or "dodgeChance" or "damageReduction" or "damagePercent" or "lifeSteal" or "vulnerability" or "slow";
            if(kind!="freeze")Line(box,Number(e,"amount",percent?"Rank 1 (%)":"Rank 1"),Number(e,"growth","Per extra rank"));
            if(kind is not ("strength" or "intelligence" or "dexterity" or "stamina"))
                Line(box,Number(e,"chance","Trigger chance (%)"),Number(e,"below","Below HP % (100 = any)"));
            if(trigger=="afterCast" || kind is "freeze" or "slow" or "poison" or "burn")
                Line(box,Number(e,"duration","Duration in updates"));
            if(trigger=="partyAura" || kind=="healParty")Line(box,Number(e,"radius","Party radius in feet"));
            box.Children.Add(Text(kind switch {
                "criticalChance"=>"Chance to double credited damage. Trigger chance is a separate roll.",
                "dodgeChance"=>"Chance to avoid incoming damage. Trigger chance is a separate roll.",
                "vulnerability"=>"Increases incoming damage.",
                "burn" or "poison"=>"Damage every 30 updates. Repeated applications refresh the effect.",
                _=>$"Maximum value at final rank   {cap}"
            },13));
            box.Children.Add(Btn("Remove "+Words(kind),()=>{
                effects!.Remove(e);
                if(effects.Count==0){
                    skill.Remove("effects");
                    if(original!=null){
                        doc["skillBonuses"]!.AsObject().Remove(original);
                        if(doc["skillBonuses"]!.AsObject().Count==0)doc.Remove("skillBonuses");
                    }
                }
                Changed();Draw(false);
            }));
        }
        if((effects?.Count??0)<8)box.Children.Add(Btn("+ Add effect",()=>{
            if(original!=null && skill.Parent==null)
                (doc["skillBonuses"]??=new JsonObject()).AsObject()[original]=skill;
            (skill["effects"]??=new JsonArray()).AsArray().Add(NewEffect());Changed();Draw(false);
        },true));
    }

    void NativeForm(JsonObject skill)
    {
        var panel=Card(SkillType(skill)+" settings");
        int id=(int)skill["native"]!;
        var action=OriginalSkills().First(v=>(int)v[1]! ==1 && (int)v[0]! ==id);
        panel.Children.Add(Text(action[5]!.ToString(),15,"#215951",true));
        if(id==91)panel.Children.Add(Text("Reanimates nearby corpses. You need fallen enemies in range.",13));
        panel.Children.Add(Text(action[6]!["description"]!.ToString(),14));
        if(action[6]!["warning"]!.ToString() is string warning && warning.Length>0)
            panel.Children.Add(Text(warning,13,"#943B26"));
        panel.Children.Add(Text("Uses the original action, equipment requirements and visuals. Some actions also check original skill IDs. Test on a spare character.",13,"#943B26"));
        Line(panel,Number(skill,"mana","Mana per cast"),Number(skill,"cooldown","Cooldown in updates"));
        if(id is 43 or 44 or 45 or 46 or 47)
            panel.Children.Add(Text("Check that every selected class can equip a bow and arrows."+ (id==46?" Arrow count affects ammunition used.":""),13,"#943B26"));
        if(id is 98 or 99)panel.Children.Add(Text("Check throwing axe access for each selected class.",13,"#943B26"));
        Columns(panel,skill,"columns",id);
    }

    static string ColumnMeaning(int id,int i)=>(id,i) switch {
                (11,0) or (90,0)=>" · Level",
                (11,1)=>" · Enchant %",
                (91,0)=>" · Radius",
                (91,1)=>" · Corpses",
                (91,2)=>" · Health %",
                (31 or 32 or 39 or 40 or 52 or 85 or 88,0)=>" · Targets",
                (31 or 32 or 39 or 40 or 52 or 85 or 88,1)=>" · Duration",
                (31 or 32 or 39 or 40 or 52 or 85 or 88,2)=>" · Chance %",
                (55 or 86 or 50,0)=>" · Heal %",
                (55 or 86,1)=>" · Aura radius",
                (55 or 86,2)=>" · Ally heal %",
                (33 or 53 or 81,0)=>" · Critical %",
                (33 or 53 or 81,1)=>" · Duration",
                (33 or 53 or 81,2)=>" · Aura radius",
                (41 or 84,0)=>" · Damage %",
                (41 or 84,1)=>" · Revolutions",
                (41 or 84,2)=>" · Control %",
                (1 or 4 or 7 or 16 or 18 or 23 or 34 or 35 or 38 or 43 or 44 or 45 or 47 or 49 or 56 or 57 or 58 or 70,0)=>" · Damage",
                (34 or 49,1)=>" · Stun %",
                (43 or 44 or 45 or 46 or 47,1)=>" · Velocity",
                (38 or 70,1)=>" · Radius",
                (51,0)=>" · Damage %",
                (51,1)=>" · Speed %",
                (51 or 77 or 78,2)=>" · Duration",
                (65,0)=>" · Growth %",
                (75,0)=>" · Arrows",
                (2,0)=>" · Ranged dodge",
                (46,0)=>" · Bow damage %",
                (46,2)=>" · Arrow count",
                (95,0)=>" · Radius",
                (95,1)=>" · Damage",
                _=>""
            };

    void Columns(Panel panel,JsonObject owner,string key,int id)
    {
        var original=catalog["nativeColumns"]?[id.ToString()]?.AsArray();
        if(original==null || original.Count==0){
            panel.Children.Add(Text("No editable scaling columns found in the local build.",13));return;
        }
        panel.Children.Add(Text("Original scaling · column meanings depend on the action. Growth 125 means +1.25 per rank. Reset restores the original value.",13));
        foreach(var item in original){
            var data=item!.AsObject();
            int i=(int)data["index"]!;
            var row=owner[key]?.AsArray().FirstOrDefault(v=>(int)v!["index"]! ==i)?.AsObject();
            string meaning=ColumnMeaning(id,i);
            string title=$"Column {i+1}{meaning} · {data["base"]} + {(int)data["growth100"]!/100.0:0.##} per rank";
            if(row==null){
                panel.Children.Add(Btn("Edit "+title,()=>{
                    var copy=data.DeepClone().AsObject();
                    copy["base"]=Math.Max(1,(int)data["base"]!);
                    copy["growth100"]=Math.Max(0,(int)data["growth100"]!);
                    if(key!="columns" && doc["skillOverrides"]==null)doc["skillOverrides"]=owner;
                    (owner[key]??=new JsonArray()).AsArray().Add(copy);Changed();Draw(false);
                }));
            }else{
                panel.Children.Add(Text(title,13));
                Line(panel,Number(row,"base","Base"),Number(row,"growth100","Growth × 100"),Btn("Reset",()=>{
                    owner[key]!.AsArray().Remove(row);
                    if(owner[key]!.AsArray().Count==0){
                        owner.Remove(key);
                        if(owner.Count==0 && doc["skillOverrides"]==owner)doc.Remove("skillOverrides");
                    }
                    Changed();Draw(false);
                }));
            }
        }
    }

    int expandedOverride;
    void OverrideForm(Panel panel,int id)
    {
        var key=id.ToString();
        bool active=doc["skillOverrides"]?[key]!=null || doc["skillBonuses"]?[key]!=null;
        if(catalog["nativeColumns"]?[key]?.AsArray().Count is null or 0){
            panel.Children.Add(Text("Fixed original ID · additional bonuses only.",13));
        }
        if(!active && expandedOverride!=id){
            panel.Children.Add(Btn("Override original for all classes…",()=>{
                if(!Confirm("This changes the original ability for every class using it, including existing characters. Saved ranks stay unchanged. Choose a bonus or scaling column to override."))return;
                expandedOverride=id;Draw(false);
            }));return;
        }
        panel.Children.Add(Text("Pack-wide override · all classes and existing characters",13,"#943B26",true));
        var owner=doc["skillOverrides"]?.AsObject()??new JsonObject();
        if(catalog["nativeColumns"]?[key]?.AsArray().Count>0)Columns(panel,owner,key,id);
        CompositeForm(doc["skillBonuses"]?[key]?.AsObject()??new JsonObject(),"trait",panel,key);
        panel.Children.Add(Btn(active?"Restore original values":"Cancel override",()=>{
            if(active){
                owner.Remove(key);if(owner.Count==0)doc.Remove("skillOverrides");
                doc["skillBonuses"]?.AsObject().Remove(key);
                if(doc["skillBonuses"]?.AsObject().Count==0)doc.Remove("skillBonuses");
                Changed();
            }
            expandedOverride=0;Draw(false);
        }));
    }
}
