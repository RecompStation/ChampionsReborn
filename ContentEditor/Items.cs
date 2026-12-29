using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    string[] Bases(string type)=>catalog["bases"]![type]!.AsArray().Select(x=>x!.ToString()).ToArray();
    string Qualified(string shortId,bool set=false)
    {
        Pack.CheckId(shortId,set?31:24);
        string id=Id+"."+shortId;
        if(Sets.Contains(id) || Definitions.Any(x=>x!["id"]!.ToString()==id))
            throw new InvalidDataException("This ID is already used.");
        return id;
    }
    internal static JsonObject MakeItem(string id,string type,string basis)
    {
        var item=new JsonObject{["id"]=id,["type"]=type,["base"]=basis,
            ["rarity"]="common",["lootBP"]=0,["shopBP"]=0};
        if(type!="enhancement" && type!="weapon")item["requirements"]=new JsonObject{["level"]=1};
        if(HasClassFlags(type))item["classMask"]=127;
        return item;
    }
    JsonObject NewItem(string id,string kind)=>MakeItem(id,kind,
        kind=="armor"?"leatherarmor1":Bases(kind)[0]);

    void AddItem(JsonObject? source=null)
    {
        var types=catalog["bases"]!.AsObject().Select(x=>x.Key);
        var type=Choice(types,"weapon");
        var key=Ask(source==null?"Add item":"Duplicate item","Item ID   /   "+Id+".",source==null?"new_item":"copy_item",
            source==null?Field("Item type",type):Text("Shop offers stay on the original item."));
        if(key==null)return;
        string id=Qualified(key);
        var kind=(string)type.SelectedItem;
        var item=source?.DeepClone().AsObject()??NewItem(id,kind);
        item["id"]=id;
        UpgradeWeapon(item);
        Definitions.Add(item);
        Navigate("Items",id);
    }
    static void UpgradeWeapon(JsonObject item)
    {
        // Leave legacy saves and pack identities alone until an edit needs the extended format.
        if(item["damage"] is not JsonNode damage)return;
        item.Remove("damage");
        item["effects"]??=new JsonObject();
        item["effects"]!["damage"]=damage;
    }
    static int SlotCount(JsonObject item)=>(item["effects"]?.AsObject().Count??0)
        +(item["requirements"]?.AsObject().Count??0)+(item["damage"]!=null?1:0)+(item["element"]!=null?1:0);

    void WeaponFields(StackPanel panel,JsonObject item)
    {
        bool active=item["element"]!=null;
        var select=Choice(Keys("elements").Prepend("None"),item["element"]?.ToString()??"None",value=>{
            if(value=="None"){
                UpgradeWeapon(item);
                item.Remove("element");item.Remove("min");item.Remove("max");
            }else{
                item["element"]=value;
                item["min"]??=1;item["max"]??=2;
            }
            Refresh(false);
        });
        select.IsEnabled=active || SlotCount(item)<4;
        var element=Field("Element",select);
        if(active)Line(panel,element,Number(item,"min","Minimum  /  1–50"),Number(item,"max","Maximum  /  1–50"));
        else Line(panel,element);
        if(item["damage"]!=null)Line(panel,Number(item,"damage","Damage bonus  /  1–50"));
        panel.Children.Add(Text($"{SlotCount(item)} of 4 slots used by effects, requirements and elemental damage."+
            (select.IsEnabled?"":" Remove an entry to add an element."),13));
    }
    static string Bonus(string raw)
    {
        if(raw=="")return "No effect";
        return string.Join("   ·   ",raw.Split('+',StringSplitOptions.RemoveEmptyEntries).Select(part=>{
            var key=new string(part.TakeWhile(char.IsLetter).ToArray());
            string label=key.Replace("attackspeed","attack speed").Replace("resist","resist ")
                .Replace("damage"," damage").Replace("burst"," burst").Replace("bonus","")
                .Replace("regeneration"," regeneration");
            return char.ToUpperInvariant(label[0])+label[1..]+" +"+part[key.Length..].Replace(",",", ");
        }));
    }
    void EnhancementForm(JsonObject item,string basis)
    {
        var panel=Card("Enhancement properties");
        var all=catalog["enhancements"]!.AsObject();
        if(all[basis] is not JsonObject details){
            panel.Children.Add(Text("Build your game in the launcher to see bonuses and grades.",13));
            return;
        }
        var grades=all.Where(x=>x.Value!["model"]!.ToString()==details["model"]!.ToString())
            .OrderBy(x=>x.Value!["level"]!.GetValue<int>()).Select(x=>x.Key);
        Line(panel,Pick(item,"base","Grade",grades,()=>Refresh(false)));
        if(details["carried"] is JsonNode stat)
            panel.Children.Add(Text($"Increases {stat} while carried. Figurines stay in your inventory.",14));
        else {
            panel.Children.Add(Text("Weapon    "+Bonus(details["weapon"]!.ToString()),14));
            panel.Children.Add(Text("Armor        "+Bonus(details["armor"]!.ToString()),14));
        }
        panel.Children.Add(Text($"Base level {details["level"]}    ·    Weight {details["weight"]}    ·    Base value {details["value"]}",13,"#49676D"));
    }
    static bool HasClassFlags(string type)=>type is "weapon" or "shield" or "armor";
    static string ItemTitle(JsonObject item)=>item["displayName"]?.ToString()??
        string.Join(" ",item["id"]!.ToString().Split('.').Last().Split('_').Select(Pretty));
    static void SetDisplayName(JsonObject item,string name,string current)
    {
        if(name.Length>40 || name.Any(c=>c<' ' || c>'~'))
            throw new InvalidDataException("Use up to 40 printable ASCII characters. Spaces are allowed.");
        if(name=="")item.Remove("displayName");
        else if(name!=current)item["displayName"]=name;
    }
    void RenameItem(JsonObject item,string name)
    {
        SetDisplayName(item,name,ItemTitle(item));
        Navigate("Items",item["id"]!.ToString());
    }

    // Store integer basis points in the pack. Invalid drafts remain strings
    // so validation rejects them instead of accepting a rounded weight.
    static bool TryWeight(string text,out int amount)
    {
        amount=0;
        if(!decimal.TryParse(text.Trim().Replace(',','.'),NumberStyles.AllowDecimalPoint,
            CultureInfo.InvariantCulture,out var value) || value<0 || value>100 ||
            decimal.Truncate(value*100)!=value*100)return false;
        amount=(int)(value*100);
        return true;
    }

    FrameworkElement Weight(JsonObject item,string key,string label,Action summary)
    {
        var box=new TextBox{Text=item[key] is JsonValue v && v.TryGetValue<int>(out int bp)
            ?(bp/100m).ToString("0.##"):item[key]?.ToString()??""};
        box.ToolTip="0 to 100%, up to two decimal places. A higher weight makes the item more likely to appear.";
        box.TextChanged+=(_,_)=>{
            if(TryWeight(box.Text,out var amount)){
                item[key]=amount;
                box.ClearValue(Control.BorderBrushProperty);
            }else{
                item[key]=box.Text;
                box.BorderBrush=Ink("#D46C55");
            }
            Changed();summary();
        };
        return Field(label,box);
    }
    void ItemForm(JsonObject item)
    {
        string id=selected,type=item["type"]!.ToString();
        bool legacy=item.ContainsKey("damage"),potion=type=="consumable",enhancement=type=="enhancement";
        string basis=item["base"]?.ToString()??"";
        Preview.SetItem(basis,ItemTitle(item),PreviewSources(id));
        Heading(ItemTitle(item)).ToolTip=id;
        Hint(Pretty(type));
        var actions=new WrapPanel{Margin=new Thickness(0,8,0,0)};
        actions.Children.Add(Btn("Rename",()=>{
            var name=Ask("Rename item","Name (up to 40 characters)",ItemTitle(item),
                Text("Leave blank to use the default name. The item ID stays the same.",13));
            if(name!=null)RenameItem(item,name);
        }));
        actions.Children.Add(Btn("Duplicate",()=>AddItem(item)));
        actions.Children.Add(Btn("Remove",()=>{
            if(!Confirm("Remove "+ItemTitle(item)+" and its shop offers? Classes using it will return to their default equipment."))return;
            foreach(var pair in doc["merchants"]?.AsObject()??new JsonObject()){
                var offers=pair.Value!.AsArray();
                foreach(var offer in offers.Where(x=>x!["item"]?.ToString()==id).ToArray())offers.Remove(offer);
            }
            Pack.GearRef(doc,id,null);
            Links.Remove(id);Definitions.Remove(item);Navigate("Items");
        }));
        actions.Children.Add(Btn("Change ID",()=>{
            var name=Ask("Change item ID","Short ID   /   "+Id+".",id.Split('.').Last(),
                Text("Changing IDs can break existing saves. Only links in this pack will update.",13));
            if(name==null || Id+"."+name==id)return;
            string key=Qualified(name);
            Pack.Ref(doc,id,key);
            if(Links[id] is JsonObject slots){Links.Remove(id);Links[key]=slots;}
            item["id"]=key;Navigate("Items",key);
        }));
        Form.Children.Add(actions);
        var info=Card("Item details");
        if(StackSize(type)>1)
            info.Children.Add(Text($"Shop stacks default to {StackSize(type)} units. Adjust the amount in Shops.",13));
        if(type=="throwable potion")
            info.Children.Add(Text("Sold individually in the weapon bag. Matching potions can stack in inventory.",13));
        var tiers=Keys("tiers").Where(t=>t!="set"||(!legacy && !potion && !enhancement));
        var rarity=Pick(item,"rarity","Rarity",tiers,()=>Refresh(false));
        if(type=="armor"){
            ArmorFields(info,item,basis);
            Line(info,Field("Can equip",ClassFlags(item)),rarity);
        }else{
            Line(info,Pick(item,"base","Base item",Bases(type),()=>Refresh(false)),rarity);
            if(HasClassFlags(type))Line(info,Field("Can equip",ClassFlags(item)));
        }
        var tier=item["rarity"]!.ToString();
        var sample=NamePreview(ItemTitle(item),RarityColor(tier));
        var colors=Btn("Rarity colors…",()=>EditRarityColors(tier,ItemTitle(item)));
        var strip=new DockPanel{Margin=new Thickness(0,12,4,0)};
        DockPanel.SetDock(colors,Dock.Right);
        strip.Children.Add(colors);strip.Children.Add(sample);
        info.Children.Add(strip);
        var summary=Text("",13,"#49676D");
        summary.Margin=new Thickness(0,9,0,0);
        void Rates(){
            if(item["lootBP"]?.GetValueKind()!=System.Text.Json.JsonValueKind.Number ||
               item["shopBP"]?.GetValueKind()!=System.Text.Json.JsonValueKind.Number){
                summary.Text="Enter 0 to 100 with up to two decimal places.";return;
            }
            summary.Text=item["price"]==null?"Leave the price blank to use the game price.":
                int.TryParse(item["price"]!.ToString(),out int cost)?
                $"Buy {cost:N0} gold   ·   Sell {cost/10:N0} gold":"Enter a price in gold.";
        }
        Line(info,Weight(item,"lootBP","Loot weight (%)",Rates),
            Weight(item,"shopBP","Shop weight (%)",Rates),
            Number(item,"price","Price (gold)",true,Rates));
        info.Children.Add(summary);Rates();
        if(enhancement)EnhancementForm(item,basis);
        else {
            var mods=Card(type=="weapon"?"Weapon damage, stats and requirements":"Effects and requirements");
            if(type=="weapon")WeaponFields(mods,item);
            mods.Children.Add(Text(potion?"Consumables support a level requirement only.":(type=="weapon"?"":"Up to four entries combined. ")+"Effects 1–50, requirements 1–255."+(HasClassFlags(type)?"":" Class 0–6."),13));
            if(!potion)Modifiers(mods,item,"effects",Keys("stats"));
            Modifiers(mods,item,"requirements",potion?new[]{"level"}:Keys("requirements").Where(k=>!HasClassFlags(type) || k!="class").ToArray());
        }
        if(!legacy){
            var routes=Card(enhancement?"Loot areas":"Loot and equipment");
            var areas=new TextBox{Text=string.Join(", ",item["lootAreas"]?.AsArray().Select(x=>x!.ToString())??Array.Empty<string>())};
            areas.TextChanged+=(_,_)=>{
                var list=areas.Text.Split(',',StringSplitOptions.RemoveEmptyEntries|StringSplitOptions.TrimEntries);
                if(list.Length==0)item.Remove("lootAreas");
                else item["lootAreas"]=new JsonArray(list.Select(x=>(JsonNode?)JsonValue.Create(x)).ToArray());
                Changed();
            };
            var areaField=Field("Area IDs (up to 3, separated by commas)",areas);
            if(!potion && !enhancement){
                var ids=Sets.Prepend("None").ToArray();
                var labels=ids.Select(k=>k=="None"?k:SetTitle(k)+"  /  "+k).ToArray();
                int index=Array.IndexOf(ids,item["set"]?.ToString()??"None");
                Line(routes,areaField,Field("Equipment set",Choice(labels,index<0?"":labels[index],s=>{
                    if(s=="None")item.Remove("set");else item["set"]=ids[Array.IndexOf(labels,s)];
                    Changed();
                })));
            }
            else Line(routes,areaField);
        }
        var quick=Card("Merchant stock");
        var shop=Choice(Keys("shops"),"hub");
        Line(quick,Field("Location",shop),Field(" ",Btn("Add to shop",()=>AddOffer((string)shop.SelectedItem,id))));
        var locations=(doc["merchants"]?.AsObject()??new JsonObject()).Where(k=>k.Value!.AsArray().Any(o=>o!["item"]?.ToString()==id)).Select(k=>k.Key);
        quick.Children.Add(Text(locations.Any()?"Listed in "+string.Join(", ",locations):"No fixed offers. This item can still appear in random stock.",13));
    }
    void Modifiers(StackPanel body,JsonObject item,string section,string[] all)
    {
        var map=item[section]?.AsObject()??new JsonObject();
        var free=all.Where(k=>!map.ContainsKey(k) && !(k=="damage" && item["damage"]!=null)).ToArray();
        foreach(string key in map.Select(p=>p.Key).ToArray()){
            if(key=="class" && HasClassFlags(item["type"]!.ToString()))continue;
            Line(body,Field(section=="effects"?"Effect":"Requirement",Choice(free.Prepend(key),key,next=>{
                var value=map[key];map.Remove(key);map[next]=value;Refresh(false);
            })),Number(map,key,"Value"),Field(" ",Btn("Remove",()=>{
                map.Remove(key);if(map.Count==0)item.Remove(section);Refresh(false);
            })));
        }
        if(free.Length==0)return;
        var options=Choice(free,free[0]);
        var add=Btn(section=="effects"?"+ Add effect":"+ Add requirement",()=>{
            if(item[section]==null)item[section]=map;
            UpgradeWeapon(item);
            string k=(string)options.SelectedItem;
            map[k]=k=="class"?0:1;Refresh(false);
        });
        add.IsEnabled=SlotCount(item)<4;
        Line(body,Field(section=="effects"?"Available effects":"Available requirements",options),Field(" ",add));
    }
}
