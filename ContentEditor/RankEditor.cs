using System;
using System.Data;
using System.Linq;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;

namespace RebornEditor;

public partial class Editor
{
    // Edit a private copy. A successful Apply is a single undo step.
    void RankEditor(JsonObject skill,Action<FrameworkElement>? inspect=null)
    {
        var draft=skill.DeepClone().AsObject();
        var rules=draft["progression"]?.AsObject()??new JsonObject();
        if(draft["progression"]==null)draft["progression"]=rules;
        int ranks=(int)draft["maxRank"]!;
        int caster=Math.Clamp((int)draft["level"]!,1,60);
        string Request()=>new JsonObject {["skill"]=draft.DeepClone(),["caster"]=caster}.ToJsonString();
        var preview=Pack.Compiler("ranks",Request());
        int donor=draft["template"]!.ToString() switch{
            "native"=>(int)draft["native"]!, "heal"=>55,"fireWeapons"=>13,"diseaseBolt"=>4,"riposte"=>9,"fireRing"=>95,_=>0
        };
        var original=OriginalSkills().FirstOrDefault(v=>(int)v[1]! ==1 && (int)v[0]! ==donor);
        string nativeDetails=original?[6]?["description"]?.ToString()??"";
        if(nativeDetails.Length==0)nativeDetails="Original details from the game";
        var fields=preview["fields"]!.AsObject();
        var keys=fields.Select(p=>p.Key).Union(rules.Select(p=>p.Key)).ToArray();
        var win=new Window{Title="Rank progression   /   "+skill["displayName"],
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Width=Math.Min(1000,SystemParameters.WorkArea.Width-24),
            Height=Math.Min(860,SystemParameters.WorkArea.Height-24),Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush"),
            Resources=this.Resources,FontFamily=this.FontFamily,FontSize=14};
        var root=new DockPanel{Margin=new Thickness(22,16,22,16),Background=win.Background};
        win.Content=root;
        var body=new StackPanel();
        var foot=new DockPanel{Margin=new Thickness(0,12,0,0)};
        DockPanel.SetDock(foot,Dock.Bottom);root.Children.Add(foot);
        root.Children.Add(new ScrollViewer{Content=body,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});
        var message=Text("",13,"#A33924",true);
        var buttons=new StackPanel{Orientation=Orientation.Horizontal};
        DockPanel.SetDock(buttons,Dock.Right);foot.Children.Add(buttons);foot.Children.Add(message);
        buttons.Children.Add(Btn("Cancel",()=>win.Close()));
        var apply=Btn("Apply changes",()=>{
            foreach(string name in new[]{"description","rankDescription","progression"}){
                if(draft[name] is null || (name=="progression" && rules.Count==0))skill.Remove(name);
                else skill[name]=draft[name]!.DeepClone();
            }
            Changed();win.Close();Refresh(false);
        },true);
        buttons.Children.Add(apply);
        void Header(string title){
            var block=Text(title,19,"#215951",true);
            block.Margin=new Thickness(0,12,0,2);body.Children.Add(block);
        }
        string Label(string k){
            if(fields[k]==null)return "Unavailable · "+k;
            if(k.StartsWith("effect"))return Pretty(draft["effects"]![int.Parse(k[6..])-1]!["kind"]!.ToString())+" · "+k;
            if(k.StartsWith("stat")){
                int index=int.Parse(k[4..]);
                return "Column "+(index+1)+ColumnMeaning((int)draft["native"]!,index);
            }
            string key=k.TrimEnd('2');
            var label=key switch{
                "enchant"=>"Enchanted weapon %","seconds"=>"Lifetime (seconds, 0 = unlimited)",
                "health"=>"Health %","guard"=>"Damage reduction %","damage"=>"Damage %",
                "size"=>"Size %","limit"=>"Active limit","count"=>"Summons per cast",
                "level"=>"Creature level","cooldown"=>"Cooldown (ticks)","duration"=>"Duration (ticks)",
                "chance"=>"Trigger %","drain"=>"Drain %",_=>Pretty(key)};
            return k.EndsWith("2")?"Group 2 · "+label:label;
        }
        Header("Progression");
        if(draft["template"]?.ToString()=="native" && draft["companions"]==null)
            body.Children.Add(Text("To include an original action property, enable its column in the skill form first. The mana cost has its own control.",13));
        body.Children.Add(Text("Choose a property to override. Original uses the main skill form. A star marks an override. A caster offset of zero matches the caster level.",13));
        int selectedRule=Array.FindIndex(keys,rules.ContainsKey);
        var property=new ComboBox{ItemsSource=keys.Select(Label).ToArray(),SelectedIndex=Math.Max(0,selectedRule)};
        var mode=new ComboBox();
        var inputs=new StackPanel();
        Line(body,Field("Property",property),Field("Progression",mode));
        body.Children.Add(inputs);
        int version=0;
        var timer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(190)};
        string[] modes=["original","fixed","linear","table","caster"];
        bool loading=false;
        var defaults=Btn("Reset all overrides",()=>{rules.Clear();SelectProperty();Schedule();});
        defaults.HorizontalAlignment=HorizontalAlignment.Left;
        body.Children.Add(defaults);
        Header("Descriptions");
        var details=new TextBox{Text=draft["description"]?.ToString()??"",MaxLength=144,TextWrapping=TextWrapping.Wrap};
        var rankText=new TextBox{Text=draft["rankDescription"]?.ToString()??"",MaxLength=144,TextWrapping=TextWrapping.Wrap};
        var variables=preview["tokens"]!.AsArray().Select(t=>t!.ToString()).ToArray();
        var token=Choice(variables.Select(k=>"{"+k+"}"+(fields[k]!=null?"  "+Label(k):"")),"{rank}");
        void Insert(TextBox target){
            if(token.SelectedIndex<0)return;
            var val="{"+variables[token.SelectedIndex]+"}";
            if(target.Text.Length-target.SelectionLength+val.Length>144)return;
            int pos=target.SelectionStart;
            target.SelectedText=val;target.Focus();target.CaretIndex=pos+val.Length;
        }
        Line(body,Field("Insert a variable",token),Btn("Insert into details",()=>Insert(details)),Btn("Insert into rank text",()=>Insert(rankText)));
        Line(body,Field("Details · blank for automatic",details),Field("Rank text · blank for automatic",rankText));
        Header("Preview");
        var slider=new Slider{Minimum=1,Maximum=ranks,Value=1,IsSnapToTickEnabled=true,TickFrequency=1};
        var casterBox=new TextBox{Text=caster.ToString()};
        Line(body,Field("Skill rank",slider),Field("Preview caster level · 1–60",casterBox));
        var graph=new RankGraph(false);
        body.Children.Add(graph);
        var current=Text("",15,"#215951",true);
        var next=Text("",14);
        var description=Text("",14);
        foreach(var block in new[]{description,current,next}){block.Margin=new Thickness(0,6,0,0);body.Children.Add(block);}
        var table=new DataGrid{Height=216,IsReadOnly=true,CanUserAddRows=false,AutoGenerateColumns=true,
            HeadersVisibility=DataGridHeadersVisibility.Column,Margin=new Thickness(0,10,0,0),CanUserSortColumns=false,
            AlternatingRowBackground=ThemeBrush("PanelBrush"),GridLinesVisibility=DataGridGridLinesVisibility.Horizontal};
        body.Children.Add(table);
        void Render(){
            var rows=preview["rows"]!.AsArray();
            int index=(int)slider.Value-1;
            if(property.SelectedIndex>=0 && keys[property.SelectedIndex] is string field && fields[field]!=null)
                graph.Plot(Label(field),rows.Select(row=>(long)(int)row![field]!).ToArray(),index+1);
            else graph.Visibility=Visibility.Collapsed;
            string Format(string key,int i,string fallback){
                var pattern=preview[key]?.ToString();
                return string.IsNullOrEmpty(pattern)?fallback:Regex.Replace(pattern,@"\{([A-Za-z0-9]+)\}",m=>rows[i]![m.Groups[1].Value]?.ToString()??"?");
            }
            description.Text=Format("details",index,nativeDetails);
            string NativeSummary(int i){
                string text=original==null?"Original in-game rank text":original[5]+" · original formula";
                if(rows[i]?["power"] is JsonNode power)text+=" · Power "+power;
                if(rows[i]?["mana"] is JsonNode mana)text+=" · Mana "+mana;
                if(rows[i]?["cooldown"] is JsonNode time)text+=" · Cooldown "+CooldownText(time);
                return text;
            }
            current.Text=$"Rank {index+1}   "+Format("line",index,NativeSummary(index));
            next.Text=index+1==ranks?"Maximum rank":$"Next rank   "+Format("line",index+1,NativeSummary(index+1));
            table.SelectedIndex=index;
            if(table.SelectedItem!=null)table.ScrollIntoView(table.SelectedItem);
        }
        void Fill(){
            var data=new DataTable();
            data.Columns.Add("Rank",typeof(int));
            foreach(var f in fields)data.Columns.Add(Label(f.Key),typeof(int));
            foreach(var row in preview["rows"]!.AsArray())
                data.Rows.Add(new object[]{(int)row!["rank"]!}.Concat(fields.Select(f=>(object)(int)row[f.Key]!)).ToArray());
            table.ItemsSource=data.DefaultView;
            var selected=property.SelectedIndex;
            loading=true;
            property.ItemsSource=keys.Select(k=>(rules.ContainsKey(k)?"* ":"")+Label(k)).ToArray();
            property.SelectedIndex=selected;
            loading=false;
            message.Text=preview["problem"]?.ToString()??"";
            apply.IsEnabled=message.Text=="";
            Render();
        }
        void Schedule(){
            version++;apply.IsEnabled=false;message.Text="Checking progression…";timer.Stop();timer.Start();
        }
        timer.Tick+=async (_,_)=>{
            timer.Stop();int id=version;
            try{
                if(!int.TryParse(casterBox.Text,out caster) || caster<1 || caster>60)throw new ArgumentException("Caster level must be 1–60.");
                string input=Request();
                var result=await Task.Run(()=>Pack.Compiler("ranks",input));
                if(id==version){preview=result;Fill();}
            }catch(Exception ex){if(id==version){message.Text=ex.Message;apply.IsEnabled=false;}}
        };
        win.Closed+=(_,_)=>{timer.Stop();version++;};
        void BindText(TextBox box,string key){
            box.TextChanged+=(_,_)=>{
                if(box.Text.Length==0)draft.Remove(key);else draft[key]=box.Text;
                Schedule();
            };
        }
        BindText(details,"description");BindText(rankText,"rankDescription");
        casterBox.TextChanged+=(_,_)=>Schedule();slider.ValueChanged+=(_,_)=>Render();
        void ShowRule(){
            inputs.Children.Clear();
            if(property.SelectedIndex<0)return;
            string k=keys[property.SelectedIndex];
            if(fields[k]==null){
                inputs.Children.Add(Btn("Remove unavailable override",()=>{rules.Remove(k);Schedule();}));
                return;
            }
            var bounds=fields[k]!.AsArray();
            inputs.Children.Add(Text($"Allowed range   {bounds[0]} – {bounds[1]}",12));
            if(rules[k] is not JsonObject rule)return;
            FrameworkElement Input(string key,string label){
                var box=new TextBox{Text=rule[key]?.ToString()??""};
                box.TextChanged+=(_,_)=>{if(int.TryParse(box.Text,out int n))rule[key]=n;else rule[key]=box.Text;Schedule();};
                return Field(label,box);
            }
            switch(rule["mode"]!.ToString()){
                case "fixed":Line(inputs,Input("base","Value"));break;
                case "linear":Line(inputs,Input("base","Rank 1"),Input("growth","Change per rank"),Input("cap","Maximum"));break;
                case "caster":Line(inputs,Input("offset","Caster level offset · 0 to match"),Input("cap","Maximum level"));break;
                case "table":
                    var values=rule["values"]!.AsArray();
                    var grid=new System.Windows.Controls.Primitives.UniformGrid{Columns=Math.Min(ranks,10)};
                    for(int i=0;i<ranks;i++){
                        int j=i;var box=new TextBox{Text=i<values.Count?values[i]?.ToString()??"":""};
                        box.TextChanged+=(_,_)=>{
                            while(values.Count<ranks)values.Add(null);
                            while(values.Count>ranks)values.RemoveAt(values.Count-1);
                            if(int.TryParse(box.Text,out int n))values[j]=n;else values[j]=box.Text;Schedule();
                        };
                        grid.Children.Add(Field("Rank "+(i+1),box));
                    }
                    inputs.Children.Add(grid);break;
            }
        }
        void SelectProperty(){
            if(property.SelectedIndex<0){mode.IsEnabled=false;return;}
            loading=true;
            string k=keys[property.SelectedIndex];
            mode.ItemsSource=new[]{"Original","Fixed","Linear with cap","Per-rank values","Caster level + offset"}.Take(k is "level" or "level2"?5:4).ToArray();
            mode.SelectedIndex=Array.IndexOf(modes,rules[k]?["mode"]?.ToString()??"original");
            mode.IsEnabled=fields[k]!=null;loading=false;ShowRule();
        }
        property.SelectionChanged+=(_,_)=>{if(!loading){SelectProperty();Render();}};
        mode.SelectionChanged+=(_,_)=>{
            if(loading || mode.SelectedIndex<0 || property.SelectedIndex<0)return;
            string k=keys[property.SelectedIndex],m=modes[mode.SelectedIndex];
            var rows=preview["rows"]!.AsArray();
            int first=(int)rows[0]![k]!,cap=(int)fields[k]![1]!;
            if(m=="original")rules.Remove(k);
            else{
                var rule=new JsonObject{["mode"]=m};
                if(m=="table")rule["values"]=new JsonArray(rows.Select(x=>x![k]!.DeepClone()).ToArray());
                else if(m=="caster"){rule["offset"]=0;rule["cap"]=cap;}
                else{
                    rule["base"]=first;
                    if(m=="linear"){rule["growth"]=ranks>1?(int)rows[1]![k]!-first:0;rule["cap"]=cap;}
                }
                rules[k]=rule;
            }
            ShowRule();Schedule();
        };
        SelectProperty();Fill();
        if(inspect!=null){
            slider.Value=Math.Min(2,ranks);
            inspect(root);
            return;
        }
        win.Owner=this;
        win.ShowDialog();
    }
}
