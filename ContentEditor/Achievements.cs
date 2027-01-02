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
    sealed record AchievementView(string Query,string[] Filters,JsonObject? Entry,double Offset);
    Func<AchievementView>? captureAchievements;
    Action<AchievementView>? restoreAchievements;
    bool AwardPage=>page is "Achievements" or "Titles";
    bool achievementDirty;
    Action? achievementSave,achievementCheck,achievementRefresh;
    Func<KeyEventArgs,bool>? achievementShortcut;

    void AchievementActions(){
        bool active=AwardPage;
        CheckButton.Content=active?"Check catalogue":"Check pack";
        CheckButton.ToolTip=active?"Validate the shared achievement catalogue (F5)":"Check for errors and warnings (F5)";
        save.Content=active?"Save catalogue":"Save";
        save.ToolTip=active?"Save the shared achievement catalogue (Ctrl+S)":"Check and save pack (Ctrl+S)";
        if(active){
            undo.IsEnabled=redo.IsEnabled=false;
            save.IsEnabled=achievementDirty;
            Status.Text="Shared across CON and RTA";
            FileLabel.Text=achievementDirty?"Unsaved changes":"Saved";
            FileLabel.ToolTip=AchievementCatalog;
        }
        Title=(Dirty || achievementDirty?"*  ":"")+Id+"  /  Reborn Content Editor";
    }

    DockPanel AchievementEditor(string file,Func<string,bool>? confirmDelete=null)
    {
        byte[]? previous=File.Exists(file)?File.ReadAllBytes(file):null;
        var source=previous==null?new JsonArray():JsonNode.Parse(previous)!;
        if(previous!=null)Pack.Compiler("achievements",source.ToJsonString());
        var achievements=source is JsonArray legacy?legacy:source["achievements"]!.AsArray();
        var titles=source is JsonArray?new JsonArray():source["titles"]!.AsArray();
        if(source is JsonArray){
            foreach(var a in achievements.OfType<JsonObject>()){
                string name=a["title"]!.ToString();
                if(name=="")continue;
                var title=titles.OfType<JsonObject>().FirstOrDefault(t=>t["name"]!.ToString()==name);
                if(title==null){
                    title=new JsonObject{["id"]="title_"+(titles.Count+1),["name"]=name,["position"]="above"};
                    titles.Add(title);
                }
                a["title"]=title["id"]!.ToString();
            }
            source=new JsonObject{["titles"]=titles,["achievements"]=achievements};
        }
        bool editingTitles=page=="Titles";
        string previewName="Cazic";
        var entries=editingTitles?titles:achievements;
        var published=achievements.OfType<JsonObject>().ToHashSet();
        string baseline=source.ToJsonString();
        IEnumerable<JsonObject> Users(JsonObject title)=>achievements.OfType<JsonObject>()
            .Where(a=>a["title"]!.ToString()==title["id"]!.ToString());
        string TitleName(JsonObject a)=>titles.FirstOrDefault(t=>t!["id"]!.ToString()==a["title"]!.ToString())?["name"]?.ToString()??"";
        var metrics=new Dictionary<string,string>{
            ["kills"]="Enemies defeated",["bosses"]="Bosses defeated",["deaths"]="Deaths",
            ["gold"]="Gold collected",["distance"]="Distance travelled",["minutes"]="Minutes played",
            ["level"]="Character level",["classes_at_80"]="Classes at level 80",
            ["completed"]="Campaign completed",["party_size"]="Party size",
            ["online_kills"]="Online kills",["online_bosses"]="Online bosses"
        };
        string[] races=["","Barbarian","Wood Elf","High Elf","Erudite","Dark Elf","Vah Shir","Iksar"];
        Dictionary<int,string> ClassOptions(){
            var options=new Dictionary<int,string>{[-1]="Any class",[0]="Warrior",[1]="Cleric",[2]="Shadow Knight",
                [3]="Ranger",[4]="Wizard",[5]="Berserker",[6]="Shaman"};
            foreach(var job in AllClasses)
                if(int.TryParse(job["slot"]?.ToString(),out int slot) && slot>=8 && slot<=255)
                    options.TryAdd(slot,$"{job["displayName"]}  ({slot})");
            foreach(var entry in achievements.OfType<JsonObject>())
                if(int.TryParse(entry["class"]?.ToString(),out int slot))
                    options.TryAdd(slot,"Unavailable class ("+slot+")");

            return options;
        }
        var jobs=ClassOptions();
        var layout=new DockPanel{Margin=new Thickness(16)};
        var removedAwards=new Stack<(int Index,JsonObject Entry)>();
        var removedTitles=new Stack<(int Index,JsonObject Entry)>();
        var removed=editingTitles?removedTitles:removedAwards;
        var reserved=published.Select(a=>a["id"]!.ToString()).ToHashSet();
        var status=Text("",13);
        status.VerticalAlignment=VerticalAlignment.Center;
        var search=new TextBox{ToolTip="Search names, categories, IDs, descriptions or titles (Ctrl+F)",Margin=new Thickness(0,8,0,8)};
        var list=new ListBox{Background=ThemeBrush("PanelBrush"),BorderThickness=new Thickness(0),
            ItemContainerStyle=(Style)FindResource(typeof(ListBoxItem))};
        ScrollViewer.SetHorizontalScrollBarVisibility(list,ScrollBarVisibility.Disabled);
        var form=new StackPanel{Margin=new Thickness(18,0,4,0)};
        var scroll=new ScrollViewer{Content=form,VerticalScrollBarVisibility=ScrollBarVisibility.Auto};
        var count=Text("",13,"#47616A",true);
        Button add=null!,duplicate=null!,delete=null!,restore=null!;
        bool resetting=false;
        ComboBox Filter(string label,string[] options){
            var box=Choice(options,options[0]);
            box.ToolTip=label;
            System.Windows.Automation.AutomationProperties.SetName(box,label);
            box.Margin=new Thickness(0,0,6,6);
            return box;
        }
        var category=Filter("Filter category",["All categories"]);
        var state=Filter("Filter status",["All statuses","Enabled","Disabled","Hidden","Visible"]);
        var campaign=Filter("Filter campaign",["All campaigns","Either game","CON","RTA"]);
        var scope=Filter("Filter scope",["All scopes","Profile","Character"]);
        var race=Filter("Filter race",["All races","Unrestricted",..races.Skip(1)]);
        var jobFilter=Filter("Filter class",["All classes","Unrestricted",..jobs.Values.Skip(1)]);
        var metricFilter=Filter("Filter statistic",["All statistics",..metrics.Values]);
        ComboBox[] facets=[category,state,campaign,scope,race,jobFilter,metricFilter];
        Button clear=null!;
        add=Btn("+ New",()=>Add(false));
        duplicate=Btn("Duplicate",()=>Add(true));
        delete=Btn("Delete",Delete);
        restore=Btn("Undo delete",Restore);
        achievementSave=Save;
        achievementCheck=()=>Check(false);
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
        DockPanel.SetDock(restore,Dock.Right);bottom.Children.Add(restore);
        bottom.Children.Add(status);
        DockPanel.SetDock(bottom,Dock.Bottom);layout.Children.Add(bottom);
        var side=new DockPanel{Width=320};
        var tools=new StackPanel{Orientation=Orientation.Horizontal,Margin=new Thickness(0,10,0,0)};
        foreach(var button in new[]{add,duplicate,delete}){
            button.Margin=new Thickness(0,0,6,0);button.Padding=new Thickness(10,6,10,6);
            tools.Children.Add(button);
        }
        DockPanel.SetDock(tools,Dock.Bottom);side.Children.Add(tools);
        DockPanel.SetDock(count,Dock.Top);side.Children.Add(count);
        DockPanel.SetDock(search,Dock.Top);side.Children.Add(search);
        var filters=new StackPanel();
        DockPanel.SetDock(filters,Dock.Top);side.Children.Add(filters);
        Line(filters,category,state);Line(filters,campaign,scope);Line(filters,race,jobFilter);
        filters.Children.Add(metricFilter);
        clear=Btn("Clear filters",()=>Reset(Current()));
        clear.Margin=new Thickness(0,0,6,8);
        filters.Children.Add(clear);
        void Categories(){
            var current=category.SelectedItem as string;
            resetting=true;
            category.ItemsSource=new[]{"All categories"}.Concat(achievements.OfType<JsonObject>()
                .Select(a=>a["category"]!.ToString()).Append(current??"").Where(s=>s!="" && s!="All categories")
                .Distinct().OrderBy(s=>s)).ToArray();
            category.SelectedItem=current;
            resetting=false;
        }
        Categories();
        category.DropDownOpened+=(_,_)=>Categories();
        void Reset(JsonObject? select){
            resetting=true;
            search.Clear();
            foreach(var box in facets)box.SelectedIndex=0;
            resetting=false;
            Categories();
            RefreshList(select);
        }
        side.Children.Add(list);
        DockPanel.SetDock(side,Dock.Left);layout.Children.Add(side);
        layout.Children.Add(scroll);

        JsonObject? Current()=>(list.SelectedItem as ListBoxItem)?.Tag as JsonObject;
        void Notice(string message,string color="#53666C"){
            status.Text=message;status.Foreground=LabelInk(color);
        }
        void Update(){
            bool dirty=source.ToJsonString()!=baseline;
            if(achievementDirty!=dirty){achievementDirty=dirty;UpdateTabs();}
            restore.IsEnabled=removed.Count>0 && entries.Count<200;
            AchievementActions();
            Notice(dirty?"Unsaved changes    •    Ctrl+S to save":"Select a record or choose + New.");
            if(Current() is JsonObject a)Caption((ListBoxItem)list.SelectedItem,a);
        }
        void Check(bool write){
            try{
                string json=source.ToJsonString(new JsonSerializerOptions{WriteIndented=true})+"\n";
                foreach(var a in achievements.OfType<JsonObject>())
                    if(!published.Contains(a) && reserved.Contains(a["id"]!.ToString())){
                        if(!editingTitles)Reset(a);
                        Notice("That ID belongs to a saved achievement. Choose a new ID to avoid inheriting unlocks.","#A13929");
                        return;
                    }
                Pack.Compiler("achievements",json);
                if(write){
                    Pack.Write(file,json,previous);
                    previous=Encoding.UTF8.GetBytes(json);
                    baseline=source.ToJsonString();
                    published.UnionWith(achievements.OfType<JsonObject>());
                    reserved.UnionWith(achievements.Select(a=>a!["id"]!.ToString()));
                    removedTitles.Clear();removedAwards.Clear();
                    Categories();RefreshList(Current());
                    Draw();Update();
                }
                Notice((write?"Saved ":"Checked ")+achievements.Count+" achievements and "+titles.Count+" titles.","#215951");
            }catch(Exception ex){
                // The shared validator identifies records by their one-based
                // catalogue position, even when the author filtered the list.
                var match=System.Text.RegularExpressions.Regex.Match(ex.Message,editingTitles?@"^Title (\d+):":@"^Achievement (\d+):");
                if(match.Success && int.TryParse(match.Groups[1].Value,out int i) && i>0 && i<=entries.Count){
                    Reset(entries[i-1]!.AsObject());
                }
                Notice(ex.Message,"#A13929");
            }
        }
        void Save()=>Check(true);
        void Caption(ListBoxItem row,JsonObject a){
            var label=new StackPanel();
            label.Children.Add(Text(a["name"]!.ToString(),14,"#263E46",true));
            if(editingTitles){
                label.Children.Add(Text(a["position"]!.ToString()=="above"?"Above name":"Below name",12,"#53666C"));
                row.Content=label;return;
            }
            string state=!(bool)a["enabled"]!?"Disabled":(bool)a["hidden"]!?"Hidden":"";
            label.Children.Add(Text(a["category"]+(state==""?"":"    /    "+state),12,"#53666C"));
            row.Content=label;row.ToolTip=a["id"]!.ToString();
        }
        void RefreshList(JsonObject? select){
            string term=search.Text.Trim();
            clear.IsEnabled=term!="" || facets.Any(box=>box.SelectedIndex>0);
            list.Items.Clear();
            ListBoxItem? active=null;
            foreach(var a in entries.OfType<JsonObject>()){
                if(editingTitles){
                    if(!a["name"]!.ToString().Contains(term,StringComparison.OrdinalIgnoreCase))continue;
                }else{
                if(!TitleName(a).Contains(term,StringComparison.OrdinalIgnoreCase) && !new[]{"name","category","id","description","title"}.Any(key=>a[key]!.ToString().Contains(term,StringComparison.OrdinalIgnoreCase)))continue;
                if(category.SelectedIndex>0 && a["category"]!.ToString()!=category.SelectedItem as string)continue;
                if(state.SelectedIndex switch{1=>!(bool)a["enabled"]!,2=>(bool)a["enabled"]!,
                        3=>!(bool)a["hidden"]!,4=>(bool)a["hidden"]!,_=>false})continue;
                if(scope.SelectedIndex>0 && a["scope"]!.ToString()!=(scope.SelectedIndex==1?"profile":"character"))continue;
                if(race.SelectedIndex>0 && a["race"]!.ToString()!=races[race.SelectedIndex-1])continue;
                if(jobFilter.SelectedIndex>0 && (int)a["class"]! !=jobs.Keys.ElementAt(jobFilter.SelectedIndex-1))continue;
                if(!a["conditions"]!.AsArray().Any(c=>
                    (campaign.SelectedIndex<=0 || c!["campaign"]!.ToString()==(campaign.SelectedIndex switch{1=>"any",2=>"con",_=>"rta"})) &&
                    (metricFilter.SelectedIndex<=0 || metrics[c!["metric"]!.ToString()]==metricFilter.SelectedItem as string)))continue;
                }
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
            var a=copy?Current()!.DeepClone().AsObject():editingTitles?
                new JsonObject{["name"]="New title",["position"]="above"}:new JsonObject{
                ["name"]="New achievement",["description"]="Defeat an enemy.",["category"]="Combat",
                ["enabled"]=true,["hidden"]=false,["scope"]="profile",["match"]="all",
                ["race"]="",["class"]=-1,["points"]=5,["title"]="",["icon"]="sword",
                ["conditions"]=new JsonArray(Condition())
            };
            string prefix=editingTitles?"title":copy?a["id"]!.ToString():"achievement";
            if(copy){
                string name=a["name"]!.ToString();
                a["name"]=name[..Math.Min(editingTitles?13:17,name.Length)]+" (copy)";
            }
            int n=1;
            do{a["id"]=prefix[..Math.Min(44,prefix.Length)]+"_"+n++;}
            while(reserved.Contains(a["id"]!.ToString()) || entries.Any(row=>row!["id"]!.ToString()==a["id"]!.ToString()));
            entries.Add(a);
            Reset(a);Update();
        }
        void Delete(){
            if(Current() is not JsonObject a)return;
            if(editingTitles && (Users(a).Any() || removedAwards.Any(r=>r.Entry["title"]!.ToString()==a["id"]!.ToString()))){
                Notice("Remove this reward from its achievements and save before deleting the title.","#A13929");return;
            }
            string prompt=editingTitles?$"Delete the title {a["name"]} from both campaigns?":$"Delete {a["name"]} ({a["id"]}) from both campaigns?\n\nSave the catalogue to apply. Existing player unlocks stay on file. Avoid reusing this ID.";
            if(!(confirmDelete??Confirm)(prompt))return;
            int index=list.SelectedIndex;
            removed.Push((entries.IndexOf(a),a));
            entries.Remove(a);
            RefreshList(null);
            if(list.Items.Count>0)list.SelectedIndex=Math.Min(index,list.Items.Count-1);
            Update();
        }
        void Restore(){
            if(removed.Count==0 || entries.Count>=200)return;
            var (index,a)=removed.Pop();
            entries.Insert(Math.Min(index,entries.Count),a);
            Reset(a);Update();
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
            delete.IsEnabled=Current()!=null;
            duplicate.IsEnabled=add.IsEnabled && Current()!=null;
            if(Current() is not JsonObject a){form.Children.Add(Text(entries.Count==0?editingTitles?"No titles yet. Choose + New to create one.":"No achievements yet. Choose + New to create one.":"No matches. Try clearing the filters."));return;}
            if(editingTitles){
                var display=Section("HUD title");
                var name=Input(a,"name",20);
                var order=Pick(a,"position",["above","below"],["Above name","Below name"]);
                Line(display,Field("Title name",name),Field("Position",order));
                var preview=Section("Preview");
                var character=new TextBox{Text=previewName,MaxLength=20,
                    ToolTip="Preview only. This does not rename a saved character."};
                preview.Children.Add(Field("Character name",character));
                var sample=Text("",18,"#215951",true);
                sample.HorizontalAlignment=HorizontalAlignment.Center;sample.TextAlignment=TextAlignment.Center;
                preview.Children.Add(sample);
                void ShowOrder()=>sample.Text=order.SelectedIndex==0?name.Text+"\n"+previewName:previewName+"\n"+name.Text;
                character.TextChanged+=(_,_)=>{previewName=character.Text;ShowOrder();};
                name.TextChanged+=(_,_)=>ShowOrder();order.SelectionChanged+=(_,_)=>ShowOrder();ShowOrder();
                var usage=Section("Awarded by");
                foreach(var item in Users(a))usage.Children.Add(Text(item["name"]!.ToString()));
                if(!Users(a).Any())usage.Children.Add(Text("Choose this title under Rewards and icon in Achievements."));
                return;
            }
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
            Line(details,enabled,hidden);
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
                    var fields=new StackPanel();
                    row.Children.Add(fields);
                    Line(fields,Field("Statistic",metric),Field("At least",target));
                    Line(fields,
                        Field("Campaign",Pick(c,"campaign",["any","con","rta"],["Either game","CON","RTA"])),
                        Field("Difficulty",difficulty));
                    rows.Children.Add(row);
                }
            }
            create.Margin=new Thickness(0,32,10,0);
            Line(rules,Field("Match",Pick(a,"match",["all","any"],["All conditions (AND)","Any condition (OR)"])),create);
            rules.Children.Add(rows);DrawConditions();
            var rewards=Section("Rewards and icon");
            var choices=titles.OfType<JsonObject>().OrderBy(t=>t["name"]!.ToString()).ToArray();
            Line(rewards,Field("Points",Input(a,"points",4,true)),Field("Title (optional)",Pick(a,"title",
                ["",..choices.Select(t=>t["id"]!.ToString())],["(None)",..choices.Select(t=>t["name"]!.ToString())])),
                Field("Icon",Pick(a,"icon",["sword","shield","star","crown"],["Sword","Shield","Star","Crown"])));
        }
        search.TextChanged+=(_,_)=>{if(!resetting)RefreshList(Current());};
        foreach(var box in facets)box.SelectionChanged+=(_,_)=>{if(!resetting)RefreshList(Current());};
        list.SelectionChanged+=(_,_)=>Draw();
        achievementShortcut=e=>{
            if(DropdownSearch.Active?.IsOpen==true)return false;
            if(e.Key==Key.F5){Check(false);return true;}
            if(e.Key==Key.Delete && list.IsKeyboardFocusWithin && Keyboard.Modifiers==ModifierKeys.None){
                if(!e.IsRepeat)Delete();
                return true;
            }
            if(!Keyboard.Modifiers.HasFlag(ModifierKeys.Control))return false;
            switch(e.Key){
                case Key.S:if(achievementDirty)Save();break;
                case Key.N:Add(false);break;
                case Key.D:Add(true);break;
                case Key.F:search.Focus();search.SelectAll();break;
                default:return false;
            }
            return true;
        };
        captureAchievements=()=>new(search.Text,facets.Select(b=>b.SelectedItem as string??"").ToArray(),
            Current(),scroll.VerticalOffset);
        restoreAchievements=view=>{
            resetting=true;
            search.Text=view.Query;
            for(int i=0;i<facets.Length;i++)
                facets[i].SelectedIndex=Math.Max(0,facets[i].Items.IndexOf(view.Filters[i]));
            resetting=false;
            RefreshList(view.Entry);
            scroll.ScrollToVerticalOffset(view.Offset);
        };
        achievementRefresh=()=>{
            if(editingTitles!=(page=="Titles")){
                editingTitles=page=="Titles";
                entries=editingTitles?titles:achievements;
                removed=editingTitles?removedTitles:removedAwards;
                Reset(null);
            }
            heading.Text=page;
            search.ToolTip=editingTitles?"Search titles (Ctrl+F)":"Search names, categories, IDs, descriptions or titles (Ctrl+F)";
            filters.Visibility=editingTitles?Visibility.Collapsed:Visibility.Visible;
            var slot=jobFilter.SelectedIndex>0?jobs.Keys.ElementAt(jobFilter.SelectedIndex-1):(int?)null;
            jobs=ClassOptions();
            resetting=true;
            jobFilter.ItemsSource=new[]{"All classes","Unrestricted"}.Concat(jobs.Values.Skip(1)).ToArray();
            jobFilter.SelectedIndex=slot.HasValue?jobs.Keys.ToList().IndexOf(slot.Value)+1:0;
            resetting=false;
            heading.Foreground=ThemeBrush("TextBrush");
            subtitle.Foreground=count.Foreground=ThemeBrush("MutedBrush");
            list.ItemContainerStyle=(Style)FindResource(typeof(ListBoxItem));
            list.Background=ThemeBrush("PanelBrush");
            RefreshList(Current());Update();
        };
        RefreshList(null);Update();
        return layout;
    }
}
