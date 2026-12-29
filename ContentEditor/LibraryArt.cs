using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace RebornEditor;

public partial class ItemPreview
{
    internal string DiscPath=>iso;
    internal void UseDisc(string path){
        if(iso==path)return;
        iso=path;
        if(IsLoaded && basis!="")Reload();
    }
}

public partial class Editor
{
    // Never put disc imagery in content folders, previews or project files.
    // This bounded, in-memory cache is private to one editor window.
    readonly Dictionary<string,ImageSource> galleryImages=new();
    ImageSource CacheImage(string key,ImageSource source){
        if(galleryImages.Count>=240)galleryImages.Remove(System.Linq.Enumerable.First(galleryImages.Keys));
        source.Freeze();
        return galleryImages[key]=source;
    }
    // A gallery can contain hundreds of appearances. Load one visible page
    // in order, sharing the ISO table, and discard obsolete search results.
    sealed class GalleryReader(Editor owner,string path):IDisposable
    {
        readonly System.Threading.SemaphoreSlim gate=new(1,1);
        Process? worker;
        bool stopped;
        readonly string stamp=File.Exists(path)?path+"|"+File.GetLastWriteTimeUtc(path).Ticks:"";
        public void Dispose(){
            stopped=true;
            if(worker==null)return;
            try{if(!worker.HasExited)worker.Kill(true);}
            catch(Exception ex) when(ex is InvalidOperationException or System.ComponentModel.Win32Exception or AggregateException){}
            worker.Dispose();
            worker=null;
        }
        Process Start(){
            var portable=Pack.At("engine/tools/portable/python/python.exe");
            var settings=new ProcessStartInfo(File.Exists(portable)?portable:"python"){
                WorkingDirectory=Pack.Root,UseShellExecute=false,CreateNoWindow=true,
                RedirectStandardInput=true,RedirectStandardOutput=true,
                StandardInputEncoding=new System.Text.UTF8Encoding(false),
                ArgumentList={"-I","-B",Pack.At("ContentEditor/preview.py"),"--thumbnails",path}
            };
            return worker=Process.Start(settings)??throw new IOException("Thumbnail reader failed to start.");
        }
        public async Task<ImageSource?> Read(string basis,string overrides,Func<bool> obsolete){
            if(stopped || stamp=="")return null;
            var key=stamp+"|"+basis+"|"+overrides;
            if(owner.galleryImages.TryGetValue(key,out var hit))return hit;
            await gate.WaitAsync();
            try{
                if(stopped || obsolete())return null;
                if(owner.galleryImages.TryGetValue(key,out hit))return hit;
                var proc=worker??Start();
                await proc.StandardInput.WriteLineAsync(JsonSerializer.Serialize(new[]{basis,overrides}));
                await proc.StandardInput.FlushAsync();
                var header=new byte[4];
                var output=proc.StandardOutput.BaseStream;
                await output.ReadExactlyAsync(header);
                if(BitConverter.ToInt32(header)==0)return null;
                var pixels=new byte[160*160*4];
                if(BitConverter.ToInt32(header)!=pixels.Length)throw new InvalidDataException("Invalid thumbnail.");
                await output.ReadExactlyAsync(pixels);
                return owner.CacheImage(key,BitmapSource.Create(160,160,96,96,PixelFormats.Bgra32,null,pixels,640));
            }catch(Exception ex) when(ex is IOException or InvalidOperationException or InvalidDataException or System.ComponentModel.Win32Exception){
                Dispose();
                return null; // The interactive preview supplies readable errors and can choose another ISO.
            }finally{gate.Release();}
        }
    }
    GalleryReader? sidebarReader;
    string sidebarDisc="";
    readonly List<(ListBoxItem row,Border art,string basis,string id)> sidebarRows=new();
    void StartLibraryThumbnails(){
        if(normalPanel==null){
            Closed+=(_,_)=>{sidebarGeneration++;sidebarReader?.Dispose();};
            Records.AddHandler(ScrollViewer.ScrollChangedEvent,new ScrollChangedEventHandler((_,_)=>{
                if(sidebarRows.Count>0)ShowLibraryThumbnails(sidebarRows,++sidebarGeneration);
            }));
        }
        sidebarGeneration++;
        sidebarRows.Clear();
        if(page!="Items" || sidebarDisc!=Preview.DiscPath){
            sidebarReader?.Dispose();sidebarReader=null;
            sidebarDisc=Preview.DiscPath;
        }
    }
    int sidebarGeneration;
    async void ShowLibraryThumbnails(List<(ListBoxItem row,Border art,string basis,string id)> targets,int generation){
        if(IsCheck || !File.Exists(Preview.DiscPath) || targets.Count==0)return;
        bool Obsolete()=>generation!=sidebarGeneration || !IsVisible;
        await Task.Delay(180);
        if(Obsolete())return;
        if(sidebarDisc!=Preview.DiscPath){
            sidebarReader?.Dispose();sidebarReader=null;sidebarDisc=Preview.DiscPath;
        }
        var reader=sidebarReader??=new GalleryReader(this,sidebarDisc);
        foreach(var (row,art,basis,id) in targets.ToArray()){
            if(Obsolete())return;
            if(!row.IsVisible || !Records.IsAncestorOf(row) || !row.TransformToAncestor(Records).TransformBounds(new Rect(row.RenderSize))
                .IntersectsWith(new Rect(Records.RenderSize)))continue;
            string sources;
            try{sources=PreviewSources(id);}
            catch(Exception e) when(e is IOException or InvalidDataException or UnauthorizedAccessException){continue;}
            var image=await reader.Read(basis,sources,Obsolete);
            if(Obsolete())return;
            if(image==null)continue;
            art.Child=new Image{Source=image,Stretch=Stretch.Uniform};
            row.ToolTip=LibraryTip(image,ItemTitleOrId(id));
        }
    }
    string ItemTitleOrId(string id){
        foreach(var entry in Items)if(entry["id"]?.ToString()==id)return ItemTitle(entry);
        return id;
    }
    static StackPanel LibraryTip(ImageSource image,string title){
        var tip=new StackPanel();
        tip.Children.Add(new Image{Source=image,Width=160,Height=160,Stretch=Stretch.Uniform});
        tip.Children.Add(new TextBlock{Text=title,Margin=new Thickness(4),TextWrapping=TextWrapping.Wrap,MaxWidth=240});
        return tip;
    }
}
