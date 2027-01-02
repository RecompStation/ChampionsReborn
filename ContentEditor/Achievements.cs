using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    const string AchievementCatalog="engine/achievements.json";
    // The achievement catalogue is shared by both campaigns and independent
    // of the open pack. Keep its save and change tracking separate as well.
    Window AchievementEditor(string file)
    {
        byte[]? previous=File.Exists(file)?File.ReadAllBytes(file):null;
        var entries=previous==null?new JsonArray():JsonNode.Parse(previous)!.AsArray();
        if(previous!=null)Pack.Compiler("achievements",entries.ToJsonString());
        var published=entries.OfType<JsonObject>().ToHashSet();
        string baseline=entries.ToJsonString();
        var metrics=new Dictionary<string,string>{
            ["kills"]="Enemies defeated",["bosses"]="Bosses defeated",["deaths"]="Deaths",
            ["gold"]="Gold collected",["distance"]="Distance travelled",["minutes"]="Minutes played",
            ["level"]="Character level",["completed"]="Campaign completed",["party_size"]="Party size",
            ["online_kills"]="Online kills",["online_bosses"]="Online bosses"
        };
        string[] races=["","Barbarian","Wood Elf","High Elf","Erudite","Dark Elf","Vah Shir","Iksar"];
        var jobs=new Dictionary<int,string>{[-1]="Any class",[0]="Warrior",[1]="Cleric",[2]="Shadow Knight",
            [3]="Ranger",[4]="Wizard",[5]="Berserker",[6]="Shaman"};
        foreach(var job in AllClasses)
            if(int.TryParse(job["slot"]?.ToString(),out int slot) && slot>=8 && slot<=255)
                jobs.TryAdd(slot,$"{job["displayName"]}  ({slot})");
        foreach(var entry in entries.OfType<JsonObject>())
            if(int.TryParse(entry["class"]?.ToString(),out int slot))
                jobs.TryAdd(slot,"Unavailable class ("+slot+")");

        var dialog=new Window{Title="Achievements",WindowStartupLocation=WindowStartupLocation.CenterOwner,
            Width=Math.Min(1130,SystemParameters.WorkArea.Width),Height=Math.Min(870,SystemParameters.WorkArea.Height),
            MinWidth=910,MinHeight=530,Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush"),
            FontSize=14,FontFamily=FontFamily};
        if(IsVisible)dialog.Owner=this;
        var layout=new DockPanel{Margin=new Thickness(18)};
        dialog.Content=layout;
        var status=Text("",13);
        status.VerticalAlignment=VerticalAlignment.Center;
        var search=new TextBox{ToolTip="Search names, categories or IDs (Ctrl+F)",Margin=new Thickness(0,8,0,8)};
        var list=new ListBox{Background=ThemeBrush("PanelBrush"),BorderThickness=new Thickness(0),
            ItemContainerStyle=(Style)FindResource(typeof(ListBoxItem))};
        ScrollViewer.SetHorizontalScrollBarVisibility(list,ScrollBarVisibility.Disabled);
        var form=new StackPanel{Margin=new Thickness(18,0,4,0)};
        var scroll=new ScrollViewer{Content=form,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};
        var count=Text("",13,"#47616A",true);
        Button add=null!,duplicate=null!,save=null!;
        add=Btn("+ New",()=>Add(false));
        duplicate=Btn("Duplicate",()=>Add(true));
        save=Btn("Save achievements",Save,true);
        var top=new DockPanel{Margin=new Thickness(0,0,0,14)};
        var heading=Text("Achievements",26,"#182F39",true);
        heading.FontFamily=new FontFamily("Cambria");
        top.Children.Add(heading);
        var subtitle=Text("Shared across CON and RTA    /    "+AchievementCatalog,13,"#53666C");
        subtitle.Margin=new Thickness(18,0,0,0);
        subtitle.VerticalAlignment=VerticalAlignment.Center;
        top.Children.Add(subtitle);
        DockPanel.SetDock(top,Dock.Top);layout.Children.Add(top);
        var bottom=new DockPanel{Margin=new Thickness(0,14,0,0)};
        foreach(var b in new[]{Btn("Close",dialog.Close),save,Btn("Check",()=>Check(false))}){
            DockPanel.SetDock(b,Dock.Right);bottom.Children.Add(b);
        }
        bottom.Children.Add(status);
        DockPanel.SetDock(bottom,Dock.Bottom);layout.Children.Add(bottom);
        var side=new DockPanel{Width=255};
        var tools=new StackPanel{Orientation=Orientation.Horizontal,Margin=new Thickness(0,10,0,0)};
        tools.Children.Add(add);tools.Children.Add(duplicate);
        DockPanel.SetDock(tools,Dock.Bottom);side.Children.Add(tools);
        DockPanel.SetDock(count,Dock.Top);side.Children.Add(count);
        DockPanel.SetDock(search,Dock.Top);side.Children.Add(search);
        side.Children.Add(list);
        DockPanel.SetDock(side,Dock.Left);layout.Children.Add(side);
        layout.Children.Add(scroll);

        JsonObject? Current()=>(list.SelectedItem as ListBoxItem)?.Tag as JsonObject;
        void Notice(string message,string color="#53666C"){
            status.Text=message;status.Foreground=LabelInk(color);
        }
        void Update(){
            bool dirty=entries.ToJsonString()!=baseline;
            dialog.Title=dirty?"Achievements  •  Unsaved changes":"Achievements";
            save.IsEnabled=dirty;
            Notice(dirty?"Unsaved changes    •    Ctrl+S to save":"Select a record or create an achievement.");
            if(Current() is JsonObject a)Caption((ListBoxItem)list.SelectedItem,a);
        }
        void Check(bool write){
            try{
                string json=entries.ToJsonString(new JsonSerializerOptions{WriteIndented=true})+"\n";
                Pack.Compiler("achievements",json);
                if(write){
                    Pack.Write(file,json,previous);
                    previous=Encoding.UTF8.GetBytes(json);
                    baseline=entries.ToJsonString();
                    published.UnionWith(entries.OfType<JsonObject>());
                    Draw();Update();
                }
                Notice((write?"Saved ":"Checked ")+entries.Count+" achievements.","#215951");
            }catch(Exception ex){
                // The shared validator identifies records by their one-based
                // catalogue position, even when the author filtered the list.
                var match=System.Text.RegularExpressions.Regex.Match(ex.Message,@"^Achievement (\d+):");
                if(match.Success && int.TryParse(match.Groups[1].Value,out int i) && i>0 && i<=entries.Count){
                    search.Clear();RefreshList(entries[i-1]!.AsObject());
                }
                Notice(ex.Message,"#A13929");
            }
        }
        void Save()=>Check(true);
        void Caption(ListBoxItem row,JsonObject a){
            var label=new StackPanel();
            label.Children.Add(Text(a["name"]!.ToString(),14,"#263E46",true));
            string state=!(bool)a["enabled"]!?"Disabled":(bool)a["hidden"]!?"Hidden":"";
            label.Children.Add(Text(a["category"]+(state==""?"":"    /    "+state),12,"#53666C"));
            row.Content=label;row.ToolTip=a["id"]!.ToString();
        }
        void RefreshList(JsonObject? select){
            string term=search.Text.Trim();
            list.Items.Clear();
            ListBoxItem? active=null;
            foreach(var a in entries.OfType<JsonObject>()){
                if(!new[]{"name","category","id"}.Any(key=>a[key]!.ToString().Contains(term,StringComparison.OrdinalIgnoreCase)))continue;
                var row=new ListBoxItem{Tag=a};
                Caption(row,a);list.Items.Add(row);
                if(a==select)active=row;
            }
            count.Text=$"Search    •    {list.Items.Count} of {entries.Count}";
            if(active!=null){list.SelectedItem=active;list.ScrollIntoView(active);}
            else if(list.Items.Count>0)list.SelectedIndex=0;
            else Draw();
        }
        JsonObject Condition()=>new(){["metric"]="kills",["target"]=1,["campaign"]="any",["difficulty"]=0};
        void Add(bool copy){
            if(entries.Count>=200 || (copy && Current()==null))return;
            var a=copy?Current()!.DeepClone().AsObject():new JsonObject{
                ["name"]="New achievement",["description"]="Defeat an enemy.",["category"]="Combat",
                ["enabled"]=true,["hidden"]=false,["scope"]="profile",["match"]="all",
                ["race"]="",["class"]=-1,["points"]=5,["title"]="",["icon"]="sword",
                ["conditions"]=new JsonArray(Condition())
            };
            string prefix=copy?a["id"]!.ToString():"achievement";
            if(copy){
                string name=a["name"]!.ToString();
                a["name"]=name[..Math.Min(17,name.Length)]+" (copy)";
            }
            int n=1;
            do{a["id"]=prefix[..Math.Min(44,prefix.Length)]+"_"+n++;}
            while(entries.Any(row=>row!["id"]!.ToString()==a["id"]!.ToString()));
            entries.Add(a);
            search.Clear();RefreshList(a);Update();
        }
        StackPanel Section(string title){
            var body=new StackPanel();
            body.Children.Add(Text(title,17,"#215951",true));
            form.Children.Add(new Border{Child=body,Background=ThemeBrush("PanelBrush"),
                BorderBrush=ThemeBrush("BorderBrush"),BorderThickness=new Thickness(1),
                CornerRadius=new CornerRadius(8),Padding=new Thickness(16,12,6,16),Margin=new Thickness(0,0,6,12)});
            return body;
        }
        TextBox Input(JsonObject a,string key,int length,bool number=false){
            var input=new TextBox{Text=a[key]!.ToString(),MaxLength=length};
            input.TextChanged+=(_,_)=>{
                if(number && int.TryParse(input.Text,out int parsed))a[key]=parsed;
                else a[key]=input.Text;
                input.Background=ThemeBrush(number && !int.TryParse(input.Text,out _)?"InvalidBrush":"FieldBrush");
                Update();
            };
            return input;
        }
        ComboBox Pick(JsonObject a,string key,string[] values,string[] labels,bool numeric=false){
            int index=Array.IndexOf(values,a[key]!.ToString());
            return Choice(labels,index<0?"":labels[index],label=>{
                string value=values[Array.IndexOf(labels,label)];
                if(numeric)a[key]=int.Parse(value);else a[key]=value;
                Update();
            });
        }
        CheckBox Flag(JsonObject a,string key,string label){
            var box=new CheckBox{Content=label,IsChecked=(bool)a[key]!,Margin=new Thickness(0,12,0,0),
                Foreground=ThemeBrush("TextBrush")};
            box.Click+=(_,_)=>{a[key]=box.IsChecked==true;Update();};
            return box;
        }
        void Draw(){
            form.Children.Clear();scroll.ScrollToTop();
            add.IsEnabled=entries.Count<200;
            duplicate.IsEnabled=add.IsEnabled && Current()!=null;
            if(Current() is not JsonObject a){form.Children.Add(Text("No matching achievements."));return;}
            var details=Section("Display");
            var id=Input(a,"id",48);
            id.IsReadOnly=published.Contains(a);
            id.ToolTip=id.IsReadOnly?"The ID preserves existing unlocks. Duplicate to create a new ID.":
                "Start with a lowercase letter. Use lowercase letters, digits and underscores.";
            Line(details,Field(id.IsReadOnly?"Saved ID":"Unique ID",id),Field("Name",Input(a,"name",24)),
                Field("Category",Input(a,"category",16)));
            var description=Input(a,"description",120);
            description.TextWrapping=TextWrapping.Wrap;description.Height=58;
            details.Children.Add(Field("Description    /    up to 120 characters",description));
            var enabled=Flag(a,"enabled","Enabled");
            var hidden=Flag(a,"hidden","Hide until unlocked");
            if(id.IsReadOnly)Line(details,enabled,hidden);
            else Line(details,enabled,hidden,Btn("Discard new record",()=>{
                if(MessageBox.Show(dialog,"Discard this new achievement?","Achievements",
                    MessageBoxButton.YesNo,MessageBoxImage.Question,MessageBoxResult.No)!=MessageBoxResult.Yes)return;
                entries.Remove(a);RefreshList(null);Update();
            }));
            var rules=Section("Requirements");
            Line(rules,Field("Scope",Pick(a,"scope",["profile","character"],["Across characters","One character"])),
                Field("Race",Pick(a,"race",races,["Any race",..races.Skip(1)])),
                Field("Class",Pick(a,"class",jobs.Keys.Select(i=>i.ToString()).ToArray(),jobs.Values.ToArray(),true)));
            var conditions=a["conditions"]!.AsArray();
            var rows=new StackPanel();
            Button create=null!;
            create=Btn("+ Condition",()=>{
                conditions.Add(Condition());DrawConditions();Update();
            });
            void DrawConditions(){
                rows.Children.Clear();
                create.IsEnabled=conditions.Count<8;
                foreach(var c in conditions.OfType<JsonObject>()){
                    var target=Input(c,"target",10,true);
                    var difficulty=Pick(c,"difficulty",["0","1","2","3"],["Any difficulty","Adventurous","Courageous","Champion"],true);
                    var metric=Pick(c,"metric",metrics.Keys.ToArray(),metrics.Values.ToArray());
                    void Limit(){
                        bool completion=c["metric"]!.ToString()=="completed";
                        target.IsEnabled=!completion;difficulty.IsEnabled=completion;
                    }
                    Limit();
                    metric.SelectionChanged+=(_,_)=>{
                        Limit();
                        if(!target.IsEnabled)target.Text="1";
                        if(!difficulty.IsEnabled)difficulty.SelectedIndex=0;
                    };
                    var remove=Btn("Remove",()=>{conditions.Remove(c);DrawConditions();Update();});
                    remove.IsEnabled=conditions.Count>1;
                    remove.Margin=new Thickness(0,32,10,0);
                    var row=new DockPanel();
                    DockPanel.SetDock(remove,Dock.Right);row.Children.Add(remove);
                    Line(row,Field("Statistic",metric),Field("At least",target),
                        Field("Campaign",Pick(c,"campaign",["any","con","rta"],["Either game","CON","RTA"])),
                        Field("Difficulty",difficulty));
                    rows.Children.Add(row);
                }
            }
            create.Margin=new Thickness(0,32,10,0);
            Line(rules,Field("Match",Pick(a,"match",["all","any"],["All conditions (AND)","Any condition (OR)"])),create);
            rules.Children.Add(rows);DrawConditions();
            var rewards=Section("Rewards and icon");
            Line(rewards,Field("Points",Input(a,"points",4,true)),Field("Title (optional)",Input(a,"title",20)),
                Field("Icon",Pick(a,"icon",["sword","shield","star","crown"],["Sword","Shield","Star","Crown"])));
        }
        search.TextChanged+=(_,_)=>RefreshList(Current());
        list.SelectionChanged+=(_,_)=>Draw();
        dialog.PreviewKeyDown+=(_,e)=>{
            if(e.Key==Key.Escape){dialog.Close();e.Handled=true;return;}
            if(Keyboard.Modifiers!=ModifierKeys.Control)return;
            switch(e.Key){
                case Key.S:if(save.IsEnabled)Save();break;
                case Key.N:Add(false);break;
                case Key.D:Add(true);break;
                case Key.F:search.Focus();search.SelectAll();break;
                default:return;
            }
            e.Handled=true;
        };
        dialog.Closing+=(_,e)=>{
            if(save.IsEnabled)e.Cancel=MessageBox.Show(dialog,"Discard unsaved achievement changes?","Achievements",
                MessageBoxButton.YesNo,MessageBoxImage.Question,MessageBoxResult.No)!=MessageBoxResult.Yes;
        };
        RefreshList(null);Update();
        return dialog;
    }
}
