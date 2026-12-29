using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    record CopiedProperty(string Section,string Kind,string Name,JsonNode Value);
    CopiedProperty? copiedProperty;

    static string PropertyName(string name)=>name switch{
        "lootBP"=>"Loot weight","shopBP"=>"Shop weight","min"=>"Minimum","max"=>"Maximum",
        "perRank"=>"Power per rank","maxRank"=>"Maximum ranks","level"=>"Level","base"=>"Base",
        "id"=>"ID","classMask"=>"Class restrictions","slot"=>"Save number",
        _=>Pretty(Regex.Replace(name,"([a-z])([A-Z])","$1 $2").ToLowerInvariant())
    };
    static string PropertyValue(string name,JsonNode? node){
        if(node==null)return "—";
        if(node is JsonValue value && value.TryGetValue<int>(out int number)){
            if(name is "lootBP" or "shopBP")return $"{number/100m:0.##}%";
            if(name=="cooldown")return $"{number/60d:0.###} s";
        }
        if(node is JsonArray array)return string.Join(", ",array.Select(v=>PropertyValue("",v)));
        if(node is JsonObject obj)return string.Join(" · ",obj.Select(f=>PropertyName(f.Key)+" "+PropertyValue(f.Key,f.Value)));
        return node.ToString();
    }
    static string KindOf(string section,JsonObject o)=>(section=="Items"?o["type"]:o["template"])?.ToString()??"";
    static bool Transferable(string section,string prop)=>section switch{
        "Items"=>prop is "lootBP" or "shopBP" or "price" or "damage" or "rarity" or "effects" or "requirements" or "armor",
        "Skills"=>prop is "mana" or "cooldown" or "level" or "power" or "perRank" or "radius" or "maxRank",
        _=>false
    };
    void CopyProperty(string section,JsonObject o,string prop){
        if(!Transferable(section,prop) || o[prop]==null)throw new InvalidOperationException("Choose a transferable value.");
        copiedProperty=new(section,KindOf(section,o),prop,o[prop]!.DeepClone());
    }
    void SetProperty(string section,string key,string prop,JsonNode? value){
        if(!Transferable(section,prop))throw new InvalidOperationException("This property needs its own editor.");
        var target=ObjectAt(section,key)??throw new InvalidOperationException("This entry no longer exists.");
        var trial=doc.DeepClone().AsObject();
        void Assign(JsonObject o){if(value==null)o.Remove(prop);else o[prop]=value.DeepClone();}
        Assign(ObjectIn(trial,section,key)!);
        Pack.Compiler("validate",Pack.Print(trial));
        Assign(target);
        Changed();Refresh(false);
    }
    void PasteProperty(string section,string key){
        if(copiedProperty is not {} clip || clip.Section!=section || ObjectAt(section,key) is not {} o || KindOf(section,o)!=clip.Kind)
            throw new InvalidOperationException("Choose an entry of the same type.");
        SetProperty(section,key,clip.Name,clip.Value);
    }
    void ChooseComparison(string section,string key){
        var entries=(section=="Items"?Items:Skills).Select(x=>x["id"]!.ToString()).Where(k=>k!=key).ToArray();
        if(entries.Length==0){Message("Add another entry to compare.");return;}
        var labels=entries.Select(k=>EntryName(section,k)+"   ·   "+k).ToArray();
        var list=Choice(labels,labels[0]);
        var pop=new Window{Owner=this,Title="Compare with",WindowStartupLocation=WindowStartupLocation.CenterOwner,
            Width=440,SizeToContent=SizeToContent.Height,Background=ThemeBrush("SurfaceBrush")};
        var layout=new StackPanel{Margin=new Thickness(20)};
        layout.Children.Add(Text("Compare "+EntryName(section,key)+" with",17));
        list.Margin=new Thickness(0,15,0,15);layout.Children.Add(list);
        var ok=Btn("Compare",()=>pop.DialogResult=true,true);ok.IsDefault=true;
        layout.Children.Add(ok);pop.Content=layout;
        if(pop.ShowDialog()==true && list.SelectedIndex>=0)CompareEntries(section,key,entries[list.SelectedIndex]);
    }
    void CompareEntries(string section,string first,string second,Action<FrameworkElement>? inspect=null){
        bool baseline=first==second;
        var initial=baseline && saved!=""?ObjectIn(JsonNode.Parse(saved)!.AsObject(),section,first):null;
        var pop=new Window{Owner=IsCheck?null:this,Title=baseline?"Properties & changes":"Compare entries",
            Width=Math.Min(1020,SystemParameters.WorkArea.Width-32),Height=Math.Min(740,SystemParameters.WorkArea.Height-32),
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush")};
        var body=new DockPanel{Margin=new Thickness(22)};
        var tools=new DockPanel{Margin=new Thickness(0,0,0,12)};
        var query=new TextBox{Width=220,ToolTip="Filter by property name or value"};
        var changes=new CheckBox{Content=baseline?"Changed only":"Differences only",VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(16,0,12,0)};
        var pins=new CheckBox{Content="Pinned only",VerticalAlignment=VerticalAlignment.Center};
        var title=Text(baseline?"Properties":"Comparison",23,"#182F39",true);
        DockPanel.SetDock(title,Dock.Right);
        tools.Children.Add(title);tools.Children.Add(query);tools.Children.Add(changes);tools.Children.Add(pins);
        DockPanel.SetDock(tools,Dock.Top);body.Children.Add(tools);
        var note=Text("",14);
        var bottom=new DockPanel{Margin=new Thickness(0,14,0,0)};
        var close=Btn("Done",pop.Close,true);close.IsCancel=true;
        DockPanel.SetDock(close,Dock.Right);bottom.Children.Add(close);bottom.Children.Add(note);
        DockPanel.SetDock(bottom,Dock.Bottom);body.Children.Add(bottom);
        var rows=new StackPanel();
        body.Children.Add(new ScrollViewer{Content=rows,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});
        pop.Content=body;
        void Render(){
            var a=baseline?initial??new JsonObject():ObjectAt(section,first)!;
            var b=ObjectAt(section,second)!;
            rows.Children.Clear();
            void Row(UIElement name,UIElement left,UIElement right,UIElement actions,bool different){
                var grid=new Grid{Margin=new Thickness(9,7,9,7)};
                foreach(double w in new[]{.95,1.2,1.2,1.1})grid.ColumnDefinitions.Add(new ColumnDefinition{Width=new GridLength(w,GridUnitType.Star)});
                int n=0;
                foreach(var el in new[]{name,left,right,actions}){Grid.SetColumn(el,n++);grid.Children.Add(el);}
                rows.Children.Add(new Border{Child=grid,Background=ThemeBrush(different?"SelectedBrush":"PanelBrush"),Margin=new Thickness(0,0,0,3)});
            }
            Row(Text("Property",15,"#215951",true),Text(baseline?"Last saved":EntryName(section,first),15,"#215951",true),
                Text(EntryName(section,second),15,"#215951",true),Text("Actions",15,"#215951",true),false);
            string Pin(string k)=>section+"/"+k;
            foreach(var k in a.Select(x=>x.Key).Union(b.Select(x=>x.Key)).OrderByDescending(k=>prefs.Pins.Contains(Pin(k))).ThenBy(PropertyName)){
                bool diff=!JsonNode.DeepEquals(a[k],b[k]),pinned=prefs.Pins.Contains(Pin(k));
                string left=PropertyValue(k,a[k]),right=PropertyValue(k,b[k]);
                if(changes.IsChecked==true&&!diff || pins.IsChecked==true&&!pinned ||
                    !(PropertyName(k)+" "+left+" "+right).Contains(query.Text,StringComparison.OrdinalIgnoreCase))continue;
                var pin=Btn((pinned?"★ ":"☆ ")+PropertyName(k),()=>{if(!prefs.Pins.Add(Pin(k)))prefs.Pins.Remove(Pin(k));Render();});
                pin.Content=Text((pinned?"★ ":"☆ ")+PropertyName(k),13);pin.ToolTip="Pin or unpin "+PropertyName(k);
                pin.HorizontalContentAlignment=HorizontalAlignment.Left;
                var actions=new WrapPanel();
                void Tool(string name,Action run){
                    var button=Btn(name,()=>{
                        try{run();Render();}
                        catch(Exception ex){note.Foreground=ThemeBrush("ErrorBrush");note.Text=ex.Message;}
                    });
                    button.Padding=new Thickness(7,6,7,6);actions.Children.Add(button);
                }
                if(Transferable(section,k)){
                    if(b[k]!=null)Tool("Copy",()=>CopyProperty(section,b,k));
                    if(diff && baseline && initial!=null)Tool("Reset",()=>SetProperty(section,second,k,a[k]));
                    if(diff && !baseline && a[k]!=null && KindOf(section,a)==KindOf(section,b))
                        Tool("Use left",()=>SetProperty(section,second,k,a[k]));
                }
                Row(pin,Text(left),Text(right),actions,diff);
            }
            if(rows.Children.Count==1)rows.Children.Add(Text("No matching properties.",15));
            note.Foreground=ThemeBrush("MutedBrush");
            note.Text=copiedProperty==null?"Pin frequently used properties with ☆. Highlighted rows differ.":
                "Copied "+PropertyName(copiedProperty.Name)+". Use Tools → Paste on a compatible entry.";
        }
        query.TextChanged+=(_,_)=>Render();changes.Click+=(_,_)=>Render();pins.Click+=(_,_)=>Render();
        Render();
        if(inspect!=null){pop.Content=null;inspect(body);pop.Close();}else pop.ShowDialog();
    }
}
