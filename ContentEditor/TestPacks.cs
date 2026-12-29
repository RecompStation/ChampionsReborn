using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    void TestPacksForm()
    {
        Heading("Test packs",Btn("Refresh",()=>{catalog=Pack.Compiler("catalogue");Refresh(false);}),
            Btn("Pack settings",()=>Navigate("Pack")));
        Hint("Restart the game after changes. Turning off a pack keeps your edits.");
        var report=Pack.Compiler("test-packs");
        var list=report["rows"]!.AsArray().OfType<JsonObject>().ToArray();
        int active=list.Count(p=>p["enabled"]!.GetValue<bool>());
        if(report["problem"] is JsonNode problem)
            Card("Fix your installed packs").Children.Add(Text(problem.ToString(),14,"#A13929"));
        else if(report["modified"]!.GetValue<bool>())
            Card($"Offline testing   ·   {active} enabled").Children.Add(Text(
                "Gameplay changes use separate saves. Restore the same packs to find test characters. Turn off all test packs to return to regular saves."));
        else
            Card($"Regular saves   ·   {active} enabled").Children.Add(Text(
                "Packs that change gameplay switch the game to offline testing with separate saves."));
        if(list.Length==0){
            var empty=Card("Add a local pack");
            empty.Children.Add(Text("Open a pack and choose Save for testing. To keep a reusable sample, put a copy in Content/Expansions/_samples/<pack ID>."));
            return;
        }
        var library=Card("Available packs");
        foreach(var entry in list){
            string id=entry["id"]!.ToString();
            bool on=entry["enabled"]!.GetValue<bool>(),official=entry["official"]!.GetValue<bool>();
            bool savedCopy=entry["saved"]!.GetValue<bool>();
            string? blocked=entry["blocked"]?.ToString();
            var row=new Grid{Margin=new Thickness(0,13,0,13)};
            foreach(double w in new[]{1.05,1.0,1.4,105})
                row.ColumnDefinitions.Add(new ColumnDefinition{Width=new GridLength(w,w>10?GridUnitType.Pixel:GridUnitType.Star)});
            void Cell(FrameworkElement c,int col){
                c.VerticalAlignment=VerticalAlignment.Center;
                c.Margin=new Thickness(0,2,10,2);
                Grid.SetColumn(c,col);
                row.Children.Add(c);
            }
            var name=Text(Pretty(id),16,"#263E46",true);
            name.ToolTip=id;
            Cell(name,0);
            var needs=entry["requires"] as JsonObject;
            string required=needs==null?"":string.Join(", ",needs.Select(p=>Pretty(p.Key)+" v"+p.Value));
            Cell(Text(required==""?"":"Requires "+required,13,"#53666C"),1);
            var state=new StackPanel();
            state.Children.Add(Text(official?"Official":on?"Enabled":savedCopy?"Disabled · saved copy":"Disabled",14,
                on?"#176258":"#263E46",on));
            if(blocked!=null)state.Children.Add(Text(blocked,13,"#A13929"));
            Cell(state,2);
            var button=Btn(official?"Official":on?"Disable":"Enable",()=>SwitchTestPack(id,on));
            button.IsEnabled=!official && blocked==null;
            button.ToolTip=blocked??(official?"Manage official packs in Pack settings.":on?"Keep a copy for later.":"Use this pack next time you start the game.");
            ToolTipService.SetShowOnDisabled(button,true);
            Cell(button,3);
            var line=new Border{BorderThickness=new Thickness(0,1,0,0),Child=row,Margin=new Thickness(0,9,0,0)};
            line.SetResourceReference(Border.BorderBrushProperty,"BorderBrush");
            library.Children.Add(line);
        }
    }

    void SwitchTestPack(string id,bool on)
    {
        if(Dirty)throw new InvalidDataException("Save your changes before switching packs.");
        bool movingCurrent=Id==id && (on?LocationOfPack()=="Testing":
            string.Equals(path,Pack.At($"Content/DisabledSamples/{id}/manifest.json"),StringComparison.OrdinalIgnoreCase));
        if(on && !Confirm($"Disable {Pretty(id)}? Your edits will be kept. Enable it again to use this copy."))return;
        Pack.Compiler("sample",new JsonObject{["id"]=id,["enable"]=!on}.ToJsonString());
        if(movingCurrent)Open(Pack.At(on?"Content/Reborn/manifest.json":$"Content/Expansions/{id}/manifest.json"));
        else catalog=Pack.Compiler("catalogue");
        Navigate("Test packs");
        Message(Pretty(id)+(on?" disabled.":" enabled.")+" Restart the game to apply changes.");
    }
}
