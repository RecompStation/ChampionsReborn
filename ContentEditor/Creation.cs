using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace RebornEditor;

public partial class Editor
{
    void CreateMenu(FrameworkElement sender)
    {
        var menu=new ContextMenu{PlacementTarget=sender,Placement=PlacementMode.Bottom};
        void Add(ItemsControl parent,string label,Action action){
            var entry=new MenuItem{Header=label};
            entry.Click+=(_,_)=>Run(action);
            parent.Items.Add(entry);
        }
        var equipment=new MenuItem{Header="Equipment"};
        menu.Items.Add(equipment);
        foreach(string family in catalog["bases"]!.AsObject().Select(p=>p.Key).Order())
            Add(family is "consumable" or "enhancement"?menu:equipment,Pretty(family),()=>CreateItemWizard(family));
        Add(equipment,"Generate equipment set…",GenerateSet);
        Add(equipment,"Empty set…",AddSet);
        var skills=new MenuItem{Header="Skill"};
        menu.Items.Add(skills);
        Add(skills,"Active skill…",()=>SkillWizard("Area spell"));
        Add(skills,"Passive skill…",()=>SkillWizard("Passive"));
        Add(skills,"Summon…",()=>SkillWizard("Summon"));
        Add(menu,"Class…",()=>NewClass());
        Add(menu,"Specialization…",()=>NewSpecialization(page switch{
            "Trees" when selected!=""=>TreeClass(selected),
            "Classes" when selected!=""=>selected,_=>JobKeys.First()}));
        Add(menu,"Shop offer…",CreateOffer);
        var assets=new MenuItem{Header="Asset"};
        menu.Items.Add(assets);
        Add(assets,"Import file…",()=>NewAsset());
        Add(assets,"Particle effect…",()=>NewAsset(true));
        Add(assets,"Copy from another pack…",CopyFromPack);
        menu.Items.Add(new Separator());
        Add(menu,"Edit multiple items…",()=>BulkEdit());
        menu.IsOpen=true;
    }

    void DuplicateCurrent(){
        if(string.IsNullOrEmpty(selected))throw new InvalidOperationException("Select an entry to copy.");
        switch(page){
            case "Items":AddItem(Items.First(i=>i["id"]!.ToString()==selected));break;
            case "Skills":SkillWizard("Area spell",Skills.First(i=>i["id"]!.ToString()==selected));break;
            case "Classes":NewClass(Classes.FirstOrDefault(o=>o["id"]!.ToString()==selected)??doc["classOverrides"]?[selected]?.AsObject(),selected);break;
            case "Trees" when Specialization(selected) is JsonObject spec:NewSpecialization(TreeClass(selected),spec);break;
            case "Assets":NewAsset(false,AssetLibrary[selected]!.AsObject());break;
            case "Sets":DuplicateSet(selected);break;
            default:Message("Choose an item, skill, class, specialization, set or asset to copy.");break;
        }
    }

    // Keep the dialog open on invalid input. No default Enter button, so typing
    // into a searchable dropdown cannot accidentally submit a batch operation.
    void CreationDialog(string title,FrameworkElement form,string submit,Action apply,Control? focus=null,double width=540)
    {
        var body=new DockPanel{Margin=new Thickness(20)};
        var win=new Window{Title=title,Owner=this,Width=Math.Min(width,SystemParameters.WorkArea.Width),
            MaxHeight=Math.Max(320,SystemParameters.WorkArea.Height-60),SizeToContent=SizeToContent.Height,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,FontFamily=FontFamily,FontSize=14,
            Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush"),Content=body};
        var heading=Text(title,22,"#182F39",true);
        heading.Margin=new Thickness(0,0,0,12);
        DockPanel.SetDock(heading,Dock.Top);body.Children.Add(heading);
        var error=Text("",14,"#A13929");
        var buttons=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,Margin=new Thickness(0,14,0,0)};
        var cancel=Btn("Cancel",win.Close);cancel.IsCancel=true;
        buttons.Children.Add(cancel);
        buttons.Children.Add(Btn(submit,()=>{
            try{apply();win.DialogResult=true;}
            catch(Exception ex){error.Text=ex.Message;}
        },true));
        DockPanel.SetDock(buttons,Dock.Bottom);body.Children.Add(buttons);
        var notice=new ScrollViewer{Content=error,MaxHeight=80,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};
        DockPanel.SetDock(notice,Dock.Bottom);body.Children.Add(notice);
        body.Children.Add(new ScrollViewer{Content=form,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Padding=new Thickness(0,0,0,8)});
        win.Loaded+=(_,_)=>{focus?.Focus();if(focus is TextBox box)box.SelectAll();};
        win.ShowDialog();
    }

    static string CreationName(string value,int max=40){
        value=value.Trim();
        if(value.Length==0 || value.Length>max || value.Any(ch=>ch<' ' || ch>'~'))
            throw new InvalidDataException($"Enter a name of 1 to {max} characters using English letters, digits or punctuation.");
        return value;
    }

    // Allocate IDs across all authored content, including earlier entries in
    // the same transaction. Display names can change independently afterwards.
    HashSet<string> UsedNames()=>Definitions.Select(x=>x!["id"]!.ToString())
        .Concat(Sets).Concat(TreeKeys).Concat(Skills.Select(s=>s["id"]!.ToString()))
        .Concat(AssetLibrary.Select(p=>p.Key)).ToHashSet(StringComparer.OrdinalIgnoreCase);
    string AllocateKey(string label,HashSet<string> used){
        string slug=Regex.Replace(label.ToLowerInvariant(),"[^a-z0-9]+","_").Trim('_');
        if(slug.Length==0 || !char.IsAsciiLetter(slug[0]))slug="new_"+slug;
        for(int i=1;;i++){
            var suffix=i==1?"":"_"+i;
            var key=slug[..Math.Min(24-suffix.Length,slug.Length)].TrimEnd('_')+suffix;
            if(used.Add(Id+"."+key))return key;
        }
    }
    static string SuggestedCopy(string name,int limit=40)=>name[..Math.Min(name.Length,limit-5)].TrimEnd()+" copy";

    void SkillWizard(string initial,JsonObject? source=null)
    {
        var form=new StackPanel();
        var name=new TextBox{Text=source==null?"New "+initial.ToLowerInvariant():SuggestedCopy(source["displayName"]!.ToString(),27),MaxLength=27};
        form.Children.Add(Field("Skill name",name));
        var templates=SkillTypes.ToDictionary(t=>t.Key,t=>t.Value[0]);
        templates["Badger summon"]="90";templates["Attribute bonus"]="passiveStrength";templates["Chain spell"]="chain";
        var copies=catalog["packs"]!.AsObject().Where(p=>p.Key!=Id)
            .SelectMany(p=>p.Value!["skills"]!.AsArray()).Select(s=>s!.AsObject())
            .Concat(Skills).Where(s=>s["template"]?.ToString()!="riposte")
            .DistinctBy(s=>s["id"]!.ToString()).ToArray();
        var picker=Choice(templates.Keys.Concat(copies.Select(c=>"Copy · "+c["displayName"]+" · "+c["id"])),initial);
        if(source==null)form.Children.Add(Field("Start with",picker));
        var options=TreeKeys.ToArray();
        var assign=Choice(options.Select(TreeLabel).Prepend("All class trees"),
            page=="Trees" && options.Contains(selected)?TreeLabel(selected):"All class trees");
        if(page=="Trees")assign.SelectedIndex=Array.IndexOf(options,selected)+1;
        if(source==null)form.Children.Add(Field("Add to",assign));
        form.Children.Add(Text(source==null?"The next available skill number is assigned automatically.":"The copy keeps its class access and progression but has its own ranks.",13));
        CreationDialog(source==null?"Create skill":"Duplicate skill",form,"Create skill",()=>{
            var label=CreationName(name.Text,27);
            if(!Regex.IsMatch(label,@"^[A-Za-z0-9][A-Za-z0-9 ]*$"))throw new InvalidDataException("Use letters, digits and spaces for skill names.");
            var key=AllocateKey(label,UsedNames());
            var item=source??(picker.SelectedIndex<templates.Count?null:copies[picker.SelectedIndex-templates.Count]);
            var tree=assign.SelectedIndex>0?options[assign.SelectedIndex-1]:"all";
            CreateSkill(key,item,item==null?templates[(string)picker.SelectedItem]:"",label,source==null?tree:null);
        },name);
    }

    void CreateOffer(){
        var ids=Items.Select(i=>i["id"]!.ToString()).Concat(catalog["packs"]!.AsObject()
            .Where(p=>p.Key!=Id).SelectMany(p=>p.Value!["items"]!.AsObject().Select(o=>o.Key))).Order().ToArray();
        if(ids.Length==0)throw new InvalidOperationException("Create an item before adding a shop offer.");
        var form=new StackPanel();
        var shop=Choice(Keys("shops"),page=="Shops" && selected!=""?selected:"hub");
        var labels=ids.Select(id=>Pretty(id)+" · "+id).ToArray();
        var item=Choice(labels,labels[Math.Max(0,Array.IndexOf(ids,selected))]);
        form.Children.Add(Field("Item",item));form.Children.Add(Field("Shop",shop));
        form.Children.Add(Text("Choosing an item from another pack adds that pack as a requirement.",13));
        CreationDialog("New shop offer",form,"Add offer",()=>AddOffer((string)shop.SelectedItem,ids[item.SelectedIndex]));
    }

    void CreateItemWizard(string kind="weapon",string? basis=null,JsonObject? source=null){
        kind=source?["type"]?.ToString()??kind;
        var form=new StackPanel();
        var suggestion=source==null?"New "+kind:SuggestedCopy(ItemTitle(source));
        var name=new TextBox{Text=suggestion,MaxLength=40};
        form.Children.Add(Field("Item name",name));
        var types=catalog["bases"]!.AsObject().Select(p=>p.Key).ToArray();
        var family=Choice(types.Select(Pretty),Pretty(kind));
        family.IsEnabled=source==null;
        var tier=new ComboBox();
        var template=new ComboBox();
        var model=new ComboBox();
        var info=Text("",13);
        info.Margin=new Thickness(0,12,0,4);
        var copies=Array.Empty<JsonObject>();
        string Family()=>types[family.SelectedIndex];
        JsonObject? Original()=>template.SelectedIndex>=3?copies[template.SelectedIndex-3]:null;
        void UseTemplate(){
            if(template.SelectedIndex<0)return;
            var original=Original();
            var next=original!=null?SuggestedCopy(ItemTitle(original)):"New "+Family();
            if(name.Text==suggestion)name.Text=next;
            suggestion=next;
            var key=original?["base"]?.ToString()??basis;
            model.SelectedItem=Bases(Family()).Contains(key)?key:NewItem("",Family())["base"]!.ToString();
            var rarity=original?["rarity"]?.ToString()??(template.SelectedIndex==1?"uncommon":template.SelectedIndex==2?"rare":"common");
            tier.ItemsSource=Keys("tiers").Where(t=>t!="set" || original?["set"]!=null).Select(Pretty).ToArray();
            tier.SelectedItem=Pretty(rarity);
            if(tier.SelectedIndex<0)tier.SelectedIndex=0;
            info.Text=template.SelectedIndex switch{
                0=>"No extra effects. Choose where it appears after creation.",
                1=>"Random shop stock with a 10% weight and the game price.",
                2=>"Random loot with a 5% weight. Eligible gear starts at level 10.",
                _=>"Keeps stats, set membership and linked art. Shop offers stay with the original. Random weights are capped at the remaining share for this base."
            };
        }
        void LoadType(){
            copies=source==null?Items.Where(i=>i["type"]!.ToString()==Family()).ToArray():[source];
            template.ItemsSource=new[]{"Blank item","Shop stock","Rare drop"}.Concat(copies.Select(c=>"Copy · "+ItemTitle(c)+" · "+c["id"])).ToArray();
            model.ItemsSource=Bases(Family());
            template.SelectedIndex=source==null?0:3;
            UseTemplate();
        }
        family.SelectionChanged+=(_,_)=>{basis=null;LoadType();};
        template.SelectionChanged+=(_,_)=>UseTemplate();
        LoadType();
        Line(form,Field("Type",family),Field("Rarity",tier));
        form.Children.Add(Field("Start with",template));
        var browse=Btn("Browse models…",()=>{
            if(PickLibraryBase(Family(),(string)model.SelectedItem) is string picked)model.SelectedItem=picked;
        });
        Line(form,Field("Base item",model),Field(" ",browse));
        form.Children.Add(info);
        CreationDialog(source==null?"Create item":"Create variation",form,"Create item",()=>{
            string id=CreateVariation(doc,CreationName(name.Text),Family(),(string)model.SelectedItem,
                ((string)tier.SelectedItem).ToLowerInvariant(),template.SelectedIndex,Original());
            Navigate("Items",id);
        },name);
    }

    string CreateVariation(JsonObject pack,string label,string family,string basis,string rarity,int template,JsonObject? original){
        string id=Id+"."+AllocateKey(label,UsedNames());
        var result=original?.DeepClone().AsObject()??MakeItem(id,family,basis);
        result["id"]=id;result["displayName"]=label;result["base"]=basis;
        result["rarity"]=rarity;
        if(template==1)result["shopBP"]=1000;
        if(template==2){
            result["lootBP"]=500;
            if(family!="enhancement")result["requirements"]=new JsonObject{["level"]=10};
        }
        UpgradeWeapon(result);
        var items=pack["definitions"]!.AsArray().OfType<JsonObject>().Where(i=>i["type"]!=null).ToArray();
        if(items.Length>=96)throw new InvalidDataException("This pack already has 96 items.");
        foreach(var field in new[]{"lootBP","shopBP"}){
            int available=10000-items.Where(i=>i["base"]?.ToString()==basis).Sum(i=>(int)i[field]!);
            if((int)result[field]!<=available)continue;
            if(original==null || available<0 || (available==0 && field=="lootBP" && result["lootAreas"]?.AsArray().Count>0))
                throw new InvalidDataException("The random weights for this base would exceed 100%. Try another base or lower the original weights.");
            result[field]=available;
        }
        pack["definitions"]!.AsArray().Add(result);
        if(original!=null && pack["bindings"]?[original["id"]!.ToString()] is JsonObject bindings)
            pack["bindings"]![id]=bindings.DeepClone();
        return id;
    }
}

