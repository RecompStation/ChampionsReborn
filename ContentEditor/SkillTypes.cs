using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Collections.Generic;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    // Categories are inferred from the existing pack identity. Opening or
    // changing the preview of an old skill never rewrites it.
    static readonly Dictionary<string,string[]> SkillTypes=new(){
        ["Area spell"]=["ring","76","cone","cloud","18","56","95","7","57","23","58","80"],
        ["Projectile"]=["bolt","chain","diseaseBolt","4","8","37","89","46","43","44","45","47"],
        ["Beam"]=["1","59"],
        ["Melee"]=["49","34","38","41","84","16","42","17"],
        ["Movement"]=["35","67","6"],
        ["Buff"]=["fireWeapons","13","12","14","26","97","98","99","54","96","94","5","15","62","78","65"],
        ["Aura"]=["heal","10","51","77","53","33","81"],
        ["Healing"]=["55","50","86","68"],
        ["Control"]=["52","31","32","85","20","21","36","39","40","66","88","87"],
        ["Summon"]=["11","90"],
        ["Raise army"]=["91"],
        ["Utility"]=["75","72","22","70","69"],
        ["Passive"]=["trait","passiveStrength","passiveIntelligence","passiveDexterity","passiveStamina","riposte"]
    };
    static string ActionKey(JsonObject skill)=>skill["template"]!.ToString() switch{
        "native"=>skill["native"]!.ToString(),
        "fireRing"=>skill["shape"]?.ToString()??"ring",
        var key=>key
    };
    static string SkillType(JsonObject skill)=>SkillTypes.First(p=>p.Value.Contains(ActionKey(skill))).Key;
    static JsonObject Pet(int id)=>new(){
        ["creature"]=id,["count"]=1,["limit"]=1,["seconds"]=0,["health"]=100,["damage"]=100,
        ["guard"]=0,["scaling"]=0,["level"]=1,["formation"]=0,["behavior"]=0,["arrival"]=0,["departure"]=0,["size"]=100
    };
    string Creature(int id)=>id switch {
        11=>"Skeleton Warrior",90=>"Badger",
        103=>"Ant Queen",104=>"Archer",109=>"Cyclops II",116=>"G Spawn",
        120=>"Lesser Demon",130=>"Sick Cyclops",131=>"Snow Beast",
        133=>"Undead Knight",135=>"War Boar",
        _=>Pretty(catalog["creaturePreviews"]![id-101]!.ToString())
    };
    void ConfigureAction(JsonObject skill,string key)
    {
        string old=skill["template"]!.ToString();
        bool native=int.TryParse(key,out int id);
        string next=native?"native":Templates.Contains(key)?key:"fireRing";
        if(old!=next || native){
            skill.Remove("columns");skill.Remove("companions");skill.Remove("native");
            foreach(var field in catalog["skillChoices"]!.AsObject().Concat(catalog["skillNumbers"]!.AsObject()))
                if(field.Key!="animation")skill.Remove(field.Key);
        }
        if(skill["travel"] is JsonObject travel){
            if(next is not ("fireRing" or "native" or "heal" or "fireWeapons" or "diseaseBolt"))skill.Remove("travel");
            else{
                if(key!="bolt")foreach(string field in new[]{"count","aim","bounce","pierce","spread","lifetime"})travel.Remove(field);
                if(key!="cone")travel.Remove("arc");
                if(next!="fireRing"){
                    foreach(string field in new[]{"flightFx","hitFx","impactSound"})travel.Remove(field);
                    if(id is not (11 or 90))travel.Remove("origin");
                }
            }
        }
        skill["template"]=next;
        if(native){
            skill["native"]=id;
            if(id is 11 or 90)skill["companions"]=new JsonArray(Pet(id));
        }
        if(next=="fireRing"){
            if(key=="ring")skill.Remove("shape");else skill["shape"]=key;
        }
        bool passive=next.StartsWith("passive") || next is "riposte" or "trait";
        if(passive)skill.Remove("animation");
        if(next.StartsWith("passive") && !old.StartsWith("passive")){
            skill["power"]=2;skill["perRank"]=1;skill["mana"]=0;skill["cooldown"]=0;
        }
        if(next=="trait" && skill["effects"]==null)skill["effects"]=new JsonArray(NewEffect());
    }
    void ChangeAction(JsonObject skill,string key)
    {
        ConfigureAction(skill,key);
        Changed();Navigate("Skills",selected);
    }
    void TypePicker(Panel panel,JsonObject skill)
    {
        string type=SkillType(skill);
        var names=OriginalSkills().Where(v=>(int)v[1]! ==1).DistinctBy(v=>(int)v[0]!)
            .ToDictionary(v=>v[0]!.ToString(),v=>v[5]!.ToString()+" · #"+v[0]);
        string Label(string key)=>names.TryGetValue(key,out var title)?title:
            Templates.Contains(key)?TemplateName(key):Pretty(key);
        var types=Choice(SkillTypes.Keys,type,t=>Run(()=>ChangeAction(skill,SkillTypes[t][0])));
        if(type=="Summon" || SkillTypes[type].Length==1)Line(panel,Field("Skill type",types));
        else {
            var options=SkillTypes[type].ToDictionary(Label,k=>k);
            Line(panel,Field("Skill type",types),Field("Action",Choice(options.Keys,Label(ActionKey(skill)),k=>Run(()=>ChangeAction(skill,options[k])))));
        }
    }
    void SummonForm(JsonObject skill)
    {
        var top=Card("Summoning");
        Line(top,Number(skill,"mana","Mana per cast"),Number(skill,"cooldown","Cooldown in updates"));
        top.Children.Add(Text("Friendly companions fight for the caster. Up to six active companions per player across all custom groups. Each entry has its own limit.",13));
        if(skill["companions"] is not JsonArray pets){
            int id=(int)skill["native"]!;
            top.Children.Add(Text(Creature(id)+" · Original summon rules",14));
            Columns(top,skill,"columns",id);
            top.Children.Add(Btn("Configure companion group…",()=>{
                if(skill["columns"]!=null && !Confirm("Replace original scaling columns with dedicated companion settings?"))return;
                skill.Remove("columns");skill["companions"]=new JsonArray(Pet(id));Changed();Draw(false);
            }));
            return;
        }
        void Update(){
            skill["native"]=(int)pets[0]!["creature"]! ==90?90:11;
            Changed();Draw(false);
        }
        if(AvailableAssets("creature particle").Any())
            top.Children.Add(Text("Custom models and effects apply to the whole group. Preview creature shows the underlying creature. Choose a built-in entry to clear the shared override.",13));
        var choices=new[]{11,90}.Concat(Enumerable.Range(101,catalog["creaturePreviews"]!.AsArray().Count))
            .ToDictionary(Creature,id=>id);
        foreach(var entry in pets){
            var pet=entry!.AsObject();
            int id=(int)pet["creature"]!;
            var card=entry==pets[0]?top:Card("Second companion");
            var choice=ContentChoice(choices.Keys.OrderBy(label=>label),Creature(id),name=>{
                int to=choices[name];
                var other=pets.FirstOrDefault(o=>o!=pet && (int)o!["creature"]! ==to);
                if(other!=null)other["creature"]=id;
                pet["creature"]=to;Update();Preview.SetItem("pet:"+to,Creature(to));
            },"companion");
            Line(card,Field("Creature",choice),Btn("Preview creature",()=>Preview.SetItem("pet:"+id,Creature(id))));
            if(id>=101)card.Children.Add(Text("Uses friendly melee AI with this creature’s model and animations. Enemy spells and boss mechanics are disabled.",13));
            Line(card,Number(pet,"count","Quantity per cast"),Number(pet,"limit","Maximum active"));
            Line(card,Number(pet,"seconds","Lifetime (sec) · 0 for no timer"),Number(pet,"size","Model size (%) · 50–175"));
            ComboBox Select(string key,params string[] labels)=>ContentChoice(labels,labels[(int)pet[key]!],v=>{
                pet[key]=Array.IndexOf(labels,v);Changed();Draw(false);
            },key is "arrival" or "departure"?key:null);
            var scaling=Field("Level scaling",Select("scaling","Original rank growth","Match caster level","Fixed level"));
            if((int)pet["scaling"]! ==2)Line(card,scaling,Number(pet,"level","Level · 1–60"));
            else Line(card,scaling);
            Line(card,Number(pet,"health","Health (%)"),Number(pet,"damage","Damage (%)"),Number(pet,"guard","Reduction (%)"));
            Line(card,Field("Spawn location",Select("formation","Original placement","Near caster","Around caster")),
                Field("Behaviour",Select("behavior","Original AI","Stay near caster","Guard spawn area")));
            string[] effects=["Original only","Embers","Frost","Arcane","Nature"];
            Line(card,Field("Spawn effect",Select("arrival",effects)),Field("Expiry effect",Select("departure",effects)));
            card.Children.Add(Text("Lifetime is up to 600 seconds. Health and damage range from 10 to 500%. Incoming damage reduction caps at 90%. Stay near caster recalls at 12 feet. Guard recalls at 8 feet.",13));
            if(pets.Count>1)card.Children.Add(Btn("Remove "+Creature(id),()=>{pets.Remove(pet);Update();}));
            else card.Children.Add(Btn("+ Add companion",()=>{int to=id==11?90:11;pets.Add(Pet(to));Update();Preview.SetItem("pet:"+to,Creature(to));},true));
        }
        top.Children.Add(Btn("Preview cast",()=>Preview.SetItem("skill:"+(skill["animation"]?.ToString()??"default"),skill["displayName"]!.ToString())));
    }
}
