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
        void Snapshot(string name)
        {
            var size=new Size(1140,765);
            var view=(FrameworkElement)Content;
            view.Measure(size);view.Arrange(new Rect(size));view.UpdateLayout();
            var bitmap=new RenderTargetBitmap(1140,765,96,96,PixelFormats.Pbgra32);
            bitmap.Render(view);
            var png=new PngBitmapEncoder();
            png.Frames.Add(BitmapFrame.Create(bitmap));
            using var output=File.Create(Path.Combine(folder,name+".png"));
            png.Save(output);
        }
        Validate();
        Check(!Dirty && Items.Count()==6,"Reborn did not load");
        Snapshot("reborn");
        // Drive the actual form controls, including numeric conversions and live selection.
        var boxes=Form.Children.OfType<Border>().Select(b=>(StackPanel)b.Child)
            .SelectMany(card=>card.Children.OfType<System.Windows.Controls.Primitives.UniformGrid>())
            .SelectMany(row=>row.Children.OfType<StackPanel>())
            .SelectMany(field=>field.Children.OfType<TextBox>()).ToArray();
        boxes[2].Text="0";
        Check(Items.First()["price"]!.GetValue<int>()==0 && Dirty,"Free price did not apply");
        Undo();Check(!Dirty && Items.First()["price"]==null,"Native price not restored");
        Search.Text="briar";
        Check(Records.Items.Count==1 && selected=="reborn.briar","Search mismatch");
        Search.Clear();
        foreach(var file in new[]{"Content/Base/manifest.json","examples/vanguard/manifest.json"}){
            Open(Pack.At(file));Validate();
            string before=doc.ToJsonString();
            foreach(var section in sections.Keys){
                Navigate(section);
                for(int i=0;i<Records.Items.Count;i++){Records.SelectedIndex=i;Draw();}
            }
            Check(before==doc.ToJsonString(),"Navigation changed the manifest");
        }
        Navigate("Items","vanguard.dawnstrike");Snapshot("advanced");
        Navigate("Shops","hub");Snapshot("shops");
        Navigate("Sets");Snapshot("sets");
        Navigate("Pack");Snapshot("pack");
        Pack.RenamePack(doc,"sample");
        Check(doc["sets"]!["sample.warden"]!=null &&
            doc["merchants"]!["hub"]![0]!["item"]!.ToString()=="sample.dawnstrike" &&
            doc["definitions"]![1]!["set"]!.ToString()=="sample.warden","Rename left stale references");
        doc=Pack.New("demo_pack");
        foreach(string kind in new[]{"weapon","elemental weapon","shield","armor","jewelry","consumable",
                "ammunition","throwing weapon","throwable potion","enhancement"}){
            string basis=Bases(kind=="elemental weapon"?"weapon":kind)[0];
            var test=MakeItem("demo_pack.trial",kind,basis);
            Definitions.Add(test);Validate();Definitions.Clear();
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
        var item=MakeItem("demo_pack.example","armor","cloth1armor1");
        Definitions.Add(item);
        Navigate("Items");
        AddOffer("hub2","demo_pack.example");Validate();
        Undo();
        Check(doc["merchants"]!["hub2"]==null,"Undo failed");
        AddOffer("hub2","demo_pack.example");
        item=Items.Single();
        var dest=Path.Combine(folder,"manifest.json");
        Pack.Write(dest,Pack.Print(doc),null);
        var bytes=File.ReadAllBytes(dest);
        item["price"]=0;
        Pack.Write(dest,Pack.Print(doc),bytes);
        Check(Pack.Read(dest).ToJsonString()==doc.ToJsonString(),"Round trip failed");
        Check(File.ReadAllBytes(Directory.GetFiles(folder,"*.bak").Single()).SequenceEqual(bytes),"Backup mismatch");
        try{Pack.Write(dest,"wrong",bytes);throw new Exception("Concurrent edit not detected");}catch(IOException){}
        doc["merchants"]!["hub2"]![0]!["chance"]=101;
        try{Validate();throw new Exception("Invalid offer passed");}catch(InvalidDataException){}
        File.WriteAllText(Path.Combine(folder,"passed.txt"),"Passed");
    }
}
