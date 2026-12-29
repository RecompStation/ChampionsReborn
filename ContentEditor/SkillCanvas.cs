using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    double treeZoom=1;
    readonly Dictionary<string,Vector> boardPositions=new();

    WrapPanel TreeSwitches(string job)
    {
        var bar=new WrapPanel();
        string owner=TreeClass(job);
        void Tab(string key,string name){
            var tab=Btn(name,()=>Navigate("Trees",key),key==job);
            tab.Padding=new Thickness(11,5,11,5);
            tab.Margin=new Thickness(0,4,6,4);
            bar.Children.Add(tab);
        }
        Tab(owner,JobTitle(owner));
        foreach(var s in Specializations.Where(s=>s["class"]!.ToString()==owner))
            Tab(s["id"]!.ToString(),s["displayName"]!.ToString());
        Form.Children.Add(bar);
        return bar;
    }

    void TreeViewTools(WrapPanel bar,ScrollViewer viewport,Canvas board,string job,TreeNode current,Func<bool> cancel,Action<Point> place)
    {
        var scale=new ScaleTransform();
        board.LayoutTransform=scale;
        var fit=new Button{Content="Fit"};
        fit.Click+=(_,_)=>Zoom(1);
        void Resize(){
            var width=viewport.ActualWidth-SystemParameters.VerticalScrollBarWidth-2;
            if(width<=0)return;
            double value=Math.Clamp(width/board.Width,.8,1.65)*treeZoom;
            scale.ScaleX=scale.ScaleY=value;
            fit.Content=$"Fit · {treeZoom:P0}";
        }
        void Zoom(double factor){
            double ratio=scale.ScaleX;
            var x=viewport.HorizontalOffset+viewport.ViewportWidth/2;
            var y=viewport.VerticalOffset+viewport.ViewportHeight/2;
            treeZoom=Math.Clamp(factor,.65,2.5);
            Resize();
            viewport.ScrollToHorizontalOffset(x*scale.ScaleX/ratio-viewport.ViewportWidth/2);
            viewport.ScrollToVerticalOffset(y*scale.ScaleY/ratio-viewport.ViewportHeight/2);
        }
        foreach(var b in new[]{Btn("−",()=>Zoom(treeZoom-.15)),fit,Btn("+",()=>Zoom(treeZoom+.15))}){
            b.Padding=new Thickness(9,5,9,5);b.Margin=new Thickness(0,4,4,4);
            b.ToolTip="Zoom with Ctrl + wheel. Drag empty space to pan. Fit resets zoom.";
            bar.Children.Add(b);
        }
        var help=Text("Drag to move  ·  OUT → IN to connect",12,"#53666C");
        help.Margin=new Thickness(6,0,0,0);help.VerticalAlignment=VerticalAlignment.Center;
        help.ToolTip="Drop an unlinked skill onto a line to insert it. Hold Shift to turn off snapping and insertion. Right-click a skill for actions.";
        bar.Children.Add(help);
        viewport.SizeChanged+=(_,_)=>Resize();
        viewport.Loaded+=(_,_)=>{
            Resize();
            if(boardPositions.TryGetValue(job,out var last)){
                viewport.ScrollToHorizontalOffset(last.X*scale.ScaleX);
                viewport.ScrollToVerticalOffset(last.Y*scale.ScaleY);
            }else viewport.ScrollToVerticalOffset(Math.Max(0,current.Y*scale.ScaleY-viewport.ActualHeight/2));
        };
        viewport.ScrollChanged+=(_,e)=>{
            if(e.OriginalSource==viewport && viewport.IsLoaded)
                boardPositions[job]=new Vector(viewport.HorizontalOffset/scale.ScaleX,viewport.VerticalOffset/scale.ScaleY);
        };
        viewport.PreviewMouseWheel+=(_,e)=>{
            if(!Keyboard.Modifiers.HasFlag(ModifierKeys.Control))return;
            Zoom(treeZoom+Math.Sign(e.Delta)*.15);e.Handled=true;
        };
        Point start=default;
        Vector offsets=default;
        bool panning=false;
        board.MouseLeftButtonDown+=(_,e)=>{
            if(e.Handled || e.OriginalSource!=board)return;
            if(cancel()){e.Handled=true;return;}
            start=e.GetPosition(viewport);
            offsets=new Vector(viewport.HorizontalOffset,viewport.VerticalOffset);
            board.CaptureMouse();
        };
        board.MouseMove+=(_,e)=>{
            if(!board.IsMouseCaptured || e.LeftButton!=MouseButtonState.Pressed)return;
            var delta=e.GetPosition(viewport)-start;
            if(!panning && delta.Length<5)return;
            panning=true;board.Cursor=Cursors.ScrollAll;
            viewport.ScrollToHorizontalOffset(offsets.X-delta.X);
            viewport.ScrollToVerticalOffset(offsets.Y-delta.Y);
        };
        board.LostMouseCapture+=(_,_)=>{panning=false;board.Cursor=null;};
        board.MouseLeftButtonUp+=(_,e)=>{
            if(!board.IsMouseCaptured)return;
            bool click=!panning;
            board.ReleaseMouseCapture();
            e.Handled=true;
            if(click)Run(()=>place(e.GetPosition(board)));
        };
    }

    static int SkillIconId(JsonObject skill)=>skill["template"]?.ToString() switch{
        "fireRing"=>95,"heal"=>55,"fireWeapons"=>13,"riposte"=>9,"diseaseBolt"=>4,
        "native"=>skill["native"]?.GetValue<int>()??1,null=>skill["spell"]?.GetValue<int>()??0,
        _=>51
    };

    FrameworkElement NodeFace(TreeNode n,bool narrow,bool focus)
    {
        var face=new DockPanel{LastChildFill=true,Width=narrow?56:96};
        int icon=n.Data["icon"]?.GetValue<int>()??0;
        var image=SkillImage(catalog["skillIcons"]?[(icon==0?SkillIconId(n.Data):icon).ToString()]);
        if(n.Local && n.Data["id"] is JsonNode id && Links[id.ToString()]?["icon"]?.ToString() is string bound
           && AvailableAssets("icon").FirstOrDefault(a=>a.Key==bound) is AssetChoice art)
            image=AssetThumbnail(art)??image;
        if(!narrow){
            FrameworkElement mark=image!=null?new Image{Source=image,Width=20,Height=20}:
                new Border{Width=19,Height=19,CornerRadius=new CornerRadius(4),Background=Ink("#4A6874"),
                   Child=new TextBlock{Text=n.Name.Length==0?"?":n.Name[..1],Foreground=Brushes.White,
                       HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center,FontWeight=FontWeights.Bold}};
            mark.Margin=new Thickness(0,0,4,0);
            face.Children.Add(mark);
        }
        var body=new StackPanel{VerticalAlignment=VerticalAlignment.Center};
        var label=new TextBlock{Text=n.Name,FontSize=11,FontWeight=FontWeights.SemiBold,
            TextTrimming=TextTrimming.CharacterEllipsis,Foreground=focus?Ink("#152933"):Brushes.White};
        label.MaxWidth=narrow?69:89;
        body.Children.Add(new Viewbox{StretchDirection=StretchDirection.DownOnly,
            HorizontalAlignment=HorizontalAlignment.Left,Child=label});
        body.Children.Add(new TextBlock{Text="Level "+n.Data["level"],FontSize=10,Foreground=focus?Ink("#36454B"):Ink("#CEE1DF")});
        face.Children.Add(body);
        return face;
    }
}
