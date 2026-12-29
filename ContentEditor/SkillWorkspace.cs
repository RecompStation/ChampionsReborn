using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    enum SkillPage { Basics, Power, Effects, Art, Advanced }
    SkillPage skillPage;
    string shownSkill="";
    readonly Dictionary<int,SkillPage> skillPages=new();
    const int UpdatesPerSecond=60;

    // Keep the compiler's whole-update precision and the user's local decimal separator.
    static string CooldownText(JsonNode? value) =>
        int.TryParse(value?.ToString(),out int ticks)?$"{ticks/(double)UpdatesPerSecond:0.###} s":"—";

    FrameworkElement Cooldown(JsonObject skill)
    {
        var box=new TextBox{Text=int.TryParse(skill["cooldown"]?.ToString(),out int old)
            ?(old/(double)UpdatesPerSecond).ToString("0.###"):skill["cooldown"]?.ToString()??""};
        box.ToolTip="0–60 seconds, rounded to the nearest game update (1/60 s).";
        box.TextChanged+=(_,_)=>{
            if(decimal.TryParse(box.Text,System.Globalization.NumberStyles.AllowDecimalPoint,
                System.Globalization.CultureInfo.CurrentCulture,out decimal seconds) && seconds>=0 && seconds<=60){
                skill["cooldown"]=(int)Math.Round(seconds*UpdatesPerSecond,MidpointRounding.AwayFromZero);
                box.ClearValue(Control.BorderBrushProperty);
            }else{
                skill["cooldown"]=box.Text;
                box.BorderBrush=Ink("#D86348");
            }
            Changed();
        };
        box.LostKeyboardFocus+=(_,_)=>{
            if(skill["cooldown"] is JsonValue value && value.TryGetValue<int>(out int ticks) && ticks>=0 && ticks<=3600)
                box.Text=(ticks/(double)UpdatesPerSecond).ToString("0.###");
        };
        return Field("Cooldown (seconds)",box);
    }

    void Section(SkillPage key)=>skillPages[Form.Children.Count]=key;
    void FinishSkillSections()
    {
        var skill=Skills.Single(s=>s["id"]!.ToString()==selected);
        var hint=(TextBlock)Form.Children[skillPages.Keys.Min()-1];
        foreach(var card in Form.Children.OfType<Border>())
            card.AddHandler(TextBox.TextChangedEvent,new TextChangedEventHandler((_,_)=>hint.Text=DescribeSkill(skill)));
        var panels=new Dictionary<UIElement,SkillPage>();
        var group=SkillPage.Basics;
        for(int i=skillPages.Keys.Min();i<Form.Children.Count;i++){
            if(skillPages.TryGetValue(i,out var key))group=key;
            panels[Form.Children[i]]=group;
        }
        var tabs=new WrapPanel{Margin=new Thickness(0,10,0,0)};
        Form.Children.Insert(skillPages.Keys.Min(),tabs);
        if(!panels.ContainsValue(skillPage))skillPage=SkillPage.Basics;
        void SelectPage(SkillPage key){
            skillPage=key;
            foreach(var pair in panels)pair.Key.Visibility=pair.Value==key?Visibility.Visible:Visibility.Collapsed;
            foreach(Button tab in tabs.Children){
                var active=(SkillPage)tab.Tag==key;
                tab.SetResourceReference(Control.BorderBrushProperty,active?"AccentBrush":"BorderBrush");
                tab.SetResourceReference(Control.ForegroundProperty,active?"AccentBrush":"TextBrush");
                tab.SetResourceReference(Control.BackgroundProperty,active?"PanelBrush":"SurfaceBrush");
                tab.FontWeight=active?FontWeights.Bold:FontWeights.Normal;
            }
        }
        foreach(var key in Enum.GetValues<SkillPage>().Where(panels.ContainsValue)){
            string name=key switch{SkillPage.Power=>"Power & ranks",SkillPage.Art=>"Art & sound",_=>key.ToString()};
            var tab=Btn(name,()=>{SelectPage(key);Scroll.ScrollToTop();});
            tab.Tag=key;tab.Padding=new Thickness(10,6,10,6);
            tab.Margin=new Thickness(0,2,5,2);
            tabs.Children.Add(tab);
        }
        SelectPage(skillPage);
    }

    // Both the quick preview and the detailed rank editor share the same chart.
    // The latter always receives evaluated values from the content compiler.
    sealed class RankGraph : StackPanel
    {
        readonly TextBlock caption=Text("",14,"#215951",true);
        readonly UniformGrid bars=new(){Rows=1,Height=80,Margin=new Thickness(0,10,0,6)};
        readonly Slider slider=new(){Minimum=1,Maximum=1,TickFrequency=1,IsSnapToTickEnabled=true};
        string[] labels=[];
        public RankGraph(bool interactive=true)
        {
            Margin=new Thickness(0,14,6,6);
            Children.Add(caption);Children.Add(bars);
            if(interactive){
                Children.Add(slider);
                slider.ValueChanged+=(_,_)=>Highlight((int)slider.Value);
            }
        }
        void Highlight(int rank)
        {
            if(rank<1 || rank>labels.Length)return;
            caption.Text=labels[rank-1];
            int i=0;
            foreach(Border bar in bars.Children){
                bool active=++i==rank;
                bar.Opacity=active?1:.56;
                bar.SetResourceReference(Border.BackgroundProperty,active?"AccentBrush":"MutedBrush");
            }
        }
        public void Plot(string name,long[] values,int? selectedRank=null)
        {
            bars.Children.Clear();
            labels=values.Select((v,i)=>$"Rank {i+1} of {values.Length}   ·   {name}  {v}").ToArray();
            Visibility=values.Length>0?Visibility.Visible:Visibility.Collapsed;
            if(values.Length==0)return;
            var max=Math.Max(1,values.Max());
            for(int i=0;i<values.Length;i++){
                int rank=i+1;
                var bar=new Border{Margin=new Thickness(2,0,2,0),CornerRadius=new CornerRadius(3,3,0,0),
                    ToolTip=labels[i],Height=Math.Max(3,bars.Height*values[i]/max),VerticalAlignment=VerticalAlignment.Bottom};
                if(selectedRank==null)bar.MouseLeftButtonDown+=(_,_)=>slider.Value=rank;
                bars.Children.Add(bar);
            }
            slider.Maximum=values.Length;
            slider.Visibility=values.Length>1?Visibility.Visible:Visibility.Collapsed;
            Highlight(selectedRank??(int)slider.Value);
        }
    }
}
