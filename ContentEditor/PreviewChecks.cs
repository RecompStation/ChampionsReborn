using System;
using System.IO;
using System.Text.Json.Nodes;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace RebornEditor;

public partial class Editor
{
    static async Task CheckDock(string folder)
    {
        var editor=new Editor {ShowActivated=false,ShowInTaskbar=false,Opacity=0};
        editor.Open(Pack.At("engine/tests/fixtures/packs/vanguard/manifest.json"));
        editor.Show();
        await editor.Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        ComboBox[] Pickers()=>editor.Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<ComboBox>()).ToArray();
        ComboBox BasePicker()=>Pickers().First();
        await editor.Preview.Expect("warmace");
        if(BasePicker().Items.Count!=135) throw new Exception("Weapon catalogue size");
        if(DropdownSearch.Score("Flame Nova","flmnv")<0 || DropdownSearch.Score("Fireball","firebalx")<0 ||
           DropdownSearch.Score("Fireball","heal")>=0)throw new Exception("Fuzzy search scoring");
        var menu=DropdownSearch.Menu();
        menu.PlacementTarget=BasePicker();
        var keep=new MenuItem{Header="Critical Hit",IsCheckable=true,IsChecked=true};
        var hide=new MenuItem{Header="Dual Wield"};
        menu.Items.Add(keep);menu.Items.Add(hide);
        menu.IsOpen=true;
        await editor.Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        var filter=(TextBox)((Grid)((MenuItem)menu.Items[0]).Header).Children[0];
        filter.Text="crtht";
        if(!keep.IsChecked || keep.Visibility!=Visibility.Visible || hide.Visibility!=Visibility.Collapsed)
            throw new Exception("Multi-select search changed flags");
        menu.IsOpen=false;
        // WPF raises Closed after the system menu fade completes.
        for(int i=0;menu.Items.Count!=2 && i<40;i++)await Task.Delay(25);
        if(menu.Items.Count!=2 || hide.Visibility!=Visibility.Visible)throw new Exception("Menu search reset");
        var picker=BasePicker();
        void ClickPart(RoutedEvent route)=>picker.RaiseEvent(
            new MouseButtonEventArgs(Mouse.PrimaryDevice,Environment.TickCount,MouseButton.Left){RoutedEvent=route});
        ClickPart(Mouse.PreviewMouseDownEvent);
        await editor.Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        if(DropdownSearch.Active!=null || picker.IsDropDownOpen)throw new Exception("Search opened before release");
        ClickPart(Mouse.PreviewMouseUpEvent);
        await editor.Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        var popup=DropdownSearch.Active??throw new Exception("Search closed on release");
        await editor.Dispatcher.InvokeAsync(()=>{},System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        var panel=(StackPanel)((Border)popup.Child).Child;
        var input=(TextBox)((Grid)panel.Children[0]).Children[0];
        var matches=(ListBox)panel.Children[1];
        input.Text="dthbw";
        if(!popup.IsOpen || matches.SelectedItem?.ToString()!="deathbow")throw new Exception("Search results");
        input.Text="no such result";
        if(matches.Items.Count!=0 || editor.Dirty)throw new Exception("Filtering made an edit");
        input.Text="deathbow";
        input.RaiseEvent(new System.Windows.Input.KeyEventArgs(System.Windows.Input.Keyboard.PrimaryDevice,
            PresentationSource.FromVisual(input),0,System.Windows.Input.Key.Enter){RoutedEvent=PreviewKeyDownEvent});
        if(popup.IsOpen || BasePicker().SelectedItem?.ToString()!="deathbow")throw new Exception("Search commit");
        await editor.Preview.Expect("deathbow");
        editor.Validate();
        editor.Undo();
        editor.Records.SelectedIndex=1;
        await editor.Preview.Expect("shield1");
        if(BasePicker().Items.Count!=64) throw new Exception("Shield catalogue size");
        BasePicker().SelectedItem="rshield4";
        await editor.Preview.Expect("rshield4");
        editor.Validate();
        editor.Undo();
        editor.Records.SelectedIndex=2;
        await editor.Preview.Expect("cloth1armor1");
        if(Pickers().Any(box=>box.Items.Contains("cloth1armor1")))throw new Exception("Armor base picker visible");
        foreach(var (choice,key) in new[]{("Tier 2 Variant 1","cloth2armor1"),("Tier 4 Variant 4","cloth4armor4"),
                                        ("Leggings","cloth1leggings1"),("Circlet","circlet11")}) {
            Pickers().Single(box=>box.Items.Contains(choice)).SelectedItem=choice;
            await editor.Preview.Expect(key);
            editor.Validate();
            editor.Undo();
            await editor.Preview.Expect("cloth1armor1");
        }
        editor.Navigate("Shops");
        if(editor.Preview.Visibility!=Visibility.Collapsed) throw new Exception("Stale preview");
        editor.Navigate("Items","vanguard.wardens_coat");
        await editor.Preview.Expect("cloth1armor1");
        await editor.Preview.CheckPreview(folder);
        editor.Open(Pack.At("engine/tests/fixtures/packs/companions/manifest.json"));
        await editor.Preview.Expect("pet:11");
        editor.Validate();
        editor.UpdateLayout();
        var shot=new RenderTargetBitmap((int)editor.ActualWidth,(int)editor.ActualHeight,96,96,PixelFormats.Pbgra32);
        shot.Render((FrameworkElement)editor.Content);
        var output=new PngBitmapEncoder();
        output.Frames.Add(BitmapFrame.Create(shot));
        using(var save=File.Create(Path.Combine(folder,"companions.png")))output.Save(save);
        editor.Open(Pack.At("engine/tests/fixtures/packs/spellbook/manifest.json"));
        await editor.Preview.Expect("skill:default");
        if(editor.page!="Skills" || editor.Skills.Length!=5)throw new Exception("Skill examples");
        editor.Validate();
        await Task.Delay(450);
        editor.UpdateLayout();
        var bitmap=new RenderTargetBitmap((int)editor.ActualWidth,(int)editor.ActualHeight,96,96,PixelFormats.Pbgra32);
        bitmap.Render((FrameworkElement)editor.Content);
        var png=new PngBitmapEncoder();
        png.Frames.Add(BitmapFrame.Create(bitmap));
        using(var file=File.Create(Path.Combine(folder,"skill-preview.png")))png.Save(file);
        editor.Open(Pack.At("engine/tests/fixtures/packs/nova/manifest.json"));
        editor.Navigate("Skills","nova.flame_nova");
        ComboBox Icons()=>Pickers().Single(x=>x.Items.OfType<IconOption>().Any());
        const string fx="nova.check_particle";
        (editor.doc["assets"]??=new JsonObject())[fx]=new JsonObject{["kind"]="particle",["emitters"]=new JsonArray(Emitter())};
        editor.Draw(false);
        var particles=Pickers().First(x=>x.Items.Contains(fx) && !x.Items.Contains("Default"));
        string fallback=(string)particles.SelectedItem;
        particles.SelectedItem=fx;
        if(editor.Links["nova.flame_nova"]?["cast"]?.ToString()!=fx)throw new Exception("Inline particle selection failed");
        editor.Validate();
        Pickers().First(x=>x.Items.Contains(fx) && x.Items.Contains(fallback)).SelectedItem=fallback;
        if(editor.Links["nova.flame_nova"]?["cast"]!=null)throw new Exception("Native particle did not clear custom cast");
        editor.Open(Pack.At("engine/tests/fixtures/packs/nova/manifest.json"));
        editor.Navigate("Skills","nova.flame_nova");
        var imported=Icons().Items.OfType<IconOption>().FirstOrDefault(o=>o.Asset is {External:true,AsKind:null});
        if(imported!=null){
            if(imported.Image==null)throw new Exception("Missing imported icon thumbnail");
            Icons().SelectedItem=imported;
            const string target="nova.flame_nova";
            string key=editor.Links[target]?["icon"]?.ToString()??throw new Exception("Missing icon binding");
            if(!key.StartsWith("nova.") || !JsonNode.DeepEquals(editor.AssetLibrary[key],imported.Asset!.Asset) ||
               (Icons().SelectedItem as IconOption)?.Asset?.Key!=key)throw new Exception("External icon copy failed");
            editor.Validate();
            string test=Path.Combine(folder,"IconCopy","manifest.json");
            editor.CopyAssets(test);
            File.WriteAllText(test,Pack.Print(editor.doc));
            editor.Open(test);
            if((Icons().SelectedItem as IconOption)?.Asset?.Key!=key)throw new Exception("Icon did not reload");
            Icons().SelectedIndex=0;
            if(editor.Links[target]?["icon"]!=null)throw new Exception("Default did not clear icon");
            editor.Undo();
            if(editor.Dirty || editor.Links[target]?["icon"]?.ToString()!=key)throw new Exception("Icon undo failed");
        }
        if(imported?.Asset is AssetChoice source){
            editor.Open(Pack.At("engine/tests/fixtures/packs/spellblade/manifest.json"));
            const string job="spellblade.spellblade";
            editor.Navigate("Classes",job);
            var portrait=Icons().Items.OfType<IconOption>().Single(o=>o.Asset?.Key==source.Key);
            if(portrait.Image==null || portrait.Asset?.AsKind!="portrait")throw new Exception("Missing custom class icon");
            Icons().SelectedItem=portrait;
            string local=editor.Links[job]?["portrait"]?.ToString()??throw new Exception("Missing class portrait");
            if(editor.AssetLibrary[local]?["kind"]?.ToString()!="portrait" ||
               !JsonNode.DeepEquals(editor.AssetLibrary[local]?["file"],source.Asset["file"]) ||
               source.Asset["kind"]?.ToString()!="icon")throw new Exception("PNG role conversion failed");
            editor.Validate();
            string test=Path.Combine(folder,"PortraitCopy","manifest.json");
            editor.CopyAssets(test);
            File.WriteAllText(test,Pack.Print(editor.doc));
            editor.Open(test);
            if((Icons().SelectedItem as IconOption)?.Asset?.Key!=local ||
               !editor.AvailableAssets("icon").Any(x=>x.Key==local && x.AsKind=="icon"))
                throw new Exception("Class portrait reload or reverse conversion failed");
            editor.Validate();
        }
        editor.Close();
    }
}

public partial class ItemPreview
{
    internal async Task Expect(string key)
    {
        await pending;
        if(basis!=key || !IsVisible || View.Source==null)
            throw new Exception($"Expected {key}, got {basis}. {State.Text}");
    }
    internal async Task CheckPreview(string folder)
    {
        async Task<byte[]> Frame(byte[]? previous=null)
        {
            await pending;
            if(View.Source is not BitmapSource image) throw new IOException(State.Text);
            var frame=new byte[640*640*4];
            image.CopyPixels(frame,640*4,0);
            if(!frame.Any(x=>x!=0) || (previous!=null && frame.SequenceEqual(previous)))
                throw new Exception("Blank or unchanged preview");
            return frame;
        }
        try {
            SetItem("shortsword","Sword");
            SetItem("cloth1armor1","Warden’s Coat");
            var first=await Frame();
            if(Race.Items.Count!=12 || Variant.Items.Count!=5) throw new Exception("Cloth choices");
            var root=(FrameworkElement)Window.GetWindow(this).Content;
            root.UpdateLayout();
            var bitmap=new RenderTargetBitmap((int)root.ActualWidth,(int)root.ActualHeight,96,96,PixelFormats.Pbgra32);
            bitmap.Render(root);
            var png=new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(bitmap));
            using(var output=File.Create(Path.Combine(folder,"preview.png"))) png.Save(output);
            yaw+=1;RequestFrame();
            await Frame(first);
            Race.SelectedIndex=1;
            var second=await Frame(first);
            Variant.SelectedIndex=1;
            var third=await Frame(second);
            Mode.SelectedIndex=1;
            await Frame(third);
            Mode.SelectedIndex=0;
            SetItem("leatherarmor1","Leather");
            await Frame();
            if(!Note.Text.Contains("Equivalent")) throw new Exception("Unmarked armor equivalent");
            foreach(string item in new[]{"leatherarmor1","shortsword","shield1"}) {
                SetItem(item,item);
                await Frame();
                if(Race.Items.Count!=12 || RacePanel.Visibility!=Visibility.Visible) throw new Exception(item);
                for(int i=0;i<12;i++) {Race.SelectedIndex=i; await Frame();}
            }
            Mode.SelectedIndex=1;
            await Frame();
            if(RacePanel.Visibility!=Visibility.Collapsed) throw new Exception("Loose shield");
            foreach(string item in new[]{"warfan","goreaxe","shield4","rshield4","throwingaxe","shuriken",
                    "greatthrowingknife","explodingpotionlt","gaspotion"}) {
                SetItem(item,item);
                var loose=await Frame();
                Mode.SelectedIndex=0;
                await Frame(loose);
                if(Race.Items.Count!=12) throw new Exception(item);
                Mode.SelectedIndex=1;
                await Frame();
            }
            foreach(string item in new[]{"fireeye","perfectdiamond","finebearfigurine"}) {
                SetItem(item,item);
                await Frame();
                if(ModePanel.Visibility!=Visibility.Collapsed)throw new Exception(item);
            }
            SetItem("arrows","Arrows");
            await Frame();
            if(ModePanel.Visibility!=Visibility.Collapsed || !ModelKey.Text.Contains("quiver"))
                throw new Exception("Arrow quiver");
            foreach(string key in new[]{"pet:11","pet:90","pet:122"}){
                SetItem(key,key);
                var initial=await Frame();
                await Task.Delay(350);
                await Frame(initial);
                var shot=new PngBitmapEncoder();
                shot.Frames.Add(BitmapFrame.Create((BitmapSource)View.Source));
                using(var stream=File.Create(Path.Combine(folder,key.Replace(":","-")+".png")))shot.Save(stream);
                if(ModePanel.Visibility!=Visibility.Collapsed)throw new Exception(key);
            }
            foreach(string motion in new[]{"cast","slam","attack","block","evade"}){
                SetItem("skill:"+motion,"Wizard");
                var start=await Frame();
                await Task.Delay(310);
                await Frame(start);
                if(Race.Items.Count!=12 || ModePanel.Visibility!=Visibility.Collapsed)
                    throw new Exception("Skill preview options");
            }
            SetItem("ring","Ring");
            await Frame();
            if(ModePanel.Visibility!=Visibility.Collapsed) throw new Exception("Jewelry");
        } finally {Clear();}
    }
}
