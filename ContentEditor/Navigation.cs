using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;

namespace RebornEditor;

public partial class ItemPreview
{
    internal record Camera(string Basis,string Race,int Variant,int Mode,double Zoom,double X,double Y,float Yaw,float Pitch);
    internal Camera CaptureTab()=>new(basis,race,variant,Mode.SelectedIndex,Scale.ScaleX,Pan.X,Pan.Y,yaw,pitch);
    internal async void RestoreTab(Camera c){
        if(c.Basis=="" || basis!=c.Basis || !IsLoaded)return;
        if(race!=c.Race || variant!=c.Variant || Mode.SelectedIndex!=c.Mode){
            binding=true;
            try{race=c.Race;variant=c.Variant;Mode.SelectedIndex=c.Mode;}finally{binding=false;}
            Reload();
        }
        int stamp=generation;
        await pending;
        if(generation!=stamp || !ready)return;
        Scale.ScaleX=Scale.ScaleY=c.Zoom;Pan.X=c.X;Pan.Y=c.Y;
        yaw=c.Yaw;pitch=c.Pitch;RequestFrame();
    }
}

public partial class Editor
{
    sealed record Place(string Page,string Key,double Y,SkillPage Section,string Focus,double Zoom,
        string Search,Dictionary<string,string> Filters,ItemPreview.Camera Camera,AchievementView? Achievements=null);
    sealed class WorkTab
    {
        public Place? Current;
        public List<Place> Back=new(),Forward=new();
    }
    readonly List<WorkTab> tabs=[new()];
    int tabIndex;
    bool travelling;
    WorkTab CurrentTab=>tabs[tabIndex];
    Button backButton=null!,forwardButton=null!,recordTools=null!;
    Place CapturePlace()=>new(page,selected,Scroll.VerticalOffset,skillPage,treeFocus,treeZoom,
        Search.Text,new(filters),Preview.CaptureTab(),page=="Achievements"?captureAchievements?.Invoke():null);

    void SetupTabs(){
        Button Tool(Panel parent,string title,string help,Action action,bool accent=false){
            var button=Btn(title,action,accent);
            button.ToolTip=help;
            button.Padding=new Thickness(10,5,10,5);
            parent.Children.Add(button);return button;
        }
        backButton=Tool(JumpBar,"←","Back (Alt+Left)",()=>Travel(false));
        forwardButton=Tool(JumpBar,"→","Forward (Alt+Right)",()=>Travel(true));
        Tool(JumpBar,"＋","New tab (Ctrl+T)",()=>OpenTab(page,selected));
        Tool(ToolBarActions,"Search   Ctrl+K","Search content and commands",()=>OpenLibrary());
        Tool(ToolBarActions,"Browse","Content browser (Alt+B)",()=>OpenLibrary(true));
        recordTools=Tool(ToolBarActions,"Tools  ▾","Actions for this selection",()=>RecordMenu(recordTools,page,selected));
        var create=Tool(ToolBarActions,"＋ Create","Create content",()=>{},true);
        create.Click+=(_,_)=>Run(()=>CreateMenu(create));
        TabScroll.PreviewMouseWheel+=(_,e)=>{TabScroll.ScrollToHorizontalOffset(TabScroll.HorizontalOffset-e.Delta);e.Handled=true;};
        ApplyDensity();
    }
    void ApplyDensity(){
        double scale=prefs.Dense?.9:1;
        ((FrameworkElement)Content).LayoutTransform=new ScaleTransform(scale,scale);
    }
    void ClearTabs(){
        tabs.Clear();tabs.Add(new());tabIndex=0;TabStrip.Children.Clear();
    }
    void TrackNavigation(string name,string key){
        if(travelling || CurrentTab.Current==null || (page==name && selected==key))return;
        var tab=CurrentTab;
        tab.Back.Add(CapturePlace());
        if(tab.Back.Count>100)tab.Back.RemoveAt(0);
        tab.Forward.Clear();
    }
    static void ApplyPlace(Editor e,Place p){
        e.page=p.Page;e.selected=p.Key;
        e.updating=true;
        try{
            e.Search.Text=p.Search;
            e.filters.Clear();
            foreach(var pair in p.Filters)e.filters[pair.Key]=pair.Value;
        }finally{e.updating=false;}
        e.shownSkill=p.Key;e.skillPage=p.Section;e.treeFocus=p.Focus;e.treeZoom=p.Zoom;
        e.Refresh();
        if(p.Achievements!=null)e.restoreAchievements?.Invoke(p.Achievements);
        if(e.selected==p.Key){
            e.Scroll.ScrollToVerticalOffset(p.Y);
            e.Preview.RestoreTab(p.Camera);
        }else if(p.Key!="")e.Message("The previous entry is no longer available.");
    }
    void Travel(bool forward){
        var from=forward?CurrentTab.Forward:CurrentTab.Back;
        if(from.Count==0)return;
        (forward?CurrentTab.Back:CurrentTab.Forward).Add(CapturePlace());
        var p=from[^1];from.RemoveAt(from.Count-1);
        ApplyPlace(this,p);
    }
    void OpenTab(string section,string key){
        CurrentTab.Current=CapturePlace();
        tabs.Add(new());tabIndex=tabs.Count-1;
        travelling=true;
        try{Navigate(section,key);}finally{travelling=false;}
    }
    void SwitchTab(int index){
        if(index==tabIndex || index<0 || index>=tabs.Count)return;
        CurrentTab.Current=CapturePlace();
        tabIndex=index;
        ApplyPlace(this,CurrentTab.Current!);
    }
    void CloseTab(int index){
        if(tabs.Count==1)return;
        bool active=index==tabIndex;
        tabs.RemoveAt(index);
        if(index<tabIndex || tabIndex==tabs.Count)tabIndex--;
        if(active)ApplyPlace(this,CurrentTab.Current!);else UpdateTabs();
    }
    string EntryName(string section,string key){
        if(section=="Achievements")return achievementDirty?"Achievements *":"Achievements";
        if(key=="" || section=="Pack")return section=="Pack"?"Pack settings":section;
        var row=ObjectAt(section,key);
        if(row!=null){
            if(section=="Items")return ItemTitle(row);
            if(section=="Sets")return SetTitle(key);
            if(row["displayName"] is JsonValue n)return n.ToString();
        }
        return Pretty(key);
    }
    void RefreshTabTitle(){
        if(TabStrip.Children.Count>tabIndex && TabStrip.Children[tabIndex] is StackPanel row &&
           ((Button)row.Children[0]).Content is TextBlock label)label.Text=EntryName(page,selected);
    }
    void UpdateTabs(){
        CurrentTab.Current=CapturePlace();
        backButton.IsEnabled=CurrentTab.Back.Count!=0;
        forwardButton.IsEnabled=CurrentTab.Forward.Count!=0;
        TabStrip.Children.Clear();
        for(int i=0;i<tabs.Count;i++){
            int index=i;
            var p=tabs[i].Current!;
            var row=new StackPanel{Orientation=Orientation.Horizontal,Margin=new Thickness(0,0,5,0)};
            var title=EntryName(p.Page,p.Key);
            var button=Btn(title,()=>SwitchTab(index));
            button.Content=new TextBlock{Text=title,TextTrimming=TextTrimming.CharacterEllipsis,MaxWidth=148};
            button.Padding=new Thickness(11,5,11,5);button.Margin=new Thickness(0,1,0,1);
            button.ToolTip=p.Page+"  /  "+title;
            if(index==tabIndex){
                button.Background=ThemeBrush("SelectedBrush");button.Foreground=ThemeBrush("AccentBrush");
            }
            row.Children.Add(button);
            if(tabs.Count>1){
                var close=Btn("×",()=>CloseTab(index));
                close.ToolTip="Close tab (Ctrl+W). Edits stay in the pack.";
                close.Padding=new Thickness(6,4,6,4);close.Margin=new Thickness(0,1,0,1);
                row.Children.Add(close);
                row.PreviewMouseDown+=(_,e)=>{if(e.ChangedButton==MouseButton.Middle){e.Handled=true;Run(()=>CloseTab(index));}};
            }
            TabStrip.Children.Add(row);
            if(index==tabIndex)row.Loaded+=(_,_)=>{if(tabIndex==index)row.BringIntoView();};
        }
    }
    bool WorkspaceShortcut(KeyEventArgs e){
        var key=e.Key==Key.System?e.SystemKey:e.Key;
        var mods=Keyboard.Modifiers;
        if(DropdownSearch.Active?.IsOpen==true)return false;
        if(mods==ModifierKeys.Alt){
            if(key==Key.B)Run(()=>OpenLibrary(true));
            else if(key==Key.Left || key==Key.Right)Run(()=>Travel(key==Key.Right));
            else return false;
            return true;
        }
        if(mods.HasFlag(ModifierKeys.Control)){
            switch(key){
                case Key.K:Run(()=>OpenLibrary());break;
                case Key.T:Run(()=>OpenTab(page,selected));break;
                case Key.W:Run(()=>CloseTab(tabIndex));break;
                case Key.Tab:Run(()=>SwitchTab((tabIndex+(mods.HasFlag(ModifierKeys.Shift)?tabs.Count-1:1))%tabs.Count));break;
                case Key.D:if(Keyboard.FocusedElement is TextBoxBase || !CanDuplicate(page,selected))return false;Run(DuplicateCurrent);break;
                default:return false;
            }
            return true;
        }
        if(mods!=ModifierKeys.None || Keyboard.FocusedElement is TextBoxBase or ComboBox or PasswordBox)return false;
        if(key==Key.F2 && CanRename(page,selected)){Run(RenameCurrent);return true;}
        if(key==Key.Delete && Records.IsKeyboardFocusWithin && CanDelete(page,selected)){
            if(!e.IsRepeat)Run(RemoveCurrent);return true;
        }
        return false;
    }
    void RememberProject(){
        if(IsCheck || path=="")return;
        prefs.RecentProjects.RemoveAll(p=>string.Equals(p,path,StringComparison.OrdinalIgnoreCase));
        prefs.RecentProjects.Insert(0,path);
        if(prefs.RecentProjects.Count>24)prefs.RecentProjects.RemoveRange(24,prefs.RecentProjects.Count-24);
    }
    void RecentProjects(){
        var dialog=new Window{Owner=this,Title="Recent projects",WindowStartupLocation=WindowStartupLocation.CenterOwner,
            Background=ThemeBrush("SurfaceBrush"),Width=650,Height=430};
        var panel=new DockPanel{Margin=new Thickness(20)};
        var query=new TextBox{ToolTip="Filter by pack folder or file path",Margin=new Thickness(0,0,0,10)};
        DockPanel.SetDock(query,Dock.Top);panel.Children.Add(query);
        var entries=new ListBox();
        void Filter(){
            entries.Items.Clear();
            foreach(string file in prefs.RecentProjects.Where(p=>p.Contains(query.Text,StringComparison.OrdinalIgnoreCase))){
                var entry=new ListBoxItem{Tag=file,IsEnabled=File.Exists(file),ToolTip=file};
                entry.Content=Text(file+(entry.IsEnabled?"":" (missing)"));entries.Items.Add(entry);
            }
            if(entries.Items.Count>0)entries.SelectedIndex=0;
        }
        query.TextChanged+=(_,_)=>Filter();
        void Accept(){if(entries.SelectedItem is ListBoxItem row && row.IsEnabled)dialog.DialogResult=true;}
        var open=Btn("Open pack",Accept,true);open.IsDefault=true;
        DockPanel.SetDock(open,Dock.Bottom);panel.Children.Add(open);
        panel.Children.Add(entries);entries.MouseDoubleClick+=(_,_)=>Accept();
        dialog.Content=panel;dialog.Loaded+=(_,_)=>query.Focus();Filter();
        if(dialog.ShowDialog()==true && Discard())Open((string)((ListBoxItem)entries.SelectedItem).Tag);
    }
    void RevertSaved(){
        if(path=="" || !Dirty){Message("No saved changes to restore.");return;}
        if(Confirm("Discard unsaved changes and reload "+Id+" from disk?"))Open(path);
    }
    void CheckNavigation(Action<string> snapshotView){
        string snapshot=doc.ToJsonString();
        Navigate("Items","reborn.emberfang");
        var count=tabs.Count;
        OpenTab("Items","reborn.rimewood");
        Navigate("Sets");
        Travel(false);
        if(selected!="reborn.rimewood")throw new Exception("Back lost the selected item");
        Travel(true);
        if(page!="Sets")throw new Exception("Forward lost the set list");
        SwitchTab(0);
        if(selected!="reborn.emberfang")throw new Exception("Tab lost its item");
        snapshotView("workspace-tabs");
        CloseTab(1);
        if(tabs.Count!=count || snapshot!=doc.ToJsonString())throw new Exception("Tab navigation edited pack");
        CopyProperty("Items",ObjectAt("Items",selected)!,"damage");
        PasteProperty("Items","reborn.rimewood");
        if((int)ObjectAt("Items","reborn.rimewood")!["damage"]! != 8)throw new Exception("Property paste failed");
        Undo();copiedProperty=null;
        if(snapshot!=doc.ToJsonString())throw new Exception("Property undo failed");
        if(Transferable("Skills","slot") || Transferable("Items","id"))throw new Exception("Unsafe property copy");
    }
}
