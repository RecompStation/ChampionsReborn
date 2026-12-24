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
        var fx=skill["travel"]?["flightFx"]?.ToString();
        var color=(fx is null or "automatic"?(skill["visual"]??skill["particle"])?.ToString():fx) switch{
            "gold"=>Color.FromRgb(255,217,120),
            "frost"=>Color.FromRgb(115,218,255),"lightning" or "arcane"=>Color.FromRgb(195,163,255),
            "blueSpark"=>Color.FromRgb(100,150,255),"amberSpark"=>Color.FromRgb(255,202,65),
            "paleSpark"=>Color.FromRgb(220,227,205),
            "venom"=>Color.FromRgb(169,224,78),"healing" or "nature"=>Color.FromRgb(95,242,180),
            _=>Color.FromRgb(255,155,65)};
        var ink=new SolidColorBrush(color);
        var faint=new SolidColorBrush(Color.FromArgb(52,color.R,color.G,color.B));
        var center=new Point(ActualWidth/2,71);
        dc.DrawRoundedRectangle(new SolidColorBrush(Color.FromRgb(18,40,50)),null,new Rect(RenderSize),6,6);
        for(int i=1;i<=4;i++)dc.DrawEllipse(null,new Pen(faint,1),center,16*i,16*i);
        double t=elapsed*Value("speed",20)/24%1;
        double r=(12+Value("radius",8)*1.7)*t;
        Point origin=center;
        if(skill["action"]!=null){
            bool shot=skill["delivery"]?.ToString()=="projectile";
            origin=center-new Vector(100,0);
            Point target=center+new Vector(8,0);
            double radius=int.TryParse(skill["radius"]?.ToString(),out var feet)?Math.Clamp(feet,0,40)*1.5:12;
            var nearby=new[]{target+new Vector(8,-6),target+new Vector(-20,12),target+new Vector(32,18)};
            var anchor=skill["origin"]?.ToString() switch{
                "caster"=>origin, "nearestEnemy"=>nearby[1], "weakestEnemy"=>nearby[2],
                "forward"=>origin+new Vector(shot?Value("reach",40)*1.5:radius,0), _=>target};
            string footprint=skill["footprint"]?.ToString()??"circle";
            double halfWidth=Value("width",3)*.75;
            double halfArc=(int.TryParse(skill["arc"]?.ToString(),out var angle)?Math.Clamp(angle,1,360):90)*Math.PI/360;
            bool InArea(Point point){
                var v=point-anchor;
                if(footprint=="line")return v.X>=0 && v.X<=radius && Math.Abs(v.Y)<=halfWidth;
                return v.Length<=radius && (footprint!="cone" || Math.Abs(Math.Atan2(v.Y,v.X))<=halfArc);
            }
            dc.DrawLine(new Pen(faint,2),origin,anchor);
            if(shot && t<.6)dc.DrawEllipse(Brushes.White,new Pen(ink,2),origin+(anchor-origin)*(t/.6),3,3);
            double pulse=shot?Math.Max(0,(t-.6)/.4):t;
            void Area(double scale,double stroke){
                var pen=new Pen(ink,stroke);
                double length=radius*scale;
                if(footprint=="line")dc.DrawRectangle(faint,pen,new Rect(anchor.X,anchor.Y-halfWidth,length,2*halfWidth));
                else if(footprint=="cone" && halfArc<Math.PI){
                    var wedge=new StreamGeometry();
                    using(var ctx=wedge.Open()){
                        ctx.BeginFigure(anchor,true,true);
                        for(int i=0;i<=64;i++){
                            double a=halfArc*(i/32.0-1);
                            ctx.LineTo(anchor+new Vector(Math.Cos(a)*length,Math.Sin(a)*length),true,true);
                        }
                    }
                    dc.DrawGeometry(faint,pen,wedge);
                }else dc.DrawEllipse(faint,pen,anchor,length,length);
            }
            Area(1,1);if(pulse>0)Area(pulse,2);
            bool included=skill["primary"]?.ToString()!="exclude" && InArea(target);
            dc.DrawEllipse(Brushes.IndianRed,new Pen(included?ink:Brushes.White,2),target,5,5);
            int remaining=Value("limit",8)-(included?1:0);
            foreach(var point in nearby)
                dc.DrawEllipse(InArea(point) && remaining-- > 0?ink:Brushes.Gray,null,point,4,4);
        }else if(shape=="bolt" && int.TryParse(skill["travel"]?["count"]?.ToString(),out var lanes) && lanes>1){
            origin=center-new Vector(65,0);
            double angle=int.TryParse(skill["travel"]?["spread"]?.ToString(),out var spread)?Math.Clamp(spread,0,180):45;
            for(int i=0;i<Math.Min(8,lanes);i++){
                double rad=(i/(lanes-1.0)-.5)*angle*Math.PI/180;
                Vector delta=new(126*Math.Cos(rad),64*Math.Sin(rad));
                dc.DrawLine(new Pen(faint,2),origin,origin+delta);
                dc.DrawEllipse(ink,null,origin+t*delta,4,4);
            }
        }else if(shape=="bolt" || shape=="chain"){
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
                double arc=int.TryParse(skill["travel"]?["arc"]?.ToString(),out var degrees)?Math.Clamp(degrees,1,360):90;
                double a=cone?(j/89.0-.5)*Math.PI*arc/180:j*Math.PI/45;
                double d=shape=="cloud"?r*(.55+.45*Math.Sin(j*11+t*6)):r+2*Math.Sin(j*3+t*9);
                var p=center+new Vector(d*Math.Cos(a),d*Math.Sin(a));
                dc.DrawEllipse(faint,null,p,5,5);
                dc.DrawEllipse(j%4==0?Brushes.White:ink,null,p,1.4,1.4);
            }
        }
        dc.DrawEllipse(Brushes.White,new Pen(ink,2),origin,5,5);
    }
}
