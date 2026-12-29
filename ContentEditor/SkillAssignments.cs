using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;

namespace RebornEditor;

public partial class Editor
{
    string[] Assigned(JsonObject skill)
    {
        var value=skill["tree"];
        if(value?.ToString()=="none")return [];
        if(value is JsonArray jobs)return jobs.Select(j=>j?.ToString()??"").ToArray();
        return value?.ToString()=="all"? JobKeys : [value?.ToString()??""];
    }

    string ClassLabel(JsonObject skill)
    {
        if(skill["tree"]?.ToString()=="all")return "All classes";
        var jobs=Assigned(skill);
        if(jobs.Length==0)return "Unassigned";
        if(jobs.Except(TreeKeys).Any())return "Check trees";
        return jobs.Length>2?$"{jobs.Length} trees":string.Join(", ",jobs.Select(TreeLabel));
    }

    // Revert replacements and splice explicit children back onto their previous
    // parent. References in other packs remain subject to combined validation.
    void Detach(JsonObject skill,string job)
    {
        if(doc["skillTrees"] is not JsonObject plans || plans[job] is not JsonObject edits)return;
        string key="s"+skill["slot"];
        string fallback=edits[key]?["replace"]?.ToString()??(edits[key]?["parent"] is JsonValue parent?parent.ToString():"");
        var removed=edits[key];
        edits.Remove(key);
        RemoveReferences(edits,key,fallback,removed);
        if(edits.Count==0)plans.Remove(job);
        if(plans.Count==0)doc.Remove("skillTrees");
    }

    void SetAssignments(JsonObject skill,IEnumerable<string> jobs,bool all=false)
    {
        var keys=TreeKeys.Where(jobs.Contains).ToArray();
        foreach(var old in Assigned(skill).Except(keys))Detach(skill,old);
        if(keys.Length==0)skill["tree"]="none";
        else if(all)skill["tree"]="all";
        else if(keys.Length==1)skill["tree"]=keys[0];
        else skill["tree"]=new JsonArray(keys.Select(k=>(JsonNode)JsonValue.Create(k)!).ToArray());
    }

    Button SkillClasses(JsonObject skill)
    {
        var menu=DropdownSearch.Menu();
        var button=Btn("",()=>menu.IsOpen=true);
        button.ContextMenu=menu;menu.PlacementTarget=button;
        var flags=TreeKeys.Prepend("all").ToDictionary(k=>k,k=>new MenuItem{
            Header=TreeLabel(k),IsCheckable=true,StaysOpenOnClick=true});
        void ShowFlags(){
            bool all=skill["tree"]!.ToString()=="all";
            var jobs=Assigned(skill);
            foreach(var (id,flag) in flags)flag.IsChecked=id=="all"?all:!all && jobs.Contains(id);
            button.Content=Text(ClassLabel(skill)+"   ▾",13);
            button.ToolTip=jobs.Length==0?"Choose a class or specialization to add this skill to a tree.":string.Join(", ",jobs.Select(TreeLabel));
        }
        foreach(var (id,flag) in flags){
            menu.Items.Add(flag);
            flag.Click+=(_,_)=>{
                if(id=="all")foreach(string key in TreeKeys)flags[key].IsChecked=false;
                else{
                    flags["all"].IsChecked=false;
                    if(flag.IsChecked){
                        if(TreeClass(id)!=id && flags.TryGetValue(TreeClass(id),out var main))main.IsChecked=false;
                        else foreach(string key in TreeKeys.Where(k=>k!=id && TreeClass(k)==id))flags[key].IsChecked=false;
                    }
                }
            };
        }
        // Apply the whole selection together so temporary changes while
        // ticking boxes cannot discard a class's custom prerequisites.
        menu.Closed+=(_,_)=>Run(()=>{
            bool all=flags["all"].IsChecked;
            var jobs=all?JobKeys:TreeKeys.Where(k=>flags[k].IsChecked).ToArray();
            if(all==(skill["tree"]!.ToString()=="all") && Assigned(skill).ToHashSet().SetEquals(jobs))return;
            var removed=Assigned(skill).Except(jobs).Where(j=>doc["skillTrees"]?[j] is JsonObject edits &&
                (edits.ContainsKey("s"+skill["slot"]) || edits.Any(e=>ExplicitLinks(e.Value).Contains("s"+skill["slot"])))).ToArray();
            if(jobs.Length==0 && !Confirm("Keep this skill in the library without assigning it to a class?")){ShowFlags();return;}
            if(removed.Length>0 && !Confirm("Remove placements and reconnect dependents in "+string.Join(", ",removed.Select(TreeLabel))+"?")){
                ShowFlags();return;
            }
            SetAssignments(skill,jobs,all);ShowFlags();Refresh(false);
        });
        ShowFlags();return button;
    }

    Button EditPlacement(JsonObject skill)
    {
        var menu=DropdownSearch.Menu();
        void Open(string id){treeFocus="s"+skill["slot"];Navigate("Trees",id);}
        var button=Btn("Edit tree",()=>{
            var ids=Assigned(skill).Intersect(TreeKeys).ToArray();
            if(ids.Length==0)throw new InvalidOperationException("Choose a registered class in Class trees first.");
            if(ids.Length==1){Open(ids[0]);return;}
            menu.Items.Clear();
            foreach(var id in ids){
                var item=new MenuItem{Header=TreeLabel(id)};
                item.Click+=(_,_)=>Run(()=>Open(id));
                menu.Items.Add(item);
            }
            menu.IsOpen=true;
        });
        menu.PlacementTarget=button;
        return button;
    }
}
