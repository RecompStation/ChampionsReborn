using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;

namespace RebornEditor;

public partial class Editor
{
    string[] JobKeys=>catalog["skillTrees"]!.AsObject().Select(x=>x.Key).ToArray();
    static string JobTitle(string job)=>job switch {
        "all"=>"All classes","shadowKnight"=>"Shadow Knight",_=>Pretty(job)
    };
    string treeFocus="";
    IEnumerable<JsonArray> OriginalSkills()=>JobKeys.SelectMany(job=>catalog["skillTrees"]![job]!.AsArray())
        .Select(v=>v!.AsArray());
    sealed record TreeNode(string Key,string Name,int X,int Y,string Parent,JsonObject Data,bool Local=false);
    Dictionary<string,TreeNode> TreeNodes(string job)
    {
        var nodes=new Dictionary<string,TreeNode>();
        int i=0;
        foreach(var row in catalog["skillTrees"]![job]!.AsArray()){
            var v=row!.AsArray();
            string k="n"+i++;
            nodes[k]=new(k,v[5]!.ToString(),(int)v[2]!, (int)v[3]!,v[4]!.ToString(),v[6]!.AsObject());
        }
        var others=catalog["packs"]!.AsObject().Where(p=>p.Key!=Id).Select(p=>p.Value!.AsObject()).ToList();
        var changes=new Dictionary<string,JsonObject>();
        foreach(var pack in others.Append(doc))
            foreach(var item in pack["skillTrees"]?[job]?.AsObject()??new JsonObject())
                changes[item.Key]=item.Value!.AsObject();
        var redirects=new Dictionary<string,string>();
        void Insert(string k,string name,JsonObject data,bool mine){
            TreeNode basis=new(k,"",-1,-1,"",data);
            if(changes.TryGetValue(k,out var edit) && edit["replace"]?.ToString() is string target &&
               nodes.Remove(target,out var old)){
                basis=old;redirects[target]=k;
            }
            nodes[k]=basis with {Key=k,Name=name,Data=data,Local=mine};
        }
        foreach(var skill in others.SelectMany(p=>p["skills"]!.AsArray().Select(x=>x!.AsObject())).Concat(Skills)
                     .Where(s=>Assigned(s).Contains(job))
                     .OrderBy(s=>int.TryParse(s["slot"]?.ToString(),out int n)?n:0)){
            Insert("s"+skill["slot"],skill["displayName"]!.ToString(),skill,Skills.Any(x=>ReferenceEquals(x,skill)));
        }
        foreach(var v in OriginalSkills()){
            var key="a"+v[6]!["ref"];
            if(changes.ContainsKey(key))Insert(key,v[5]!.ToString(),v[6]!.AsObject(),doc["skillTrees"]?[job]?[key]!=null);
        }
        foreach(var key in nodes.Keys.ToArray()){
            var node=nodes[key];
            changes.TryGetValue(key,out var e);
            string parent=e?["parent"]?.ToString()??node.Parent;
            if(parent=="either" && job=="wizard")parent="n0";
            nodes[key]=node with {X=e?["x"]?.GetValue<int>()??node.X,Y=e?["y"]?.GetValue<int>()??node.Y,
                Parent=redirects.GetValueOrDefault(parent,parent)};
        }
        foreach(var node in nodes.Values.Where(n=>n.X<0).ToArray()){
            var pos=(from y in catalog["treeRows"]!.AsArray().Select(v=>(int)v!)
                     from x in new[]{17,235,126,237}
                     where nodes.Values.All(n=>n.X<0 || Math.Abs(n.X-x)>=60 || Math.Abs(n.Y-y)>=78)
                     select (x,y)).FirstOrDefault();
            nodes[node.Key]=node with {X=pos.x,Y=pos.y};
        }
        return nodes;
    }
    void InsertBefore(string job,Dictionary<string,TreeNode> nodes,TreeNode child,string key)
    {
        var edits=doc["skillTrees"]?[job]?.DeepClone().AsObject()??new JsonObject();
        if(child.Parent=="" || child.Parent=="either")
            throw new InvalidOperationException("Select a skill with one prerequisite first.");
        if(key==child.Key || nodes.Values.Any(n=>n.Parent==key) || edits[key]?["replace"]!=null)
            throw new InvalidOperationException("Choose a separate skill with no dependents to insert.");
        if(!nodes.ContainsKey(key) && nodes.Count>=47)
            throw new InvalidOperationException("This tree is full. Replace or remove a node first.");
        JsonObject Record(string id)=>(edits[id]??=new JsonObject()).AsObject();
        var inserted=Record(key);
        inserted["x"]=child.X;inserted["y"]=child.Y;inserted["parent"]=child.Parent;
        Record(child.Key)["parent"]=key;
        // Propagate only enough movement to clear the new node, its links and
        // any nearby icons. Earlier rows never move into later ones unnoticed.
        var placed=new List<(int X,int Y)>{(child.X,child.Y)};
        var heights=new Dictionary<string,int>{{key,child.Y}};
        foreach(var n in nodes.Values.Where(n=>n.Key!=key).OrderBy(n=>n.Y)){
            if(n.Y<child.Y){heights[n.Key]=n.Y;continue;}
            int y=n.Y;
            if(heights.TryGetValue(n.Parent,out int parent))y=Math.Max(y,parent+78);
            foreach(var p in placed)if(Math.Abs(n.X-p.X)<60)y=Math.Max(y,p.Y+78);
            if(y>(int)catalog["treeMaxY"]!)
                throw new InvalidOperationException("There is no room below this branch. Move a lower node first.");
            heights[n.Key]=y;
            placed.Add((n.X,y));
            if(y!=n.Y || (!n.Key.StartsWith("n") && edits[n.Key]?["x"]==null && edits[n.Key]?["replace"]==null)){
                Record(n.Key)["x"]=n.X;Record(n.Key)["y"]=y;
            }
        }
        foreach(var pack in catalog["packs"]!.AsObject().Where(p=>p.Key!=Id))
            if(edits.Any(e=>pack.Value?["skillTrees"]?[job]?[e.Key]!=null))
                throw new InvalidOperationException("Another pack controls a node that would need to move.");
        (doc["skillTrees"]??=new JsonObject()).AsObject()[job]=edits;
        treeFocus=key;Changed();Draw(false);
    }

    void Library(StackPanel panel,string job,Dictionary<string,TreeNode> nodes,TreeNode current)
    {
        var rows=catalog["skillTrees"]![job]!.AsArray();
        static string Identity(JsonArray v)=>v[1]+"-"+v[0];
        var used=rows.Select(v=>Identity(v!.AsArray())).ToHashSet();
        var originals=OriginalSkills().ToArray();
        foreach(var v in originals)
            if(nodes.ContainsKey("a"+v[6]!["ref"]))used.Add(Identity(v));
        bool replace=current.Key.StartsWith("n") && doc["skillTrees"]?[job]?[current.Key]==null;
        var choices=new Dictionary<string,string>();
        bool insert=nodes.ContainsKey(current.Parent);
        if(replace || insert)
            foreach(var n in nodes.Values.Where(n=>n.Key.StartsWith("s") && n.Local && n.Key!=current.Key))
                choices[$"{n.Name} · Custom · {n.Key}"]=n.Key;
        foreach(var v in originals.Where(v=>!used.Contains(Identity(v))).OrderBy(v=>v[5]!.ToString()))
            choices[$"{v[5]}{((int)v[1]! ==0?" (passive)":"")} · {JobTitle(v[6]!["source"]!.ToString())} · Lv {v[6]!["level"]}"]="a"+v[6]!["ref"];
        var available=Skills.Where(s=>!Assigned(s).Contains(job)).ToDictionary(s=>"s"+s["slot"]);
        foreach(var (k,s) in available)choices[$"{s["displayName"]} · Share · {k}"]=k;
        if(choices.Count==0)return;
        var picker=Choice(choices.Keys,choices.FirstOrDefault(p=>p.Value.StartsWith("a")).Key??choices.Keys.First());
        panel.Children.Add(Field("Skill library",picker));
        string Key()=>choices[(string)picker.SelectedItem];
        void Place(bool swap){
            var key=Key();
            if(swap && doc["skillTrees"]?[job]?[key]!=null &&
                !Confirm("Replacing this node will clear the chosen skill’s current position and prerequisite. Continue?"))return;
            var trees=(doc["skillTrees"]??=new JsonObject()).AsObject();
            var edits=(trees[job]??=new JsonObject()).AsObject();
            if(available.TryGetValue(key,out var shared))SetAssignments(shared,Assigned(shared).Append(job));
            var entry=new JsonObject();
            if(swap)entry["replace"]=current.Key;
            edits[key]=entry;
            treeFocus=key;
            Changed();Draw(false);
        }
        var add=Btn("+ Add existing",()=>Place(false));
        add.IsEnabled=!nodes.ContainsKey(Key());
        picker.SelectionChanged+=(_,_)=>add.IsEnabled=!nodes.ContainsKey(Key());
        if(replace)Line(panel,add,Btn("Replace selected",()=>Place(true),true));
        else panel.Children.Add(add);
        if(insert)panel.Children.Add(Btn("Insert between "+nodes[current.Parent].Name+" and "+current.Name,
            ()=>{
                string k=Key();
                if(available.TryGetValue(k,out var shared)){
                    var old=shared["tree"]!.DeepClone();
                    SetAssignments(shared,Assigned(shared).Append(job));
                    try{InsertBefore(job,nodes,current,k);}catch{shared["tree"]=old;throw;}
                }else InsertBefore(job,nodes,current,k);
            }));
    }

    void TreeForm()
    {
        string job=selected;
        var nodes=TreeNodes(job);
        if(!nodes.ContainsKey(treeFocus))treeFocus=nodes.Keys.First();
        var current=nodes[treeFocus];
        var local=doc["skillTrees"]?[job]?.AsObject();
        void Change(Action<JsonObject> action){
            var trees=(doc["skillTrees"]??=new JsonObject()).AsObject();
            var edits=(trees[job]??=new JsonObject()).AsObject();
            var record=(edits[current.Key]??=new JsonObject()).AsObject();
            action(record);
            if(record.Count==0 && !current.Key.StartsWith("a"))edits.Remove(current.Key);
            if(edits.Count==0)trees.Remove(job);
            if(trees.Count==0)doc.Remove("skillTrees");
            Changed();Draw(false);
        }
        Heading(JobTitle(job)+" tree",Btn("+ New skill",AddSkill,true),Btn("Reset class edits",()=>{
            if(local==null || !Confirm("Clear this pack’s tree edits for "+JobTitle(job)+"? Skills stay in the pack."))return;
            doc["skillTrees"]!.AsObject().Remove(job);
            if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
            Changed();Draw(false);
        }));
        Hint("Select a skill, then click empty space to move it. To insert a skill, select the lower node and choose from the skill library.");
        var layout=new DockPanel{Margin=new Thickness(0,14,0,0)};
        Form.Children.Add(layout);
        int maxY=(int)catalog["treeMaxY"]!;
        var board=new Canvas{Width=390,Height=maxY+70,Background=Ink("#192F38"),ClipToBounds=true};
        var viewport=new ScrollViewer{Content=board,Width=410,Height=Math.Clamp(ActualHeight-295,390,870),
            VerticalScrollBarVisibility=ScrollBarVisibility.Auto,VerticalAlignment=VerticalAlignment.Top};
        DockPanel.SetDock(viewport,Dock.Left);layout.Children.Add(viewport);
        viewport.ScrollToVerticalOffset(Math.Max(0,current.Y-viewport.Height/2));
        var panel=new StackPanel{Margin=new Thickness(16,0,0,0)};
        layout.Children.Add(panel);
        double X(TreeNode n)=>61+(n.X-17)*1.21;
        double Y(TreeNode n)=>n.Y+17;
        foreach(var n in nodes.Values){
            var parents=n.Parent=="either"?catalog["skillTrees"]![job]!.AsArray()
                .Select((v,i)=>(v,i)).Where(t=>(int)t.v![0]! is 60 or 61).Select(t=>"n"+t.i).ToArray():new[]{n.Parent};
            foreach(string key in parents)if(nodes.TryGetValue(key,out var p)){
                double mid=(Y(p)+Y(n))/2;
                board.Children.Add(new Polyline{Stroke=Ink(n.Key==treeFocus?"#ECC48A":"#78979B"),StrokeThickness=2,
                    IsHitTestVisible=false,Points=new PointCollection{new(X(p),Y(p)),new(X(p),mid),new(X(n),mid),new(X(n),Y(n))}});
            }
        }
        string Label(TreeNode n)=>n.Name+"  ·  "+n.Key;
        foreach(var n in nodes.Values){
            bool focus=n.Key==treeFocus;
            var button=Btn(n.Name,()=>{treeFocus=n.Key;Draw(false);},focus);
            button.ToolTip=Label(n);
            button.Content=Text(n.Name,12,focus?"#152933":"#FFFFFF",true);
            button.Padding=new Thickness(4,1,4,1);
            bool narrow=nodes.Values.Any(p=>p!=n && Math.Abs(n.Y-p.Y)<48 && Math.Abs(n.X-p.X)<90);
            button.Margin=new Thickness(0);button.Width=narrow?68:104;button.Height=48;
            if(!focus)button.Background=Ink(n.Key.StartsWith("s")?"#216D67":"#365463");
            Canvas.SetLeft(button,X(n)-button.Width/2);Canvas.SetTop(button,Y(n)-24);
            board.Children.Add(button);
        }
        var notice=Text("",13,"#943B26");
        board.MouseLeftButtonDown+=(_,e)=>{
            if(e.OriginalSource!=board)return;
            var pt=e.GetPosition(board);
            int x=Math.Clamp((int)Math.Round((pt.X-61)/1.21)+17,17,237),y=Math.Clamp((int)Math.Round(pt.Y)-17,24,maxY);
            if(nodes.Values.Any(n=>n!=current && Math.Abs(n.X-x)<60 && Math.Abs(n.Y-y)<78)){
                notice.Text="Too close to another node. Choose a free area.";return;
            }
            Change(o=>{o["x"]=x;o["y"]=y;});
        };
        panel.Children.Add(Text(current.Name,21,"#215951",true));
        var data=current.Data;
        string source=data["source"] is JsonNode origin?JobTitle(origin.ToString()):"Custom";
        panel.Children.Add(Text($"{source}    ·    Level {data["level"]}    ·    {data["maxRank"]} {(data["maxRank"]!.ToString()=="1"?"rank":"ranks")}    ·    {current.X}, {current.Y}",13,"#215951",true));
        if(current.Key.StartsWith("s")){
            panel.Children.Add(Text(ClassLabel(data)+" · slot "+data["slot"],13,"#215951"));
            if(data["progression"] is JsonObject curves && curves.Count>0)
                panel.Children.Add(Text("Rank overrides · "+string.Join(", ",curves.Select(p=>Words(p.Key))),13));
        }
        if(data["description"]?.ToString() is string description && description.Length>0)
            panel.Children.Add(Text(description,14));
        if(data["warning"]?.ToString() is string warning && warning.Length>0)
            panel.Children.Add(Text(warning,13,"#943B26"));
        if(data["spell"] is JsonNode spell && (int)spell>0)OverrideForm(panel,(int)spell);
        if(data["template"]?.ToString() is "trait" or "native"){
            string title=SkillType(data);
            if(data["native"] is JsonNode action){
                if(data["companions"]==null){
                    var original=OriginalSkills().First(row=>(int)row[1]! ==1 && (int)row[0]! ==(int)action);
                    title+=" · "+original[5];
                }
                title+=$" · {data["mana"]} mana · {data["cooldown"]} updates";
            }
            panel.Children.Add(Text(title,13));
            foreach(var pet in data["companions"]?.AsArray()??new JsonArray()){
                string duration=pet!["seconds"]!.ToString()=="0"?"until killed":pet["seconds"]+" s";
                panel.Children.Add(Text($"{pet["count"]} × {Creature((int)pet["creature"]!)} · {duration} · cap {pet["limit"]}",13));
            }
        }else if(data["template"]?.ToString() is string kind && kind.StartsWith("passive")){
            panel.Children.Add(Text($"{TemplateName(kind)}    ·    +{data["power"]} at rank 1, +{data["perRank"]} per extra rank",13));
        }else if(data["template"]!=null){
            string key=ActionKey(data);
            string title=SkillType(data)+" · "+(Templates.Contains(key)?TemplateName(key):Pretty(key));
            if(key!="riposte")title+=$" · {data["mana"]} mana · {data["cooldown"]} updates";
            panel.Children.Add(Text(title,13));
            string values=$"Power {data["power"]} · +{data["perRank"]} per rank";
            if(data["template"]!.ToString()=="fireRing")
                values+=(key=="chain"?" · Jump distance ":" · Radius ")+data["radius"]+" ft";
            panel.Children.Add(Text(values,13));
        }
        foreach(var effect in data["effects"]?.AsArray()??new JsonArray())
            panel.Children.Add(Text($"{Pretty(effect!["kind"]!.ToString())} · {Pretty(effect["event"]!.ToString())} · {effect["amount"]} (+{effect["growth"]} per rank)",13));
        var options=nodes.Values.Where(n=>n.Y+78<=current.Y).ToDictionary(Label,n=>n.Key);
        options["No prerequisite"]="";
        if(current.Parent=="either")options["Either weapon mastery"]="either";
        if(!options.ContainsValue(current.Parent)){
            notice.Text="Move this skill below its prerequisite or select another link.";
            options["Choose a valid link"]=current.Parent;
        }
        panel.Children.Add(Field("Requires",Choice(options.Keys,options.FirstOrDefault(p=>p.Value==current.Parent).Key??"Choose a valid link",
            name=>Change(o=>o["parent"]=options[name]))));
        if(current.Key.StartsWith("s") || current.Key.StartsWith("a")){
            var targets=new Dictionary<string,string>{{"Add as a separate node",""}};
            string replace=local?[current.Key]?["replace"]?.ToString()??"";
            int i=0;
            foreach(var row in catalog["skillTrees"]![job]!.AsArray()){
                string k="n"+i++;
                if(k==replace || nodes.ContainsKey(k))targets[row![5]!.ToString()+"  ·  "+k]=k;
            }
            panel.Children.Add(Field("Replace original",Choice(targets.Keys,targets.FirstOrDefault(p=>p.Value==replace).Key??"Add as a separate node",
                name=>Change(o=>{o.Clear();if(targets[name]!="")o["replace"]=targets[name];}))));
            if(current.Local && current.Key.StartsWith("s"))panel.Children.Add(Btn("Edit skill",()=>Navigate("Skills",Skills.First(s=>"s"+s["slot"]==current.Key)["id"]!.ToString())));
        }
        if(current.Local && current.Key.StartsWith("s") && Assigned(data).Length>1)
            panel.Children.Add(Btn("Remove from "+JobTitle(job),()=>{
                if(!Confirm("Remove "+current.Name+" from "+JobTitle(job)+" and reconnect its dependents? Other trees keep this skill. Saved characters may be affected."))return;
                SetAssignments(data,Assigned(data).Where(k=>k!=job));Changed();Draw(false);
            }));
        Library(panel,job,nodes,current);
        panel.Children.Add(Btn("Reset node",()=>Change(o=>o.Clear())));
        if(current.Key.StartsWith("a") && current.Local)
            panel.Children.Add(Btn("Remove added skill",()=>{
                local!.Remove(current.Key);
                if(local.Count==0)doc["skillTrees"]!.AsObject().Remove(job);
                if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
                foreach(var pair in local)
                    if(pair.Value?["parent"]?.ToString()==current.Key)pair.Value!.AsObject()["parent"]="";
                Changed();Draw(false);
            }));
        if(nodes.Count>47)notice.Text="Over capacity. Replace a node or remove a skill from this tree.";
        else if(nodes.Values.Any(n=>n.X<17 || n.Y<24))notice.Text="No free position. Move a node or replace an original.";
        else if(nodes.TryGetValue(current.Parent,out var parent) && int.TryParse(parent.Data["level"]?.ToString(),out int pl) &&
            int.TryParse(data["level"]?.ToString(),out int level) && pl>level)
            notice.Text=$"{parent.Name} needs level {pl}. This skill must wait until then.";
        panel.Children.Add(notice);
        panel.Children.Add(Text("A prerequisite must sit above its child. Replacing an original inherits its position and connections. Reset any edits to the original first. Saved ranks stay with their skill IDs.",13));
        panel.Children.Add(Text("Validate before saving to check links across packs.",13,"#215951",true));
        foreach(var k in local?.Select(p=>p.Key).Where(k=>!nodes.ContainsKey(k)).ToArray()??[])
            panel.Children.Add(Btn("Clear unused edit "+k,()=>{
                local!.Remove(k);
                if(local.Count==0)doc["skillTrees"]!.AsObject().Remove(job);
                if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
                Changed();Draw(false);
            }));
    }
}
