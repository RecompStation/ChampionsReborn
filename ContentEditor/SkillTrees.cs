using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Input;
using System.Windows.Shapes;

namespace RebornEditor;

public partial class Editor
{
    string[] NativeJobs=>catalog["skillTrees"]!.AsObject().Select(x=>x.Key).ToArray();
    string[] JobKeys=>NativeJobs.Concat(AllClasses.Select(c=>c["id"]!.ToString())).Distinct().ToArray();
    string JobTitle(string job)=>AllClasses.FirstOrDefault(c=>c["id"]!.ToString()==job)?["displayName"]?.ToString()??job switch {
        "all"=>"All classes","shadowKnight"=>"Shadow Knight",_=>Pretty(job)
    };
    string treeFocus="";
    IEnumerable<JsonArray> OriginalSkills()=>NativeJobs.SelectMany(job=>catalog["skillTrees"]![BaseJob(job)]!.AsArray())
        .Select(v=>v!.AsArray());
    sealed record TreeNode(string Key,string Name,int X,int Y,string Parent,JsonObject Data,bool Local=false,
        string[]? Links=null,bool All=false,Dictionary<string,int>? Groups=null){
        public IEnumerable<IGrouping<int,string>> Clauses()=>Parents.GroupBy(k=>{
            int group=Groups?.GetValueOrDefault(k)??(All?0:1);
            return group==0?-1-Array.IndexOf(Parents,k):group;
        });
        public string[] Parents=>Links??(Parent==""?[]:[Parent]);
    }
    Dictionary<string,TreeNode> TreeNodes(string job)
    {
        var nodes=new Dictionary<string,TreeNode>();
        int i=0;
        foreach(var row in InheritedNodes(job)){
            var v=row!.AsArray();
            string k="n"+i++;
            nodes[k]=new(k,v[5]!.ToString(),(int)v[2]!, (int)v[3]!,v[4]!.ToString(),v[6]!.AsObject());
        }
        var others=catalog["packs"]!.AsObject().Where(p=>p.Key!=Id).Select(p=>p.Value!.AsObject()).ToList();
        var changes=new Dictionary<string,JsonObject>();
        foreach(var pack in others.Append(doc))
            foreach(var item in pack["skillTrees"]?[job]?.AsObject()??new JsonObject())
                changes[item.Key]=item.Value!.AsObject();
        foreach(var (key,edit) in changes)
            if(edit["removed"]?.GetValue<bool>()==true)nodes.Remove(key);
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
                     .Where(s=>Assigned(s).Contains(job) || changes.ContainsKey("s"+s["slot"]))
                     .OrderBy(s=>int.TryParse(s["slot"]?.ToString(),out int n)?n:0)){
            string key="s"+skill["slot"];
            Insert(key,skill["displayName"]!.ToString(),skill,Skills.Any(x=>ReferenceEquals(x,skill)) ||
                (doc["skillTrees"]?[job]?[key]!=null && !Assigned(skill).Contains(job)));
        }
        foreach(var v in OriginalSkills()){
            var key="a"+v[6]!["ref"];
            if(changes.ContainsKey(key))Insert(key,v[5]!.ToString(),v[6]!.AsObject(),doc["skillTrees"]?[job]?[key]!=null);
        }
        foreach(var key in nodes.Keys.ToArray()){
            var node=nodes[key];
            changes.TryGetValue(key,out var e);
            string parent=e?["parent"]?.ToString()??node.Parent;
            var links=e?["parent"] is JsonArray refs?refs.Select(v=>v!.ToString()).ToArray():
                parent=="either"?InheritedNodes(job).Select((v,i)=>(v,i))
                    .Where(t=>(int)t.v![0]! is 60 or 61).Select(t=>"n"+t.i).ToArray():
                parent==""?Array.Empty<string>():new[]{parent};
            links=links.Select(p=>redirects.GetValueOrDefault(p,p)).Distinct().ToArray();
            var groups=ReadGroups(e)?.ToDictionary(p=>redirects.GetValueOrDefault(p.Key,p.Key),p=>p.Value);
            nodes[key]=node with {Groups=groups,X=e?["x"]?.GetValue<int>()??node.X,Y=e?["y"]?.GetValue<int>()??node.Y,
                Parent=links.Length==1?links[0]:"",Links=links,All=e?["match"]?.ToString()=="all"};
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
    void InsertBefore(string job,Dictionary<string,TreeNode> nodes,TreeNode child,string key,string? edge=null)
    {
        var edits=doc["skillTrees"]?[job]?.DeepClone().AsObject()??new JsonObject();
        if(child.Parents.Length==0)
            throw new InvalidOperationException("Select a skill with prerequisites first.");
        if(key==child.Key || nodes.Values.Any(n=>n.Parents.Contains(key)) || edits[key]?["replace"]!=null)
            throw new InvalidOperationException("Choose a separate skill with no dependents to insert.");
        if(!nodes.ContainsKey(key) && nodes.Count>=47)
            throw new InvalidOperationException("This tree is full. Replace or remove a node first.");
        JsonObject Record(string id)=>(edits[id]??=new JsonObject()).AsObject();
        var inserted=Record(key);
        inserted["x"]=child.X;inserted["y"]=child.Y;
        if(edge==null){
            SetLinks(inserted,child.Parents,child.All,child.Groups);
            SetLinks(Record(child.Key),[key],false);
        }else{
            if(!child.Parents.Contains(edge) || edge==key || child.Parents.Contains(key))
                throw new InvalidOperationException("Choose a different path.");
            SetLinks(inserted,[edge],false);
            var groups=child.Groups==null?null:new Dictionary<string,int>(child.Groups);
            if(groups!=null && groups.Remove(edge,out int g))groups[key]=g;
            SetLinks(Record(child.Key),child.Parents.Select(p=>p==edge?key:p),child.All,groups);
        }
        // Propagate only enough movement to clear the new node, its links and
        // any nearby icons. Earlier rows never move into later ones unnoticed.
        var placed=new List<(int X,int Y)>{(child.X,child.Y)};
        var heights=new Dictionary<string,int>{{key,child.Y}};
        foreach(var n in nodes.Values.Where(n=>n.Key!=key).OrderBy(n=>n.Y)){
            if(n.Y<child.Y){heights[n.Key]=n.Y;continue;}
            int y=n.Y;
            foreach(var p in n.Parents)if(heights.TryGetValue(p,out int parent))y=Math.Max(y,parent+78);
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

    bool OwnedElsewhere(string job,string key)=>catalog["packs"]!.AsObject()
        .Any(p=>p.Key!=Id && p.Value?["skillTrees"]?[job]?[key]!=null);

    void RemoveTreeSkill(string job,Dictionary<string,TreeNode> nodes,TreeNode current)
    {
        string key=current.Key;
        if(OwnedElsewhere(job,key) || (!key.StartsWith("n") && !current.Local))
            throw new InvalidOperationException("Open the pack that owns this skill or placement to remove it.");
        var edits=doc["skillTrees"]?[job]?.DeepClone().AsObject()??new JsonObject();
        string? restore=edits[key]?["replace"]?.ToString();
        if(nodes.Count==1 && restore==null && Specialization(job)==null)throw new InvalidOperationException("Keep at least one skill in the tree.");
        edits.Remove(key);
        if(key.StartsWith("n"))edits[key]=new JsonObject{{"removed",true}};
        foreach(var child in nodes.Values.Where(n=>n.Parents.Contains(key))){
            if(OwnedElsewhere(job,child.Key))
                throw new InvalidOperationException("Another pack controls the requirements of "+child.Name+". Edit that pack first.");
            // Implicit edges already point at the original restored by a replacement.
            if(restore!=null && edits[child.Key]?["parent"]==null)continue;
            var record=(edits[child.Key]??=new JsonObject()).AsObject();
            if(restore==null && child.Parents.Length==1){
                SetLinks(record,current.Parents,current.All,current.Groups);
                continue;
            }
            var groups=child.Groups==null?null:new Dictionary<string,int>(child.Groups);
            if(groups!=null && groups.Remove(key,out int g) && restore!=null)groups[restore]=g;
            SetLinks(record,child.Parents.Select(k=>k==key?restore??"":k).Where(k=>k!=""),child.All,groups);
        }
        var plans=(doc["skillTrees"]??=new JsonObject()).AsObject();
        var owner=Classes.FirstOrDefault(c=>c["id"]!.ToString()==job)??doc["classOverrides"]?[job]?.AsObject();
        if(owner?["starter"]?.ToString()==(key.StartsWith("s")?key[1..]:current.Data["spell"]?.ToString()))
            owner?.Remove("starter");
        plans[job]=edits;
        if(key.StartsWith("s") && Skills.Contains(current.Data))SetAssignments(current.Data,Assigned(current.Data).Where(k=>k!=job));
        else if(edits.Count==0){plans.Remove(job);if(plans.Count==0)doc.Remove("skillTrees");}
        treeFocus=restore??nodes.Values.FirstOrDefault(n=>n.Parents.Contains(key))?.Key??current.Parents.FirstOrDefault()??"";
        Changed();Draw(false);
    }

    void Library(StackPanel panel,string job,Dictionary<string,TreeNode> nodes,TreeNode? current)
    {
        var rows=InheritedNodes(job);
        var hidden=Enumerable.Range(0,rows.Count).Where(i=>doc["skillTrees"]?[job]?["n"+i]?["removed"]!=null)
            .ToDictionary(i=>rows[i]![5]+" · n"+i,i=>"n"+i);
        if(hidden.Count>0){
            var removed=Choice(hidden.Keys,hidden.Keys.First());
            panel.Children.Add(Field("Removed originals",removed));
            panel.Children.Add(Btn("Restore to tree",()=>{
                string key=hidden[(string)removed.SelectedItem];
                var edits=doc["skillTrees"]![job]!.AsObject();
                edits.Remove(key);
                if(edits.Count==0)doc["skillTrees"]!.AsObject().Remove(job);
                if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
                treeFocus=key;Changed();Draw(false);
            }));
        }
        static string Identity(JsonArray v)=>v[1]+"-"+v[0];
        var used=rows.Select(v=>Identity(v!.AsArray())).ToHashSet();
        var originals=OriginalSkills().ToArray();
        foreach(var v in originals)
            if(nodes.ContainsKey("a"+v[6]!["ref"]))used.Add(Identity(v));
        // The base and selected specialization are available together and share ranks.
        // Separate specializations are exclusive, so may reuse each other's skills.
        string[] conflicts=Specialization(job)!=null
            ?JobKeys.Contains(TreeClass(job))?[TreeClass(job)]:[]
            :Specializations.Where(s=>s["class"]!.ToString()==job).Select(s=>s["id"]!.ToString()).ToArray();
        var reserved=conflicts.SelectMany(k=>TreeNodes(k).Values)
            .Select(n=>n.Key.StartsWith("s")?n.Key:"spell"+n.Data["spell"]).ToHashSet();
        bool replace=current!=null && current.Key.StartsWith("n") && doc["skillTrees"]?[job]?[current.Key]==null;
        var choices=new Dictionary<string,string>();
        bool insert=current!=null && current.Parents.Length>0 && current.Parents.All(nodes.ContainsKey);
        if(current!=null && (replace || insert))
            foreach(var n in nodes.Values.Where(n=>n.Key.StartsWith("s") && n.Local && n.Key!=current.Key))
                choices[$"{n.Name} · Custom · {n.Key}"]=n.Key;
        foreach(var v in originals.Where(v=>!used.Contains(Identity(v)) && !reserved.Contains("spell"+v[6]!["spell"])).OrderBy(v=>v[5]!.ToString()))
            choices[$"{v[5]}{((int)v[1]! ==0?" (passive)":"")} · {JobTitle(v[6]!["source"]!.ToString())} · Lv {v[6]!["level"]}"]="a"+v[6]!["ref"];
        var imported=new Dictionary<string,string>();
        foreach(var (pack,data) in catalog["packs"]!.AsObject().Where(p=>p.Key!=Id))
            foreach(var skill in data!["skills"]!.AsArray()){
                string k="s"+skill!["slot"];
                if(reserved.Contains(k) || nodes.ContainsKey(k) || Skills.Any(local=>"s"+local["slot"]==k))continue;
                choices[$"{skill["displayName"]} · {pack} · {k}"]=k;
                imported[k]=pack;
            }
        void RequirePack(string key){
            if(imported.TryGetValue(key,out string? pack))
                (doc["requires"]??=new JsonObject())[pack]??=catalog["packs"]![pack]!["version"]!.DeepClone();
        }
        var available=Skills.Where(s=>!reserved.Contains("s"+s["slot"]) && !nodes.ContainsKey("s"+s["slot"]) && !Assigned(s).Contains(job)).ToDictionary(s=>"s"+s["slot"]);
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
            if(swap)entry["replace"]=current!.Key;
            edits[key]=entry;
            RequirePack(key);
            treeFocus=key;
            Changed();Draw(false);
        }
        var add=Btn("+ Add existing",()=>Place(false));
        add.IsEnabled=!nodes.ContainsKey(Key());
        picker.SelectionChanged+=(_,_)=>add.IsEnabled=!nodes.ContainsKey(Key());
        if(replace)Line(panel,add,Btn("Replace selected",()=>Place(true),true));
        else panel.Children.Add(add);
        if(insert && current!=null){
            var place=Btn("Insert before selected skill",
            ()=>{
                string k=Key();
                if(available.TryGetValue(k,out var shared)){
                    var old=shared["tree"]!.DeepClone();
                    SetAssignments(shared,Assigned(shared).Append(job));
                    try{InsertBefore(job,nodes,current,k);}catch{shared["tree"]=old;throw;}
                }else {InsertBefore(job,nodes,current,k);RequirePack(k);Changed();}
            });
            place.ToolTip="Require this skill after "+string.Join(", ",current.Parents.Select(id=>nodes[id].Name))+" and before "+current.Name+".";
            panel.Children.Add(place);
        }
    }

    // Hit-test the same orthogonal segments that are painted on the board.
    static (TreeNode Parent,TreeNode Child)? PathAt(Dictionary<string,TreeNode> nodes,TreeNode moving,Point pt)
    {
        if(moving.Parents.Length!=0 || nodes.Values.Any(n=>n.Parents.Contains(moving.Key)))return null;
        static double X(TreeNode n)=>61+(n.X-17)*1.21;
        static double Y(TreeNode n)=>n.Y+17;
        if(nodes.Values.Any(n=>n!=moving && Math.Abs(pt.X-X(n))<49 && Math.Abs(pt.Y-Y(n))<20))return null;
        static double Distance(double v,double a,double b)=>Math.Abs(v-Math.Clamp(v,Math.Min(a,b),Math.Max(a,b)));
        double best=13;
        (TreeNode,TreeNode)? result=null;
        foreach(var child in nodes.Values)
            foreach(var key in child.Parents){
                if(!nodes.TryGetValue(key,out var parent) || pt.Y<Y(parent)+20 || pt.Y>Y(child)-20)continue;
                double mid=(Y(child)+Y(parent))/2;
                double d=Math.Min(Math.Max(Math.Abs(pt.Y-mid),Distance(pt.X,X(child),X(parent))),
                    Math.Min(Math.Max(Math.Abs(pt.X-X(parent)),Distance(pt.Y,Y(parent),mid)),
                             Math.Max(Math.Abs(pt.X-X(child)),Distance(pt.Y,mid,Y(child)))));
                // Prefer the continuous vertical line at a T junction.
                if(parent.X==child.X && d<=10)d-=10;
                if(d<best){result=(parent,child);best=d;}
                else if(d==best)result=null; // Never guess at a fork.
            }
        return result;
    }

    static (int X,int Y,string Error) DropPoint(Dictionary<string,TreeNode> nodes,TreeNode moving,
        int x,int y,int maxY,bool snap)
    {
        x=Math.Clamp(x,17,237);y=Math.Clamp(y,24,maxY);
        var others=nodes.Values.Where(n=>n.Key!=moving.Key && n.Y>=24).ToArray();
        int low=moving.Parents.Where(nodes.ContainsKey).Select(k=>nodes[k].Y+78).DefaultIfEmpty(24).Max();
        int high=others.Where(n=>n.Parents.Contains(moving.Key)).Select(n=>n.Y-78).DefaultIfEmpty(maxY).Min();
        if(snap){
            int Align(int value,IEnumerable<int> anchors,int radius){
                var candidates=anchors.Where(a=>Math.Abs(a-value)<=radius).ToArray();
                if(candidates.Length==0)return value;
                int distance=candidates.Min(a=>Math.Abs(a-value));
                // Auto-placed nodes can be a few units off the main row or column.
                return candidates.Where(a=>Math.Abs(a-value)<=distance+4).GroupBy(a=>a)
                    .OrderByDescending(g=>g.Count()).ThenBy(g=>Math.Abs(g.Key-value)).First().Key;
            }
            x=Align(x,others.Select(n=>n.X).Concat([17,127,237]).Where(v=>v>=17),26);
            y=Align(y,others.Select(n=>n.Y).Prepend(24).Where(v=>v>=low && v<=high),36);
            if(low<=high && y>=low-36 && y<=high+36)y=Math.Clamp(y,low,high);
            if(others.Length>0 && y>others.Max(n=>n.Y))
                y=Align(y,others.Select(n=>n.Y+88).Where(v=>v<=maxY && v>=low && v<=high),32);
        }
        if(y<low || y>high)return (x,y,"Place this skill below the skills it requires and above those that need it.");
        if(others.Any(n=>Math.Abs(n.X-x)<60 && Math.Abs(n.Y-y)<78))
            return (x,y,"Too close to another skill.");
        return (x,y,"");
    }

    void TreeForm()
    {
        string job=selected;
        var nodes=TreeNodes(job);
        var spec=Specialization(job);
        var local=doc["skillTrees"]?[job]?.AsObject();
        var heading=Heading((spec?["displayName"]?.ToString()??JobTitle(job))+" tree",Btn("+ New skill",AddSkill,true),Btn("Reset tree edits",()=>{
            if(local==null || !Confirm("Clear this pack’s tree edits for "+TreeLabel(job)+"? Skills stay in the pack."))return;
            doc["skillTrees"]!.AsObject().Remove(job);
            if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
            Changed();Draw(false);
        }));
        var treeBar=TreeSwitches(job);
        if(spec!=null)SpecializationSettings(spec,nodes.Count==0,heading);
        if(nodes.Count==0){
            Library(Card("Add the first skill from the library or choose New skill"),job,nodes,null);
            return;
        }
        if(!nodes.ContainsKey(treeFocus))treeFocus=nodes.Keys.First();
        var current=nodes[treeFocus];
        void Change(Action<JsonObject> action)=>Edit(current,action);
        void Edit(TreeNode target,Action<JsonObject> action){
            if(OwnedElsewhere(job,target.Key))
                throw new InvalidOperationException("Another pack controls this placement. Open that pack to edit its requirements.");
            var previous=doc["skillTrees"]?.DeepClone();
            var trees=(doc["skillTrees"]??=new JsonObject()).AsObject();
            var edits=(trees[job]??=new JsonObject()).AsObject();
            var record=(edits[target.Key]??=new JsonObject()).AsObject();
            try{
                action(record);
                var conflict=RedundantLinks(TreeNodes(job)).Except(RedundantLinks(nodes)).FirstOrDefault();
                if(conflict!=null)throw new InvalidOperationException(conflict);
            }catch(Exception ex){
                if(previous==null)doc.Remove("skillTrees");else doc["skillTrees"]=previous;
                Draw(false);Message(ex.Message,true);return;
            }
            treeFocus=target.Key;
            if(record.Count==0 && !target.Key.StartsWith("a"))edits.Remove(target.Key);
            if(edits.Count==0)trees.Remove(job);
            if(trees.Count==0)doc.Remove("skillTrees");
            Changed();Draw(false);
        }
        var layout=new DockPanel{Margin=new Thickness(0,10,0,0)};
        Form.Children.Add(layout);
        int maxY=(int)catalog["treeMaxY"]!;
        var board=new Canvas{Width=390,Height=maxY+70,Background=ThemeBrush("SurfaceBrush"),ClipToBounds=true,
            HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Top};
        var viewport=new ScrollViewer{Content=board,HorizontalScrollBarVisibility=ScrollBarVisibility.Auto,
            VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Background=board.Background};
        var panel=new StackPanel{Margin=new Thickness(16,12,12,16)};
        var inspector=new ScrollViewer{Content=panel,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,
            Background=ThemeBrush("PanelBrush"),Margin=new Thickness(10,0,0,0)};
        DockPanel.SetDock(inspector,Dock.Right);
        layout.Children.Add(inspector);layout.Children.Add(viewport);
        void SizeLayout(){
            layout.Height=Math.Clamp(Scroll.ViewportHeight-(spec==null?120:202),305,1300);
            inspector.Width=Math.Clamp(layout.ActualWidth*.38,282,420);
        }
        SizeLayout();
        layout.SizeChanged+=(_,_)=>SizeLayout();
        layout.Loaded+=(_,_)=>SizeLayout();
        double X(TreeNode n)=>61+(n.X-17)*1.21;
        double Y(TreeNode n)=>n.Y+17;
        foreach(var n in nodes.Values.OrderBy(n=>n.Key==treeFocus || n.Parents.Contains(treeFocus)))
            foreach(string key in n.Parents)if(nodes.TryGetValue(key,out var p)){
                bool active=n.Key==treeFocus || key==treeFocus;
                double mid=(Y(p)+Y(n))/2;
                board.Children.Add(new Polyline{Stroke=Ink(active?"#ECC48A":"#78979B"),StrokeThickness=active?3:2,
                    IsHitTestVisible=false,Points=new PointCollection{new(X(p),Y(p)),new(X(p),mid),new(X(n),mid),new(X(n),Y(n))}});
            }
        var notice=Text("",13,"#943B26");
        panel.Children.Add(notice);
        var cancel=ConnectionPorts(board,viewport,nodes,X,Y,notice,Edit);
        var ghost=new Border{Width=104,Height=40,CornerRadius=new CornerRadius(5),Opacity=.92,
            IsHitTestVisible=false,Visibility=Visibility.Hidden};
        Panel.SetZIndex(ghost,10);board.Children.Add(ghost);
        (int X,int Y,string Error) Location(TreeNode moving,Point pt)=>DropPoint(nodes,moving,
            (int)Math.Round((pt.X-61)/1.21)+17,(int)Math.Round(pt.Y)-17,maxY,
            !Keyboard.Modifiers.HasFlag(ModifierKeys.Shift));
        (TreeNode Parent,TreeNode Child)? Edge(TreeNode n,Point pt)=>
            Keyboard.Modifiers.HasFlag(ModifierKeys.Shift) || OwnedElsewhere(job,n.Key) ||
            local?[n.Key]?["replace"]!=null?null:PathAt(nodes,n,pt);
        void PlaceNode(TreeNode moving,Point pt,bool drag=false){
            if(drag && Edge(moving,pt) is { } link){
                InsertBefore(job,nodes,link.Child,moving.Key,link.Parent.Key);return;
            }
            var spot=Location(moving,pt);
            if(spot.Error!=""){Message(spot.Error,true);notice.Text=spot.Error;return;}
            if(spot.X==moving.X && spot.Y==moving.Y)return;
            Edit(moving,o=>{o["x"]=spot.X;o["y"]=spot.Y;});
        }
        void Remove(TreeNode target){
            var children=nodes.Values.Where(n=>n.Parents.Contains(target.Key)).Select(n=>n.Name).ToArray();
            string message="Remove "+target.Name+" from "+TreeLabel(job)+"? Other trees keep their skills.";
            if(local?[target.Key]?["replace"]!=null)message+=" The original skill will return.";
            else if(children.Length>0)message+=" Skills that only require this one inherit its requirements. Others lose this link.";
            if(children.Length>0)message+="\nAffected skills: "+string.Join(", ",children);
            if(Confirm(message+"\nSaved characters may be affected."))RemoveTreeSkill(job,nodes,target);
        }
        bool CanRemove(TreeNode target)=>!OwnedElsewhere(job,target.Key) && (target.Key.StartsWith("n") || target.Local);
        ContextMenu Actions(TreeNode node){
            var menu=new ContextMenu();
            void Add(string label,Action action,bool enabled=true){
                var entry=new MenuItem{Header=label,IsEnabled=enabled};
                entry.Click+=(_,_)=>Run(action);
                menu.Items.Add(entry);
            }
            Add("Show details",()=>{treeFocus=node.Key;Draw(false);});
            if(node.Local && Skills.Contains(node.Data)){
                Add("Edit skill",()=>Navigate("Skills",node.Data["id"]!.ToString()));
                Add("Duplicate skill",()=>NewSkill(node.Data));
            }
            Add("Reset placement",()=>Edit(node,o=>o.Clear()),!OwnedElsewhere(job,node.Key));
            Add("Remove from tree",()=>Remove(node),CanRemove(node));
            return menu;
        }
        foreach(var n in nodes.Values){
            bool focus=n.Key==treeFocus;
            var button=Btn(n.Name,()=>{treeFocus=n.Key;Draw(false);},focus);
            button.ToolTip=$"{n.Name} · Level {n.Data["level"]}   ({n.X}, {n.Y})";
            button.ContextMenu=Actions(n);
            button.Padding=new Thickness(4,1,4,1);
            bool narrow=nodes.Values.Any(p=>p!=n && Math.Abs(n.Y-p.Y)<48 && Math.Abs(n.X-p.X)<95);
            button.Margin=new Thickness(0);button.Width=narrow?68:108;button.Height=40;
            button.Content=NodeFace(n,narrow,focus);
            button.BorderBrush=focus?Ink("#ECC48A"):Ink("#607D88");
            if(!focus)button.Background=Ink(n.Key.StartsWith("s")?"#216D67":"#365463");
            Canvas.SetLeft(button,X(n)-button.Width/2);Canvas.SetTop(button,Y(n)-20);
            board.Children.Add(button);
            Point start=default;
            bool dragging=false;
            Point Center(Point pt)=>new(X(n)+pt.X-start.X,Y(n)+pt.Y-start.Y);
            button.PreviewMouseLeftButtonDown+=(_,e)=>{
                cancel();start=e.GetPosition(board);button.Focus();
                e.Handled=true;button.CaptureMouse();
            };
            button.LostMouseCapture+=(_,_)=>{dragging=false;ghost.Visibility=Visibility.Hidden;};
            button.PreviewKeyDown+=(_,e)=>{
                if(e.Key==Key.Escape && button.IsMouseCaptured){button.ReleaseMouseCapture();e.Handled=true;}
            };
            button.PreviewMouseMove+=(_,e)=>{
                if(!button.IsMouseCaptured || e.LeftButton!=MouseButtonState.Pressed)return;
                var pt=e.GetPosition(board);
                if(!dragging && (pt-start).Length<5)return;
                dragging=true;
                double edge=e.GetPosition(viewport).Y;
                double side=e.GetPosition(viewport).X;
                if(side<25)viewport.ScrollToHorizontalOffset(viewport.HorizontalOffset-12);
                if(side>viewport.ActualWidth-25)viewport.ScrollToHorizontalOffset(viewport.HorizontalOffset+12);
                if(edge<25)viewport.ScrollToVerticalOffset(viewport.VerticalOffset-12);
                if(edge>viewport.ActualHeight-25)viewport.ScrollToVerticalOffset(viewport.VerticalOffset+12);
                var spot=Location(n,Center(pt));
                ghost.Visibility=Visibility.Visible;
                if(Edge(n,Center(pt)) is { } insertion){
                    ghost.Background=Ink("#2262A2");
                    ghost.Child=Text(insertion.Parent.Name+" → "+insertion.Child.Name,12,"#FFFFFF",true);
                    Canvas.SetLeft(ghost,Math.Clamp(Center(pt).X-52,0,board.Width-104));
                    Canvas.SetTop(ghost,Center(pt).Y-20);
                    return;
                }
                ghost.Background=Ink(spot.Error==""?"#16735C":"#A13929");
                ghost.Child=Text(spot.Error==""?$"{spot.X}, {spot.Y}":"Unavailable",13,"#FFFFFF",true);
                Canvas.SetLeft(ghost,61+(spot.X-17)*1.21-52);Canvas.SetTop(ghost,spot.Y-3);
            };
            button.PreviewMouseLeftButtonUp+=(_,e)=>{
                if(!button.IsMouseCaptured)return;
                bool drop=dragging;
                var pt=Center(e.GetPosition(board));
                button.ReleaseMouseCapture();e.Handled=true;
                if(drop)Run(()=>PlaceNode(n,pt,true));
                else button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            };
        }
        TreeViewTools(treeBar,viewport,board,job,current,cancel,pt=>PlaceNode(current,pt));
        panel.Children.Add(Text(current.Name,21,"#215951",true));
        var data=current.Data;
        string source=data["source"] is JsonNode origin?JobTitle(origin.ToString()):"Custom";
        panel.Children.Add(Text($"{source}    ·    Level {data["level"]}    ·    {data["maxRank"]} {(data["maxRank"]!.ToString()=="1"?"rank":"ranks")}",13,"#215951",true));
        if(current.Key.StartsWith("s")){
            panel.Children.Add(Text(ClassLabel(data),13,"#215951"));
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
                title+=$" · {data["mana"]} mana · {CooldownText(data["cooldown"])} cooldown";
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
            if(key!="riposte")title+=$" · {data["mana"]} mana · {CooldownText(data["cooldown"])} cooldown";
            panel.Children.Add(Text(title,13));
            string values=$"Power {data["power"]} · +{data["perRank"]} per rank";
            if(data["template"]!.ToString()=="fireRing")
                values+=(key=="chain"?" · Jump distance ":" · Radius ")+data["radius"]+" ft";
            panel.Children.Add(Text(values,13));
        }
        foreach(var effect in data["effects"]?.AsArray()??new JsonArray())
            panel.Children.Add(Text($"{Pretty(effect!["kind"]!.ToString())} · {Pretty(effect["event"]!.ToString())} · {effect["amount"]} (+{effect["growth"]} per rank)",13));
        panel.Children.Add(Field("Requires",PrerequisitePicker(nodes,current,Change)));
        if(current.Parents.Length>1){
            const string any="Any selected skill",all="All selected skills";
            const string mixed="Grouped";
            panel.Children.Add(Field("Unlock rule",Choice([any,all,mixed],current.Groups!=null?mixed:current.All?all:any,
                label=>Run(()=>Change(o=>SetLinks(o,current.Parents,label==all,
                    label==mixed?current.Parents.ToDictionary(k=>k,k=>current.All?0:1):null))))));
            if(current.Groups is { } groups){
                panel.Children.Add(Text("Learn every Required skill and at least one skill from each numbered group.",13));
                int count=Math.Max(current.Parents.Length,groups.Values.DefaultIfEmpty().Max());
                var choices=Enumerable.Range(0,count+1).Select(i=>i==0?"Required":"Any of group "+i).ToArray();
                foreach(string key in current.Parents){
                    var pick=Choice(choices,choices[groups.GetValueOrDefault(key)],value=>Run(()=>Change(o=>{
                        var updated=new Dictionary<string,int>(groups){[key]=Array.IndexOf(choices,value)};
                        SetLinks(o,current.Parents,false,updated);
                    })));
                    pick.Tag=key;
                    panel.Children.Add(Field(nodes.GetValueOrDefault(key)?.Name??key,pick));
                }
            }
        }
        if(current.Parents.Any(k=>!nodes.TryGetValue(k,out var p) || p.Y+78>current.Y))
            notice.Text="Remove unavailable prerequisites or move this skill lower.";
        if(current.Key.StartsWith("s") || current.Key.StartsWith("a")){
            var targets=new Dictionary<string,string>{{"Add as a separate node",""}};
            string replace=local?[current.Key]?["replace"]?.ToString()??"";
            int i=0;
            foreach(var row in InheritedNodes(job)){
                string k="n"+i++;
                if(k==replace || nodes.ContainsKey(k))targets[row![5]!.ToString()+"  ·  "+k]=k;
            }
            if(spec==null)panel.Children.Add(Field("Replace original",Choice(targets.Keys,targets.FirstOrDefault(p=>p.Value==replace).Key??"Add as a separate node",
                name=>Change(o=>{o.Clear();if(targets[name]!="")o["replace"]=targets[name];}))));
            if(current.Local && current.Key.StartsWith("s") && Skills.Contains(current.Data))panel.Children.Add(Btn("Edit skill",()=>Navigate("Skills",Skills.First(s=>"s"+s["slot"]==current.Key)["id"]!.ToString())));
        }
        Library(panel,job,nodes,current);
        var remove=Btn("Remove from tree",()=>Remove(current));
        remove.IsEnabled=CanRemove(current);
        ToolTipService.SetShowOnDisabled(remove,true);
        if(!remove.IsEnabled)remove.ToolTip="Open the pack that owns this skill or placement to remove it.";
        remove.Padding=new Thickness(5,8,5,8);
        var reset=Btn("Reset",()=>Change(o=>o.Clear()));
        reset.ToolTip="Reset this skill’s placement and requirements.";
        Line(panel,reset,remove);
        if(nodes.Count>47)notice.Text="Over capacity. Replace a node or remove a skill from this tree.";
        else if(nodes.Values.Any(n=>n.X<17 || n.Y<24))notice.Text="No free position. Move a node or replace an original.";
        else if(current.Parents.Length>0 && notice.Text=="" && int.TryParse(data["level"]?.ToString(),out int level)){
            int needed=current.Clauses().Max(group=>group.Min(k=>
                int.TryParse(nodes[k].Data["level"]?.ToString(),out int pl)?pl:0));
            if(needed>level)notice.Text=$"The selected prerequisites delay this skill until at least level {needed}.";
        }
        panel.Children.Add(Text(spec==null
            ?"Replacing a skill keeps its position and links. Ranks stay with the original skill."
            :"Class and specialization trees share a limit of 47 spells.",13));

        foreach(var k in local?.Select(p=>p.Key).Where(k=>!nodes.ContainsKey(k) && local[k]?["removed"]==null).ToArray()??[])
            panel.Children.Add(Btn("Clear unused edit "+k,()=>{
                local!.Remove(k);
                if(local.Count==0)doc["skillTrees"]!.AsObject().Remove(job);
                if(doc["skillTrees"]!.AsObject().Count==0)doc.Remove("skillTrees");
                Changed();Draw(false);
            }));
    }
}
