using System;
using System.Diagnostics;
using System.IO;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    static async Task<string> CampaignTool(params string[] args)
    {
        var python=Pack.At("engine/tools/portable/python/python.exe");
        var registration=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),
            "Saved Games","Champions - Return to Arms","Campaigns");
        var start=new ProcessStartInfo(File.Exists(python)?python:"python"){
            WorkingDirectory=Pack.Root,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,RedirectStandardError=true,
            ArgumentList={"-I","-B",Pack.At("ContentEditor/campaign.py"),registration}
        };
        foreach(var arg in args)start.ArgumentList.Add(arg);
        using var process=Process.Start(start)!;
        var output=process.StandardOutput.ReadToEndAsync();
        var error=process.StandardError.ReadToEndAsync();
        await process.WaitForExitAsync();
        if(process.ExitCode!=0)throw new IOException((await error).Trim());
        return await output;
    }

    void CampaignPreview()
    {
        var panel=new StackPanel{Margin=new Thickness(20)};
        var window=new Window{Owner=this,Title="Champions of Norrath playtest",Width=500,Height=670,
            MinWidth=350,MinHeight=320,WindowStartupLocation=WindowStartupLocation.CenterOwner,
            Background=Background,Foreground=Foreground,
            Content=new ScrollViewer{Content=panel,VerticalScrollBarVisibility=ScrollBarVisibility.Auto}};
        TextBlock Label(string text){
            var block=new TextBlock{Text=text,TextWrapping=TextWrapping.Wrap,Margin=new Thickness(0,9,0,5)};
            panel.Children.Add(block);
            return block;
        }
        ComboBox List(string label,params string[] entries){
            Label(label);
            var combo=new ComboBox{ItemsSource=entries,SelectedIndex=0};
            panel.Children.Add(combo);
            return combo;
        }
        TextBox Number(string title,string value){
            Label(title);
            var box=new TextBox{Text=value};
            panel.Children.Add(box);
            return box;
        }
        Label("Use the installed content and selected RTA disc. Changes in this test are discarded when the viewer closes.");
        var area=List("Starting area","Kelethin","Lesser Faydark","Greater Faydark gate");
        var summary=Label("Reading registered disc...");
        var difficulty=List("Difficulty","Adventurous","Courageous","Champion");
        var language=List("Subtitle language","English","Français","Deutsch","Español");
        var level=Number("Character level (1–60)","1");
        var seed=Number("World seed (0–4294967295)","0");
        var gold=Number("Starting gold (0–99999)","30");
        var status=Label("");
        var launch=new Button{Content="Start playtest",IsEnabled=false};
        panel.Children.Add(launch);
        window.Loaded+=async (_,_)=>{
            try{
                var disc=JsonNode.Parse(await CampaignTool())!;
                void Update(){
                    var a=disc["areas"]![area.SelectedIndex]!;
                    summary.Text=$"{disc["profile"]}   ·   {a["objects"]} objects   ·   {a["npcs"]} NPCs   ·   {a["spawns"]} spawns   ·   {a["triggers"]} triggers";
                }
                Update();
                area.SelectionChanged+=(_,_)=>Update();
                launch.IsEnabled=true;
            }catch(Exception e){
                summary.Text="Register a CON disc in Game Library, then reopen this window.";
                status.Text=e.Message;
            }
        };
        bool running=false;
        window.Closing+=(_,e)=>e.Cancel=running;
        launch.Click+=async (_,_)=>{
            if(!int.TryParse(level.Text,out int rank) || rank is <1 or >60 ||
               !uint.TryParse(seed.Text,out uint world) || !uint.TryParse(gold.Text,out uint coins) || coins>99999){
                status.Text="Check the level, seed and gold ranges.";
                return;
            }
            running=true;
            launch.IsEnabled=false;
            status.Text="Preparing the viewer. Close the game preview to return here.";
            try{
                await CampaignTool(new[]{"en","fr","de","es"}[language.SelectedIndex],area.SelectedIndex.ToString(),
                    (difficulty.SelectedIndex+1).ToString(),rank.ToString(),world.ToString(),coins.ToString());
                status.Text="Playtest finished. No progress saved.";
            }catch(Exception e){status.Text=e.Message;}
            finally{running=false;launch.IsEnabled=true;}
        };
        window.ShowDialog();
    }
}
