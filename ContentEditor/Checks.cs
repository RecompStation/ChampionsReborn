using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace RebornEditor;

public partial class Editor
{
    internal void Smoke(string folder)
    {
        void Check(bool ok,string reason){if(!ok)throw new Exception(reason);}
        void Snapshot(string name,FrameworkElement? target=null)
        {
            var size=new Size(1140,765);
            var view=target??(FrameworkElement)Content;
            view.Measure(size);view.Arrange(new Rect(size));view.UpdateLayout();
            var bitmap=new RenderTargetBitmap(1140,765,96,96,PixelFormats.Pbgra32);
            bitmap.Render(view);
            var png=new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(bitmap));
            using var output=File.Create(Path.Combine(folder,name+".png"));
            png.Save(output);
        }
        void CheckAchievements(){
            string file=Path.Combine(folder,"achievement-test-"+Guid.NewGuid()+".json");
            bool accepted=false;
            var dialog=AchievementEditor(file,_=>accepted);
            AchievementHost.Content=dialog;
            Navigate("Achievements");
            System.Collections.Generic.IEnumerable<DependencyObject> Walk(DependencyObject parent){
                foreach(var child in LogicalTreeHelper.GetChildren(parent).OfType<DependencyObject>()){
                    yield return child;
                    foreach(var next in Walk(child))yield return next;
                }
            }
            void Click(string label)=>(label=="Save catalogue"?save:Walk(dialog).OfType<Button>().Single(b=>Equals(b.Content,label)))
                .RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            void Pick(string key,string value)=>Walk(dialog).OfType<ComboBox>()
                .First(c=>System.Windows.Automation.AutomationProperties.GetName(c)==key).SelectedItem=value;
            Click("+ New");
            Pick("Race","Dark Elf");Pick("Class","Shadow Knight");
            Pick("Scope","One character");Pick("Match","Any condition (OR)");
            Click("+ Condition");Pick("Statistic","Campaign completed");
            Pick("Campaign","CON");Pick("Difficulty","Champion");
            Click("Duplicate");
            TextBox GetField(string label)=>Walk(dialog).OfType<TextBox>()
                .Single(t=>System.Windows.Automation.AutomationProperties.GetName(t)==label);
            string copiedId=GetField("Unique ID").Text;
            GetField("Unique ID").Text="achievement_1";
            Click("Save catalogue");
            Check(!File.Exists(file),"Duplicate achievement ID accepted");
            GetField("Unique ID").Text=copiedId;
            var hide=Walk(dialog).OfType<CheckBox>().Single(c=>Equals(c.Content,"Hide until unlocked"));
            hide.IsChecked=true;hide.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            OpenTab("Titles","");
            Click("+ New");
            GetField("Title name").Text="Master of Shadows";
            GetField("Character name").Text="Gwendolyne";
            Check(Walk(dialog).OfType<TextBlock>().Any(t=>t.Text=="Master of Shadows\nGwendolyne"),"Title preview did not update");
            Pick("Position","Below name");
            Check(Walk(dialog).OfType<TextBlock>().Any(t=>t.Text=="Gwendolyne\nMaster of Shadows"),"Preview order did not update");
            Snapshot("titles");
            SwitchTab(0);
            Pick("Title (optional)","Master of Shadows");
            CloseTab(1);
            Click("Save catalogue");
            var records=JsonNode.Parse(File.ReadAllBytes(file))!["achievements"]!.AsArray();
            var a=records[1]!;
            Check(records.Count==2 && a["id"]!.ToString()!=records[0]!["id"]!.ToString() &&
                a["race"]!.ToString()=="Dark Elf" && (int)a["class"]! == 2 &&
                a["scope"]!.ToString()=="character" && a["match"]!.ToString()=="any" &&
                a["conditions"]![0]!["campaign"]!.ToString()=="con" && (int)a["conditions"]![0]!["difficulty"]! == 3 &&
                (bool)a["hidden"]! && a["title"]!.ToString()=="title_1" &&
                JsonNode.Parse(File.ReadAllBytes(file))!["titles"]![0]!["position"]!.ToString()=="below" &&
                a["conditions"]!.AsArray().Count==2 && GetField("Saved ID").IsReadOnly,"Achievement changes were lost");
            OpenTab("Titles","");
            Check(GetField("Character name").Text=="Gwendolyne" && !File.ReadAllText(file).Contains("Gwendolyne"),"Preview name was lost or saved in the catalogue");
            GetField("Character name").Text="Cazic";
            accepted=true;Click("Delete");
            Check(GetField("Title name").Text=="Master of Shadows" && !achievementDirty,"Deleted an assigned title");
            accepted=false;SwitchTab(0);CloseTab(1);
            Pick("Filter race","Dark Elf");
            Pick("Filter class","Shadow Knight");
            Pick("Filter campaign","CON");
            Pick("Filter statistic","Campaign completed");
            Pick("Filter status","Hidden");
            var list=Walk(dialog).OfType<ListBox>().Single();
            Check(list.Items.Count==1 && GetField("Saved ID").Text==copiedId,"Combined achievement filters failed");
            Snapshot("achievements");
            Click("Delete");
            Check(list.Items.Count==1,"Cancelled deletion removed an achievement");
            OpenTab("Achievements","");
            Click("Clear filters");
            Check(list.Items.Count==2,"Clear filters did not show the catalogue");
            SwitchTab(0);
            Check(list.Items.Count==1,"Achievement tabs shared filter state");
            CloseTab(1);
            accepted=true;
            Click("Delete");
            Check(list.Items.Count==0 && achievementDirty,"Saved achievement was not removed");
            OpenTab("Items","");
            SwitchTab(0);
            Check(page=="Achievements" && list.Items.Count==0 && achievementDirty,"Tab switch lost achievement edits");
            Click("Undo delete");
            Check(list.Items.Count==2 && !achievementDirty,"Undo did not restore original achievement order");
            Click("Delete");Click("Save catalogue");
            Check(JsonNode.Parse(File.ReadAllBytes(file))!["achievements"]!.AsArray().Count==1 && !achievementDirty,"Deletion was not saved");
            CloseTab(1);
            Click("+ New");
            Pick("Statistic","Classes at level 80");
            GetField("At least").Text="7";
            Click("Save catalogue");
            var rule=JsonNode.Parse(File.ReadAllBytes(file))!["achievements"]![1]!["conditions"]![0]!;
            Check(rule["metric"]!.ToString()=="classes_at_80" && (int)rule["target"]! == 7,"Mastery rule was lost");
            AchievementHost.Content=null;
        }
        CheckAchievements();
        Open(Pack.At("Tests/Fixtures/Reborn/manifest.json"));
        Validate();
        Check(!Dirty && Items.Count()==6,"Reborn did not load");
        Snapshot("reborn");
        Check(!prefs.Light,"Default should be dark");
        SwitchTheme();Snapshot("light");
        Check(prefs.Light,"Light theme");
        SwitchTheme();
        ToggleRecords();Check(Sidebar.Visibility==Visibility.Collapsed,"List still visible");ToggleRecords();
        doc["version"]=2;Changed();Undo();Check(!Dirty && redo.IsEnabled,"Undo failed");
        Redo();Check(Dirty && doc["version"]!.ToString()=="2","Redo failed");
        Undo();
        doc["version"]=3;Changed();Check(!redo.IsEnabled,"Stale redo after a new edit");Undo();
        Check(NewItem("reborn.plain","weapon")["rarity"]!.ToString()=="common","New item rarity");
        bool? TestPalette(Window dialog){
            var body=(StackPanel)dialog.Content;
            var controls=(StackPanel)((DockPanel)body.Children[2]).Children[1];
            var preview=(TextBlock)((Border)controls.Children[0]).Child;
            var fields=(System.Windows.Controls.Primitives.UniformGrid)controls.Children[4];
            var hex=(TextBox)((StackPanel)fields.Children[0]).Children[1];
            var reset=(Button)((StackPanel)fields.Children[1]).Children[1];
            var footer=(DockPanel)body.Children[3];
            var apply=(Button)((StackPanel)footer.Children[1]).Children[1];
            hex.Text="#gg0000";
            Check(!apply.IsEnabled,"Invalid color accepted");
            hex.Text="1a2b3c";
            Check(apply.IsEnabled && preview.Foreground.ToString()=="#FF1A2B3C","Hex preview");
            ((Slider)((DockPanel)controls.Children[1]).Children[2]).Value=255;
            Check(hex.Text=="#FF2B3C","RGB slider");
            reset.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Check(hex.Text==DefaultRgb("unique"),"Single reset");
            hex.Text="#567890";
            ((Button)footer.Children[0]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Check(hex.Text==DefaultRgb("unique"),"Full reset");
            hex.Text="#39D5A0";
            dialog.Content=null;
            var frame=new Border{Child=body,Width=604,Background=dialog.Background,HorizontalAlignment=HorizontalAlignment.Left,
                VerticalAlignment=VerticalAlignment.Top};
            frame.Resources.MergedDictionaries.Add(Resources);
            Snapshot("rarity-colors",frame);
            hex.Text="#123456";
            return true;
        }
        EditRarityColors("unique","Example",TestPalette);
        Check(Dirty && RarityColor("unique")=="#123456","Palette was not applied");
        Validate();
        Undo();
        Check(!Dirty && doc["rarityColors"]==null,"Palette undo");
        Open(Pack.At("Tests/Fixtures/packs/spellblade/manifest.json"));
        Check(selected=="spellblade.spellblade","Missing Spellblade");
        Validate();Snapshot("classes");
        void TestStarter(JsonObject profile){
            const string id="reborn.emberfang";
            var kit=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
                .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
                .SelectMany(row=>row.Children.OfType<StackPanel>()).SelectMany(field=>field.Children.OfType<ComboBox>())
                .Single(box=>box.Items.OfType<string>().Any(label=>label.EndsWith(" /  "+id)));
            kit.SelectedItem=kit.Items.OfType<string>().Single(label=>label.EndsWith(" /  "+id));
            Check(profile["weapon"]?.ToString()==id,"Custom starting weapon was not selected");
            Validate();
        }
        TestStarter(Classes.First());
        doc["classOverrides"]=new JsonObject{{"warrior",DefaultClass("warrior")}};
        Navigate("Classes","warrior");
        TestStarter(doc["classOverrides"]!["warrior"]!.AsObject());
        var copy=doc.DeepClone().AsObject();
        Pack.Ref(copy,"reborn.emberfang","example.other");
        Check(copy["classOverrides"]!["warrior"]!["weapon"]!.ToString()=="example.other" &&
              copy["classes"]![0]!["weapon"]!.ToString()=="example.other","Starting gear rename failed");
        Open(Pack.At("Tests/Fixtures/packs/spellblade/manifest.json"));
        Navigate("Trees",selected);
        Check(TreeNodes(selected).ContainsKey("s102"),"Missing starter");
        Validate();Snapshot("spellblade-tree");
        Navigate("Trees","warrior");
        treeFocus="n4";Draw();
        const string borrowed="Flame Nova \u00b7 nova \u00b7 s102";
        TreePicker(borrowed).SelectedItem=borrowed;
        LibraryClick("+ Add existing");
        Check(TreeNodes("warrior")["s102"].Local,"Installed skill missing from native tree");
        Validate();
        Open(Pack.At("Tests/Fixtures/packs/spellblade/manifest.json"));
        Navigate("Trees","spellblade.spellblade");
        AddClass("copy","warrior","Copy",Classes.First(),selected);
        Check(TreeNodes("spellblade.copy").ContainsKey("s102"),"Copied tree lost its starter");
        Validate();
        Navigate("Trees",selected);
        var copied=TreeNodes(selected);
        RemoveTreeSkill(selected,copied,copied["s102"]);
        Check(Classes.Last()["starter"]==null && !TreeNodes(selected).ContainsKey("s102"),"Borrowed starter removal");
        Check(TreeNodes("spellblade.spellblade").ContainsKey("s102"),"Removing a copy modified the original");
        CreateSkill("arc",null,SkillTypes["Area spell"][0]);
        Check(Skills.Last()["tree"]!.ToString()==selected,"Created skill lost custom class");
        AddClass("support","cleric","Support");
        Check(Classes.Last()["healing"]!.GetValue<int>()==15,"Missing support bonus");
        AddClass("minimal","warrior","Minimal (one root)");
        Check(TreeNodes(selected).Count==1,"Minimal template has unexpected skills");
        Classes.Last()["slot"]=217;
        Classes.Last()["weapon"]=15;
        Classes.Last()["shield"]=127;
        Validate();
        var gearTest=new JsonObject{{"classMask",127},{"type","armor"}};
        var flagsTest=ClassFlags(gearTest).ContextMenu;
        var blade=flagsTest.Items.Cast<MenuItem>().Single(m=>m.Header.ToString()=="Spellblade");
        blade.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        Check(gearTest["classMask"]!.GetValue<int>()==384,"Custom class mask");
        doc["classOverrides"]=new JsonObject{{"warrior",DefaultClass("warrior")}};
        Navigate("Classes","warrior");
        Validate();
        AddSpecialization("frost","spellblade.spellblade");
        Check(SharedLevel==30 && TreeNodes(selected).Count==0,"Specialization inherited a class tree");
        Snapshot("specialization-empty");
        var specEditor=(StackPanel)Form.Children.OfType<Expander>().Single().Content;
        var specFields=((Panel)specEditor.Children[0]).Children.OfType<StackPanel>().ToArray();
        ((TextBox)specFields[0].Children[1]).Text="Cold Steel";
        ((ComboBox)specFields[2].Children[1]).SelectedItem="25";
        Check(SharedLevel==25 && Specializations.Single()["displayName"]!.ToString()=="Cold Steel","Specialization settings");
        var specPanel=(StackPanel)Form.Children.OfType<Expander>().Single().Content;
        var rates=(StackPanel)specPanel.Children.OfType<Expander>().Single().Content;
        ((Button)((Panel)rates.Children[1]).Children[0]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        var rateFields=((Panel)rates.Children[1]).Children.OfType<StackPanel>().ToArray();
        ((ComboBox)rateFields[1].Children[1]).SelectedItem="3";
        Check(doc["specializationPoints"]?["25"]?.GetValue<int>()==3,"Wrong unlock award");
        CreateSkill("ice",null,SkillTypes["Area spell"][0]);
        var ice=Skills.Last();
        var iceKey="s"+ice["slot"];
        Check(TreeNodes(selected).ContainsKey(iceKey) && !TreeNodes("spellblade.spellblade").ContainsKey(iceKey),"Specialization leaked into main tree");
        doc["skillTrees"]![selected]=new JsonObject{{iceKey,new JsonObject{{"x",127},{"y",24}}}};
        var frost=Specializations.Single();
        AddSpecialization("fire","spellblade.spellblade",frost);
        Check(Specializations.Last()["slot"]!.ToString()!="1" && TreeNodes(selected)[iceKey].X==127 &&
            Assigned(ice).Length==2,"Duplicate specialization lost skill or placement");
        Validate();Snapshot("specialization-tree");
        DeleteSpecialization(Specializations.Last());
        Check(Assigned(ice).Single()=="spellblade.frost" && doc["skillTrees"]?["spellblade.fire"]==null,"Delete left a stale assignment");
        AddSpecialization("guardian","warrior");
        var emptyLibrary=(StackPanel)Form.Children.OfType<Border>().Single().Child;
        emptyLibrary.Children.OfType<Button>().Single().RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(SharedLevel==25 && TreeNodes(selected).Keys.Single().StartsWith("a"),"Missing native skill or shared level");
        CreateSkill("ward",null,SkillTypes["Area spell"][0]);
        Check(!Assigned(new JsonObject{{"tree","all"}}).Contains(selected),"All classes included a specialization");
        Validate();
        string specFile=Path.Combine(folder,"specializations.json");
        Pack.Write(specFile,Pack.Print(doc),null);
        Check(JsonNode.DeepEquals(Pack.Read(specFile),doc),"Specialization manifest round-trip");
        var specfork=doc.DeepClone().AsObject();
        Pack.RenamePack(specfork,"specfork");
        Check(specfork["specializations"]![0]!["class"]!.ToString()=="specfork.spellblade" &&
            specfork["specializations"]![0]!["id"]!.ToString()=="specfork.frost" && specfork["skillTrees"]?["specfork.frost"]!=null &&
            specfork["skills"]!.AsArray().Any(s=>s!["tree"]!.ToString()=="specfork.frost"),"Stale specialization reference after rename");
        DeleteSpecialization(Specializations.Last());
        DeleteSpecialization(frost);
        Check(Assigned(ice).Length==0 && !doc.ContainsKey("specializations") && !doc.ContainsKey("specializationLevel") && !doc.ContainsKey("specializationPoints"),"Deleted specialization lost its library entry or left settings");
        Validate();
        Pack.RenamePack(doc,"classes");
        Check(doc["skillTrees"]?["classes.copy"]!=null,"Stale class reference");
        Open(Pack.At("Tests/Fixtures/packs/nova/manifest.json"));
        Navigate("Skills");
        Check(selected=="nova.flame_nova","Missing Flame Nova");
        Validate();
        Snapshot("skills");
        var originalSkill=Skills.First();
        var unlock=originalSkill["level"]!.GetValue<int>();
        originalSkill["level"]=59;
        ReviewPack(true);
        Check(page=="Problems","Check pack did not show Problems");
        Snapshot("pack-warning");
        var warningAction=Form.Children.OfType<Border>().Select(c=>c.Child).OfType<StackPanel>()
            .SelectMany(c=>c.Children.OfType<DockPanel>()).SelectMany(c=>c.Children.OfType<Button>())
            .First(b=>b.Content.ToString()=="Open skills");
        warningAction.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(page=="Skills" && selected=="nova.flame_nova","Warning did not open the right skill");
        originalSkill["level"]=unlock;
        Refresh();
        var classMenu=SkillClasses(originalSkill).ContextMenu;
        var warriorFlag=classMenu.Items.Cast<MenuItem>().Single(m=>m.Header.ToString()=="Warrior");
        warriorFlag.IsChecked=true;
        warriorFlag.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        classMenu.RaiseEvent(new RoutedEventArgs(ContextMenu.ClosedEvent));
        Check(Assigned(originalSkill).SequenceEqual(new[]{"warrior","wizard"}),"Class selection did not persist");
        Check(TreeNodes("warrior").ContainsKey("s102") && !TreeNodes("cleric").ContainsKey("s102"),"Unexpected skill access");
        Validate();Snapshot("shared-skill");
        Navigate("Trees","warrior");
        StackPanel TreeInspector()=>(StackPanel)((ScrollViewer)((DockPanel)Form.Children[2]).Children[0]).Content;
        void PortClick(string node,string port){
            var view=(ScrollViewer)((DockPanel)Form.Children[2]).Children[1];
            ((Canvas)view.Content).Children.OfType<Button>().Single(b=>b.Tag?.ToString()==node && b.Content.ToString()==port)
                .RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        }
        var warrior=TreeNodes("warrior");
        var ancestors=Inherited(warrior);
        Check(ancestors["n9"].IsSupersetOf(["n1","n4","n7"]) && !ancestors["n3"].Contains("n1"),"Inherited choices");
        PortClick("n1","OUT");PortClick("n9","IN");
        Check(TreeNodes("warrior")["n9"].Parent=="n7" && doc["skillTrees"]?["warrior"]?["n9"]==null,"Duplicate path accepted");
        treeFocus="n9";Draw(false);
        var rulesMenu=(TreeInspector()).Children.OfType<StackPanel>()
            .SelectMany(p=>p.Children.OfType<Button>()).Single(b=>b.ContextMenu!=null).ContextMenu;
        Check(!rulesMenu.Items.OfType<MenuItem>().Single(m=>m.Tag?.ToString()=="n1").IsEnabled,"Inherited prerequisite enabled");
        var drop=DropPoint(warrior,warrior["n9"],222,324,1480,true);
        Check(drop==(237,306,""),"Snap to Warrior row and column "+drop+" "+string.Join(" ",warrior.Values.Select(n=>$"{n.Key}:{n.X}/{n.Y}")));
        Check(DropPoint(warrior,warrior["n9"],222,324,1480,false)==(222,324,""),"Fine movement");
        Check(DropPoint(warrior,warrior["n9"],68,306,1480,true).Error!="","Occupied drop");
        Check(DropPoint(warrior,warrior["n9"],237,121,1480,true).Error!="","Invalid parent height");
        var targetNode=TreeNodes("warrior").Values.First(n=>Math.Abs(n.X-127)<3 && n.Y<43);
        PortClick(targetNode.Key,"OUT");PortClick("n3","IN");
        Check(TreeNodes("warrior")["n3"].Parents.Length==3,"Did not extend the original mastery choices");
        TreePicker("Grouped").SelectedItem="Grouped";
        var rules=TreeInspector();
        rules.Children.OfType<StackPanel>().SelectMany(p=>p.Children.OfType<ComboBox>())
            .Single(c=>c.Tag?.ToString()==targetNode.Key).SelectedItem="Required";
        var grouped=TreeNodes("warrior")["n3"];
        Check(grouped.Clauses().Count()==2 && grouped.Groups!.Keys.ToHashSet().SetEquals(["n0","n1"]),"Mixed rule");
        Validate();Snapshot("grouped");
        TreePicker("All selected skills").SelectedItem="All selected skills";
        Check(TreeNodes("warrior")["n3"].All,"Missing all-of rule");
        Validate();Snapshot("links");
        Requirements("n0",targetNode.Key);
        Check(TreeNodes("warrior")["n3"].Parents.Length==2 && TreeNodes("warrior")["n3"].All,"Multiple choices");
        Requirements(targetNode.Key);
        Check(TreeNodes("warrior")["n3"].Parent==targetNode.Key,"Single choice");
        Requirements();
        Check(TreeNodes("warrior")["n3"].Parents.Length==0,"Clear prerequisites");
        doc.Remove("skillTrees");
        var paths=TreeNodes("warrior");
        var edge=PathAt(paths,paths["s102"],new Point(325,90));
        Check(edge?.Parent.Key=="n1" && edge?.Child.Key=="n4","Slashing to Dodge path");
        InsertBefore("warrior",paths,edge!.Value.Child,"s102",edge.Value.Parent.Key);
        var wired=TreeNodes("warrior");
        Check(wired["s102"].Parent=="n1" && wired["n4"].Parent=="s102" && wired["n7"].Y>209,"Path insertion failed");
        Validate();Snapshot("drag-path");
        doc.Remove("skillTrees");
        var fork=PathAt(paths,paths["s102"],new Point(123,90));
        Check(fork?.Parent.Key=="n0" && fork?.Child.Key=="n3","Bind Wound fork");
        InsertBefore("warrior",paths,fork!.Value.Child,"s102",fork.Value.Parent.Key);
        var branch=TreeNodes("warrior");
        Check(branch["n3"].Parents.ToHashSet().SetEquals(["s102","n1"]) &&
              branch["s102"].Parent=="n0" && !branch["n3"].All,"Alternative branch lost");
        Validate();
        doc.Remove("skillTrees");
        var beforeRemoval=TreeNodes("warrior");
        RemoveTreeSkill("warrior",beforeRemoval,beforeRemoval["n7"]);
        var afterRemoval=TreeNodes("warrior");
        Check(!afterRemoval.ContainsKey("n7") && afterRemoval["n9"].Parent=="n4" &&
            afterRemoval["n13"].Parent=="n4","Critical Hit removal failed");
        Validate();Snapshot("removed");
        (TreeInspector()).Children.OfType<Button>()
            .Single(b=>b.Content.ToString()=="Restore to tree").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(TreeNodes("warrior").ContainsKey("n7"),"Original skill restoration failed");
        doc.Remove("skillTrees");
        RemoveTreeSkill("warrior",beforeRemoval,beforeRemoval["s102"]);
        Check(!TreeNodes("warrior").ContainsKey("s102") && TreeNodes("wizard").ContainsKey("s102"),"Shared removal failed");
        var wizardNodes=TreeNodes("wizard");
        RemoveTreeSkill("wizard",wizardNodes,wizardNodes["s102"]);
        Check(Assigned(originalSkill).Length==0 && !TreeNodes("wizard").ContainsKey("s102"),"Unassign failed");
        Validate();
        SetAssignments(originalSkill,["warrior","wizard"]);
        doc.Remove("skillTrees");Navigate("Skills");
        CreateSkill("summon_test",null,"11");
        var prototype=Skills.Last();
        Check(prototype["companions"]![0]!["creature"]!.ToString()=="11","Summon template");
        SetAssignments(prototype,new[]{"wizard","warrior"});
        CreateSkill("summon_copy",prototype,"");
        var clone=Skills.Last();
        clone["companions"]![0]!["health"]=125;
        Check(clone["slot"]!.ToString()!=prototype["slot"]!.ToString() &&
            prototype["companions"]![0]!["health"]!.ToString()=="100" &&
            Assigned(clone).Length==2,"Independent duplicate settings");
        Validate();
        Open(Pack.At("Tests/Fixtures/packs/nova/manifest.json"));
        Navigate("Trees","warrior");
        treeFocus="n4";Draw();
        const string share="Flame Nova · Share · s102";
        TreePicker(share).SelectedItem=share;
        LibraryClick("Replace selected");
        Check(TreeNodes("wizard")["s102"].Parent=="" && TreeNodes("warrior")["n7"].Parent=="s102",
            "Shared replacement changed the wrong tree");
        Validate();Snapshot("shared-tree");
        SetAssignments(Skills.First(),new[]{"wizard"});
        Check(TreeNodes("warrior")["n7"].Parent=="n4" && doc["skillTrees"]==null,"Detached replacement was not restored");
        Validate();
        Open(Pack.At("Tests/Fixtures/packs/nova/manifest.json"));
        Navigate("Skills");
        void SkillTab(SkillPage tab){
            Form.Children.OfType<WrapPanel>().SelectMany(p=>p.Children.OfType<Button>())
                .Single(b=>Equals(b.Tag,tab)).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Check(skillPage==tab,"Skill tab selection");
        }
        SkillTab(SkillPage.Power);
        Check(Form.Children.OfType<Border>().Where(b=>b.Visibility==Visibility.Visible)
            .SelectMany(b=>((StackPanel)b.Child).Children.OfType<RankGraph>()).Any(),"Missing rank preview");
        Snapshot("skill-power");
        SkillTab(SkillPage.Basics);
        ComboBox EffectPicker(string value)=>Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<Panel>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<ComboBox>()).Single(x=>x.Items.Contains(value));
        var actions=SkillTypes.Values.SelectMany(keys=>keys).ToArray();
        Check(actions.Distinct().Count()==actions.Length,"An action appears in multiple skill types");
        Check(catalog["nativeSkills"]!.AsArray().Select(id=>id!.ToString()).ToHashSet()
            .SetEquals(actions.Where(key=>int.TryParse(key,out _))),"Missing original action");
        foreach(var (type,keys) in SkillTypes){
            EffectPicker("Area spell").SelectedItem=type;
            Check(SkillType(Skills.First())==type,"Type picker failed for "+type);
            Validate();
            if(type=="Summon")continue;
            foreach(var key in keys.Skip(1)){
                ChangeAction(Skills.First(),key);
                Check(ActionKey(Skills.First())==key,"Action picker failed for "+key);
            }
        }
        EffectPicker("Area spell").SelectedItem="Area spell";
        var directed=Skills.First();
        directed["travel"]=JsonNode.Parse("""{"facing":"nearestEnemy","castFx":"embers","flightFx":"gold","hitFx":"arcane","lingerFx":"nature","lingerTicks":60}""");
        directed["rules"]=JsonNode.Parse("""[{"event":"onCast","action":"damagePercent","origin":"caster","recipient":"companions","footprint":"line"}]""");
        Draw(false);Validate();
        SkillTab(SkillPage.Art);Scroll.UpdateLayout();
        var stageCard=Form.Children.OfType<Border>().Single(b=>ReferenceEquals(b.Tag,directed["travel"]));
        Scroll.ScrollToVerticalOffset(stageCard.TranslatePoint(new Point(),Form).Y);
        Snapshot("visual-stages");Scroll.ScrollToTop();
        EffectPicker(Words("companions")).SelectedItem=Words("enemies");
        EffectPicker(Words("decrease")).SelectedItem=Words("decrease");
        EffectPicker(Words("line")).SelectedItem=Words("cone");
        Check(directed["rules"]![0]!["recipient"]!.ToString()=="enemies" && directed["rules"]![0]!["footprint"]!.ToString()=="cone","Recipient or footprint did not change");
        directed.Remove("travel");Draw(false);
        EffectPicker(Words("caster")).SelectedItem=Words("weakestEnemy");
        EffectPicker(Words("instant")).SelectedItem=Words("projectile");
        Check(directed["rules"]![0]!["delivery"]!.ToString()=="projectile","Missing directed delivery");
        Validate();
        SkillTab(SkillPage.Effects);Scroll.UpdateLayout();
        var targetCard=Form.Children.OfType<Border>().Single(b=>ReferenceEquals(b.Tag,directed["rules"]![0]));
        Scroll.ScrollToVerticalOffset(targetCard.TranslatePoint(new Point(),Form).Y);
        Snapshot("directed-rule");Scroll.ScrollToTop();
        directed.Remove("rules");
        directed["travel"]=JsonNode.Parse("""{"castFx":"gold","origin":"nearestEnemy","flightFx":"frost"}""");
        ConfigureAction(directed,"11");
        Check(directed["travel"]?["flightFx"]==null && directed["travel"]?["origin"]?.ToString()=="nearestEnemy","Summon travel cleanup");
        Draw(false);Validate();
        ConfigureAction(directed,"1");
        Check(directed["travel"]?["origin"]==null && directed["travel"]?["castFx"]?.ToString()=="gold","Native targeting cleanup");
        Draw(false);Validate();
        ConfigureAction(directed,"ring");
        directed.Remove("travel");Draw(false);
        EffectPicker("Passive").SelectedItem="Passive";
        Check(Skills.First()["effects"]!.AsArray().Count==1,"Missing starting effect");
        EffectPicker(Words("damagePercent")).SelectedItem=Words("damageReduction");
        EffectPicker(Words("partyAura")).SelectedItem=Words("partyAura");
        Check(Skills.First()["effects"]![0]!["event"]!.ToString()=="partyAura","Aura edit failed");
        SkillTab(SkillPage.Effects);Validate();Snapshot("trait");
        var trait=Skills.First();
        trait["rules"]=JsonNode.Parse("""[{"action":"explosion","event":"onHit","visual":"embers","growth":2}]""");
        trait["rankDescription"]="Explosion deals {rule1} damage.";
        Draw(false);Validate();
        EffectPicker(Words("struckEnemy")).SelectedItem=Words("nearestEnemy");
        Check(trait["rules"]![0]!["origin"]!.ToString()=="nearestEnemy","Rule origin did not change");
        EffectPicker(Words("struckEnemy")).SelectedItem=Words("struckEnemy");
        EffectPicker(Words("sword")).SelectedItem=Words("sword");
        EffectPicker(Words("weaponAndAny")).SelectedItem=Words("weaponAndAny");
        SkillTab(SkillPage.Effects);Validate();Scroll.UpdateLayout();
        var ruleCard=Form.Children.OfType<Border>().Single(b=>ReferenceEquals(b.Tag,trait["rules"]![0]));
        Scroll.ScrollToVerticalOffset(ruleCard.TranslatePoint(new Point(),Form).Y);
        Snapshot("combat-rule");Scroll.ScrollToTop();
        trait.Remove("rules");trait.Remove("rankDescription");Draw(false);
        EffectPicker("Summon").SelectedItem="Summon";
        Check(Skills.First()["companions"]?[0]?["creature"]?.ToString()=="11","Missing summon");
        Check(EffectPicker("Badger").Items.Count==38+AvailableAssets("creature").Count(),"Companion roster incomplete");
        EffectPicker("Ogre").SelectedItem="Ogre";
        Check(Skills.First()["companions"]?[0]?["creature"]?.ToString()=="122","Ogre selection");
        Validate();Snapshot("ogre");
        var ranked=Skills.First().DeepClone().AsObject();
        ranked["progression"]=JsonNode.Parse("""{"level":{"mode":"linear","base":3,"growth":2,"cap":40}}""");
        ranked["rankDescription"]="{creature} level {level}, {health}% HP";
        RankEditor(ranked,view=>{
            Snapshot("rank-editor",view);
            var body=(StackPanel)((ScrollViewer)((DockPanel)view).Children[1]).Content;
            var labels=body.Children.OfType<TextBlock>().ToArray();
            Check(labels.Any(x=>x.Text.Contains("Ogre level 5")) && labels.Any(x=>x.Text.Contains("Ogre level 7")),"Current and next values disagree");
            var slider=body.Children.OfType<Panel>().SelectMany(x=>x.Children.OfType<StackPanel>())
                .SelectMany(field=>field.Children.OfType<Slider>()).Single();
            slider.Value=1;
            Check(labels.Any(x=>x.Text.Contains("Ogre level 3")),"Rank slider did not refresh");
            var grid=body.Children.OfType<DataGrid>().Single();
            Check(grid.Items.Count==(int)ranked["maxRank"]!,"Incomplete rank table");
            var controls=body.Children.OfType<Panel>().SelectMany(x=>x.Children.OfType<StackPanel>())
                .SelectMany(field=>field.Children.OfType<ComboBox>()).ToArray();
            var mode=controls.Single(x=>x.Items.Contains("Linear with cap"));
            mode.SelectedItem="Per-rank values";
            mode.SelectedItem="Caster level + offset";
            var frame=new System.Windows.Threading.DispatcherFrame();
            var limit=new System.Windows.Threading.DispatcherTimer{Interval=TimeSpan.FromMilliseconds(50)};
            int attempts=0;
            limit.Tick+=(_,_)=>{
                if(++attempts>160 || labels.Any(x=>x.Text.Contains("Ogre level 1,")))frame.Continue=false;
            };
            limit.Start();
            System.Windows.Threading.Dispatcher.PushFrame(frame);
            limit.Stop();
            Check(attempts<=160,"Changing progression failed to update the preview");
            Check(ranked["progression"]!["level"]!["mode"]!.ToString()=="linear","Preview edited the original");
        });
        EffectPicker("Badger").SelectedItem="Badger";
        Check(Skills.First()["native"]!.ToString()=="90","Companion change");
        SkillTab(SkillPage.Power);Validate();Snapshot("summon");
        Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child).SelectMany(c=>c.Children.OfType<Button>())
            .Single(b=>b.Content.ToString()=="+ Add companion").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(Skills.First()["companions"]!.AsArray().Count==2,"Missing mixed group");
        Validate();
        EffectPicker("Beam").SelectedItem="Beam";
        Check(Skills.First()["companions"]==null,"Leftover summon settings");
        Validate();Snapshot("action");
        Navigate("Trees","warrior");treeFocus="n4";expandedOverride=2;Draw();
        var details=TreeInspector();
        details.Children.OfType<Button>().First(b=>b.Content.ToString()!.StartsWith("Edit Column")).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(doc["skillOverrides"]?["2"]?.AsArray().Count==1,"Override not created");
        details=TreeInspector();
        details.Children.OfType<Button>().Single(b=>b.Content.ToString()=="+ Add effect").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(doc["skillBonuses"]?["2"]?["effects"]?.AsArray().Count==1,"Original bonus missing");
        Validate();Snapshot("override");
        details=TreeInspector();
        details.Children.OfType<Button>().Single(b=>b.Content.ToString()=="Restore original values").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(doc["skillOverrides"]==null && doc["skillBonuses"]==null,"Override not reset");
        Open(Pack.At("Tests/Fixtures/packs/nova/manifest.json"));
        Navigate("Trees","wizard");
        treeFocus="s102";
        Draw();
        Check(TreeNodes("wizard").ContainsKey("s102"),"Official skill missing");
        Snapshot("tree");
        treeFocus="n5";Draw();
        Check(TreeNodes("wizard")["n5"].Name=="Endurance","Native skill name missing");
        Snapshot("tree-details");
        void LibraryClick(string label)=>(TreeInspector()).Children
            .OfType<System.Windows.Controls.Primitives.UniformGrid>().SelectMany(p=>p.Children.OfType<Button>())
            .Single(b=>b.Content.ToString()==label).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        LibraryClick("+ Add existing");
        Check(treeFocus.StartsWith("a") && TreeNodes("wizard").Count==22,"Library addition failed");
        Validate();
        doc.Remove("skillTrees");
        treeFocus="n5";Draw();
        TreePicker("Flame Nova · Custom · s102").SelectedItem="Flame Nova · Custom · s102";
        LibraryClick("Replace selected");
        Check(treeFocus=="s102" && !TreeNodes("wizard").ContainsKey("n5"),"Library replacement failed");
        Validate();
        doc.Remove("skillTrees");
        foreach(var cls in JobKeys){
            Skills.First()["tree"]=cls;
            Navigate("Trees",cls);
            Check(TreeNodes(cls).ContainsKey("s102"),"Missing skill in "+cls);
        }
        Skills.First()["tree"]="all";
        Navigate("Trees","warrior");
        treeFocus="s102";
        Draw();
        ComboBox TreePicker(string option)=>(TreeInspector()).Children
            .OfType<StackPanel>().SelectMany(p=>p.Children.OfType<ComboBox>()).Single(c=>c.Items.Contains(option));
        TreePicker("Add as a separate node").SelectedItem="Dodge  ·  n4";
        Check(!TreeNodes("warrior").ContainsKey("n4") && TreeNodes("warrior")["n7"].Parent=="s102","Replacement failed");
        void Requirements(params string[] keys){
            var panel=TreeInspector();
            var menu=panel.Children.OfType<StackPanel>().SelectMany(p=>p.Children.OfType<Button>())
                .Single(b=>b.ContextMenu!=null).ContextMenu;
            foreach(var item in menu.Items.OfType<MenuItem>())item.IsChecked=item.Tag is string k && keys.Contains(k);
            menu.RaiseEvent(new RoutedEventArgs(ContextMenu.ClosedEvent));
        }
        Requirements("n0");
        Check(TreeNodes("warrior")["s102"].Parent=="n0","Custom link failed");
        Validate();
        Snapshot("replacement");
        doc.Remove("skillTrees");
        var testSkill=Skills.First();
        testSkill["displayName"]="Unleashed Rage";
        testSkill["template"]="passiveStrength";
        testSkill["tree"]="warrior";
        testSkill["power"]=2;testSkill["perRank"]=1;
        treeFocus="n4";Draw();
        TreePicker("Unleashed Rage · Custom · s102").SelectedItem="Unleashed Rage · Custom · s102";
        (TreeInspector()).Children.OfType<Button>()
            .Single(b=>b.Content.ToString()=="Insert before selected skill").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        var moved=TreeNodes("warrior");
        Check(moved["n4"].Parent=="s102" && moved["s102"].Parent=="n1" && moved["n7"].Y>209 &&
              moved["n2"].Y==121,"Branch insertion failed");
        Validate();Snapshot("insert");
        Navigate("Skills",testSkill["id"]!.ToString());SkillTab(SkillPage.Power);Snapshot("passive");
        testSkill["template"]="fireRing";
        testSkill["power"]=35;testSkill["perRank"]=7;
        testSkill["displayName"]="Flame Nova";
        doc.Remove("skillTrees");
        Skills.First()["tree"]="wizard";
        Navigate("Skills");
        var iconPicker=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<ComboBox>()).Single(x=>x.Items.OfType<IconOption>().Count(o=>o.Asset==null)==68);
        iconPicker.SelectedItem=iconPicker.Items.Cast<IconOption>().Single(x=>x.Id==58);
        Check(Skills.First()["icon"]!.GetValue<int>()==58,"Icon selection failed");
        Validate();
        SkillTab(SkillPage.Art);Snapshot("frost-icon");
        Undo();
        Check(!Dirty,"Icon undo failed");
        EffectPicker("Aura").SelectedItem="Aura";
        Check(Dirty && Skills.First()["template"]!.ToString()=="heal","Skill template edit failed");
        Validate();
        Undo();
        Check(!Dirty && Skills.First()["template"]!.ToString()=="fireRing","Skill undo failed");
        Open(Pack.At("Tests/Fixtures/Reborn/manifest.json"));
        var installed=catalog["packs"]!.AsObject().Select(pair=>pair.Key)
            .Where(key=>File.Exists(Pack.At($"Content/Expansions/{key}/manifest.json"))).ToArray();
        if(installed.All(key=>key is "spellblade" or "nova"))
            Check(PackActions.Children.Count==0,"Unexpected example pack shortcut on the Reborn sidebar");
        foreach(var key in installed.Where(key=>key is "spellblade" or "nova")){
            Open(Pack.At($"Content/Expansions/{key}/manifest.json"));
            Check(LocationOfPack()=="Testing" && PackActions.Children.OfType<Button>().Any(),
                "Opening a testing example should retain promotion controls");
            Open(Pack.At("Tests/Fixtures/Reborn/manifest.json"));
        }
        if(PackActions.Children.OfType<Button>().SingleOrDefault()?.Content is TextBlock){
            PackActions.Children.OfType<Button>().Single().RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Check(page=="Pack" && LocationOfPack()=="Testing","Testing shortcut did not open the installed pack");
            Snapshot("installed");
            Navigate("Items");Snapshot("installed-items");
            Open(Pack.At("Tests/Fixtures/Reborn/manifest.json"));
        }
        // Drive the actual form controls, including numeric conversions and live selection.
        var boxes=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<TextBox>()).ToArray();
        boxes[2].Text="0";
        Check(Items.First()["price"]!.GetValue<int>()==0 && Dirty,"Free price did not apply");
        Undo();Check(!Dirty && Items.First()["price"]==null,"Native price not restored");
        var originalId=Items.First()["id"]!.ToString();
        RenameItem(Items.First(),"Warden's Blade, Mk II");
        Check(Items.First()["id"]!.ToString()==originalId && ItemTitle(Items.First())=="Warden's Blade, Mk II" &&
            doc["merchants"]!["hub"]![0]!["item"]!.ToString()==originalId,"Renaming changed item identity");
        Validate();
        Search.Text="Blade, Mk";
        Check(Records.Items.Count==1 && selected==originalId,"Display name search failed");
        Search.Clear();
        Undo();
        Check(!Dirty,"Display name undo failed");
        void ToggleJob(JsonObject gear,int index){
            var flag=(MenuItem)ClassFlags(gear).ContextMenu.Items[index];
            flag.RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        }
        ToggleJob(Items.First(),5);
        Check(Items.First()["classMask"]!.GetValue<int>()==16 &&
            Items.First()["effects"]!["damage"]!.GetValue<int>()==8,"Lost elemental weapon bonus");
        Validate();Undo();
        Control[] WeaponControls()=>Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<Control>()).ToArray();
        ComboBox Element()=>WeaponControls().OfType<ComboBox>().Single(box=>box.Items.Contains("shock"));
        Element().SelectedItem="None";
        Check(Items.First()["element"]==null && Items.First()["min"]==null &&
            Items.First()["effects"]!["damage"]!.GetValue<int>()==8,"Lost physical damage");
        Validate();Undo();
        Check(!Dirty && Items.First()["damage"]!=null,"Legacy weapon undo failed");
        WeaponControls().OfType<ComboBox>().Single(box=>box.Items.Contains("health")).SelectedItem="strength";
        WeaponControls().OfType<Button>().Single(b=>b.Content.ToString()=="+ Add effect")
            .RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(Items.First()["effects"]!["strength"]!.GetValue<int>()==1 &&
            Items.First()["element"]!.ToString()=="fire" && Items.First()["max"]!.GetValue<int>()==5,
            "Adding stats lost fire damage");
        Validate();Snapshot("weapon");Undo();
        Search.Text="briar";
        Check(Records.Items.Count==1 && selected=="reborn.briar","Search mismatch");
        Search.Clear();
        CheckBrowser();
        CheckNavigation(name=>Snapshot(name));
        void DialogSnapshot(string name,FrameworkElement panel){
            Snapshot(name,new Border{Background=ThemeBrush("SurfaceBrush"),Child=panel});
        }
        CompareEntries("Items","reborn.emberfang","reborn.rimewood",panel=>DialogSnapshot("compare",panel));
        CheckLibrary(panel=>DialogSnapshot("library",panel));
        CheckCreation();
        CheckReferences();
        foreach(var file in new[]{"Content/Base/manifest.json","Tests/Fixtures/packs/vanguard/manifest.json"}){
            Open(Pack.At(file));Validate();
            string before=doc.ToJsonString();
            foreach(var section in sections.Keys){
                Navigate(section);
                for(int i=0;i<Records.Items.Count;i++){Records.SelectedIndex=i;Draw();}
            }
            Check(before==doc.ToJsonString(),"Navigation changed the manifest");
        }
        doc["assets"]=new JsonObject{["vanguard.sparks"]=new JsonObject{
            ["kind"]="particle",["emitters"]=new JsonArray(Emitter(),Emitter())}};
        Navigate("Assets","vanguard.sparks");
        Check(Studio.Visibility==Visibility.Visible && clock.IsEnabled,"Emitter preview did not start");
        Validate();Snapshot("assets");
        doc.Remove("assets");
        Navigate("Items","vanguard.dawnstrike");Snapshot("advanced");
        Check(!clock.IsEnabled,"Asset preview leaked into item view");
        Navigate("Shops","hub");Snapshot("shops");
        Navigate("Sets");
        var set=doc["sets"]!["vanguard.warden"]!.AsObject();
        SetDisplayName(set,"Warden's Oath",SetTitle("vanguard.warden"));
        AddBonus(set);
        Refresh(false);Validate();Snapshot("sets");
        Check(SetTitle("vanguard.warden")=="Warden's Oath" &&
            set["additionalBonuses"]![0]!["pieces"]!.ToString()=="3","Set name or threshold lost");
        RemoveBonus(set,set);
        Check(set["pieces"]!.ToString()=="3" && !set.ContainsKey("additionalBonuses"),"Bonus removal failed");
        Navigate("Pack");Snapshot("pack");
        Navigate("Test packs");Snapshot("test-packs");
        Navigate("Problems");Snapshot("problems");
        Check(ProblemTarget("Invalid item "+Items.First()["id"])==("Items",Items.First()["id"]!.ToString()),
            "Problems did not find the item");
        Check(LocationOfPack()=="Draft","Example unexpectedly marked official");
        string draftPath=path;
        path=Pack.At("Content/Expansions/vanguard/manifest.json");Navigate("Pack");
        Check(PackStatus.Text=="Testing","Expansion status");Snapshot("promotion");
        foreach(string section in new[]{"Items","Shops","Sets"}){
            Navigate(section);
            Check(PackActions.Children.OfType<Button>().Single().Content.ToString()=="Include in release",
                "Missing promotion on "+section);
        }
        path=Pack.At("Content/Official/vanguard/manifest.json");Navigate("Pack");
        Check(PackStatus.Text=="Official","Official status");Snapshot("demotion");
        path=draftPath;
        string testing=Path.Combine(folder,"Expansions","sample"),official=Path.Combine(folder,"Official","sample");
        Directory.CreateDirectory(testing);
        string manifest=Path.Combine(testing,"manifest.json");
        File.Copy(path,manifest);
        var source=File.ReadAllBytes(manifest);
        try{Pack.MoveFolder(manifest,official,Array.Empty<byte>());throw new Exception("Stale move succeeded");}
        catch(IOException){}
        Directory.CreateDirectory(official);
        var note=Path.Combine(official,"notes.txt");
        File.WriteAllText(note,"preserve");
        try{Pack.MoveFolder(manifest,official,source);throw new Exception("Moved onto a nonempty folder");}
        catch(IOException){}
        Check(File.ReadAllText(note)=="preserve","Overwrote existing files");
        File.Delete(note);
        Pack.MoveFolder(manifest,official,source);
        Check(!Directory.Exists(testing),"Duplicate testing folder");
        Pack.MoveFolder(Path.Combine(official,"manifest.json"),testing,source);
        Check(File.ReadAllBytes(manifest).SequenceEqual(source),"Moved manifest changed");
        Pack.RenamePack(doc,"sample");
        Check(doc["sets"]!["sample.warden"]!=null &&
            doc["merchants"]!["hub"]![0]!["item"]!.ToString()=="sample.dawnstrike" &&
            doc["definitions"]![1]!["set"]!.ToString()=="sample.warden","Rename left stale references");
        doc=Pack.New("demo_pack");
        foreach(string kind in new[]{"weapon","shield","armor","jewelry","consumable",
                "ammunition","throwing weapon","throwable potion","enhancement"}){
            var test=NewItem("demo_pack.trial",kind);
            Definitions.Add(test);
            if(kind is "weapon" or "shield" or "armor"){
                Check(test["classMask"]!.GetValue<int>()==127,"Expected All on new gear");
                ToggleJob(test,1);ToggleJob(test,5);
                Check(test["classMask"]!.GetValue<int>()==17,"Expected Warrior and Wizard");
            }
            Validate();Definitions.Clear();
        }
        Check(Bases("enhancement").Length==143,"Incomplete enhancement catalogue");
        Definitions.Add(MakeItem("demo_pack.eye","enhancement","fireeye"));
        Navigate("Items","demo_pack.eye");
        Snapshot("enhancements");
        if(catalog["enhancements"]!["fireeye"]!=null){
            var grade=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
                .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
                .SelectMany(row=>row.Children.OfType<StackPanel>())
                .SelectMany(field=>field.Children.OfType<ComboBox>())
                .Single(box=>box.Items.Contains("fireeye") && box.Items.Count<143);
            grade.SelectedItem="burningfireeye";
            Check(Definitions[0]!["base"]!.ToString()=="burningfireeye","Grade did not update base");
        }
        catalog["packs"]!["check_shop"]=new JsonObject{["version"]=9,["items"]=new JsonObject{["check_shop.item"]="weapon"}};
        Navigate("Shops","hub");
        Check(EffectPicker("check_shop.item").Items.Contains("demo_pack.eye"),"Installed shop item unavailable");
        AddOffer("hub","check_shop.item");
        Check((int)doc["requires"]!["check_shop"]! ==9,"Missing shop item dependency");
        doc["requires"]!.AsObject().Remove("check_shop");
        doc.Remove("merchants");
        catalog["packs"]!.AsObject().Remove("check_shop");
        AddOffer("hub","demo_pack.eye");
        Validate();
        doc=Pack.New("demo_pack");
        Definitions.Add(MakeItem("demo_pack.arrows","ammunition","arrows"));
        Definitions.Add(MakeItem("demo_pack.axe","throwing weapon","throwingaxe"));
        AddOffer("hub2","demo_pack.arrows");
        AddOffer("hub2","demo_pack.axe");
        var offers=doc["merchants"]!["hub2"]!;
        Check(offers[0]!["stackSize"]!.GetValue<int>()==20 && offers[1]!["stackSize"]!.GetValue<int>()==40,
              "Incorrect starting quantities");
        var units=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<TextBox>()).Last();
        units.Text="7";
        Check(offers[1]!["stackSize"]!.GetValue<int>()==7,"Shop stack edit did not apply");
        Validate();
        Snapshot("projectiles");
        doc=Pack.New("demo_pack");
        var item=NewItem("demo_pack.example","armor");
        Check(item["base"]!.ToString()=="leatherarmor1","Expected standard chest armor");
        Definitions.Add(item);
        Navigate("Items");
        Check(item["classMask"]!.GetValue<int>()==127,"New armor must allow all classes");
        var tiers=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<ComboBox>())
            .Single(box=>box.Items.Contains("Tier 4 Variant 4"));
        Check(tiers.SelectedItem?.ToString()=="Tier 1 Variant 1","Unexpected default armor tier");
        Check(tiers.Items.Count==16,"Missing armor tiers");
        tiers.SelectedItem="Tier 4 Variant 4";
        Check(item["base"]!.ToString()=="champbody4","Tier lost standard base");
        ToggleJob(item,1);ToggleJob(item,5);
        RenameItem(item,"Knight's Guard");
        Check(item["classMask"]!.GetValue<int>()==17,"Expected Warrior and Wizard");
        Refresh(false);
        Snapshot("armor");
        AddOffer("hub2","demo_pack.example");Validate();
        Undo();
        Check(doc["merchants"]!["hub2"]==null,"Undo failed");
        AddOffer("hub2","demo_pack.example");
        Definitions.Add(MakeItem("demo_pack.original","armor","cloth4armor1"));
        var dest=Path.Combine(folder,"manifest.json");
        Pack.Write(dest,Pack.Print(doc),null);
        var bytes=File.ReadAllBytes(dest);
        Open(dest);
        Items.First()["price"]=0;
        Save(false);
        // Two RGBA colour swatches in a non-interlaced PNG.
        var swatch=Convert.FromBase64String("iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAYAAAD0In+KAAAADklEQVR4nGP4z8DwHwQBEPgD/U6VwW8AAAAASUVORK5CYII=");
        var sourceName=Convert.ToHexStringLower(System.Security.Cryptography.SHA256.HashData(swatch))+".png";
        Directory.CreateDirectory(Path.Combine(stage,"Assets"));
        File.WriteAllBytes(Path.Combine(stage,"Assets",sourceName),swatch);
        doc["assets"]=new JsonObject{["demo_pack.tint"]=new JsonObject{["kind"]="texture",["file"]=sourceName,["tint"]="#FFAA22"}};
        doc["bindings"]=new JsonObject{["demo_pack.example"]=new JsonObject{["texture0"]="demo_pack.tint"}};
        Navigate("Assets","demo_pack.tint");
        Check(Uses(selected).Single()==("demo_pack.example","texture0"),"Lost race texture reference");
        var renamed=doc.DeepClone().AsObject();
        Pack.RenamePack(renamed,"other");
        Check(renamed["bindings"]!["other.example"]!["texture0"]!.ToString()=="other.tint","Asset rename failed");
        Items.First()["displayName"]="Updated Guard";
        Save(false);
        Check(File.ReadAllBytes(Path.Combine(folder,"Assets",sourceName)).SequenceEqual(swatch),"Missing saved asset");
        Check(!Dirty && path==dest,"Save did not update the open manifest");
        testRecovery=Path.Combine(folder,"test-recovery");
        Items.First()["displayName"]="Recovery test";Changed();
        WriteDraft();
        var backedUp=System.Text.Json.JsonSerializer.Deserialize<Draft>(File.ReadAllText(DraftFile))!;
        Check(backedUp.Document==doc.ToJsonString() && SourceMatches(backedUp),"Draft recovery");
        Check(!SourceMatches(backedUp with {Original=new byte[]{123}}),"Stale draft could overwrite disk changes");
        Check(File.ReadAllBytes(Path.Combine(DraftHome,"Assets",sourceName)).SequenceEqual(swatch),"Draft lost asset");
        Undo();ForgetDraft();Check(!File.Exists(DraftFile) && !Dirty,"Draft cleanup");
        testRecovery=null;
        Check(Pack.Read(dest).ToJsonString()==doc.ToJsonString(),"Round trip failed");
        Check(!Directory.EnumerateFiles(folder,"*.bak").Any(),"Unexpected manifest backup");
        try{Pack.Write(dest,"wrong",bytes);throw new Exception("Concurrent edit not detected");}catch(IOException){}
        Check(Pack.Read(dest).ToJsonString()==doc.ToJsonString(),"Stale write overwrote the manifest");
        doc["merchants"]!["hub2"]![0]!["chance"]=101;
        try{Validate();throw new Exception("Invalid offer passed");}catch(InvalidDataException){}
        File.WriteAllText(Path.Combine(folder,"passed.txt"),"Passed");
    }
}
