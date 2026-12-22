using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Microsoft.Win32;

namespace RebornEditor;

public partial class ItemPreview : System.Windows.Controls.UserControl
{
    string iso="", basis="", race="", cameraKey="";
    int variant, generation;
    bool binding;
    Process? process;
    Task pending=Task.CompletedTask;
    Point last;
    float yaw, pitch, startYaw, startPitch;

    public ItemPreview()
    {
        InitializeComponent();
        try { iso=Pack.At(File.ReadAllText(Pack.At("disc.path")).Trim()); }
        catch(IOException) {}
        catch(UnauthorizedAccessException) {}
        Mode.SelectionChanged+=(_,_)=>{if(!binding) Reload();};
        Race.SelectionChanged+=(_,_)=>{
            if(!binding && Race.SelectedValue is string value) {race=value; Reload();}
        };
        Variant.SelectionChanged+=(_,_)=>{
            if(!binding && Variant.SelectedValue is int value) {variant=value; Reload();}
        };
        Stage.MouseDown+=(_,e)=>{
            if(e.ClickCount==2) {Reset(null,e);return;}
            last=e.GetPosition(Stage);
            Stage.CaptureMouse();
        };
        Stage.MouseUp+=(_,_)=>Stage.ReleaseMouseCapture();
        Stage.MouseMove+=(_,e)=>{
            if(!Stage.IsMouseCaptured) return;
            var point=e.GetPosition(Stage);
            var delta=point-last;
            last=point;
            if(e.RightButton==MouseButtonState.Pressed) {
                Pan.X+=delta.X; Pan.Y+=delta.Y;
            } else if(e.LeftButton==MouseButtonState.Pressed) {
                yaw+=(float)delta.X*.012f;
                pitch=Math.Clamp(pitch+(float)delta.Y*.012f,-1.56f,1.56f);
                RequestFrame();
            }
        };
        Stage.MouseWheel+=(_,e)=>Scale.ScaleX=Scale.ScaleY=Math.Clamp(
            Scale.ScaleX*Math.Pow(1.14,e.Delta/120.0),.45,6);
        Loaded+=(_,_)=>{if(basis!="") Reload();};
        Unloaded+=(_,_)=>Stop();
    }

    internal void Clear()
    {
        Stop();
        basis="";
        View.Source=null;
        Visibility=Visibility.Collapsed;
    }

    internal void SetItem(string key,string name)
    {
        Visibility=Visibility.Visible;
        ItemName.Text=name;
        Label.Text="ITEM PREVIEW    /    "+key;
        if(basis==key) return;
        basis=key;
        variant=0;
        if(IsLoaded) Reload();
    }

    void ChooseIso(object sender,RoutedEventArgs e)
    {
        var dialog=new OpenFileDialog{Filter="Disc image (*.iso)|*.iso", InitialDirectory=Pack.At("isos")};
        if(dialog.ShowDialog(Window.GetWindow(this))!=true) return;
        iso=dialog.FileName;
        Reload();
    }

    void Reset(object? sender,RoutedEventArgs e)
    {
        yaw=startYaw; pitch=startPitch;
        Scale.ScaleX=Scale.ScaleY=1;
        Pan.X=Pan.Y=0;
        RequestFrame();
    }

    void Stop()
    {
        generation++;
        ready=false;
        drawing=false;
        if(process is not {} old) return;
        process=null;
        try {if(!old.HasExited) old.Kill();}
        catch(InvalidOperationException) {}
        finally {old.Dispose();}
    }

    void Fail(Exception ex)
    {
        Stop();
        View.Source=null;
        ModelKey.Text=Note.Text="";
        State.Text=ex.Message;
    }

    Process Start(string path,params string[] args)
    {
        var info=new ProcessStartInfo(path){
            WorkingDirectory=Pack.Root,UseShellExecute=false,CreateNoWindow=true,
            RedirectStandardOutput=true,RedirectStandardError=true,RedirectStandardInput=true
        };
        foreach(var arg in args) info.ArgumentList.Add(arg);
        return process=Process.Start(info) ?? throw new IOException("Could not start the preview helper.");
    }

    void Reload()
    {
        Stop();
        View.Source=null;
        State.Text="Loading model…";
        ModelKey.Text=Note.Text="";
        Options.Visibility=Visibility.Collapsed;
        pending=LoadModel(generation);
    }

    async Task LoadModel(int id)
    {
        try {
            await Task.Delay(80);
            if(id!=generation) return;
            if(!File.Exists(iso)) throw new IOException("Choose your local US or European ISO to preview this item.");
            var portable=Pack.At("engine/tools/portable/python/python.exe");
            var reader=Start(File.Exists(portable)?portable:"python","-I","-B",
                Pack.At("ContentEditor/preview.py"),iso,basis,race,variant.ToString(),Mode.SelectedIndex==0?"worn":"item");
            var errors=reader.StandardError.ReadToEndAsync();
            using var data=new MemoryStream();
            await reader.StandardOutput.BaseStream.CopyToAsync(data);
            await reader.WaitForExitAsync();
            string error=await errors;
            if(id!=generation) return;
            if(reader.ExitCode!=0) throw new IOException(error.Trim());
            reader.Dispose();
            process=null;
            byte[] bytes=data.GetBuffer();
            int offset=Array.IndexOf(bytes,(byte)10,0,(int)data.Length)+1;
            if(offset==0) throw new IOException("No model data received.");
            using var metadata=JsonDocument.Parse(bytes.AsMemory(0,offset));
            Bind(metadata.RootElement);
            string exe=Path.Combine(AppContext.BaseDirectory,"RebornPreview.exe");
            if(!File.Exists(exe)) exe=Pack.At("ContentEditor/out/RebornPreview.exe");
            if(!File.Exists(exe)) throw new IOException("Publish ContentEditor to ContentEditor/out to build RebornPreview.exe.");
            var renderer=Start(exe);
            var input=renderer.StandardInput.BaseStream;
            int size=(int)data.Length-offset;
            await input.WriteAsync(BitConverter.GetBytes(size));
            await input.WriteAsync(bytes.AsMemory(offset,size));
            if(id!=generation) return;
            ready=true;
            await Draw(renderer);
        } catch(Exception ex) {if(id==generation) Fail(ex);}
    }

    void Bind(JsonElement info)
    {
        binding=true;
        try {
            var characters=info.GetProperty("appearances").Deserialize<Dictionary<string,string>>()!;
            bool wearable=characters.Count>0;
            bool armor=info.GetProperty("armor").GetBoolean();
            bool equipped=wearable && Mode.SelectedIndex==0;
            ModePanel.Visibility=wearable?Visibility.Visible:Visibility.Collapsed;
            RacePanel.Visibility=armor || equipped?Visibility.Visible:Visibility.Collapsed;
            Race.ItemsSource=characters;
            if(wearable) Race.SelectedValue=info.GetProperty("prefix").GetString()!;
            var styles=new Dictionary<int,string>();
            foreach(var value in info.GetProperty("variants").EnumerateArray()) {
                int v=value.GetInt32();
                styles[v]=v==65535?"Default":v.ToString();
            }
            Variant.ItemsSource=styles;
            Variant.SelectedValue=variant=info.GetProperty("variant").GetInt32();
            Variant.IsEnabled=styles.Count>1;
            Options.Visibility=Visibility.Visible;
            string model=info.GetProperty("key").GetString()!;
            ModelKey.Text=info.GetProperty("edition")+"   /   "+model;
            Note.Text=info.GetProperty("equivalent").GetBoolean()
                ? "Equivalent armor for this race. The game selects the model automatically. Equip requirements still apply."
                : wearable ? "Preview only. Character and variant choices don’t change the item."
                : info.GetProperty("generic").GetBoolean() ? "Shared model for this item family. Item view only."
                : "Item view only. Preview choices don’t change the item.";
            startYaw=equipped ? (armor ? 0 : basis.Contains("shield") ? -.87f : .53f)
                : armor ? .15f : wearable ? .82f : .4f;
            startPitch=equipped || armor ? .1f : wearable ? 1.21f : .35f;
            // Keep the camera aligned when comparing characters or styles.
            string key=basis+"/"+Mode.SelectedIndex;
            if(cameraKey!=key) {
                cameraKey=key;
                Reset(null,new RoutedEventArgs());
            }
        } finally {binding=false;}
    }

    // Keep only the most recent camera position while a frame is in flight.
    bool ready,drawing,changed;
    void RequestFrame()
    {
        if(!ready || process==null) return;
        changed=true;
        if(!drawing) pending=Draw(process);
    }

    async Task Draw(Process renderer)
    {
        drawing=true;
        try {
            var pixels=new byte[640*640*4];
            do {
                changed=false;
                var input=renderer.StandardInput.BaseStream;
                using(var camera=new BinaryWriter(input,System.Text.Encoding.UTF8,true)) {
                    camera.Write(yaw); camera.Write(pitch); camera.Write(1f);
                }
                await renderer.StandardOutput.BaseStream.ReadExactlyAsync(pixels);
                if(renderer!=process) return;
                View.Source=BitmapSource.Create(640,640,96,96,PixelFormats.Bgra32,null,pixels,640*4);
                State.Text="";
            } while(changed);
        } catch(Exception ex) {if(renderer==process) Fail(ex);}
        finally {if(renderer==process) drawing=false;}
    }
}
