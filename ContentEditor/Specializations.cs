using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    JsonObject[] Specializations=>doc["specializations"]?.AsArray().OfType<JsonObject>().ToArray()??[];
    IEnumerable<JsonObject> OtherPacks=>catalog["packs"]!.AsObject().Where(p=>p.Key!=Id).Select(p=>p.Value!.AsObject());
    IEnumerable<JsonObject> AllSpecializations=>Specializations.Concat(OtherPacks.SelectMany(p=>p["specializations"]?.AsArray().OfType<JsonObject>()??[]));
    string[] TreeKeys=>JobKeys.Concat(Specializations.Select(s=>s["id"]!.ToString())).ToArray();
    JsonObject? Specialization(string key)=>Specializations.FirstOrDefault(s=>s["id"]!.ToString()==key);
    string TreeClass(string key)=>Specialization(key)?["class"]?.ToString()??key;
    string TreeLabel(string key)=>Specialization(key) is JsonObject spec
        ?JobTitle(TreeClass(key))+" / "+spec["displayName"]:JobTitle(key);
    JsonArray InheritedNodes(string job)=>Specialization(job)==null?catalog["skillTrees"]![BaseJob(job)]!.AsArray():new JsonArray();

    int SharedLevel=>doc["specializationLevel"]?.GetValue<int>()??
        OtherPacks.Select(p=>p["specializationLevel"]?.GetValue<int>()).FirstOrDefault(n=>n.HasValue)??30;

    void LinkClass(JsonObject spec,string job)
    {
        if(!JobKeys.Contains(job))throw new InvalidOperationException("Select a registered class.");
        if(job.Contains('.') && !job.StartsWith(Id+".",StringComparison.Ordinal)){
            var pack=job.Split('.')[0];
            doc["requires"]![pack]??=catalog["packs"]![pack]!["version"]!.DeepClone();
        }
        spec["class"]=job;
    }

    void AddSpecialization(string name,string job,JsonObject? source=null)
    {
        Pack.CheckId(name);
        string key=Id+"."+name;
        if(TreeKeys.Contains(key) || Skills.Any(s=>s["id"]!.ToString()==key) || Items.Any(i=>i["id"]!.ToString()==key))
            throw new InvalidOperationException("Choose an unused specialization ID.");
        var used=AllSpecializations.Select(s=>s["slot"]!.GetValue<int>()).ToHashSet();
        int slot=Enumerable.Range(1,255).FirstOrDefault(i=>!used.Contains(i));
        if(slot==0)throw new InvalidOperationException("All specialization slots are occupied.");
        var spec=new JsonObject{
            ["id"]=key,["slot"]=slot,["displayName"]=Pretty(name)[..Math.Min(name.Length,22)].Trim(),
            ["description"]=source?["description"]?.ToString()??""
        };
        LinkClass(spec,job);
        doc["specializationLevel"]??=SharedLevel;
        (doc["specializations"]??=new JsonArray()).AsArray().Add(spec);
        if(source!=null){
            string old=source["id"]!.ToString();
            if(doc["skillTrees"]?[old] is JsonObject edits)
                (doc["skillTrees"]??=new JsonObject()).AsObject()[key]=edits.DeepClone();
            foreach(var skill in Skills.Where(s=>Assigned(s).Contains(old)))
                SetAssignments(skill,Assigned(skill).Append(key));
        }
        treeFocus="";
        Navigate("Trees",key);
    }

    void NewSpecialization(string job,JsonObject? source=null)
    {
        var picker=Choice(JobKeys,job);
        var id=Ask(source==null?"New specialization":"Duplicate specialization","Local ID","new_spec",
            Field("Class ID",picker),Text(source==null
                ?"The original tree stays available. Each hero can choose one specialization."
                :"Copies placements and prerequisites. Both trees share the skill definitions.",13));
        if(id!=null)AddSpecialization(id,(string)picker.SelectedItem,source);
    }

    void DeleteSpecialization(JsonObject spec)
    {
        string key=spec["id"]!.ToString();
        foreach(var skill in Skills.Where(s=>Assigned(s).Contains(key)))
            SetAssignments(skill,Assigned(skill).Where(k=>k!=key));
        if(doc["skillTrees"] is JsonObject trees){
            trees.Remove(key);
            if(trees.Count==0)doc.Remove("skillTrees");
        }
        doc["specializations"]!.AsArray().Remove(spec);
        if(Specializations.Length==0){
            doc.Remove("specializations");
            doc.Remove("specializationLevel");
            doc.Remove("specializationPoints");
        }
        Navigate("Trees",spec["class"]!.ToString());
    }

    void PointCurve(Panel body)
    {
        var curve=doc["specializationPoints"]?.AsObject();
        var rows=new StackPanel();
        var group=new Expander{Header="Specialization points per level · all classes",Content=rows,
            Margin=new Thickness(0,10,0,8),IsExpanded=curve!=null};
        body.Children.Add(group);
        void Render(){
            rows.Children.Clear();
            rows.Children.Add(Text("Earn 1 point per level from unlock, including the unlock level. Each rate below replaces the previous rate until the next change. Class points stay separate.",13));
            var values=curve?.OrderBy(p=>int.Parse(p.Key)).ToArray()??[];
            foreach(var pair in values){
                string from=pair.Key;
                var level=Choice(Enumerable.Range(SharedLevel,61-SharedLevel).Where(n=>n.ToString()==from ||
                    !curve!.ContainsKey(n.ToString())).Select(n=>n.ToString()),from,n=>{
                    if(from==n)return;
                    var value=curve![from];curve.Remove(from);curve[n]=value;Changed();Render();
                });
                var amount=Choice(Enumerable.Range(0,21).Select(n=>n.ToString()),pair.Value!.ToString(),
                    n=>{curve![from]=int.Parse(n);Changed();Render();});
                Line(rows,Field("From level",level),Field("Points per level",amount),Field(" ",Btn("Remove",()=>{
                    curve!.Remove(from);
                    if(curve.Count==0)doc.Remove("specializationPoints");
                    Changed();Render();
                })));
            }
            int total=0,rate=1;
            for(int n=SharedLevel;n<=60;n++){
                rate=curve?[n.ToString()]?.GetValue<int>()??rate;
                total+=rate;
            }
            int next=Enumerable.Range(SharedLevel,61-SharedLevel).FirstOrDefault(i=>curve?[i.ToString()]==null);
            var add=Btn("+ Add rate",()=>{
                curve??=new JsonObject();
                curve[next.ToString()]=1;
                doc["specializationPoints"]??=curve;
                Changed();Render();
            });
            add.IsEnabled=next!=0;
            Line(rows,add,Text($"{total} points by level 60",13));
        }
        Render();
    }

    void SpecializationSettings(JsonObject spec,bool empty,TextBlock heading)
    {
        string key=spec["id"]!.ToString(),job=TreeClass(key);
        var body=new StackPanel{Margin=new Thickness(10,4,10,12)};
        var title=new Expander{Content=body,IsExpanded=empty,Margin=new Thickness(0,8,0,8)};
        void UpdateTitle()=>title.Header=$"Specialization settings   ·   {JobTitle(TreeClass(key))}   ·   Level {SharedLevel}   ·   Slot {spec["slot"]}";
        UpdateTitle();
        FrameworkElement Edit(string field,string label,int limit){
            var input=new TextBox{Text=spec[field]?.ToString()??"",MaxLength=limit,TextWrapping=TextWrapping.Wrap};
            input.TextChanged+=(_,_)=>{spec[field]=input.Text;Changed();};
            if(field=="displayName")input.TextChanged+=(_,_)=>{
                heading.Text=input.Text+" tree";
                if(Records.SelectedItem is ListBoxItem row && (string)row.Tag==key && row.Content is StackPanel labels)
                    ((TextBlock)labels.Children[0]).Text=input.Text;
            };
            return Field(label,input);
        }
        var owner=Choice(JobKeys,job,s=>Run(()=>{LinkClass(spec,s);Refresh(false);}));
        var levels=Choice(Enumerable.Range(1,60).Select(n=>n.ToString()),SharedLevel.ToString(),
            s=>{
                int next=int.Parse(s);
                if(doc["specializationPoints"] is JsonObject rates && rates.Any(p=>int.Parse(p.Key)<next)){
                    if(!Confirm("Remove point rates below the new unlock level?")){Refresh(false);return;}
                    foreach(var k in rates.Select(p=>p.Key).Where(k=>int.Parse(k)<next).ToArray())rates.Remove(k);
                }
                doc["specializationLevel"]=next;Changed();Refresh(false);
            });
        Line(body,Edit("displayName","Display name",22),Field("Class ID",owner),Field("Unlock level · all classes",levels));
        PointCurve(body);
        body.Children.Add(Edit("description","Description shown when choosing",150));
        body.Children.Add(Text($"{key}   ·   Keep the ID, slot and class stable for existing heroes. All packs must agree on the unlock level.",13));
        Line(body,Btn("Duplicate tree",()=>NewSpecialization(TreeClass(key),spec)),Btn("Delete tree",()=>{
            if(Confirm("Delete "+key+" and its placements? Skills stay in the library. Heroes who chose this tree may lose access to it."))DeleteSpecialization(spec);
        }));
        Form.Children.Add(title);
        Hint("Heroes keep their original tree and choose one specialization permanently. Use distinct skills for the original and specialization trees.");
    }
}
