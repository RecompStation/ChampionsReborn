using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    static bool IsCheck => Environment.GetEnvironmentVariable("REBORN_EDITOR_SMOKE")=="1";
    static readonly string EditorHome=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"ChampionsReborn","Editor");
    static string SettingsFile=>Path.Combine(EditorHome,"workspace.json");
    sealed class Workspace
    {
        public bool Dense {get;set;}
        public List<string> RecentProjects {get;set;}=new();
        public HashSet<string> Pins {get;set;}=new();
        public bool Light {get;set;}
        public bool? Compact {get;set;}
        public bool HideRecords {get;set;}
        public bool HidePreview {get;set;}
        public double ListWidth {get;set;}=226;
        public double DockWidth {get;set;}=345;
        public double Width {get;set;}
        public double Height {get;set;}
        public string File {get;set;}="";
        public string Page {get;set;}="";
        public string Record {get;set;}="";
        public double Offset {get;set;}
    }
    static Workspace LoadSettings(){
        if(!IsCheck && File.Exists(SettingsFile)){
            try{return JsonSerializer.Deserialize<Workspace>(File.ReadAllText(SettingsFile))??new();}
            catch(Exception e) when(e is JsonException or IOException or UnauthorizedAccessException){}
        }
        return new();
    }
    readonly Workspace prefs=LoadSettings();
    readonly Stack<string> future=new();
    readonly Dictionary<string,(string Record,double Y)> positions=new();
    static ResourceDictionary? controls;
    static bool? currentLight;
    internal static Brush ThemeBrush(string key)=>(Brush)Application.Current.FindResource(key);
    static Brush LabelInk(string color)=>color switch{
        "#263E46" or "#182F39" or "#193C40" or "#1B4044" or "#38454B"=>ThemeBrush("TextBrush"),
        "#215951" or "#216D67" or "#176258" or "#16624E" or "#16735C" or "#247B67"=>ThemeBrush("SuccessBrush"),
        "#793519" or "#2262A2"=>ThemeBrush("AccentBrush"),
        "#A13929" or "#943B26" or "#A04129" or "#A33924"=>ThemeBrush("ErrorBrush"),
        "#47616A" or "#53666C" or "#49676D" or "#899A9E"=>ThemeBrush("MutedBrush"),
        _=>Ink(color)
    };
    void ApplyTheme(){
        bool light=prefs.Light;
        if(currentLight==light)return;
        var app=Application.Current;
        var resources=app.Resources;
        if(controls!=null)resources.MergedDictionaries.Remove(controls);
#pragma warning disable WPF0001
        app.ThemeMode=light?System.Windows.ThemeMode.Light:System.Windows.ThemeMode.Dark;
#pragma warning restore WPF0001
        void Set(string key,string dark,string pale)=>resources[key+"Brush"]=Ink(light?pale:dark);
        Set("Surface","#10191E","#F5F3ED");
        Set("Panel","#19252B","#FFFEFB");
        Set("Field","#111C22","#F9F8F5");
        Set("Text","#F1F0EB","#1C3038");
        Set("Muted","#ADC0C7","#506369");
        Set("Border","#384950","#D2DAD9");
        Set("Gold","#F0C483","#F0C483");
        Set("Accent","#F1C481","#805212");
        Set("Success","#8ADCC4","#166454");
        Set("Error","#FFAD99","#9A3221");
        Set("Invalid","#632D27","#FFEBE4");
        Set("Hover","#263941","#E8EFEE");
        Set("Selected","#433929","#FFECCA");
        controls=new ResourceDictionary{Source=new Uri("/RebornEditor;component/Controls.xaml",UriKind.Relative)};
        resources.MergedDictionaries.Add(controls);
        currentLight=light;
    }
    Button themeButton=null!,listsButton=null!,dockButton=null!,achievementsButton=null!;
    bool Compact=>prefs.Compact??(MainWidth<1360);
    double MainWidth=>ActualWidth>0?ActualWidth:IsCheck?1140:Width;
    void SetupWorkspace(){
        Width=Math.Clamp(prefs.Width>0?prefs.Width:Width,MinWidth,Math.Max(MinWidth,SystemParameters.WorkArea.Width));
        Height=Math.Clamp(prefs.Height>0?prefs.Height:Height,MinHeight,Math.Max(MinHeight,SystemParameters.WorkArea.Height));
        SetupTabs();
        var file=Btn("File  ▾",()=>{});
        var menu=new ContextMenu{PlacementTarget=file,Placement=PlacementMode.Bottom};
        void Command(string title,string shortcut,Action action){
            var item=new MenuItem{Header=title,InputGestureText=shortcut};
            item.Click+=(_,_)=>Run(action);
            menu.Items.Add(item);
        }
        Command("Recent projects...","",RecentProjects);
        Command("Revert to saved","",RevertSaved);
        Command("New pack…","Ctrl+N",New);
        Command("Open pack…","Ctrl+O",Choose);
        Command("Save as…","Ctrl+Shift+S",()=>Save(true));
        Command("Save for testing…","",()=>Save(true,true));
        Command("Recover a draft…","",()=>OfferRecovery(true));
        file.Click+=(_,_)=>menu.IsOpen=true;
        undo=Btn("Undo",Undo); undo.ToolTip="Undo edit (Ctrl+Z)";
        redo=Btn("Redo",Redo); redo.ToolTip="Redo edit (Ctrl+Y)";
        save=Btn("Save",()=>Save(false),true);save.ToolTip="Check and save pack (Ctrl+S)";
        listsButton=Btn("List",ToggleRecords);
        dockButton=Btn("Preview",()=>{prefs.HidePreview=!prefs.HidePreview;LayoutWorkspace();});
        foreach(var b in new[]{file,undo,redo,listsButton,dockButton,save})Actions.Children.Add(b);
        MenuToggle.Click+=(_,_)=>{prefs.Compact=!Compact;LayoutWorkspace();};
        void Section(string name,string title,string glyph){
            var b=Btn(title,()=>GoToPage(name));
            b.Tag=(title,glyph);
            sections.Add(name,b);Nav.Children.Add(b);
        }
        Section("Items","Items","\uE8D7");
        Section("Sets","Sets","\uE81E");
        Section("Shops","Shops","\uE7BF");
        Section("Skills","Skills","\uE945");
        Section("Trees","Skill trees","\uE8FD");
        Section("Classes","Classes","\uE716");
        Section("Assets","Assets","\uE91B");
        achievementsButton=Btn("Achievements",()=>AchievementEditor(Pack.At(AchievementCatalog)).ShowDialog());
        Nav.Children.Add(achievementsButton);
        Nav.Children.Add(new Border{Height=1,Background=ThemeBrush("BorderBrush"),Margin=new Thickness(6,10,6,10)});
        Section("Pack","Pack settings","\uE713");
        Section("Test packs","Test packs","\uE768");
        Section("Problems","Problems","\uE7BA");
        themeButton=Btn("",SwitchTheme);
        SettingsBar.Children.Add(themeButton);
        SizeChanged+=(_,_)=>LayoutWorkspace();
        RecordGrip.DragDelta+=(_,e)=>{prefs.ListWidth=Math.Clamp(Sidebar.Width+e.HorizontalChange,200,425);LayoutWorkspace();};
        PreviewGrip.DragDelta+=(_,e)=>{prefs.DockWidth=Math.Clamp(Preview.Width-e.HorizontalChange,260,620);LayoutWorkspace();};
        draftTimer.Tick+=(_,_)=>WriteDraft();
    }
    void SwitchTheme(){
        prefs.Light=!prefs.Light;
        ApplyTheme();
        Refresh(false);
        SaveWorkspace();
    }
    void LayoutWorkspace(){
        bool compact=Compact;
        Navigation.Width=compact?60:174;
        Nav.Children.OfType<Border>().First().Background=ThemeBrush("BorderBrush");
        void Face(Button b,string label,string icon,bool active){
            string key=label+compact+active+prefs.Light;
            if(b.CommandParameter as string==key)return;
            b.CommandParameter=key;
            b.ToolTip=label;
            System.Windows.Automation.AutomationProperties.SetName(b,label);
            var row=new StackPanel{Orientation=Orientation.Horizontal};
            row.Children.Add(new TextBlock{Text=icon,FontSize=16,FontFamily=new FontFamily("Segoe MDL2 Assets"),VerticalAlignment=VerticalAlignment.Center});
            if(!compact)row.Children.Add(new TextBlock{Text=label,Margin=new Thickness(12,0,0,0)});
            b.Content=row;
            b.HorizontalContentAlignment=compact?HorizontalAlignment.Center:HorizontalAlignment.Left;
            b.Padding=new Thickness(compact?6:12,10,6,10);
            b.Margin=new Thickness(0,2,0,2);
            b.Background=b.BorderBrush=ThemeBrush(active?"SelectedBrush":"PanelBrush");
            b.Foreground=ThemeBrush(active?"AccentBrush":"TextBrush");
        }
        foreach(var (name,b) in sections){
            var (label,glyph)=((string,string))b.Tag;
            Face(b,label,glyph,page==name);
        }
        Face(achievementsButton,"Achievements","\uE735",false);
        Face(themeButton,prefs.Light?"Dark theme":"Light theme",prefs.Light?"\uE708":"\uE706",false);
        bool hasList=page is not ("Pack" or "Test packs" or "Problems");
        bool show=hasList && !prefs.HideRecords;
        listsButton.Visibility=hasList?Visibility.Visible:Visibility.Collapsed;
        listsButton.IsEnabled=hasList;
        listsButton.Content=show?"Hide list":"Show list";
        listsButton.ToolTip="Toggle the record list (Ctrl+B)";
        Sidebar.Visibility=RecordGrip.Visibility=show?Visibility.Visible:Visibility.Collapsed;
        Sidebar.Width=Math.Clamp(prefs.ListWidth,200,Math.Clamp(MainWidth-Navigation.Width-660,200,425));
        bool hasPreview=Preview.Visibility==Visibility.Visible;
        bool hasStudio=Studio.Visibility==Visibility.Visible;
        dockButton.IsEnabled=hasPreview || hasStudio;
        dockButton.Visibility=dockButton.IsEnabled?Visibility.Visible:Visibility.Collapsed;
        dockButton.Content=prefs.HidePreview?"Show preview":"Hide preview";
        double room=MainWidth-Navigation.Width-(show?Sidebar.Width+5:0)-486;
        double width=Math.Clamp(prefs.DockWidth,260,Math.Clamp(room,260,620));
        Preview.Width=prefs.HidePreview?0:width;
        Studio.Width=prefs.HidePreview?0:width-20;
        Studio.Margin=prefs.HidePreview?new Thickness():new Thickness(10);
        PreviewGrip.Visibility=dockButton.IsEnabled&&!prefs.HidePreview?Visibility.Visible:Visibility.Collapsed;
    }
    void ToggleRecords(){
        if(!listsButton.IsEnabled)return;
        prefs.HideRecords=!prefs.HideRecords;
        LayoutWorkspace();
    }
    void FocusSearch(){
        if(Search.Visibility!=Visibility.Visible)return;
        prefs.HideRecords=false;LayoutWorkspace();Search.Focus();Search.SelectAll();
    }
    void RememberPosition(){
        if(!updating && selected!="")positions[page]=(selected,Scroll.VerticalOffset);
    }
    void GoToPage(string name){
        RememberPosition();
        var position=positions.GetValueOrDefault(name);
        if(page==name && prefs.HideRecords)prefs.HideRecords=false;
        Navigate(name,position.Record??"");
        Scroll.ScrollToVerticalOffset(position.Y);
    }
    void SaveWorkspace(){
        if(IsCheck)return;
        prefs.Width=RestoreBounds.Width>0?RestoreBounds.Width:Width;
        prefs.Height=RestoreBounds.Height>0?RestoreBounds.Height:Height;
        prefs.File=path;prefs.Page=page;prefs.Record=selected;prefs.Offset=Scroll.VerticalOffset;
        try{
            Directory.CreateDirectory(EditorHome);
            AtomicText(SettingsFile,JsonSerializer.Serialize(prefs));
        }catch(Exception e) when(e is IOException or UnauthorizedAccessException){Message("Could not save workspace settings.",true);}
    }
    void RestoreWorkspace(){
        if(!IsCheck && string.Equals(path,prefs.File,StringComparison.OrdinalIgnoreCase) && sections.ContainsKey(prefs.Page)){
            Navigate(prefs.Page,prefs.Record);
            Scroll.ScrollToVerticalOffset(prefs.Offset);
        }
    }
}

