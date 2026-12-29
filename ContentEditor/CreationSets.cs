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
    // Work on a copy so capacity, dependencies, and slot checks run before
    // any generated changes reach the live document or its undo stack.
    void CommitBatch(JsonObject draft,string section,string focus){
        if(JsonNode.DeepEquals(doc,draft))throw new InvalidDataException("Choose at least one change.");
        Pack.Compiler("validate",Pack.Print(draft));
        doc=draft;
        Navigate(section,focus);
    }
    void DuplicateSet(string original){
        var input=new TextBox{Text=SuggestedCopy(SetTitle(original)),MaxLength=40};
        var form=new StackPanel();
        form.Children.Add(Field("Set name",input));
        form.Children.Add(Text("Each piece gets its own copy. Bonuses and art are kept. Shop offers stay with the original.",13));
        CreationDialog("Duplicate equipment set",form,"Duplicate",()=>{
            var draft=doc.DeepClone().AsObject();
            var id=CopySet(draft,original,CreationName(input.Text));
            CommitBatch(draft,"Sets",id);
        },input);
    }
    string CopySet(JsonObject draft,string original,string title){
        var used=UsedNames();
        string key=Id+"."+AllocateKey(title,used);
        var set=doc["sets"]![original]!.DeepClone();
        set["displayName"]=title;
        draft["sets"]![key]=set;
        foreach(var piece in Items.Where(i=>i["set"]?.ToString()==original)){
            var copied=piece.DeepClone();
            string initial=piece["id"]!.ToString();
            string newId=Id+"."+AllocateKey(title+" "+ItemTitle(piece),used);
            copied["id"]=newId;
            copied["displayName"]=SuggestedCopy(ItemTitle(piece));
            copied["set"]=key;
            draft["definitions"]!.AsArray().Add(copied);
            if(Links[initial]!=null)draft["bindings"]![newId]=Links[initial]!.DeepClone();
        }
        return key;
    }

    static int Whole(string value,string label,int min,int max){
        if(!int.TryParse(value,out int number) || number<min || number>max)
            throw new InvalidDataException($"Enter {label} as a whole number from {min} to {max}.");
        return number;
    }
    static int Percent(string value){
        if(!TryWeight(value,out var bp))throw new InvalidDataException("Use a percentage from 0 to 100, with up to two decimal places.");
        return bp;
    }
    static void ApplyClassAccess(JsonObject item,JsonObject access){
        if(!HasClassFlags(item["type"]!.ToString()))throw new InvalidDataException("Only weapons, armor and shields support class choices.");
        UpgradeWeapon(item);
        item["classMask"]=access["classMask"]!.DeepClone();
        if(access["classSlots"]!=null)item["classSlots"]=access["classSlots"]!.DeepClone();
        else item.Remove("classSlots");
        if(item["requirements"] is JsonObject req && req.Remove("class") && req.Count==0)item.Remove("requirements");
    }

    sealed record SetPlan(string Title,string Tier,string Source,string Rarity,int Level,
        string[] Slots,JsonObject Access,string Stat,int Amount,int Pieces,int Loot,int Shop,string? FixedShop,string Shield);

    string BuildSet(JsonObject draft,SetPlan plan)
    {
        if(plan.Slots.Distinct().Count()<2 || plan.Slots.Length<plan.Pieces)
            throw new InvalidDataException("Choose enough pieces to earn the bonus.");
        var used=UsedNames();
        string setId=Id+"."+AllocateKey(plan.Title,used);
        (draft["sets"]??=new JsonObject())[setId]=new JsonObject{
            ["displayName"]=plan.Title,["stat"]=plan.Stat,["amount"]=plan.Amount,["pieces"]=plan.Pieces};
        var models=catalog["armor"]!.AsObject();
        foreach(var slot in plan.Slots){
            var family=slot=="Shield"?"shield":"armor";
            var basis=slot=="Shield"?plan.Shield:models.FirstOrDefault(p=>
                p.Value!["source"]!.ToString()==plan.Source && p.Value["slot"]!.ToString()==slot &&
                p.Value["tier"]!.ToString()==plan.Tier).Key;
            if(basis==null)throw new InvalidDataException($"No {slot.ToLowerInvariant()} for this style. Choose a different tier.");
            string label=CreationName(plan.Title+" "+slot);
            string id=Id+"."+AllocateKey(label,used);
            var item=MakeItem(id,family,basis);
            item["set"]=setId;
            item["displayName"]=label;
            item["rarity"]=plan.Rarity;
            item["requirements"]!["level"]=plan.Level;
            item["lootBP"]=plan.Loot;
            item["shopBP"]=plan.Shop;
            ApplyClassAccess(item,plan.Access);
            draft["definitions"]!.AsArray().Add(item);
            if(plan.FixedShop!=null)InsertOffer(draft,plan.FixedShop,id,family);
        }
        return setId;
    }
    void GenerateSet()
    {
        var form=new StackPanel();
        var name=new TextBox{Text="Warden",MaxLength=31};
        var level=new TextBox{Text="1"};
        var tier=Choice(catalog["armor"]!.AsObject().Select(p=>p.Value!["tier"]!.ToString()).Distinct(),"Tier 1 Variant 1");
        var style=Choice(["Standard","Cloth"],"Standard");
        var rarity=Choice(Keys("tiers").Select(Pretty),"Set");
        var access=new JsonObject{["classMask"]=127};
        Line(form,Field("Set name",name),Field("Rarity",rarity));
        Line(form,Field("Appearance",tier),Field("Armor style",style));
        Line(form,Field("Required level",level),Field("Allowed classes",ClassFlags(access,true)));
        var layout=new WrapPanel{Margin=new Thickness(0,14,0,0)};
        var slots=new[]{"Helmet","Chest","Gloves","Leggings","Boots","Shield"}.Select(slot=>
            new CheckBox{Content=slot,IsChecked=slot!="Shield",MinWidth=99,Margin=new Thickness(0,0,5,4)}).ToArray();
        foreach(var check in slots)layout.Children.Add(check);
        form.Children.Add(layout);
        var shield=Choice(Bases("shield"),Bases("shield")[0]);
        var shieldField=Field("Shield appearance",shield);
        shieldField.Visibility=Visibility.Collapsed;
        slots[^1].Checked+=(_,_)=>shieldField.Visibility=Visibility.Visible;
        slots[^1].Unchecked+=(_,_)=>shieldField.Visibility=Visibility.Collapsed;
        form.Children.Add(shieldField);
        var stat=Choice(BonusStats.Select(Pretty),"Stamina");
        var bonus=new TextBox{Text="1"};
        var threshold=Choice(["2","3","4","5","6"],"2");
        Line(form,Field("Set bonus",stat),Field("Amount",bonus),Field("Pieces required",threshold));
        var loot=new TextBox{Text="0"};
        var stock=new TextBox{Text="0"};
        var fixedShop=Choice(Keys("shops").Prepend("None"),"None");
        Line(form,Field("Loot weight (%)",loot),Field("Shop weight (%)",stock),Field("Fixed offer",fixedShop));
        var summary=Text("",14,"#176258",true);
        summary.Margin=new Thickness(0,14,0,4);
        form.Children.Add(summary);
        void Update(){
            int count=slots.Count(c=>c.IsChecked==true);
            summary.Text=$"{count} pieces · "+(fixedShop.SelectedIndex>0 && count>4
                ?"Fixed offers allow up to four pieces. Use shop weight for larger sets."
                :count<int.Parse((string)threshold.SelectedItem)?"Choose more pieces to unlock the bonus.":"One undo step for the whole set.");
        }
        foreach(var slot in slots)slot.Click+=(_,_)=>Update();
        fixedShop.SelectionChanged+=(_,_)=>Update();threshold.SelectionChanged+=(_,_)=>Update();Update();
        form.Children.Add(Text("Zero weights keep the set out of random drops and random stock. You can edit each piece individually later.",13));
        CreationDialog("Generate equipment set",form,"Create set",()=>{
            var plan=new SetPlan(CreationName(name.Text,31),(string)tier.SelectedItem,
                style.SelectedIndex==0?"standard":"cloth",((string)rarity.SelectedItem).ToLowerInvariant(),
                Whole(level.Text,"the required level",1,255),
                slots.Where(c=>c.IsChecked==true).Select(c=>(string)c.Content).ToArray(),
                access,BonusStats[stat.SelectedIndex],Whole(bonus.Text,"the bonus",1,50),
                int.Parse((string)threshold.SelectedItem),Percent(loot.Text),Percent(stock.Text),
                fixedShop.SelectedIndex==0?null:(string)fixedShop.SelectedItem,(string)shield.SelectedItem);
            if(plan.FixedShop!=null && plan.Slots.Length>4)throw new InvalidDataException("Select at most four pieces for a fixed offer or use random stock.");
            var draft=doc.DeepClone().AsObject();
            var key=BuildSet(draft,plan);
            CommitBatch(draft,"Sets",key);
        },name,690);
    }
}

