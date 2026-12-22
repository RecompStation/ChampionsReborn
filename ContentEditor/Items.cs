using System;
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
        var item=new JsonObject{["id"]=id,["type"]=type=="elemental weapon"?"weapon":type,["base"]=basis,
            ["rarity"]="rare",["lootBP"]=0,["shopBP"]=0};
        if(type=="elemental weapon"){
            item["damage"]=1;item["element"]="fire";item["min"]=1;item["max"]=2;item["lootBP"]=100;
        }else if(type!="enhancement")item["requirements"]=new JsonObject{["level"]=1};
        return item;
    }
    void AddItem(JsonObject? source=null)
    {
        var types=catalog["bases"]!.AsObject().Select(x=>x.Key).Append("elemental weapon");
        var type=Choice(types,"weapon");
        var key=Ask(source==null?"Add item":"Duplicate item","Item ID   /   "+Id+".",source==null?"new_item":"copy_item",
            source==null?Field("Family",type):Text("Shop offers stay on the original item."));
        if(key==null)return;
        string id=Qualified(key);
        var kind=(string)type.SelectedItem;
        var item=source?.DeepClone().AsObject()??MakeItem(id,kind,Bases(kind=="elemental weapon"?"weapon":kind)[0]);
        item["id"]=id;
        Definitions.Add(item);
        Navigate("Items",id);
        if(source?["damage"]!=null)Message("Change the base or elemental damage values to give this copy a unique weapon signature.");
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
            panel.Children.Add(Text("Build a supported disc in the launcher to see native bonuses and grades.",13));
            return;
        }
        var grades=all.Where(x=>x.Value!["model"]!.ToString()==details["model"]!.ToString())
            .OrderBy(x=>x.Value!["level"]!.GetValue<int>()).Select(x=>x.Key);
        Line(panel,Pick(item,"base","Grade within this family",grades,()=>Refresh(false)));
        if(details["carried"] is JsonNode stat)
            panel.Children.Add(Text($"Increases {stat} while carried. Figurines stay in your inventory.",14));
        else {
            panel.Children.Add(Text("Weapon    "+Bonus(details["weapon"]!.ToString()),14));
            panel.Children.Add(Text("Armor        "+Bonus(details["armor"]!.ToString()),14));
        }
        panel.Children.Add(Text($"Base level {details["level"]}    ·    Weight {details["weight"]}    ·    Base value {details["value"]}",13,"#49676D"));
    }
    void ItemForm(JsonObject item)
    {
        string id=selected,type=item["type"]!.ToString();
        bool legacy=item.ContainsKey("damage"),potion=type=="consumable",enhancement=type=="enhancement";
        string basis=item["base"]?.ToString()??"";
        Preview.SetItem(basis,Pretty(id));
        Heading(Pretty(id),Btn("Rename",()=>{
            var name=Ask("Rename item","Short ID   /   "+Id+".",id.Split('.').Last());
            if(name==null || Id+"."+name==id)return;
            string key=Qualified(name);
            Pack.Ref(doc,id,key);
            item["id"]=key;Navigate("Items",key);
        }),Btn("Duplicate",()=>AddItem(item)),Btn("Remove",()=>{
            if(!Confirm("Remove "+id+" and its offers in this manifest?"))return;
            foreach(var pair in doc["merchants"]?.AsObject()??new JsonObject()){
                var offers=pair.Value!.AsArray();
                foreach(var offer in offers.Where(x=>x!["item"]?.ToString()==id).ToArray())offers.Remove(offer);
            }
            Definitions.Remove(item);Navigate("Items");
        }));
        Hint(id+"    /    "+(legacy?"elemental weapon":type)+"    ·    Keep IDs stable for existing saves.");
        var info=Card("Item details");
        if(StackSize(type)>1)
            info.Children.Add(Text($"Shop stacks default to {StackSize(type)} units. Adjust the amount in Shops.",13));
        if(type=="throwable potion")
            info.Children.Add(Text("Sold individually in the weapon bag. Matching potions can stack in inventory.",13));
        var bases=Bases(type);
        var tiers=Keys("tiers").Where(t=>t!="set"||(!legacy && !potion && !enhancement));
        Line(info,Pick(item,"base","Base item",bases,()=>Refresh(false)),
            Pick(item,"rarity","Rarity",tiers,()=>Refresh(false)));
        var summary=Text("",13,"#49676D");
        summary.Margin=new Thickness(0,9,0,0);
        void Rates(){
            string Rate(string key)=>int.TryParse(item[key]?.ToString(),out int n)?(n/100m).ToString("0.##")+"%":"—";
            summary.Text="Loot "+Rate("lootBP")+"    ·    Random stock "+Rate("shopBP")+"    ·    "+
                (item["price"]==null?"Native pricing":int.TryParse(item["price"]!.ToString(),out int cost)?
                 $"Buy {cost:N0} gold   /   Resell {cost/10:N0}":"Invalid price");
        }
        Line(info,Number(item,"lootBP","Loot weight  /  0–10000",false,Rates),
            Number(item,"shopBP","Shop weight  /  0–10000",false,Rates),
            Number(item,"price","Price  /  blank for native",true,Rates));
        info.Children.Add(summary);Rates();
        if(legacy){
            var element=Card("Weapon damage");
            Line(element,Number(item,"damage","Bonus  /  1–50"),Pick(item,"element","Element",Keys("elements")),
                Number(item,"min","Minimum  /  1–50"),Number(item,"max","Maximum  /  1–50"));
        }else{
            if(enhancement)EnhancementForm(item,basis);
            else {
                var mods=Card("Effects and requirements");
                mods.Children.Add(Text(potion?"Consumables support a level requirement only.":"Up to four entries combined. Effects 1–50, requirements 1–255, class 0–6.",13));
                if(!potion)Modifiers(mods,item,"effects",Keys("stats"));
                Modifiers(mods,item,"requirements",potion?new[]{"level"}:Keys("requirements"));
            }
            var routes=Card(enhancement?"Loot areas":"Loot and equipment");
            var areas=new TextBox{Text=string.Join(", ",item["lootAreas"]?.AsArray().Select(x=>x!.ToString())??Array.Empty<string>())};
            areas.TextChanged+=(_,_)=>{
                var list=areas.Text.Split(',',StringSplitOptions.RemoveEmptyEntries|StringSplitOptions.TrimEntries);
                if(list.Length==0)item.Remove("lootAreas");
                else item["lootAreas"]=new JsonArray(list.Select(x=>(JsonNode?)JsonValue.Create(x)).ToArray());
                Changed();
            };
            var areaField=Field("Area IDs  /  up to 3, comma separated",areas);
            if(!potion && !enhancement)Line(routes,areaField,Field("Equipment set",Choice(Sets.Prepend("None"),item["set"]?.ToString()??"None",s=>{
                if(s=="None")item.Remove("set");else item["set"]=s;
                Changed();
            })));
            else Line(routes,areaField);
        }
        var quick=Card("Merchant stock");
        var shop=Choice(Keys("shops"),"hub");
        Line(quick,Field("Location",shop),Field(" ",Btn("Add to shop",()=>AddOffer((string)shop.SelectedItem,id))));
        var locations=(doc["merchants"]?.AsObject()??new JsonObject()).Where(k=>k.Value!.AsArray().Any(o=>o!["item"]?.ToString()==id)).Select(k=>k.Key);
        quick.Children.Add(Text(locations.Any()?"Listed in "+string.Join(", ",locations):"No extra offers. Random stock rolls are separate.",13));
    }
    void Modifiers(StackPanel body,JsonObject item,string section,string[] all)
    {
        var map=item[section]?.AsObject()??new JsonObject();
        var free=all.Where(k=>!map.ContainsKey(k)).ToArray();
        foreach(string key in map.Select(p=>p.Key).ToArray()){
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
            string k=(string)options.SelectedItem;
            map[k]=k=="class"?0:1;Refresh(false);
        });
        add.IsEnabled=(item["effects"]?.AsObject().Count??0)+(item["requirements"]?.AsObject().Count??0)<4;
        Line(body,Field(section=="effects"?"Available effects":"Available requirements",options),Field(" ",add));
    }
}
