using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    void SampleControls()
    {
        if(catalog["samples"] is not JsonArray samples || samples.Count==0)return;
        var card=Card("Sample expansions");
        card.Children.Add(Text("Restart the game after changes. Testing uses separate offline saves. Disabling keeps your edits.",13));
        foreach(var info in samples.OfType<JsonObject>()){
            string key=info["id"]!.ToString();
            bool enabled=info["enabled"]!.GetValue<bool>(), saved=info["saved"]!.GetValue<bool>();
            bool official=info["official"]!.GetValue<bool>();
            var row=new DockPanel{Margin=new Thickness(0,7,0,0)};
            var action=Btn(official?"Official":enabled?"Disable":"Enable",()=>{
                if(Dirty)throw new InvalidDataException("Save your edits before switching samples.");
                if(enabled && !Confirm($"Disable the installed {key} pack? Its entire folder, including local edits, will be kept in Content/DisabledSamples/{key}."))return;
                Pack.Compiler("sample",new JsonObject{["id"]=key,["enable"]=!enabled}.ToJsonString());
                if(enabled && Id==key && LocationOfPack()=="Testing")
                    Open(Pack.At("Content/Reborn/manifest.json"));
                else catalog=Pack.Compiler("catalogue");
                Navigate("Pack");
                Message(key+(enabled?" disabled.":" enabled.")+" Restart the game to apply changes.");
            },enabled);
            action.IsEnabled=!official;
            action.Width=90;
            DockPanel.SetDock(action,Dock.Right);
            row.Children.Add(action);
            string detail=official?"Official pack":enabled?"Enabled":saved?"Disabled · saved copy":"Disabled";
            if(!enabled && !official && catalog["packs"]?["nova"] is null && key is "companions" or "skill_lab" or "spellblade" or "spellbook")
                detail+=" · enable nova first";
            var label=Text(key+"    /    "+detail,13,enabled?"#16624E":"#304851",enabled);
            label.VerticalAlignment=VerticalAlignment.Center;
            row.Children.Add(label);
            card.Children.Add(row);
        }
    }

    int StackSize(string family)=>catalog["stacks"]?[family]?.GetValue<int>()??1;

    string OfferFamily(string id)
    {
        var local=Items.FirstOrDefault(x=>x["id"]?.ToString()==id);
        return local?["type"]?.ToString() ??
            catalog["packs"]?[id.Split('.')[0]]?["items"]?[id]?.ToString() ?? "";
    }

    void RequireItemPack(string id)
    {
        string owner=id.Split('.')[0];
        if(owner!=Id && catalog["packs"]?[owner]?["version"] is JsonNode version)
            (doc["requires"]??=new JsonObject())[owner]??=version.DeepClone();
    }

    void AddOffer(string shop,string id)
    {
        doc["merchants"]??=new JsonObject();
        var map=doc["merchants"]!.AsObject();
        map[shop]??=new JsonArray();
        var offers=map[shop]!.AsArray();
        if(offers.Any(x=>x!["item"]?.ToString()==id))throw new InvalidDataException("This item is already listed in "+shop+".");
        var entry=new JsonObject{["item"]=id,["chance"]=100,["quantity"]=1};
        int units=StackSize(OfferFamily(id));
        if(units>1)entry["stackSize"]=units;
        RequireItemPack(id);
        offers.Add(entry);
        Navigate("Shops",shop);
    }
    void ShopForm()
    {
        string shop=selected;
        Heading(shop=="hub"?"Firiona’s shop":Pretty(shop));
        Hint("Extra stock in "+shop+"   /   Each offer rolls once per fresh shop inventory. Prices come from the item.");
        var offers=doc["merchants"]?[shop]?.AsArray()??new JsonArray();
        var ids=Items.Select(i=>i["id"]!.ToString()).ToList();
        foreach(var (owner,data) in catalog["packs"]!.AsObject())
            if(owner!=Id && data?["items"] is JsonObject list)ids.AddRange(list.Select(x=>x.Key));
        var available=ids.Distinct().Where(id=>!offers.Any(o=>o!["item"]?.ToString()==id)).Order().ToArray();
        var add=Card("Add an offer");
        add.Children.Add(Text("Stocking an item from another pack adds that pack as a dependency.",13));
        if(available.Length>0){
            var choice=Choice(available,available[0]);
            Line(add,Field("Local or installed item",choice),Field(" ",Btn("+ Add to stock",()=>AddOffer(shop,(string)choice.SelectedItem),true)));
        }else add.Children.Add(Text("No other items available. Create or install more items first."));
        var capacity=Text("",13);
        capacity.Margin=new Thickness(0,12,0,4);
        add.Children.Add(capacity);
        void CountOffers(){
            int[] totals=new int[3];
            var types=Items.ToDictionary(x=>x["id"]!.ToString(),x=>x["type"]!.ToString());
            var stock=offers.OfType<JsonObject>().ToList();
            foreach(var pack in catalog["packs"]!.AsObject()){
                if(pack.Key==Id)continue;
                foreach(var row in pack.Value!["items"]!.AsObject())types[row.Key]=row.Value!.ToString();
                if(pack.Value["merchants"] is JsonObject shops && shops[shop] is JsonArray entries)
                    stock.AddRange(entries.OfType<JsonObject>());
            }
            foreach(var offer in stock){
                if(!types.TryGetValue(offer["item"]?.ToString()??"",out var type) ||
                    !int.TryParse(offer["quantity"]?.ToString(),out var qty) || qty is <1 or >4){
                    capacity.Text="Check the items and quantities before saving.";
                    capacity.Foreground=Ink("#A13929");return;
                }
                totals[type switch {"weapon" or "ammunition" or "throwable potion" or "throwing weapon"=>0,
                    "shield" or "armor"=>1,_=>2}]+=qty;
            }
            capacity.Foreground=Ink(totals.Max()>4?"#A13929":"#176258");
            capacity.Text=$"Weapons & projectiles  {totals[0]}/4      Armor & shields  {totals[1]}/4      Jewelry, consumables & enhancements  {totals[2]}/4";
        }
        CountOffers();
        add.Children.Add(Text("Includes installed packs. Each bag has four extra slots per location.",13));
        foreach(var node in offers){
            var offer=node!.AsObject();
            string id=offer["item"]?.ToString()??"";
            var local=Items.FirstOrDefault(x=>x["id"]!.ToString()==id);
            var card=Card(local==null?id:ItemTitle(local)+"  ·  "+id);
            int max=StackSize(OfferFamily(id));
            var picker=Choice(available.Prepend(id),id,next=>{
                RequireItemPack(next);
                offer["item"]=next;
                int units=StackSize(OfferFamily(next));
                if(units>1)offer["stackSize"]=units;
                else offer.Remove("stackSize");
                Changed();Refresh(false);
            });
            Line(card,Field("Item",picker),Number(offer,"chance","Chance %  /  1–100"),
                Number(offer,"quantity",max>1?"Stacks  /  1–4":"Quantity  /  1–4",false,CountOffers));
            if(max>1){
                Line(card,Number(offer,"stackSize",$"Units per stack  /  1–{max}  ·  blank uses {max}",true));
                card.Children.Add(Text("Each stack takes one shop slot. Matching stacks can merge in inventory.",13));
            }
            var tools=new StackPanel{Orientation=Orientation.Horizontal,Margin=new Thickness(0,10,0,0)};
            if(Items.Any(x=>x["id"]!.ToString()==id))tools.Children.Add(Btn("Edit item",()=>Navigate("Items",id)));
            tools.Children.Add(Btn("Remove offer",()=>{
                if(Confirm("Remove "+id+" from "+shop+"?")){offers.Remove(offer);Refresh(false);}
            }));
            card.Children.Add(tools);
        }
    }
    void AddSet()
    {
        var key=Ask("New equipment set","Short ID   /   "+Id+".","new_set");
        if(key==null)return;
        string id=Qualified(key,true);
        doc["sets"]??=new JsonObject();
        doc["sets"]![id]=new JsonObject{["pieces"]=2,["stat"]="stamina",["amount"]=1};
        Navigate("Sets",id);
    }
    string SetTitle(string id)=>doc["sets"]![id]!["displayName"]?.ToString()??
        string.Join(" ",id.Split('.').Last().Split('_').Select(s=>s.Length==0?"":Pretty(s))).Trim();
    static readonly string[] BonusStats={"strength","intelligence","dexterity","stamina"};
    static void AddBonus(JsonObject set)
    {
        var extra=(set["additionalBonuses"]??=new JsonArray()).AsArray();
        var rows=extra.Prepend(set).ToArray();
        var choices=from n in Enumerable.Range(2,16)
                    from stat in BonusStats
                    where !rows.Any(b=>b!["pieces"]?.ToString()==n.ToString() && b["stat"]?.ToString()==stat)
                    orderby rows.Any(b=>b!["pieces"]?.ToString()==n.ToString()),n
                    select new JsonObject{["pieces"]=n,["stat"]=stat,["amount"]=1};
        extra.Add(choices.FirstOrDefault()??throw new InvalidDataException("All bonus slots are used."));
    }
    static void RemoveBonus(JsonObject set,JsonObject row)
    {
        var extra=set["additionalBonuses"]!.AsArray();
        if(row==set){
            foreach(string key in new[]{"pieces","stat","amount"})set[key]=extra[0]![key]!.DeepClone();
            extra.RemoveAt(0);
        }else extra.Remove(row);
        if(extra.Count==0)set.Remove("additionalBonuses");
    }
    void SetForm()
    {
        string id=selected;
        var sets=doc["sets"]!.AsObject();
        var bonus=sets[id]!.AsObject();
        var members=Items.Where(i=>i["set"]?.ToString()==id).ToList();
        Heading(SetTitle(id),Btn("Rename",()=>{
            var name=Ask("Rename set","Display name  /  up to 40 ASCII characters",SetTitle(id),
                Text("Clear the field to use the name from the ID. Renaming keeps item links and the save folder.",13));
            if(name==null)return;
            SetDisplayName(bonus,name,SetTitle(id));
            Navigate("Sets",id);
        }),Btn("Change ID",()=>{
            var name=Ask("Change set ID","Short ID   /   "+Id+".",id.Split('.').Last());
            if(name==null || Id+"."+name==id)return;
            string next=Qualified(name,true);
            sets.Remove(id);sets.Add(next,bonus);Pack.Ref(doc,id,next);Navigate("Sets",next);
        }),Btn("Remove",()=>{
            if(members.Count>0)throw new InvalidDataException("Detach the items before removing this set.");
            if(Confirm("Remove "+id+"?")){sets.Remove(id);Navigate("Sets");}
        }));
        Hint(id+"   /   Each bonus stays active when you equip more distinct pieces.");
        var config=Card("Set bonuses");
        var rows=(bonus["additionalBonuses"]?.AsArray()??new JsonArray()).Prepend(bonus).ToArray();
        foreach(var node in rows){
            var row=node!.AsObject();
            var remove=Btn("Remove",()=>{RemoveBonus(bonus,row);Refresh(false);});
            remove.IsEnabled=rows.Length>1;
            Line(config,Number(row,"pieces","Pieces  /  2-17"),
                Pick(row,"stat","Attribute",BonusStats),
                Number(row,"amount","Bonus  /  1-50"),Field(" ",remove));
        }
        var add=Btn("+ Add bonus",()=>{AddBonus(bonus);Refresh(false);});
        add.HorizontalAlignment=HorizontalAlignment.Left;
        config.Children.Add(add);
        var body=Card("Members   /   "+members.Count);
        foreach(var item in members){
            string key=item["id"]!.ToString();
            Line(body,Field("Item",Btn(ItemTitle(item),()=>Navigate("Items",key))),Field(" ",Btn("Detach",()=>{
                item.Remove("set");
                if(item["rarity"]?.ToString()=="set")item["rarity"]="rare";
                Refresh(false);
            })));
        }
        var choices=Items.Where(i=>i["set"]==null && i["damage"]==null && i["type"]!.ToString() is not ("consumable" or "enhancement")).ToArray();
        if(choices.Length>0){
            var pick=Choice(choices.Select(i=>i["id"]!.ToString()),"");
            Line(body,Field("Unassigned equipment",pick),Field(" ",Btn("+ Assign item",()=>{
                choices[pick.SelectedIndex]["set"]=id;Refresh(false);
            })));
        }else body.Children.Add(Text("Add an advanced equipment item in Items to assign another piece.",13));
    }
    void PackForm()
    {
        Heading("Manifest");
        Hint("Schema 1   /   Dependencies must match installed versions. Renaming changes local item and set IDs.");
        var status=LocationOfPack();
        var release=Card("Distribution   /   "+status);
        release.Children.Add(Text(status switch {
            "Testing"=>"This expansion runs locally. Promote it to include it in the next release.",
            "Official"=>"Included in the next release. Moving it to testing removes it from the official build.",
            "Built-in"=>"Base and Reborn are always included. Use Open to select a testing pack’s manifest and see Promote to official.",
            _ when File.Exists(Pack.At($"Content/Expansions/{Id}/manifest.json"))=>
                "This is a separate copy. Use Open to select the installed testing manifest for promotion.",
            _=>"Save as expansion first, then promote the installed copy here."
        },13));
        if(status is "Testing" or "Official"){
            var move=DistributionButton(status);
            move.HorizontalAlignment=HorizontalAlignment.Left;
            move.Margin=new Thickness(0,10,0,0);
            release.Children.Add(move);
        }
        SampleControls();
        var details=Card("Pack identity");
        Line(details,Field("Pack ID",Btn(Id+"   ·   Rename",()=>{
            var next=Ask("Rename pack","Pack ID",Id);
            if(next==null || next==Id)return;
            Pack.CheckId(next);
            if(catalog["packs"]![next]!=null)throw new InvalidDataException("An installed pack already uses this ID.");
            var copy=doc.DeepClone().AsObject();
            Pack.RenamePack(copy,next);doc=copy;path="";original=null;Refresh();
        })),Number(doc,"version","Version  /  1–65535"));
        var palette=Card("Item rarity colors");
        palette.Children.Add(Text("Customize item names in this pack. Colors apply to every item of the same rarity.",13));
        var editColors=Btn("Edit rarity colors…",()=>EditRarityColors("common","Item name"));
        editColors.Margin=new Thickness(0,10,0,0);
        editColors.HorizontalAlignment=HorizontalAlignment.Left;
        palette.Children.Add(editColors);
        var depCard=Card("Dependencies");
        var requires=doc["requires"]!.AsObject();
        foreach(string name in requires.Select(p=>p.Key).ToArray()){
            Line(depCard,Number(requires,name,name+"   /   required version"),
                Field(" ",Btn("Remove",()=>{requires.Remove(name);Refresh(false);})));
        }
        var add=Btn("+ Add dependency",()=>{
            var key=Ask("New dependency","Pack ID","");
            if(key==null)return;
            Pack.CheckId(key);
            if(key==Id || requires.ContainsKey(key))throw new InvalidDataException("Choose a different pack.");
            requires[key]=1;Refresh(false);
        });
        add.Margin=new Thickness(0,12,8,0);
        depCard.Children.Add(add);
        var files=Card("Project manifests");
        void Shortcut(string name,string relative){
            var target=Pack.At(relative);
            if(!File.Exists(target))return;
            var b=Btn(name,()=>{if(Discard())Open(target);});
            b.Margin=new Thickness(0,9,8,0);
            b.ToolTip=target;files.Children.Add(b);
        }
        Shortcut("Reborn   /   official source","Content/Reborn/manifest.json");
        foreach(string key in catalog["packs"]!.AsObject().Select(p=>p.Key))
            if(key is not ("base" or "reborn")){
                Shortcut(key+"   /   official",$"Content/Official/{key}/manifest.json");
                Shortcut(key+"   /   testing",$"Content/Expansions/{key}/manifest.json");
            }
        files.Children.Add(Text("Use Save as to make a working copy. Save as expansion writes to Content/Expansions/<id>/manifest.json. Modified packs use separate offline progress.",13));
        int preserved=Definitions.Count-Items.Count();
        if(preserved>0)files.Children.Add(Text($"{preserved} event modifiers preserved with their labels. These entries are read-only here."));
    }
}
