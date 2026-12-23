using System;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Media;
using System.Windows.Threading;

namespace RebornEditor;

// Schematic preview. It never runs the guest simulation or spends a skill point.
internal sealed class SkillDiagram : FrameworkElement
{
    readonly JsonObject skill;
    readonly DispatcherTimer clock=new(){Interval=TimeSpan.FromMilliseconds(33)};
    double elapsed=.44;
    internal SkillDiagram(JsonObject data)
    {
        skill=data;
        Height=142;
        ClipToBounds=true;
        clock.Tick+=(_,_)=>{elapsed+=.033;InvalidateVisual();};
        Loaded+=(_,_)=>clock.Start();
        Unloaded+=(_,_)=>clock.Stop();
    }
    protected override void OnRender(DrawingContext dc)
    {
        int Value(string key,int fallback)=>int.TryParse(skill[key]?.ToString(),out int n)?Math.Clamp(n,1,60):fallback;
        var shape=skill["shape"]?.ToString()??"ring";
        var color=skill["particle"]?.ToString() switch{
            "frost"=>Color.FromRgb(115,218,255),"lightning"=>Color.FromRgb(195,163,255),
            "blueSpark"=>Color.FromRgb(100,150,255),"amberSpark"=>Color.FromRgb(255,202,65),
            "paleSpark"=>Color.FromRgb(220,227,205),
            "venom"=>Color.FromRgb(169,224,78),"healing"=>Color.FromRgb(95,242,180),
            _=>Color.FromRgb(255,155,65)};
        var ink=new SolidColorBrush(color);
        var faint=new SolidColorBrush(Color.FromArgb(52,color.R,color.G,color.B));
        var center=new Point(ActualWidth/2,71);
        dc.DrawRoundedRectangle(new SolidColorBrush(Color.FromRgb(18,40,50)),null,new Rect(RenderSize),6,6);
        for(int i=1;i<=4;i++)dc.DrawEllipse(null,new Pen(faint,1),center,16*i,16*i);
        double t=elapsed*Value("speed",20)/24%1;
        double r=(12+Value("radius",8)*1.7)*t;
        Point origin=center;
        if(shape=="bolt" || shape=="chain"){
            double length=Math.Min(ActualWidth*.72,Value("range",12)*14);
            origin.X-=length/2;
            int steps=shape=="bolt"?1:Value("targets",3);
            Point last=origin;
            for(int i=1;i<=steps;i++){
                Point next=new(origin.X+length*i/steps,71+(steps==1?0:i%2==1?-32:32));
                dc.DrawEllipse(faint,new Pen(ink,1),next,6,6);
                dc.DrawLine(new Pen(faint,2),last,next);
                double fraction=Math.Clamp(t*steps-i+1,0,1);
                if(fraction>0){
                    var p=last+(next-last)*fraction;
                    dc.DrawLine(new Pen(ink,2),last,p);
                    if(fraction<1)dc.DrawEllipse(Brushes.White,new Pen(ink,5),p,4,4);
                }
                last=next;
            }
        }else{
            bool cone=shape=="cone";
            if(shape=="cloud"){
                r=12+Value("radius",8)*1.7;
                dc.DrawEllipse(faint,null,center,r,r);
            }
            for(int j=0;j<90;j++){
                double a=cone?(j/89.0-.5)*Math.PI/2:j*Math.PI/45;
                double d=shape=="cloud"?r*(.55+.45*Math.Sin(j*11+t*6)):r+2*Math.Sin(j*3+t*9);
                var p=center+new Vector(d*Math.Cos(a),d*Math.Sin(a));
                dc.DrawEllipse(faint,null,p,5,5);
                dc.DrawEllipse(j%4==0?Brushes.White:ink,null,p,1.4,1.4);
            }
        }
        dc.DrawEllipse(Brushes.White,new Pen(ink,2),origin,5,5);
    }
}
