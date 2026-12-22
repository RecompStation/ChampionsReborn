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
        string slot=row?["slot"]?.ToString()??"Chest",tier=row?["tier"]?.ToString()??"Leather 1";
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
            Field("Visual tier",Choice(tiers,row==null?"Unknown":tier,t=>Select(slot,t))));
        if(row==null)return;
        panel.Children.Add(Text(slot=="Circlet"?"Circlets have 12 separate styles.":
            $"Erudite · {row["cloth"]}     /     Other races · {tier}",13,"#49676D"));
    }

    Button ClassFlags(JsonObject item)
    {
        const int all=127;
        var requirements=item["requirements"]?.AsObject();
        int.TryParse(item["classMask"]?.ToString(),out int mask);
        var menu=new ContextMenu{Placement=PlacementMode.Bottom};
        var button=Btn("",()=>menu.IsOpen=true);
        menu.PlacementTarget=button;
        button.ContextMenu=menu;
        var flags=Jobs.Prepend("All").Select(name=>new MenuItem{
            Header=name,IsCheckable=true,StaysOpenOnClick=true
        }).ToArray();
        void Display()
        {
            var names=Jobs.Where((_,i)=>(mask & (1<<i))!=0).ToArray();
            string label=mask==all?"All":string.Join(", ",names);
            if(mask==0){
                label="Original class rules";
                if(int.TryParse(requirements?["class"]?.ToString(),out int job) && job>=0 && job<Jobs.Length)
                    label+=" · "+Jobs[job];
            }
            button.Content=Text((label.Length>20 && mask!=0?$"{names.Length} classes":label)+"   ▾",13);
            button.ToolTip=label;
            flags[0].IsChecked=mask==all;
            for(int i=0;i<Jobs.Length;i++)flags[i+1].IsChecked=mask!=all && (mask & (1<<i))!=0;
        }
        for(int i=0;i<flags.Length;i++){
            int index=i;
            menu.Items.Add(flags[i]);
            flags[i].Click+=(_,_)=>{
                mask=index==0?all:(mask==all?0:mask)^(1<<(index-1));
                if(mask==0)mask=all;
                UpgradeWeapon(item);
                item["classMask"]=mask;
                if(requirements?.Remove("class")==true && requirements.Count==0)item.Remove("requirements");
                Display();
                Changed();
            };
        }
        menu.Closed+=(_,_)=>{if(item["classMask"]!=null)Refresh(false);};
        Display();
        return button;
    }
}
