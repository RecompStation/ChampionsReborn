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
    static Brush Ink(string color)=>(Brush)new BrushConverter().ConvertFromString(color)!;
    static string Pretty(string key)
    {
        var label=key.Split('.').Last().Replace('_',' ');
        return label.Length>0?char.ToUpperInvariant(label[0])+label[1..]:key;
    }
    static TextBlock Text(string value,double size=14,string color="#263E46",bool bold=false)=>new(){
        Text=value,FontSize=size,Foreground=LabelInk(color),TextWrapping=TextWrapping.Wrap,
        FontWeight=bold?FontWeights.SemiBold:FontWeights.Normal
    };
    Button Btn(string name,Action action,bool accent=false)
    {
        var button=new Button{Content=name};
        if(accent){
            button.Background=button.BorderBrush=Ink("#EAC084");
            button.Foreground=Ink("#152933");
        }
        button.Click+=(_,_)=>Run(action);
        return button;
    }
    TextBlock Heading(string title,params Button[] buttons)
    {
        var row=new DockPanel{Margin=new Thickness(0,0,0,5)};
        var tools=new StackPanel{Orientation=Orientation.Horizontal};
        foreach(var b in buttons)tools.Children.Add(b);
        DockPanel.SetDock(tools,Dock.Right);row.Children.Add(tools);
        var label=Text(title,30,"#182F39",true);
        label.FontFamily=new FontFamily("Cambria");
        row.Children.Add(label);Form.Children.Add(row);
        return label;
    }
    void Hint(string text)=>Form.Children.Add(Text(text,13,"#53666C"));
    StackPanel Card(string title,Brush? heading=null)
    {
        var body=new StackPanel();
        var caption=Text("▾  "+title,17,"#215951",true);
        if(heading!=null)caption.Foreground=heading;
        var toggle=new ToggleButton{Content=caption,IsChecked=true,Background=Brushes.Transparent,
            BorderThickness=new Thickness(0),HorizontalContentAlignment=HorizontalAlignment.Left,
            Cursor=System.Windows.Input.Cursors.Hand,ToolTip="Collapse or expand this section"};
        System.Windows.Automation.AutomationProperties.SetName(toggle,title);
        var hidden=new List<UIElement>();
        toggle.Unchecked+=(_,_)=>{
            caption.Text="▸  "+title;
            foreach(UIElement child in body.Children)
                if(child!=toggle && child.Visibility==Visibility.Visible){
                    hidden.Add(child);child.Visibility=Visibility.Collapsed;
                }
        };
        toggle.Checked+=(_,_)=>{
            caption.Text="▾  "+title;
            foreach(var child in hidden)child.Visibility=Visibility.Visible;
            hidden.Clear();
        };
        body.Children.Add(toggle);
        Form.Children.Add(new Border{Child=body,Background=ThemeBrush("PanelBrush"),CornerRadius=new CornerRadius(8),
            BorderThickness=new Thickness(1),BorderBrush=ThemeBrush("BorderBrush"),Padding=new Thickness(18,14,12,16),
            Margin=new Thickness(0,15,0,0)});
        return body;
    }
    static StackPanel Field(string label,Control control)
    {
        var column=new StackPanel{Margin=new Thickness(0,10,10,0)};
        System.Windows.Automation.AutomationProperties.SetName(control,label);
        var caption=Text(label,13,"#47616A",true);
        caption.Margin=new Thickness(0,0,0,4);
        column.Children.Add(caption);column.Children.Add(control);
        if(control.Tag is Button gallery)column.Children.Add(gallery);
        return column;
    }
    static void Line(Panel parent,params UIElement[] fields)
    {
        var row=new UniformGrid{Columns=fields.Length,Rows=1};
        foreach(var field in fields)row.Children.Add(field);
        parent.Children.Add(row);
    }
    static ComboBox Choice(IEnumerable<string> values,string current,Action<string>? change=null)
    {
        var box=new ComboBox{ItemsSource=values.ToArray(),SelectedItem=current};
        if(box.SelectedIndex<0 && box.Items.Count>0 && current=="")box.SelectedIndex=0;
        box.SelectionChanged+=(_,_)=>{if(box.SelectedItem is string s)change?.Invoke(s);};
        return box;
    }
    FrameworkElement Number(JsonObject obj,string key,string label,bool optional=false,Action? extra=null)
    {
        var box=new TextBox{Text=obj[key]?.ToString()??""};
        box.TextChanged+=(_,_)=>{
            var value=box.Text.Trim();
            if(optional && value=="")obj.Remove(key);
            else if(int.TryParse(value,out int n))obj[key]=n;
            else obj[key]=value;
            box.Background=obj[key] is null || int.TryParse(value,out _)?ThemeBrush("FieldBrush"):ThemeBrush("InvalidBrush");
            Changed();extra?.Invoke();
        };
        var initial=box.Text;
        var field=Field(label,box);
        var caption=(TextBlock)field.Children[0];
        caption.ToolTip="Right-click to reset this value to "+(initial==""?"blank":initial)+".";
        var reset=new MenuItem{Header="Reset "+label+" to "+(initial==""?"blank":initial)};
        reset.Click+=(_,_)=>box.Text=initial;
        caption.ContextMenu=new ContextMenu();
        caption.ContextMenu.Items.Add(reset);
        return field;
    }
    FrameworkElement Pick(JsonObject obj,string key,string label,IEnumerable<string> choices,Action? extra=null)
        =>Field(label,Choice(choices,obj[key]?.ToString()??"",s=>Run(()=>{
            obj[key]=s;Changed();extra?.Invoke();
        })));
    string? Ask(string title,string label,string value,params FrameworkElement[] fields)
    {
        var body=new StackPanel{Margin=new Thickness(22)};
        var dialog=new Window{Title=title,Content=body,Owner=this,Width=405,SizeToContent=SizeToContent.Height,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,ResizeMode=ResizeMode.NoResize,
            FontFamily=FontFamily,FontSize=14,Background=Background};
        body.Children.Add(Text(title,21,"#1B4044",true));
        var input=new TextBox{Text=value,Height=32,Padding=new Thickness(6)};
        body.Children.Add(Field(label,input));
        foreach(var field in fields)body.Children.Add(field);
        var ok=Btn("Apply",()=>dialog.DialogResult=true,true);
        ok.IsDefault=true;ok.Padding=new Thickness(12,7,12,7);
        var cancel=Btn("Cancel",()=>dialog.DialogResult=false);
        cancel.IsCancel=true;cancel.Padding=ok.Padding;
        var row=new StackPanel{Orientation=Orientation.Horizontal,Margin=new Thickness(0,20,0,0),HorizontalAlignment=HorizontalAlignment.Right};
        row.Children.Add(cancel);row.Children.Add(ok);body.Children.Add(row);
        dialog.Loaded+=(_,_)=>{input.Focus();input.SelectAll();};
        return dialog.ShowDialog()==true?input.Text.Trim():null;
    }
}
