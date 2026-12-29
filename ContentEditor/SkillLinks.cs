using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Shapes;

namespace RebornEditor;

public partial class Editor
{
    static Dictionary<string,int>? ReadGroups(JsonNode? edit)=>edit?["groups"] is JsonObject groups
        ?groups.ToDictionary(p=>p.Key,p=>p.Value!.GetValue<int>()):null;

    static void SetLinks(JsonObject edit,IEnumerable<string> keys,bool all,Dictionary<string,int>? groups=null)
    {
        var ids=keys.Distinct().ToArray();
        edit.Remove("match");edit.Remove("groups");
        if(ids.Length<2)edit["parent"]=ids.FirstOrDefault()??"";
        else{
            edit["parent"]=new JsonArray(ids.Select(k=>(JsonNode)JsonValue.Create(k)!).ToArray());
            edit["match"]=groups!=null?"grouped":all?"all":"any";
            if(groups!=null){
                var selected=new JsonObject();
                foreach(var id in ids)if(groups.GetValueOrDefault(id)>0)selected[id]=groups[id];
                edit["groups"]=selected;
            }
        }
    }

    static string[] ExplicitLinks(JsonNode? edit)=>edit?["parent"] switch{
        JsonArray list=>list.Select(v=>v!.ToString()).ToArray(),
        JsonValue id=>[id.ToString()],_=>[]
    };

    static void RemoveReferences(JsonObject edits,string key,string fallback,JsonNode? removed=null)
    {
        foreach(var (_,entry) in edits){
            var links=ExplicitLinks(entry);
            if(!links.Contains(key))continue;
            if(links.Length==1 && fallback=="" && removed?["parent"] is JsonArray)
                SetLinks(entry!.AsObject(),ExplicitLinks(removed),removed["match"]?.ToString()=="all",ReadGroups(removed));
            else{
                var groups=ReadGroups(entry);
                if(groups!=null && groups.Remove(key,out int g) && fallback!="" && !links.Contains(fallback))
                    groups[fallback]=g;
                SetLinks(entry!.AsObject(),links.Select(k=>k==key?fallback:k).Where(k=>k!=""),
                    entry["match"]?.ToString()=="all",groups);
            }
        }
    }

    // Each clause contributes only the ancestors shared by all of its alternatives.
    static Dictionary<string,HashSet<string>> Inherited(Dictionary<string,TreeNode> nodes)
    {
        var known=new Dictionary<string,HashSet<string>>();
        foreach(var node in nodes.Values.OrderBy(n=>n.Y)){
            var inherited=new HashSet<string>();
            foreach(var clause in node.Clauses()){
                HashSet<string>? shared=null;
                foreach(var key in clause){
                    var path=new HashSet<string>(known.GetValueOrDefault(key)??[]){key};
                    if(shared==null)shared=path;else shared.IntersectWith(path);
                }
                if(shared!=null)inherited.UnionWith(shared);
            }
            known[node.Key]=inherited;
        }
        return known;
    }

    static IEnumerable<string> RedundantLinks(Dictionary<string,TreeNode> nodes)
    {
        var known=Inherited(nodes);
        foreach(var child in nodes.Values)
            foreach(var parent in child.Parents)
                foreach(var key in child.Parents)
                    if(known.TryGetValue(parent,out var path) && path.Contains(key) && nodes.ContainsKey(key))
                        yield return $"{child.Name} already requires {nodes[key].Name} through {nodes[parent].Name}. Remove the extra link.";
    }

    Button PrerequisitePicker(Dictionary<string,TreeNode> nodes,TreeNode current,Action<Action<JsonObject>> change)
    {
        var menu=DropdownSearch.Menu();
        var button=Btn("",()=>menu.IsOpen=true);
        menu.PlacementTarget=button;button.ContextMenu=menu;
        string Title(string k)=>nodes.TryGetValue(k,out var n)?n.Name:"Missing "+k;
        var names=current.Parents.Select(Title).ToArray();
        string label=names.Length switch{
            0=>"No prerequisite",1=>names[0],_=>(current.All?"All of ":"Any of ")+string.Join(", ",names)
        };
        if(current.Groups!=null)label=string.Join(" AND ",current.Clauses().Select(clause=>
            clause.Count()==1?Title(clause.First()):"("+string.Join(" OR ",clause.Select(Title))+")"));
        button.Content=Text(label+"   ▾",13);button.ToolTip=label;
        var clear=new MenuItem{Header="No prerequisite",IsCheckable=true,StaysOpenOnClick=true};
        menu.Items.Add(clear);menu.Items.Add(new Separator());
        var flags=new Dictionary<string,MenuItem>();
        var known=Inherited(nodes);
        void Refresh(){
            var selected=flags.Where(p=>p.Value.IsChecked).Select(p=>p.Key).ToArray();
            clear.IsChecked=selected.Length==0;
            foreach(var (key,flag) in flags){
                var other=selected.FirstOrDefault(k=>known.GetValueOrDefault(k)?.Contains(key)==true ||
                    known.GetValueOrDefault(key)?.Contains(k)==true);
                flag.IsEnabled=flag.IsChecked || other==null;
                ToolTipService.SetShowOnDisabled(flag,true);
                flag.ToolTip=flag.IsEnabled?null:"Already on the same requirement path as "+Title(other!);
            }
        }
        foreach(var key in nodes.Values.Where(n=>n.Y+78<=current.Y).OrderBy(n=>n.Y).ThenBy(n=>n.X)
                    .Select(n=>n.Key).Union(current.Parents)){
            var flag=new MenuItem{Header=Title(key)+"  ·  "+key,Tag=key,IsCheckable=true,StaysOpenOnClick=true};
            flags.Add(key,flag);menu.Items.Add(flag);
            flag.Click+=(_,_)=>Refresh();
        }
        clear.Click+=(_,_)=>{
            foreach(var f in flags.Values)f.IsChecked=false;
            Refresh();
        };
        void Reset(){
            clear.IsChecked=names.Length==0;
            foreach(var (key,f) in flags)f.IsChecked=current.Parents.Contains(key);
            Refresh();
        }
        Reset();menu.Opened+=(_,_)=>Reset();
        menu.Closed+=(_,_)=>Run(()=>{
            var keys=flags.Where(f=>f.Value.IsChecked).Select(f=>f.Key).ToArray();
            if(!current.Parents.ToHashSet().SetEquals(keys))
                change(edit=>SetLinks(edit,keys,current.All,current.Groups));
        });
        return button;
    }

    Func<bool> ConnectionPorts(Canvas board,ScrollViewer viewport,Dictionary<string,TreeNode> nodes,
        Func<TreeNode,double> x,Func<TreeNode,double> y,TextBlock notice,Action<TreeNode,Action<JsonObject>> edit)
    {
        TreeNode? source=null;
        var trace=new Polyline{Stroke=Ink("#ECC48A"),StrokeThickness=2,IsHitTestVisible=false};
        board.Children.Add(trace);
        var inputs=new Dictionary<Button,TreeNode>();
        var ports=new Dictionary<Button,TreeNode>();
        void Reveal(Point? pointer=null){
            foreach(var (port,node) in ports){
                bool visible=node.Key==treeFocus || port.IsKeyboardFocusWithin ||
                    (pointer is Point pt && Math.Abs(pt.X-x(node))<52 && Math.Abs(pt.Y-y(node))<=37) ||
                    (source!=null && (node==source || inputs.ContainsKey(port) && node.Y>=source.Y+78));
                port.Opacity=visible?1:0;
                port.IsHitTestVisible=visible;
            }
        }
        bool Cancel(){
            if(source==null)return false;
            source=null;Reveal();trace.Points.Clear();notice.Text="";
            foreach(var input in inputs.Keys)input.Background=Ink("#43636B");
            return true;
        }
        void Connect(TreeNode target){
            if(source==null){notice.Text="Start with OUT on the required skill.";return;}
            if(source.Y+78>target.Y){notice.Text="Choose a skill at least one row below "+source.Name+".";return;}
            string key=source.Key;
            if(target.Parents.Contains(key)){
                Cancel();notice.Text="Already connected. Uncheck the skill under Requires to disconnect it.";return;
            }
            Cancel();
            edit(target,o=>SetLinks(o,target.Parents.Append(key),target.All,target.Groups));
        }
        foreach(var n in nodes.Values){
            Button Port(string name,double top){
                var port=new Button{Content=name,Tag=n.Key,Width=36,Height=16,MinHeight=0,MinWidth=0,
                    FontSize=10,FontWeight=FontWeights.Bold,Padding=new Thickness(0),Margin=new Thickness(0),
                    Background=Ink(name=="IN"?"#43636B":"#226F68"),Foreground=Brushes.White,
                    BorderThickness=new Thickness(0),Cursor=Cursors.Hand,ToolTip=n.Name+" · "+name};
                Canvas.SetLeft(port,x(n)-18);Canvas.SetTop(port,top);
                port.Opacity=n.Key==treeFocus?1:0;
                port.IsHitTestVisible=n.Key==treeFocus;
                port.IsKeyboardFocusWithinChanged+=(_,_)=>{if(port.IsKeyboardFocusWithin)port.Opacity=1;};
                ports[port]=n;board.Children.Add(port);return port;
            }
            var input=Port("IN",y(n)-36);inputs.Add(input,n);
            input.Click+=(_,_)=>Run(()=>Connect(n));
            var output=Port("OUT",y(n)+20);
            void Start(){
                Cancel();source=n;Reveal();
                notice.Text="Choose IN below "+n.Name+". Click empty space to cancel.";
                foreach(var (port,target) in inputs)
                    port.Background=Ink(target.Y>=n.Y+78?"#247B67":"#38454B");
            }
            output.Click+=(_,_)=>{if(source==n)Cancel();else Start();};
            output.PreviewMouseLeftButtonDown+=(_,e)=>{
                e.Handled=true;
                if(source==n){Cancel();return;}
                Start();output.Focus();output.CaptureMouse();
            };
            output.PreviewMouseLeftButtonUp+=(_,e)=>{
                if(!output.IsMouseCaptured)return;
                e.Handled=true;output.ReleaseMouseCapture();
                foreach(var (port,target) in inputs)
                    if(new Rect(port.RenderSize).Contains(e.GetPosition(port))){
                        Run(()=>Connect(target));break;
                    }
            };
        }
        board.PreviewKeyDown+=(_,e)=>{if(e.Key==Key.Escape && Cancel())e.Handled=true;};
        board.MouseLeave+=(_,_)=>Reveal();
        board.PreviewMouseMove+=(_,e)=>{
            var point=e.GetPosition(board);
            Reveal(point);
            if(source==null)return;
            double start=y(source)+36,mid=(start+point.Y)/2;
            trace.Points=new PointCollection{new(x(source),start),new(x(source),mid),new(point.X,mid),point};
            if(e.LeftButton==MouseButtonState.Pressed){
                double at=e.GetPosition(viewport).Y;
                if(at<20)viewport.ScrollToVerticalOffset(viewport.VerticalOffset-12);
                if(at>viewport.ActualHeight-20)viewport.ScrollToVerticalOffset(viewport.VerticalOffset+12);
            }
        };
        return Cancel;
    }
}
