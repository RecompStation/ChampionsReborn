using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    // Saving and explicit checks must enforce the very same compiler rules.
    JsonObject CheckCurrentPack()
    {
        CheckAssets();
        return Pack.Compiler("validate",Pack.Print(doc));
    }

    void ReviewPack(bool show)
    {
        if(show){Navigate("Problems");return;}
        var result=CheckCurrentPack();
        int count=result["issues"]!.AsArray().Count;
        Message((count==0?"No issues found":$"{count} warnings · Open Problems to review"));
    }

    (string section,string key) ProblemTarget(string message)
    {
        bool Has(string value)=>message.Contains(value,StringComparison.OrdinalIgnoreCase);
        // Prefer the actual record ID over a guessed section and avoid matching
        // a short ID when the message names a longer one.
        foreach(var (name,records) in new (string, System.Collections.Generic.IEnumerable<string>)[]{
            ("Assets",AssetLibrary.Select(p=>p.Key)),
            ("Skills",Skills.Select(s=>s["id"]!.ToString())),
            ("Trees",Specializations.Select(s=>s["id"]!.ToString())),
            ("Classes",Classes.Select(s=>s["id"]!.ToString())),
            ("Items",Items.Select(i=>i["id"]!.ToString())),
            ("Sets",Sets)
        }){
            foreach(var id in records.OrderByDescending(x=>x.Length))
                if(Has(id))return (name,id);
        }
        if(Has("requires ") || Has("dependenc"))return ("Pack","");
        if(Has("icon") || Has("skill") || Has("rank"))return ("Skills","");
        if(Has("specialization") || Has("tree") || Has("prerequisite"))return ("Trees","");
        if(Has("class"))return ("Classes","");
        if(Has("asset") || Has("texture"))return ("Assets","");
        if(Has("shop") || Has("merchant"))return ("Shops","");
        if(Has("item") || Has("weapon") || Has("armor"))return ("Items","");
        return ("Pack","");
    }

    void ProblemsForm()
    {
        Heading("Problems",Btn("Check again",()=>Navigate("Problems")));
        Hint($"Checking {Id} with the installed packs. This includes unsaved changes.");
        JsonObject result;
        try{
            result=CheckCurrentPack();
        }catch(Exception ex) when(ex is InvalidDataException or IOException or UnauthorizedAccessException){
            var (section,key)=ProblemTarget(ex.Message);
            AddProblem("Error",ex.Message,section,key,true);
            Message("Fix the error before saving. Check again to see any remaining issues.",true);
            return;
        }
        var issues=result["issues"]!.AsArray();
        if(issues.Count==0){
            Card("No issues found").Children.Add(Text("This pack works with the installed packs.",14));
            Message("Pack check passed");
        }else{
            Message("Warnings found. You can still save.");
            foreach(var issue in issues.OfType<JsonObject>())
                AddProblem("Warning",issue["message"]!.ToString(),issue["page"]!.ToString(),issue["key"]!.ToString(),false);
        }
        var info=new Expander{Header="Technical details",Margin=new Thickness(0,20,0,0),
            Content=Text($"Compiled size   {result["size"]} bytes\nGameplay hash   {result["hash"]}",13)};
        Form.Children.Add(info);
    }

    void AddProblem(string severity,string message,string section,string key,bool error)
    {
        string title=section switch{"Pack"=>"Pack settings","Trees"=>"Skill trees",_=>section};
        var issue=Card(severity+"   ·   "+title);
        ((TextBlock)issue.Children[0]).Foreground=ThemeBrush(error?"ErrorBrush":"AccentBrush");
        var row=new DockPanel{Margin=new Thickness(0,10,0,0)};
        var action=Btn("Open "+title.ToLowerInvariant(),()=>Navigate(section,key));
        action.Margin=new Thickness(12,0,0,0);
        action.VerticalAlignment=VerticalAlignment.Center;
        DockPanel.SetDock(action,Dock.Right);
        row.Children.Add(action);
        var explanation=Text(message,14);
        explanation.VerticalAlignment=VerticalAlignment.Center;
        row.Children.Add(explanation);
        issue.Children.Add(row);
    }
}
