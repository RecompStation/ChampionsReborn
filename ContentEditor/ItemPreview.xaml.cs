using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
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

    bool Companion => basis.StartsWith("pet:");
    bool Skill => basis.StartsWith("skill:") || Companion;
    readonly System.Windows.Threading.DispatcherTimer playback=new(){Interval=TimeSpan.FromMilliseconds(50)};
    readonly Stopwatch elapsed=new();

    public ItemPreview()
    {
        InitializeComponent();
        playback.Tick+=(_,_)=>{if(!drawing && IsVisible && Skill)RequestFrame();};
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

    string sourceOverrides="";
    internal void SetItem(string key,string name,string sources="")
    {
        Visibility=Visibility.Visible;
        ItemName.Text=name;
        Label.Text=key.StartsWith("character:")?"CHARACTER PREVIEW":key.StartsWith("pet:")?"COMPANION PREVIEW":key.StartsWith("skill:")?"CAST PREVIEW":"ITEM PREVIEW";
        ItemName.ToolTip=name;
        if(basis==key && sources==sourceOverrides) return;
        sourceOverrides=sources;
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
        playback.Stop();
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
        State.Text=Environment.GetCommandLineArgs().Contains("--check-preview") ? basis+" "+race+" "+ex : ex.Message;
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
        State.Text=File.Exists(iso)?"Loading model…":"Choose a game ISO to preview this model.";
        Label.ToolTip=basis;
        ModelKey.Text=Note.Text="";
        Options.Visibility=Visibility.Collapsed;
        pending=LoadModel(generation);
    }

    async Task LoadModel(int id)
    {
        try {
            await Task.Delay(80);
            if(id!=generation) return;
            if(!File.Exists(iso)) throw new IOException("Choose a US or European game ISO to start the preview.");
            var portable=Pack.At("engine/tools/portable/python/python.exe");
            var reader=Start(File.Exists(portable)?portable:"python","-I","-B",
                Pack.At("ContentEditor/preview.py"),iso,basis,race,variant.ToString(),Mode.SelectedIndex==0?"worn":"item",sourceOverrides);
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
            elapsed.Restart();
            await Draw(renderer);
            if(id==generation && ready && Skill)playback.Start();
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
            Label.ToolTip=ModelKey.Text;
            bool enhancement=info.GetProperty("enhancement").GetBoolean();
            Note.Text=basis=="arrows" ? "The disc uses a quiver for arrows. Item view only."
                : enhancement ? "Grades share this model. Item view only."
                : info.GetProperty("equivalent").GetBoolean()
                ? "Equivalent armor for this race. Equip requirements still apply."
                : wearable ? "Changing the preview won’t edit this item."
                : info.GetProperty("generic").GetBoolean() ? "Shared model for this item family. Item view only."
                : "Item view only.";
            if(basis.StartsWith("character:")){
                Options.Visibility=Visibility.Collapsed;
                Note.Text="Original character model.";
            }else if(Skill){
                ModePanel.Visibility=Visibility.Collapsed;
                Note.Text=Companion?"Weapons and spell effects appear in-game.":"One-handed preview. Equipment can change the animation.";
            }
            if(sourceOverrides!="")Note.Text="Check how your custom assets fit in-game.";
            // Show the broad face of the fan, bow or shield instead of its edge.
            float equippedYaw=basis switch {
                "warfan" => 1.65f,
                _ when model.StartsWith("throwing") || model.StartsWith("potion") => 1.45f,
                "deathbow" => -.87f,
                _ when basis.Contains("shield") => -.87f,
                _ => armor ? 0 : .53f
            };
            bool diagonal=wearable || basis=="arrows";
            startYaw=Companion?0:equipped ? equippedYaw : armor ? .15f : diagonal ? .82f : .4f;
            startPitch=Companion || equipped || armor ? .1f : diagonal ? 1.21f : .35f;
            // Most pickup meshes lie flat, including all four figurines.
            if(enhancement && model is not ("fire_beetle_eye" or "mistyglobe" or "resistall")){
                startYaw=0;
                startPitch=1.3f;
            }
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
                    camera.Write(yaw); camera.Write(pitch); camera.Write(Skill?-1f-(float)elapsed.Elapsed.TotalSeconds*30:1f);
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
