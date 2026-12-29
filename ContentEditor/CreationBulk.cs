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
    sealed record BulkPlan(string? Rarity=null,int? Level=null,int? Price=null,int? Loot=null,int? Shop=null,
        int? Damage=null,string? Element=null,int Min=1,int Max=1,JsonObject? Access=null,string? FixedShop=null);
    void ChangeItems(JsonObject draft,IEnumerable<string> ids,BulkPlan change){
        var targets=ids.ToHashSet();
        if(targets.Count==0)throw new InvalidDataException("Select one or more items.");
        foreach(var item in draft["definitions"]!.AsArray().OfType<JsonObject>().Where(i=>i["type"]!=null)){
            var key=item["id"]!.ToString();
            if(!targets.Remove(key))continue;
            var family=item["type"]!.ToString();
            if(change.Rarity!=null){
                if(change.Rarity=="set" && item["set"]==null)throw new InvalidDataException($"{ItemTitle(item)} must belong to a set first.");
                item["rarity"]=change.Rarity;
            }
            if(change.Price==-1)item.Remove("price");
            else if(change.Price is int price)item["price"]=price;
            if(change.Loot is int loot){
                if(loot==0 && item["lootAreas"]?.AsArray().Count>0)
                    throw new InvalidDataException($"Clear the loot areas on {ItemTitle(item)} first.");
                item["lootBP"]=loot;
            }
            if(change.Shop is int stock)item["shopBP"]=stock;
            if(change.Access!=null)ApplyClassAccess(item,change.Access);
            if(change.Level is int level){
                if(family=="enhancement")throw new InvalidDataException("Enhancements use the level of the base item.");
                UpgradeWeapon(item);
                (item["requirements"]??=new JsonObject())["level"]=level;
            }
            if(change.Damage!=null || change.Element!=null){
                if(family!="weapon")throw new InvalidDataException("Choose only weapons to edit damage or element.");
                UpgradeWeapon(item);
                if(change.Damage is int damage){
                    if(damage==0)item["effects"]?.AsObject().Remove("damage");
                    else (item["effects"]??=new JsonObject())["damage"]=damage;
                }
                if(change.Element=="None"){
                    item.Remove("element");item.Remove("min");item.Remove("max");
                }else if(change.Element!=null){
                    item["element"]=change.Element;item["min"]=change.Min;item["max"]=change.Max;
                }
            }
            if(SlotCount(item)>4)throw new InvalidDataException($"{ItemTitle(item)} has no free modifier slot. Remove an effect or requirement first.");
            if(change.FixedShop!=null && !(draft["merchants"]?[change.FixedShop]?.AsArray().Any(o=>o!["item"]!.ToString()==key)??false))
                InsertOffer(draft,change.FixedShop,key,family);
        }
        if(targets.Count!=0)throw new InvalidDataException("Select only items from the open pack.");
    }

    void BulkEdit(IEnumerable<string>? ids=null)
    {
        if(!Items.Any())throw new InvalidOperationException("Add items to this pack first.");
        var initial=(ids??(page=="Items"?new[]{selected}:Array.Empty<string>())).ToHashSet();
        var form=new Grid();
        form.ColumnDefinitions.Add(new ColumnDefinition{Width=new GridLength(3,GridUnitType.Star)});
        form.ColumnDefinitions.Add(new ColumnDefinition{Width=new GridLength(5,GridUnitType.Star)});
        var left=new StackPanel{Margin=new Thickness(0,0,18,0)};
        var right=new StackPanel();
        Grid.SetColumn(right,1);form.Children.Add(left);form.Children.Add(right);
        var search=new TextBox();
        left.Children.Add(Field("Find in this pack",search));
        var entries=new StackPanel();
        var count=Text("",14,"#176258",true);
        var checks=Items.Select(item=>{
            string id=item["id"]!.ToString();
            var label=$"{ItemTitle(item)}  ·  {Pretty(item["type"]!.ToString())}";
            var check=new CheckBox{Content=Text(label,13),Tag=id,ToolTip=id,IsChecked=initial.Contains(id),
                Margin=new Thickness(0,4,0,4)};
            entries.Children.Add(check);
            return check;
        }).ToArray();
        string[] SelectedIds()=>checks.Where(c=>c.IsChecked==true).Select(c=>(string)c.Tag).ToArray();
        void Update(){
            int n=SelectedIds().Length;
            int hidden=checks.Count(c=>c.IsChecked==true && c.Visibility!=Visibility.Visible);
            count.Text=$"{n} selected"+(hidden==0?"":$"  ·  {hidden} hidden by search");
        }
        foreach(var row in checks)row.Click+=(_,_)=>Update();
        search.TextChanged+=(_,_)=>{
            foreach(var c in checks)c.Visibility=(((TextBlock)c.Content).Text+" "+c.Tag).Contains(search.Text.Trim(),StringComparison.OrdinalIgnoreCase)?Visibility.Visible:Visibility.Collapsed;
            Update();
        };
        var select=new WrapPanel{Margin=new Thickness(0,8,0,8)};
        select.Children.Add(Btn("Select visible",()=>{foreach(var c in checks.Where(c=>c.Visibility==Visibility.Visible))c.IsChecked=true;Update();}));
        select.Children.Add(Btn("Clear all",()=>{foreach(var c in checks)c.IsChecked=false;Update();}));
        left.Children.Add(select);left.Children.Add(count);Update();
        left.Children.Add(new ScrollViewer{Content=entries,Height=346,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});
        right.Children.Add(Text("Blank fields keep existing values. Changes apply to every selected item in a single undo step.",14));
        var rarity=Choice(Keys("tiers").Prepend("Keep"),"Keep");
        var level=new TextBox();
        var price=new TextBox{ToolTip="Enter 0 for free items."};
        var original=new CheckBox{Content="Use game price",VerticalAlignment=VerticalAlignment.Center};
        original.Click+=(_,_)=>price.IsEnabled=original.IsChecked!=true;
        var loot=new TextBox();var stock=new TextBox();
        var fixedShop=Choice(Keys("shops").Prepend("Keep"),"Keep");
        Line(right,Field("Rarity",rarity),Field("Required level",level));
        Line(right,Field("Price (gold)",price),Field(" ",original));
        Line(right,Field("Loot weight (%)",loot),Field("Shop weight (%)",stock));
        Line(right,Field("Add to shop",fixedShop));
        right.Children.Add(Text("Existing shop offers are preserved.",13));
        var changeAccess=new CheckBox{Content="Change classes",VerticalAlignment=VerticalAlignment.Center};
        var access=new JsonObject{["classMask"]=127};
        var allowed=ClassFlags(access,true);
        allowed.IsEnabled=false;
        changeAccess.Click+=(_,_)=>allowed.IsEnabled=changeAccess.IsChecked==true;
        Line(right,Field("Weapons, armor & shields",changeAccess),Field("Allowed classes",allowed));
        var damage=new TextBox{ToolTip="0 removes the damage bonus."};
        var element=Choice(Keys("elements").Prepend("None").Prepend("Keep"),"Keep");
        var min=new TextBox{Text="1"};var max=new TextBox{Text="2"};
        var limits=new StackPanel{Visibility=Visibility.Collapsed};
        Line(limits,Field("Minimum",min),Field("Maximum",max));
        element.SelectionChanged+=(_,_)=>limits.Visibility=element.SelectedIndex>=2?Visibility.Visible:Visibility.Collapsed;
        Line(right,Field("Weapon bonus (0–50)",damage),Field("Element",element));right.Children.Add(limits);
        int? Optional(TextBox field,string label,int low,int high)=>string.IsNullOrWhiteSpace(field.Text)?null:Whole(field.Text,label,low,high);
        int? WeightOf(TextBox field)=>string.IsNullOrWhiteSpace(field.Text)?null:Percent(field.Text);
        CreationDialog("Edit multiple items",form,"Apply changes",()=>{
            var targets=SelectedIds();
            bool elemental=element.SelectedIndex>=2;
            int low=elemental?Whole(min.Text,"minimum damage",1,50):1;
            var changes=new BulkPlan(rarity.SelectedIndex>0?(string)rarity.SelectedItem:null,
                Optional(level,"the level",1,255),original.IsChecked==true?-1:Optional(price,"price",0,9999999),
                WeightOf(loot),WeightOf(stock),Optional(damage,"damage",0,50),
                element.SelectedIndex>0?(string)element.SelectedItem:null,low,
                elemental?Whole(max.Text,"maximum damage",low,50):1,changeAccess.IsChecked==true?access:null,
                fixedShop.SelectedIndex>0?(string)fixedShop.SelectedItem:null);
            var draft=doc.DeepClone().AsObject();
            ChangeItems(draft,targets,changes);
            CommitBatch(draft,"Items",targets[0]);
        },search,850);
    }

    void CheckCreation()
    {
        // Exercise real compiler validation, including a failure after a staged
        // update. Leave the current fixture and its selection completely intact.
        var before=doc.ToJsonString();
        var used=UsedNames();
        var a=AllocateKey("3, Golden Arrows!",used);
        var b=AllocateKey("3, Golden Arrows!",used);
        Pack.CheckId(a,24);Pack.CheckId(b,24);
        if(a==b)throw new Exception("Duplicate generated key");
        var plan=new SetPlan("Warden","Tier 1 Variant 1","standard","set",30,
            ["Helmet","Chest","Gloves","Leggings","Boots"],new JsonObject{["classMask"]=127},
            "stamina",2,3,100,0,null,"");
        var draft=doc.DeepClone().AsObject();
        var key=BuildSet(draft,plan);
        var members=draft["definitions"]!.AsArray().OfType<JsonObject>().Where(i=>i["set"]?.ToString()==key).ToArray();
        if(members.Length!=5 || members.Any(i=>i["requirements"]!["level"]!.ToString()!="30"))
            throw new Exception("Set generation failed");
        ChangeItems(draft,members.Select(m=>m["id"]!.ToString()),new BulkPlan(Price:500,Shop:75));
        if(members.Any(m=>(int)m["price"]! !=500 || (int)m["shopBP"]! !=75))throw new Exception("Bulk edit missed a member");
        var weapon=Items.First(i=>i["id"]!.ToString()=="reborn.emberfang");
        var copy=CreateVariation(draft,"Ember copy","weapon","shortsword","epic",3,weapon);
        var variation=draft["definitions"]!.AsArray().OfType<JsonObject>().Single(i=>i["id"]!.ToString()==copy);
        if((int)variation["effects"]!["damage"]! !=8 || variation["damage"]!=null || variation["element"]!.ToString()!="fire")
            throw new Exception("Legacy weapon copy lost its effects");
        Pack.Compiler("validate",Pack.Print(draft));
        try{
            ChangeItems(draft,members.Select(m=>m["id"]!.ToString()),new BulkPlan(Price:0,Element:"fire"));
            throw new Exception("Applied a weapon edit to armor");
        }catch(InvalidDataException){}
        if(doc.ToJsonString()!=before)throw new Exception("Bulk edit touched open file before confirmation");
    }
}

