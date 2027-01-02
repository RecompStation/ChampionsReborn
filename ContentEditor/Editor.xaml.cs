using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using Microsoft.Win32;

namespace RebornEditor;

public partial class Editor : Window
{
    [STAThread]
    public static int Main(string[] args)
    {
        try {
            var app=new Application();
            if(args.Length==2 && args[0]=="--check-preview") {
                Environment.SetEnvironmentVariable("REBORN_EDITOR_SMOKE","1");
                app.ShutdownMode=ShutdownMode.OnExplicitShutdown;
                app.Startup+=async (_,_)=>{
                    try {await CheckDock(args[1]); app.Shutdown();}
                    catch(Exception ex) {
                        File.WriteAllText(Path.Combine(args[1],"failure.log"),ex.ToString());
                        app.Shutdown(1);
                    }
                };
                return app.Run();
            }
            if(args.Length==2 && args[0]=="--check-ui")
                Environment.SetEnvironmentVariable("REBORN_EDITOR_SMOKE","1");
            var window=new Editor();
            if(args.Length==2 && args[0]=="--check-ui") {
                window.Smoke(args[1]);
                return 0;
            }
            if(args.Length==1) window.Open(Path.GetFullPath(args[0]));
            return app.Run(window);
        } catch(Exception e) {
            if(args.Contains("--check-ui")) File.WriteAllText(Path.Combine(args.Last(),"failure.log"),e.ToString());
            else MessageBox.Show(e.GetBaseException().Message,"Reborn Editor");
            return 1;
        }
    }
    JsonObject doc=Pack.New("my_pack"), catalog=Pack.Compiler("catalogue");
    JsonArray Definitions => doc["definitions"]!.AsArray();
    string Id => doc["id"]!.ToString();
    string page="Items", selected="", saved="", path="";
    byte[]? original;
    bool updating;
    readonly Dictionary<string,Button> sections=new();
    Button save=null!,undo=null!,redo=null!;
    readonly List<string> history=new();
    string last="";
    bool Dirty => doc.ToJsonString()!=saved;
    string[] Keys(string key) => catalog[key]!.AsArray().Select(n=>n!.ToString()).ToArray();
    IEnumerable<JsonObject> Items => Definitions.OfType<JsonObject>().Where(n=>n["type"]!=null);
    string[] Sets => (doc["sets"]?.AsObject() ?? new()).Select(pair=>pair.Key).ToArray();
    static Editor()=>DropdownSearch.Install();
    public Editor()
    {
        ApplyTheme();
        InitializeComponent();
        SetupWorkspace();
        CheckButton.Click+=(_,_)=>Run(()=>{if(page=="Achievements")achievementCheck?.Invoke();else ReviewPack(true);});
        Records.SelectionChanged+=(_,_)=>{
            if(!updating && Records.SelectedItem is ListBoxItem row){
                TrackNavigation(page,(string)row.Tag);
                selected=(string)row.Tag;
                RememberRecord();
                Draw();
            }
        };
        Search.TextChanged+=(_,_)=>{if(!updating)Refresh(false);};
        Closed+=(_,_)=>{
            SaveWorkspace();
            ForgetDraft();
            StopStudio();
            try{if(Directory.Exists(stage) && !File.GetAttributes(stage).HasFlag(FileAttributes.ReparsePoint))
                Directory.Delete(stage,true);
            }catch(IOException){}catch(UnauthorizedAccessException){}
        };
        Closing+=(_,e)=>e.Cancel=!Discard() || (achievementDirty && !Confirm("Discard unsaved achievement edits?"));
        PreviewKeyDown+=(_,e)=>{
            if(page=="Achievements" && achievementShortcut?.Invoke(e)==true){e.Handled=true;return;}
            if(page=="Achievements" && Keyboard.Modifiers.HasFlag(ModifierKeys.Control) && e.Key is Key.Z or Key.Y)return;
            if(WorkspaceShortcut(e)){e.Handled=true;return;}
            if(e.Key==Key.F5){Run(()=>ReviewPack(true));e.Handled=true;return;}
            if(!Keyboard.Modifiers.HasFlag(ModifierKeys.Control))return;
            switch(e.Key){
                case Key.S:Run(()=>Save(Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)));break;
                case Key.O:Run(Choose);break;
                case Key.N:Run(New);break;
                case Key.Z:Run(Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)?Redo:Undo);break;
                case Key.Y:Run(Redo);break;
                case Key.F:FocusSearch();break;
                case Key.B:ToggleRecords();break;
                default:return;
            }
            e.Handled=true;
        };
        Navigate("Items");
        if(Environment.GetCommandLineArgs().Length==1 || IsCheck){
            string builtIn=Pack.At("Content/Reborn/manifest.json");
            var recent=prefs.File;
            if(!IsCheck && File.Exists(recent) && File.Exists(builtIn) && !string.Equals(recent,builtIn,StringComparison.OrdinalIgnoreCase)){
                try{Open(recent);}
                catch(Exception ex){Run(()=>Open(builtIn));Message("Could not reopen the last pack. "+ex.Message,true);}
            }else Run(()=>Open(builtIn));
        }
        Loaded+=(_,_)=>{if(!IsCheck)Run(()=>OfferRecovery());};
    }
    void Run(Action action)
    {
        try { action(); }
        catch(Exception ex){Message(ex.Message,true);}
    }
    void Message(string text,bool error=false)
    {
        Status.Foreground=ThemeBrush(error?"ErrorBrush":"SuccessBrush");
        Status.ToolTip=text;
        Status.Text=text;
    }
    bool Confirm(string text) => MessageBox.Show(this,text,"Reborn Editor",MessageBoxButton.YesNo,
        MessageBoxImage.Question,MessageBoxResult.No)==MessageBoxResult.Yes;
    bool Discard()=>!Dirty || Confirm("Discard unsaved edits to "+Id+"?");
    void Undo()
    {
        if(history.Count==0)return;
        future.Push(last);
        last=history[^1];
        history.RemoveAt(history.Count-1);
        doc=JsonNode.Parse(last)!.AsObject();
        Refresh(false);
        ScheduleDraft();
    }
    void Redo()
    {
        if(future.Count==0)return;
        history.Add(last);
        last=future.Pop();
        doc=JsonNode.Parse(last)!.AsObject();
        Refresh(false);
        ScheduleDraft();
    }
    void Changed()
    {
        var now=doc.ToJsonString();
        if(last!=now){
            future.Clear();
            if(last!="")history.Add(last);
            if(history.Count>100)history.RemoveAt(0);
            last=now;
            RememberRecord();
            ScheduleDraft();
        }
        undo.IsEnabled=history.Count>0;
        RefreshTabTitle();
        redo.IsEnabled=future.Count>0;
        Title=(Dirty?"●  ":"")+Id+"  /  Reborn Content Editor";
        PackStatus.Text=LocationOfPack();
        PackName.Text=Id+"   ·   v"+doc["version"];
        FileLabel.Text=path==""?"New pack":path;
        FileLabel.ToolTip=FileLabel.Text;
        FileLabel.Text=Dirty?"Unsaved changes":"Saved";
        save.IsEnabled=Dirty || path=="";
        AchievementActions();
        Message(Dirty?"Check pack before testing":"Ready");
    }
    void Choose()
    {
        var dlg=new OpenFileDialog{Filter="Content packs|*.json",InitialDirectory=Pack.At("Content")};
        if(dlg.ShowDialog(this)==true && Discard())Open(dlg.FileName);
    }
    void Open(string file)
    {
        if(new FileInfo(file).Length>131072)throw new InvalidDataException("Maximum pack size is 128 KiB.");
        var bytes=File.ReadAllBytes(file);
        var loaded=Pack.Read(file);
        if(!bytes.SequenceEqual(File.ReadAllBytes(file)))throw new IOException("File changed. Try opening it again.");
        catalog=Pack.Compiler("catalogue");
        foreach(var rule in loaded["definitions"]!.AsArray())
            if(rule!["type"] is JsonNode type && catalog["bases"]![type.ToString()]==null)
                throw new InvalidDataException("Unsupported item family: "+type);
        doc=loaded;
        original=bytes;
        path=file;
        saved=doc.ToJsonString();
        ResetHistory(saved);
        RememberProject();
        if(Specializations.Length>0)Navigate("Trees",Specializations[0]["id"]!.ToString());
        else Navigate(Classes.Length>0?"Classes":!Items.Any() && Skills.Length>0?"Skills":"Items");
        RestoreWorkspace();
        Run(Validate);
    }
    void New()
    {
        if(!Discard())return;
        var id=Ask("New expansion","Pack ID","my_pack");
        if(id==null)return;
        Pack.CheckId(id);
        if(id is "base" or "reborn" || catalog["packs"]![id]!=null)throw new InvalidDataException("An installed pack already uses this ID.");
        doc=Pack.New(id); path=""; original=null; saved="";
        ResetHistory(doc.ToJsonString());
        ScheduleDraft();
        Navigate("Items");
    }
    string LocationOfPack()
    {
        bool Is(string folder)=>string.Equals(path,Pack.At($"Content/{folder}/manifest.json"),StringComparison.OrdinalIgnoreCase);
        if(Is("Base") || Is("Reborn"))return "Built-in";
        if(Is($"Official/{Id}"))return "Official";
        if(Is($"Expansions/{Id}"))return "Testing";
        return "Draft";
    }
    void ShowPackActions()
    {
        PackActions.Children.Clear();
        var status=LocationOfPack();
        Button action;
        if(status is "Testing" or "Official"){
            if(page is "Pack" or "Test packs" or "Problems")return; // The distribution card already has this action.
            action=DistributionButton(status);
        }else{
            var testing=catalog["packs"]!.AsObject().Select(p=>p.Key)
                .Where(key=>File.Exists(Pack.At($"Content/Expansions/{key}/manifest.json")))
                .OrderBy(key=>key).ToArray();
            if(testing.Length==0)return;
            void Review(string key){
                if(!Discard())return;
                Open(Pack.At($"Content/Expansions/{key}/manifest.json"));
                Navigate("Pack");
            }
            if(testing.Length==1){
                var label="Open "+testing[0]+" (testing)";
                action=Btn(label,()=>Review(testing[0]));
                action.Content=new TextBlock{Text=label,TextTrimming=TextTrimming.CharacterEllipsis};
            }else{
                var menu=DropdownSearch.Menu();
                foreach(var key in testing){
                    var entry=new MenuItem{Header=key};
                    entry.Click+=(_,_)=>Run(()=>Review(key));
                    menu.Items.Add(entry);
                }
                action=Btn("Open testing pack...",()=>menu.IsOpen=true);
                menu.PlacementTarget=action;
            }
            action.ToolTip="Open an installed testing pack to review it and promote it to official.";
        }
        action.Margin=new Thickness(3,7,3,0);
        action.Padding=new Thickness(6,7,6,7);
        PackActions.Children.Add(action);
    }
    Button DistributionButton(string status)
    {
        bool promote=status=="Testing";
        return Btn(promote?"Include in release":"Move to testing",()=>MovePack(promote),promote);
    }
    void MovePack(bool promote)
    {
        if(Dirty)throw new InvalidDataException("Save your changes before moving this pack.");
        Pack.CheckId(Id);
        if(LocationOfPack()!=(promote?"Testing":"Official") || Id is "base" or "reborn")
            throw new InvalidDataException("Open the installed pack before moving it.");
        CheckAssets();
        var result=Pack.Compiler(promote?"promote":"demote",Pack.Print(doc));
        string destination=promote?"Official":"Expansions";
        string target=Pack.At($"Content/{destination}/{Id}");
        string message=promote?"Include "+Id+" in future official builds?":"Move "+Id+" to local testing and exclude it from future builds?";
        if(!result["compatible"]!.GetValue<bool>())
            message+="\n\nRemoving items can prevent saves from the current official version from loading.";
        if(!Confirm(message+"\n\nThe entire pack folder will move to "+target))return;
        Pack.MoveFolder(path,target,original!);
        path=Path.Combine(target,"manifest.json");
        RememberProject();
        catalog=Pack.Compiler("catalogue");
        Navigate("Pack");
        Message(promote?"Official source moved. Build a new release to distribute it.":"Moved to local testing.");
    }
    void Validate()=>ReviewPack(false);
    void Save(bool choose,bool expansion=false)
    {
        string json=Pack.Print(doc);
        Validate();
        string target=path;
        if(expansion){
            Pack.CheckId(Id);
            if(Id is "reborn" or "base")throw new InvalidDataException("Choose File > New pack for a separate expansion. Reborn and Base are built-in packs.");
            target=Pack.At($"Content/Expansions/{Id}/manifest.json");
        } else if(choose || path==""){
            var dlg=new SaveFileDialog{Filter="Content pack|*.json",FileName="manifest.json",OverwritePrompt=false,
                InitialDirectory=path==""?Pack.Root:Path.GetDirectoryName(path)!};
            if(dlg.ShowDialog(this)!=true)return;
            target=dlg.FileName;
        }
        if(!Path.GetExtension(target).Equals(".json",StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Save packs as .json files.");
        string relative=Path.GetRelativePath(Pack.At("Content"),target).Replace('\\','/');
        if(relative.StartsWith("Official/",StringComparison.OrdinalIgnoreCase) &&
           (!string.Equals(path,target,StringComparison.OrdinalIgnoreCase) || LocationOfPack()!="Official"))
            throw new InvalidDataException("Save for testing first, then choose Include in release in Pack settings.");
        if(relative.StartsWith("Expansions/",StringComparison.OrdinalIgnoreCase) &&
           Directory.Exists(Pack.At($"Content/DisabledSamples/{Id}")) && !File.Exists(target))
            throw new InvalidDataException("Enable the saved copy in Test packs before replacing it.");
        if(relative.StartsWith("Expansions/",StringComparison.OrdinalIgnoreCase) &&
           File.Exists(Pack.At($"Content/Official/{Id}/manifest.json")))
            throw new InvalidDataException("This ID is official. Use Move to testing in Pack settings.");
        if(relative.StartsWith("Expansions/",StringComparison.OrdinalIgnoreCase) && relative!=$"Expansions/{Id}/manifest.json")
            throw new InvalidDataException("Use Save for testing to match the folder and pack ID.");
        if((relative.Equals("Base/manifest.json",StringComparison.OrdinalIgnoreCase) && Id!="base") ||
           (relative.Equals("Reborn/manifest.json",StringComparison.OrdinalIgnoreCase) && Id!="reborn"))
            throw new InvalidDataException("This destination belongs to a different built-in pack.");
        bool same=string.Equals(path,target,StringComparison.OrdinalIgnoreCase);
        bool exists=File.Exists(target);
        if(same && !exists)throw new IOException("The original file was moved. Save a new copy.");
        var before=same?original:exists?File.ReadAllBytes(target):null;
        if(!same && (exists || expansion) &&
           !Confirm((exists?"Replace this other pack without a backup?":"Install this local expansion?")+"\n\n"+target))return;
        CopyAssets(target);
        Pack.Write(target,json,before);
        original=File.ReadAllBytes(target); path=target; saved=doc.ToJsonString();
        ForgetDraft();last=saved;
        RememberProject();
        catalog=Pack.Compiler("catalogue");
        if(page=="Pack")Refresh(false);else {ShowPackActions();Changed();}
        Message("Saved and validated");
    }
    void Navigate(string name,string key="")
    {
        TrackNavigation(name,key);
        RememberPosition();
        ClearBrowseFilters();
        page=name; selected=key;
        updating=true; Search.Clear(); updating=false;
        Refresh();
    }
    void Refresh(bool reset=true)
    {
        updating=true;
        LayoutWorkspace();
        Records.Items.Clear(); AddPanel.Children.Clear();
        Search.Visibility=page is "Items" or "Assets" or "Trees" or "Classes" or "Skills"?Visibility.Visible:Visibility.Collapsed;
        ListTitle.Text=page=="Trees"?"SKILL TREES":page.ToUpperInvariant();
        void Row(string id,string title,string description)
        {
            if(Search.Visibility==Visibility.Visible && page is not ("Items" or "Assets") &&
               !(title+" "+id+" "+description).Contains(Search.Text,StringComparison.OrdinalIgnoreCase))return;
            var body=new StackPanel();
            body.Children.Add(Text(title,14,"#263E46",true));
            body.Children.Add(Text(description,12,"#53666C"));
            Records.Items.Add(new ListBoxItem{Content=body,Tag=id});
        }
        if(page=="Items"){
            foreach(var item in Items){
                string key=item["id"]!.ToString();
                var detail=$"{item["rarity"]}   ·   {item["base"]}";
                var title=ItemTitle(item);
                if((key+" "+title+" "+detail+" "+item["type"]).Contains(Search.Text,StringComparison.OrdinalIgnoreCase))
                    Row(key,title,detail);
            }
            AddPanel.Children.Add(Btn("+   Add item",()=>AddItem(),true));
            AddPanel.Children.Add(Btn("Bulk edit...",()=>BulkEdit()));
            if(Records.Items.Count==0)
                AddPanel.Children.Add(Btn("Rarity colors…",()=>EditRarityColors("common","Item name")));
        }else if(page=="Assets"){
            foreach(var (key,value) in AssetLibrary){
                string info=value!["kind"]+"   /   "+Uses(key).Count()+" uses";
                if((key+" "+info).Contains(Search.Text,StringComparison.OrdinalIgnoreCase))Row(key,key[(key.IndexOf('.')+1)..],info);
            }
            AddPanel.Children.Add(Btn("CON playtest...",CampaignPreview));
            AddPanel.Children.Add(Btn("+   Import asset",()=>NewAsset(),true));
            AddPanel.Children.Add(Btn("+   Particle effect",()=>NewAsset(true)));
            AddPanel.Children.Add(Btn("Copy from pack...",CopyFromPack));
        }else if(page=="Classes"){
            foreach(var c in Classes)Row(c["id"]!.ToString(),c["displayName"]!.ToString(),"Custom · "+JobTitle(c["base"]!.ToString()));
            foreach(var job in NativeJobs)Row(job,JobTitle(job),doc["classOverrides"]?[job]==null?"Original":"Override enabled");
            AddPanel.Children.Add(Btn("+ Add class",()=>NewClass(),true));
            AddPanel.Children.Add(Btn("+ Add specialization",()=>NewSpecialization(selected)));
        }else if(page=="Trees"){
            foreach(var spec in Specializations)
                Row(spec["id"]!.ToString(),spec["displayName"]!.ToString(),JobTitle(spec["class"]!.ToString())+" · Specialization");
            foreach(string job in JobKeys)Row(job,JobTitle(job),doc["skillTrees"]?[job] is JsonObject edits && edits.Count>0 ? edits.Count+" node edits" : "Class tree");
            AddPanel.Children.Add(Btn("+   Add specialization",()=>NewSpecialization(TreeClass(selected))));

        }else if(page=="Skills"){
            foreach(var skill in Skills)Row(skill["id"]!.ToString(),skill["displayName"]!.ToString(),
                $"{ClassLabel(skill)}   ·   Level {skill["level"]}   ·   {SkillType(skill)}");
            AddPanel.Children.Add(Btn("+   Add skill",AddSkill,true));
        }else if(page=="Shops"){
            foreach(string shop in Keys("shops"))
                Row(shop,shop=="hub"?"Hub  /  Firiona":shop, (doc["merchants"]?[shop]?.AsArray().Count??0)+" offers in this pack");
        }else if(page=="Sets"){
            foreach(string key in Sets)Row(key,SetTitle(key),key);
            AddPanel.Children.Add(Btn("+   New set",AddSet,true));
            AddPanel.Children.Add(Btn("Generate set...",GenerateSet));
        }else if(page=="Pack")Row("settings","Pack settings","Version and required packs");
        ConfigureBrowser();
        WireRecords();
        foreach(Button b in AddPanel.Children.OfType<Button>())b.Margin=new Thickness(0,2,0,2);
        var match=Records.Items.OfType<ListBoxItem>().FirstOrDefault(x=>(string)x.Tag==selected)
            ?? Records.Items.OfType<ListBoxItem>().FirstOrDefault();
        Records.SelectedItem=match;
        selected=match?.Tag.ToString()??"";
        if(match!=null)Records.ScrollIntoView(match);
        updating=false;
        ShowPackActions();
        Changed(); Draw(reset);
    }
    void Draw(bool reset=true)
    {
        StopStudio();
        choices=null;
        Form.Children.Clear();
        if(page!="Items" || selected=="")Preview.Clear();
        if(reset)Scroll.ScrollToTop();
        bool achievements=page=="Achievements";
        Scroll.Visibility=achievements?Visibility.Collapsed:Visibility.Visible;
        AchievementHost.Visibility=achievements?Visibility.Visible:Visibility.Collapsed;
        if(achievements){
            AchievementHost.Content??=AchievementEditor(Pack.At(AchievementCatalog));
            achievementRefresh?.Invoke();
        }
        else if(page=="Pack")PackForm();
        else if(page=="Test packs")TestPacksForm();
        else if(page=="Problems")ProblemsForm();
        else if(page=="Shops" && selected!="")ShopForm();
        else if(page=="Assets" && selected=="" && !HasBrowseFilter() && Search.Text==""){
            Heading(Search.Text==""?"Asset library":"No matching assets");
            Hint("Import art or sound, create a particle effect or copy an asset from a different pack. Select it under Pack assets in Items, Skills or Classes.");
            Card("Images").Children.Add(Text("RGB or RGBA PNG, 8 bits per channel. Use up to 1024 pixels per side for equipment and 2048 for icons and portraits."));
            Card("Models and motion").Children.Add(Text("Export binary glTF (.glb) with applied transforms. Use one mesh, triangle faces, and numbered bone_N joints for rigged models. Animations use linear keys."));
            Card("Audio").Children.Add(Text("16-bit PCM WAV, mono or stereo, up to 15 seconds."));
        }
        else if(selected==""){
            Heading(Search.Text!="" || HasBrowseFilter()?"No matches":"No "+page.ToLowerInvariant()+" yet");
            Hint(Search.Text!="" || HasBrowseFilter()?"Try a different search or clear your filters.":"Use the add button in the sidebar to create the first entry.");
        }else if(page=="Assets")AssetForm();
        else if(page=="Sets")SetForm();
        else if(page=="Skills")SkillForm();
        else if(page=="Trees")TreeForm();
        else if(page=="Classes")ClassForm();
        else ItemForm(Items.First(i=>i["id"]!.ToString()==selected));
        if(selected!="" && (page is "Items" or "Skills" or "Classes"))AssetLinks();
        if(page=="Skills" && selected!="")FinishSkillSections();
        LayoutWorkspace();
        UpdateTabs();
    }
}
