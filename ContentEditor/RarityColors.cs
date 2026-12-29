using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    static bool ValidRgb(string? value)=>value!=null && Regex.IsMatch(value,@"\A#[0-9a-fA-F]{6}\z");
    string DefaultRgb(string tier)=>catalog["rarityColors"]![tier]?.ToString()??"#FFFFFF";
    string RarityColor(string tier){
        var value=(doc["rarityColors"] as JsonObject)?[tier]?.ToString();
        return ValidRgb(value)?value!:DefaultRgb(tier);
    }

    static Border NamePreview(string name,string color){
        var title=Text(name,17,color,true);
        title.TextWrapping=TextWrapping.NoWrap;
        title.TextTrimming=TextTrimming.CharacterEllipsis;
        title.ToolTip=name;
        title.HorizontalAlignment=HorizontalAlignment.Center;
        return new Border{Child=title,Background=Ink("#10161C"),CornerRadius=new CornerRadius(5),
            Padding=new Thickness(10,8,10,8),Margin=new Thickness(0,0,8,0)};
    }

    void EditRarityColors(string tier,string name,Func<Window,bool?>? show=null){
        var tiers=Keys("tiers").ToArray();
        var palette=tiers.ToDictionary(t=>t,t=>RarityColor(t).ToUpperInvariant());
        if(!palette.ContainsKey(tier))tier="common";
        var body=new StackPanel{Margin=new Thickness(22)};
        var dialog=new Window{Owner=IsVisible?this:null,Title="Item rarity colors",Content=body,Width=620,
            SizeToContent=SizeToContent.Height,WindowStartupLocation=WindowStartupLocation.CenterOwner,
            ResizeMode=ResizeMode.NoResize,Background=Background,FontFamily=FontFamily,FontSize=14};
        // Inherit the editor styles without attaching the dialog to the main form.
        dialog.Resources.MergedDictionaries.Add(Resources);
        body.Children.Add(Text("Item rarity colors",21,"#1B4044",true));
        body.Children.Add(Text("Choose the name color for each rarity in this pack.",13));
        var area=new DockPanel{Margin=new Thickness(0,16,0,18)};
        body.Children.Add(area);
        var list=new StackPanel{Width=174,Margin=new Thickness(0,0,18,0)};
        area.Children.Add(list);
        var controls=new StackPanel();
        area.Children.Add(controls);
        var preview=NamePreview(name,palette[tier]);
        preview.Padding=new Thickness(12,16,12,16);
        controls.Children.Add(preview);
        var hex=new TextBox{Height=32,Padding=new Thickness(6)};
        var cancel=Btn("Cancel",()=>dialog.DialogResult=false);
        cancel.IsCancel=true;
        var apply=Btn("Apply",()=>dialog.DialogResult=true,true);
        apply.IsDefault=true;
        var sliders=new Slider[3];
        var labels=new TextBlock[3];
        var buttons=new Button[tiers.Length];
        var status=Text("",12);
        bool updating=false;
        var reset=Btn("Reset to default",()=>SetColor(DefaultRgb(tier)));
        var resetAll=Btn("Reset all",()=>{
            foreach(var key in tiers)palette[key]=DefaultRgb(key);
            SetColor(palette[tier]);
        });

        for(int i=0;i<tiers.Length;i++){
            var key=tiers[i];
            var button=Btn(Pretty(key),()=>{tier=key;SetColor(palette[key]);});
            button.Margin=new Thickness(0,0,0,5);
            buttons[i]=button;
            list.Children.Add(button);
        }
        for(int i=0;i<3;i++){
            var row=new DockPanel{Margin=new Thickness(0,12,10,0)};
            var label=Text(new[]{"Red","Green","Blue"}[i],13);
            label.Width=48;
            row.Children.Add(label);
            labels[i]=Text("",13);
            labels[i].Width=34;
            labels[i].TextAlignment=TextAlignment.Right;
            DockPanel.SetDock(labels[i],Dock.Right);
            row.Children.Add(labels[i]);
            sliders[i]=new Slider{Maximum=255,TickFrequency=1,IsSnapToTickEnabled=true,IsMoveToPointEnabled=true};
            sliders[i].ValueChanged+=(_,_)=>{
                if(!updating)SetColor("#"+string.Concat(sliders.Select(s=>((int)s.Value).ToString("X2"))));
            };
            row.Children.Add(sliders[i]);
            controls.Children.Add(row);
        }
        Line(controls,Field("Hex   /   #RRGGBB",hex),Field("Selected rarity",reset));
        status.Margin=new Thickness(0,8,0,0);
        controls.Children.Add(status);
        var footer=new DockPanel();
        var actions=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right};
        actions.Children.Add(cancel);actions.Children.Add(apply);
        resetAll.HorizontalAlignment=HorizontalAlignment.Left;
        footer.Children.Add(resetAll);footer.Children.Add(actions);
        body.Children.Add(footer);

        void SetColor(string value,bool typing=false){
            updating=true;
            var color=palette[tier]=value.ToUpperInvariant();
            if(!typing)hex.Text=color;
            hex.ClearValue(Control.BackgroundProperty);
            apply.IsEnabled=true;
            ((TextBlock)preview.Child).Foreground=Ink(color);
            for(int i=0;i<3;i++){
                int channel=Convert.ToInt32(color.Substring(1+i*2,2),16);
                sliders[i].Value=channel;
                labels[i].Text=channel.ToString();
            }
            for(int i=0;i<tiers.Length;i++){
                var key=tiers[i];
                var swatch=new Border{Width=19,Height=19,CornerRadius=new CornerRadius(4),
                    Background=Ink(palette[key]),BorderBrush=Ink("#899A9E"),BorderThickness=new Thickness(1),
                    Margin=new Thickness(0,0,10,0)};
                var row=new StackPanel{Orientation=Orientation.Horizontal,Width=125};
                row.Children.Add(swatch);row.Children.Add(Text(Pretty(key),14,"#193C40",key==tier));
                buttons[i].Content=row;
                buttons[i].Background=ThemeBrush(key==tier?"BorderBrush":"FieldBrush");
                buttons[i].ToolTip=palette[key];
            }
            status.Text=Pretty(tier)+"   /   Default "+DefaultRgb(tier);
            updating=false;
        }
        hex.TextChanged+=(_,_)=>{
            if(updating)return;
            var value=hex.Text.Trim();
            if(value.Length==6)value="#"+value;
            if(ValidRgb(value))SetColor(value,true);
            else{
                apply.IsEnabled=false;
                hex.Background=ThemeBrush("InvalidBrush");
                status.Text="Enter a color like #FFC840.";
            }
        };
        SetColor(palette[tier]);
        if((show==null?dialog.ShowDialog():show(dialog))!=true)return;
        var overrides=new JsonObject();
        foreach(var key in tiers)if(palette[key]!=DefaultRgb(key))overrides[key]=palette[key];
        if(overrides.Count==0)doc.Remove("rarityColors");
        else doc["rarityColors"]=overrides;
        Refresh(false);
    }
}
