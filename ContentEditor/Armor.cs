using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace RebornEditor;

public partial class Editor
{
    static readonly string[] Jobs={"Warrior","Cleric","Shadow Knight","Ranger","Wizard","Berserker","Shaman"};

    void ArmorFields(StackPanel panel,JsonObject item,string basis)
    {
        var rows=catalog["armor"]!.AsObject();
        var row=rows[basis];
        if(row==null){
            panel.Children.Add(Text("Unknown armor base. Choose a slot or tier to replace it.",13,"#A13929"));
        }
        string slot=row?["slot"]?.ToString()??"Chest",tier=row?["tier"]?.ToString()??"Tier 1 Variant 1";
        var source=row?["source"]?.ToString()??"standard";
        var slots=rows.Select(x=>x.Value!["slot"]!.ToString()).Distinct();
        var tiers=rows.Where(x=>x.Value!["slot"]!.ToString()==slot)
            .Select(x=>x.Value!["tier"]!.ToString()).Distinct();
        void Select(string target,string grade)
        {
            // Preserve cloth vs. standard stats on a visual tier change.
            var candidates=rows.Where(x=>x.Value!["slot"]!.ToString()==target &&
                x.Value["source"]!.ToString()==(target=="Circlet"?"standard":source)).ToArray();
            var match=candidates.FirstOrDefault(x=>x.Value!["tier"]!.ToString()==grade);
            item["base"]=match.Key??candidates[0].Key;
            Changed();
            Refresh(false);
        }
        Line(panel,Field("Armor slot",Choice(slots,row==null?"Unknown":slot,s=>Select(s,tier))),
            Field("Appearance",Choice(tiers,row==null?"Unknown":tier,t=>Select(slot,t))));
        if(row==null)return;
        panel.Children.Add(Text(slot=="Circlet"?"Circlets have 12 separate styles.":
            "Armor appearance varies by race.",13,"#49676D"));
    }

    Button ClassFlags(JsonObject item,bool draft=false)
    {
        const int all=127;
        var requirements=item["requirements"]?.AsObject();
        int.TryParse(item["classMask"]?.ToString(),out int mask);
        var menu=DropdownSearch.Menu();
        var button=Btn("",()=>menu.IsOpen=true);
        menu.PlacementTarget=button;
        button.ContextMenu=menu;
        var custom=AllClasses.OrderBy(c=>c["slot"]!.GetValue<int>()).ToArray();
        var namesBySlot=Jobs.Concat(custom.Select(c=>c["displayName"]!.ToString())).ToArray();
        var slots=Enumerable.Range(0,7).Concat(custom.Select(c=>c["slot"]!.GetValue<int>())).ToArray();
        // Old packs inherit the permissions of the chosen equipment class.
        var selectedSlots=slots.Where(i=>i<16 && (mask&(1<<i))!=0).ToHashSet();
        foreach(var id in item["classSlots"]?.AsArray()??new JsonArray())selectedSlots.Add((int)id!);
        if(mask!=all && (mask&128)==0)foreach(var c in custom){
            int donor=c["equipment"]?.GetValue<int>()??Array.IndexOf(NativeJobs,c["base"]!.ToString());
            if((mask&(1<<donor))!=0)selectedSlots.Add((int)c["slot"]!);
        }
        var flags=namesBySlot.Prepend("All").Select(name=>new MenuItem{
            Header=name,IsCheckable=true,StaysOpenOnClick=true
        }).ToArray();
        void Display()
        {
            var names=namesBySlot.Where((_,i)=>selectedSlots.Contains(slots[i])).ToArray();
            string label=mask==all?"All":string.Join(", ",names);
            if(mask==0){
                label="Original class rules";
                if(int.TryParse(requirements?["class"]?.ToString(),out int job) && job>=0 && job<Jobs.Length)
                    label+=" · "+Jobs[job];
            }
            button.Content=Text((label.Length>20 && mask!=0?$"{names.Length} classes":label)+"   ▾",13);
            button.ToolTip=label;
            flags[0].IsChecked=mask==all;
            for(int i=0;i<slots.Length;i++)flags[i+1].IsChecked=mask!=all && selectedSlots.Contains(slots[i]);
        }
        for(int i=0;i<flags.Length;i++){
            int index=i;
            menu.Items.Add(flags[i]);
            flags[i].Click+=(_,_)=>{
                if(index==0 || mask==all)selectedSlots.Clear();
                if(index!=0 && !selectedSlots.Add(slots[index-1]))selectedSlots.Remove(slots[index-1]);
                mask=selectedSlots.Count==0?all:custom.Length!=0?128:0;
                foreach(int slot in selectedSlots.Where(i=>i<16))mask|=1<<slot;
                var extended=selectedSlots.Where(i=>i>=16).Order().ToArray();
                if(extended.Length==0)item.Remove("classSlots");
                else item["classSlots"]=new JsonArray(extended.Select(i=>(JsonNode)JsonValue.Create(i)!).ToArray());
                UpgradeWeapon(item);
                item["classMask"]=mask;
                if(requirements?.Remove("class")==true && requirements.Count==0)item.Remove("requirements");
                Display();
                if(!draft)Changed();
            };
        }
        menu.Closed+=(_,_)=>{if(!draft && item["classMask"]!=null)Refresh(false);};
        Display();
        return button;
    }
}
