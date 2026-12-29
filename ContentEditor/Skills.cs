using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Controls;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace RebornEditor;

public partial class Editor
{
    JsonObject[] Skills => doc["skills"]?.AsArray().Select(n=>n!.AsObject()).ToArray() ?? [];
    static readonly string[] Templates = ["fireRing","heal","fireWeapons","riposte","diseaseBolt","passiveStrength","passiveIntelligence","passiveDexterity","passiveStamina","native","trait"];

    static string TemplateName(string key)=>key switch {
        "native"=>"Original action",
        "trait"=>"Custom passive",
        "fireRing"=>"Modular spell",
        "heal"=>"Healing aura",
        "fireWeapons"=>"Fire weapons",
        "riposte"=>"Riposte (passive)",
        "diseaseBolt"=>"Disease bolt",
        _ when key.StartsWith("passive")=>"Passive · "+key[7..],
        _=>key
    };

    void AddSkill()=>NewSkill(null);
    void NewSkill(JsonObject? source)
    {
        var choices=SkillTypes.ToDictionary(pair=>pair.Key,pair=>pair.Value[0]);
        choices["Badger summon"]="90";
        choices["Attribute bonus"]="passiveStrength";
        choices["Chain spell"]="chain";
        var examples=catalog["packs"]!.AsObject().Where(p=>p.Key!=Id)
            .SelectMany(p=>p.Value!["skills"]!.AsArray()).Select(s=>s!.AsObject())
            .Concat(Skills).Where(s=>s["template"]?.ToString()!="riposte")
            .DistinctBy(s=>s["id"]!.ToString()).ToDictionary(s=>$"Copy · {s["displayName"]} ({s["id"]})");
        var picker=Choice(choices.Keys.Concat(examples.Keys),"Area spell");
        var key=source==null
            ?Ask("New skill","Skill ID without pack prefix","new_skill",Field("Starting template",picker))
            :Ask("Duplicate skill","New skill ID without pack prefix","skill_copy",
                Text("Copies class access, effects, progression and text. Each tree gets a separate new node.",13));
        if(key==null)return;
        var label=(string)picker.SelectedItem;
        if(source==null && examples.TryGetValue(label,out var example)){
            var copy=example.DeepClone().AsObject();
            copy["tree"]=page=="Trees"?selected:"all";
            CreateSkill(key,copy,"");
        }else CreateSkill(key,source,choices[label]);
    }
    void CreateSkill(string key,JsonObject? source,string action)
    {
        Pack.CheckId(key);
        if(source?["template"]?.ToString()=="riposte")
            throw new InvalidOperationException("Only one custom riposte can be active. Share this skill through Class trees instead.");
        var uid=Id+"."+key;
        if(Specialization(uid)!=null || Skills.Any(x=>x["id"]!.ToString()==uid))throw new InvalidOperationException("Choose an unused skill ID.");
        var slots=Skills.Select(x=>x["slot"]!.GetValue<int>()).ToHashSet();
        foreach(var pack in catalog["packs"]!.AsObject())
            if(pack.Key!=Id)foreach(var slotId in pack.Value!["skillSlots"]!.AsArray())slots.Add(slotId!.GetValue<int>());
        int slot=Enumerable.Range(102,(int)catalog["slotEnd"]!-102).FirstOrDefault(i=>!slots.Contains(i));
        if(slot==0)throw new InvalidOperationException("All 128 custom save slots are occupied across installed packs.");
        var skill=source?.DeepClone().AsObject()??new JsonObject{
            ["tree"]=page=="Trees"?selected:"all",["template"]="fireRing",
            ["level"]=1,["maxRank"]=10,["mana"]=12,["cooldown"]=90,
            ["power"]=35,["perRank"]=7,["radius"]=8
        };
        skill["slot"]=slot;skill["id"]=uid;
        string name=Pretty(key);
        skill["displayName"]=name[..Math.Min(name.Length,27)].Trim();
        if(source==null)ConfigureAction(skill,action);
        (doc["skills"]??=new JsonArray()).AsArray().Add(skill);
        if(page=="Trees"){treeFocus="s"+slot;Navigate("Trees",selected);}
        else Navigate("Skills",uid);
    }

    sealed record IconOption(int Id,string Label,ImageSource? Image,AssetChoice? Asset=null);
    static string IconLabel(string key)=>key switch {
        "ressurect"=>"Resurrect","tagarsinsect"=>"Tagar's Insect","pussstorm"=>"Pus Storm",
        "raiseskeleton"=>"Raise Skeleton","raisearmy"=>"Raise Army","multishot"=>"Multi Shot",
        "battlechant"=>"Battle Chant","heatarrow"=>"Heat Arrow","heatweapons"=>"Heat Weapons",
        "groundpound"=>"Ground Pound","cycloneattack"=>"Cyclone Attack","bloodlust"=>"Bloodlust",
        "drowsy"=>"Drowsy","criticalhit"=>"Critical Hit","giantgrowth"=>"Giant Growth",
        "engulfingdarkness"=>"Engulfing Darkness","unspokenword"=>"Unspoken Word",
        "hammerofwrath"=>"Hammer of Wrath","ringoffire"=>"Ring of Fire",
        "coneoffrost"=>"Cone of Frost","coneoffire"=>"Cone of Fire",
        "shockoffrost"=>"Shock of Frost","shockoffire"=>"Shock of Fire",
        _=>System.Globalization.CultureInfo.InvariantCulture.TextInfo.ToTitleCase(
            System.Text.RegularExpressions.Regex.Replace(key,
                @"(?<=[a-z])(weapons|arrows?|beam|bolt|storm|shield|trail|light|fire|frost|healing|undead|armor|strike|touch|wind|step|enemy|axe|insect|flares|tap|badger|call|blade)$"," $1"))
    };
    static ImageSource? SkillImage(JsonNode? item){
        if(item?["pixels"] is not JsonNode raw)return null;
        byte[] pixels=Convert.FromBase64String(raw.ToString());
        for(int i=0;i<pixels.Length;i+=4)(pixels[i],pixels[i+2])=(pixels[i+2],pixels[i]);
        return BitmapSource.Create(32,32,96,96,PixelFormats.Bgra32,null,pixels,128);
    }
    ComboBox IconPicker(JsonObject skill)
    {
        var picker=new ComboBox {MaxDropDownHeight=335,IsTextSearchEnabled=true,Height=46};
        var icons=catalog["skillIcons"]!.AsObject();
        picker.ItemTemplate=(DataTemplate)FindResource("SkillIcon");
        TextSearch.SetTextPath(picker,"Label");
        void Add(int id,string label,JsonNode? data){
            var item=new IconOption(id,label,SkillImage(data));
            picker.Items.Add(item);
            if(id==(skill["icon"]?.GetValue<int>()??0))picker.SelectedItem=item;
        }
        int donor=new[]{95,55,13,9,4,51,51,51,51,skill["native"]?.GetValue<int>()??1,51}[Math.Max(0,Array.IndexOf(Templates,skill["template"]?.ToString()??""))];
        if(skill["template"]==null)Add(0,"No icon",null);
        else Add(0,"Template default",icons[donor.ToString()]);
        string target=selected,slot=skill["template"]==null?"portrait":"icon";
        string? bound=Links[target]?[slot]?.ToString();
        IconOption? active=null;
        foreach(var entry in AvailableAssets(slot)){
            var item=new IconOption(-1,entry.Label,AssetThumbnail(entry),entry);
            picker.Items.Add(item);
            if(entry.Key==bound)active=item;
        }
        foreach(var pair in icons.OrderBy(x=>x.Value!["name"]!.ToString()))
            Add(int.Parse(pair.Key),IconLabel(pair.Value!["name"]!.ToString()),pair.Value);
        if(active!=null)picker.SelectedItem=active;
        picker.SelectionChanged+=(_,_)=>Run(()=>{
            if(picker.SelectedItem is not IconOption option)return;
            bool redraw=bound!=null || option.Asset!=null;
            try{
                BindAsset(target,slot,option.Asset);
                if(option.Asset==null){
                    if(option.Id==0)skill.Remove("icon");else skill["icon"]=option.Id;
                }
                Changed();
            }finally{if(redraw)Draw(false);}
        });
        return picker;
    }

    void Effects(JsonObject skill,string template)
    {
        var choices=catalog["skillChoices"]!.AsObject();
        var numbers=catalog["skillNumbers"]!.AsObject();
        var view=new SkillDiagram(skill);
        FrameworkElement Option(string key,string label){
            var list=choices[key]!.AsArray().Select(x=>x!.ToString()).ToArray();
            var box=ContentChoice(list.Select(Pretty),Pretty(skill[key]?.ToString()??list[0]),choice=>{
                string value=list.Single(x=>Pretty(x)==choice);
                if(value==list[0])skill.Remove(key);else skill[key]=value;
                Changed();view.InvalidateVisual();
                if(key=="animation")Preview.SetItem("skill:"+value,skill["displayName"]!.ToString());
                if(key is "status" or "stacking")Draw(false);
            },key switch{
                "animation" or "sound"=>key,"impact"=>"impactSound",
                "particle"=>ActionKey(skill) is "bolt" or "chain"?"travel":"cast",_=>null
            });
            return Field(label,box);
        }
        FrameworkElement Amount(string key,string label){
            var limits=numbers[key]!.AsArray();
            var box=new TextBox{Text=(skill[key]??limits[2])!.ToString()};
            box.TextChanged+=(_,_)=>{
                if(box.Text==limits[2]!.ToString())skill.Remove(key);
                else if(int.TryParse(box.Text,out int n))skill[key]=n;
                else skill[key]=box.Text;
                Changed();view.InvalidateVisual();
            };
            return Field($"{label}  ·  {limits[0]}–{limits[1]}",box);
        }
        var presentation=Card("Presentation");
        var description=new TextBox{Text=skill["description"]?.ToString()??"",MaxLength=144};
        description.TextChanged+=(_,_)=>{
            if(description.Text=="")skill.Remove("description");else skill["description"]=description.Text;
            Changed();
        };
        if(template.StartsWith("passive") || template is "trait" or "riposte")
            Line(presentation,Field("Skill icon",IconPicker(skill)));
        else Line(presentation,Field("Skill icon",IconPicker(skill)),Option("animation","Casting motion"));
        Line(presentation,Field(template.StartsWith("passive")?"Details text  ·  optional":"Details text  ·  leave empty for the original description",description));
        if(template!="fireRing")return;
        var area=Card("Delivery and visuals");
        area.Children.Add(view);
        area.Children.Add(Text("Animated targeting guide   ·   The guide shows the delivery shape. Cloud affects targets inside the initial area.",12));
        string shape=ActionKey(skill),status=skill["status"]?.ToString()??"none";
        Line(area,Option("element","Damage type"));
        if((skill["travel"]?["flightFx"]?.ToString()??"automatic")=="automatic")Line(area,Option("particle","Particle effect"));
        Line(area,Option("sound","Cast sound"));
        if((skill["travel"]?["impactSound"]?.ToString()??"default")=="default")Line(area,Option("impact","Hit sound"));
        if(shape!="cloud")Line(area,Amount("speed","Speed (ft/s)"));
        if(shape is "bolt" or "chain")Line(area,Amount("range","Range (ft)"));
        if(shape=="chain")Line(area,Amount("targets","Chain hits"));
        if(shape=="cloud" || status!="none")Line(area,Amount("duration",shape=="cloud"?"Cloud and status duration":"Status duration (ticks)"));
        var secondary=Card("Secondary effects");
        Line(secondary,Option("trigger","Condition"),Amount("chance","Chance (%)"),Amount("bonus","Extra damage"));
        Line(secondary,Option("status","Status"),Amount("drain","Heal on hit (%)"));
        if(status!="none"){
            if(status!="freeze")Line(secondary,Amount("strength",status=="slow"?"Slow (%)":"Damage per tick"));
            Line(secondary,Option("stacking","Repeated applications"));
            if((skill["stacking"]?.ToString()??"refresh")!="refresh")Line(secondary,Amount("stacks","Stack limit"));
        }
        secondary.Children.Add(Text("Wounded checks the caster below half health. Finisher checks the target below half health. First affects the first hit only. Burn and poison deal damage every 30 ticks.",13));
    }

    void ShowMotion(JsonObject skill)
    {
        if(skill["template"]!.ToString().StartsWith("passive") || skill["template"]!.ToString()=="trait")Preview.Clear();
        else if(SkillType(skill)=="Summon")Preview.SetItem("pet:"+(skill["companions"]?[0]?["creature"]??skill["native"]),skill["displayName"]!.ToString(),PreviewSources(skill["id"]!.ToString()));
        else Preview.SetItem("skill:"+(skill["animation"]?.ToString()??"default"),skill["displayName"]!.ToString());
    }
    void SkillForm()
    {
        var skill=Skills.Single(s=>s["id"]!.ToString()==selected);
        ShowMotion(skill);
        Heading("Skill",EditPlacement(skill),Btn("Duplicate",()=>NewSkill(skill)),Btn("Delete",()=>{
            if(!Confirm("Remove "+selected+"? This may make existing characters incompatible."))return;
            foreach(var job in Assigned(skill))Detach(skill,job);
            Links.Remove(selected);doc["skills"]!.AsArray().Remove(skill);
            Navigate("Skills");
        }));
        Hint(selected+"   ·   "+ClassLabel(skill)+"   ·   All races");
        var summary=Text("",14,"#215951",true);
        var basics=Card("Identity and progression");
        var name=new TextBox{Text=skill["displayName"]!.ToString(),MaxLength=27};
        name.TextChanged+=(_,_)=>{skill["displayName"]=name.Text;Changed();ShowMotion(skill);};
        name.TextChanged+=(_,_)=>{
            if(Records.SelectedItem is ListBoxItem {Content:StackPanel body} && body.Children[0] is TextBlock label)
                label.Text=name.Text;
        };
        string template=skill["template"]!.ToString();
        bool attribute=template.StartsWith("passive");
        TypePicker(basics,skill);
        Line(basics,Field("Display name",name),Field("Class trees",SkillClasses(skill)));
        var unlock=Text("",13,"#943B26");
        void CheckLevel(){
            unlock.Text=int.TryParse(skill["level"]?.ToString(),out int first) &&
                int.TryParse(skill["maxRank"]?.ToString(),out int count) && (long)first+count-1>60
                ? $"Rank {count} requires level {(long)first+count-1}. Characters can only reach level 60." : "";
            unlock.Visibility=unlock.Text==""?Visibility.Collapsed:Visibility.Visible;
        }
        Line(basics,Number(skill,"slot","Save slot  ·  102–229"),Number(skill,"level","Unlock level  ·  1–60",extra:CheckLevel),
            Number(skill,"maxRank","Ranks  ·  1–20",extra:()=>{Update();CheckLevel();}));
        basics.Children.Add(unlock);CheckLevel();
        basics.Children.Add(Text("Keep published slots stable. Allocate consecutive slots across all packs, starting with Flame Nova at 102.",13));
        var rankPanel=Card("Rank progression");
        rankPanel.Children.Add(Text($"Overrides   {skill["progression"]?.AsObject().Count??0}    ·    Rank text   {(skill["rankDescription"]==null?"Automatic":"Custom")}",13));
        rankPanel.Children.Add(Btn("Edit progression and descriptions…",()=>RankEditor(skill),true));
        if(SkillType(skill)=="Summon")SummonForm(skill);
        else if(template=="native")NativeForm(skill);
        CombatForm(skill,template);
        CompositeForm(skill,template);
        Effects(skill,template);
        if(template is "trait" or "native")return;
        var effects=Card(attribute?"Passive bonus":"Casting and scaling");
        bool passive=template=="riposte" || attribute;
        if(!passive)Line(effects,Number(skill,"mana","Mana cost"),Number(skill,"cooldown","Cooldown in ticks"));

        void Update(){
            int Get(string k)=>int.TryParse(skill[k]?.ToString(),out var n)?n:0;
            if(attribute){
                summary.Text=string.Join("     ",Enumerable.Range(1,Math.Clamp(Get("maxRank"),1,20))
                    .Select(i=>$"Rank {i}   +{Get("power")+(long)(i-1)*Get("perRank")}"));
                return;
            }
            summary.Text=$"Rank 1   {Get("power")}      ·      Rank {Get("maxRank")}   {Get("power")+((long)Get("maxRank")-1)*Get("perRank")}";
        }
        Line(effects,Number(skill,"power",attribute?"Bonus at rank 1":"Base power",extra:Update),Number(skill,"perRank",attribute?"Bonus per extra rank":"Power per rank",extra:Update));
        if(template=="fireRing")Line(effects,Number(skill,"radius",ActionKey(skill)=="chain"?"Jump distance (ft)":ActionKey(skill)=="bolt"?"Hit radius (ft)":"Radius in feet  ·  1–30"));
        if(skill["progression"]?["power"]!=null)
            effects.Children.Add(Text("Power uses your rank override. Open Rank progression for the effective values.",13));
        else effects.Children.Add(summary);
        Update();
        effects.Children.Add(Text(template switch{
            "fireRing"=>"Power scales with rank. Choose the action above, then adjust its element and particles.",
            "heal"=>"Restores a percentage of the caster’s health and heals nearby allies.",
            "fireWeapons"=>"Adds fire damage to weapons for 10 seconds.",
            "riposte"=>"Passive counterattack with a 10% trigger chance. Only one riposte can be registered.",
            _ when attribute=>"Adds "+template[7..]+" automatically while learned. Maximum bonus 200. No casting or shortcut needed.",
            _=>"Ranged disease projectile."
        }));
    }
}
