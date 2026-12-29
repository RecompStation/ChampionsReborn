using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;

namespace RebornEditor;

public partial class Editor
{
    static IEnumerable<LibraryEntry> SearchLibrary(IEnumerable<LibraryEntry> entries,string query){
        query=query.Trim();
        if(query=="")return entries;
        int Score(LibraryEntry row){
            int score=DropdownSearch.Score(row.Name,query);
            if(score==0)return 0;
            if(row.Id.Contains(query,StringComparison.OrdinalIgnoreCase))return 1;
            if((row.Category+" "+row.Kind+" "+row.Detail+" "+row.Source).Contains(query,StringComparison.OrdinalIgnoreCase))
                return score<0?30:Math.Min(30,score);
            return score;
        }
        return entries.Select(row=>(row,score:Score(row))).Where(x=>x.score>=0).OrderBy(x=>x.score).Select(x=>x.row);
    }

    void BrowseLibrary(string title,LibraryEntry[] entries,bool grid,string current="",Action<LibraryEntry>? pick=null,Action<FrameworkElement>? inspect=null){
        var panel=new DockPanel{Margin=new Thickness(16)};
        var dialog=new Window{Title=title,Content=panel,Width=1140,Height=780,MinWidth=810,MinHeight=520,
            Owner=IsCheck?null:Application.Current.Windows.OfType<Window>().FirstOrDefault(w=>w.IsActive)??this,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,MaxHeight=SystemParameters.WorkArea.Height,
            MaxWidth=SystemParameters.WorkArea.Width,Background=ThemeBrush("SurfaceBrush"),Foreground=ThemeBrush("TextBrush")};
        void DockChild(UIElement child,Dock side=Dock.Top){DockPanel.SetDock(child,side);panel.Children.Add(child);}
        var search=new TextBox{MinWidth=160,ToolTip="Search by name, ID or action"};
        System.Windows.Automation.AutomationProperties.SetName(search,"Search content");
        var header=new DockPanel{Margin=new Thickness(0,0,0,8)};
        var caption=Text(pick==null?"Find content or run a command":title,18,bold:true);
        caption.Margin=new Thickness(0,4,14,0);
        header.Children.Add(caption);
        header.Children.Add(search);
        DockChild(header);
        var filters=new WrapPanel{Margin=new Thickness(0,0,0,8)};
        DockChild(filters);
        ComboBox Filter(string label,IEnumerable<string> values){
            var options=values.Where(x=>x!="").Distinct().Order().Prepend(label).ToArray();
            var box=Choice(options,label);
            box.MaxWidth=175;
            box.Margin=new Thickness(0,0,8,4);
            box.ToolTip=label;
            if(options.Length>2 || label=="All types" && options.Length>1)filters.Children.Add(box);
            return box;
        }
        var source=Filter("All sources",entries.Select(x=>x.Source));
        var category=Filter("All categories",entries.Select(x=>x.Category));
        var kind=Filter("All types",entries.Select(x=>x.Kind));
        var list=new ListBox{SelectionMode=pick==null?SelectionMode.Extended:SelectionMode.Single,
            Background=ThemeBrush("PanelBrush"),BorderThickness=new Thickness(0)};
        list.ItemContainerStyle=(Style)FindResource(typeof(ListBoxItem));
        ScrollViewer.SetHorizontalScrollBarVisibility(list,ScrollBarVisibility.Disabled);
        ScrollViewer.SetCanContentScroll(list,false);
        var viewer=new ItemPreview{Height=402};
        viewer.UseDisc(Preview.DiscPath);
        using var reader=new GalleryReader(this,viewer.DiscPath);
        var details=new StackPanel();
        var operations=new WrapPanel();
        var inspector=new DockPanel{Width=354,Margin=new Thickness(14,0,0,0)};
        DockPanel.SetDock(operations,Dock.Bottom);
        inspector.Children.Add(operations);
        inspector.Children.Add(new ScrollViewer{Content=details,VerticalScrollBarVisibility=ScrollBarVisibility.Auto});
        DockChild(inspector,Dock.Right);
        var footer=new DockPanel{Margin=new Thickness(0,8,0,0)};
        DockChild(footer,Dock.Bottom);
        panel.Children.Add(list);
        var count=Text("",13);
        count.VerticalAlignment=VerticalAlignment.Center;
        const int size=36;
        int offset=0,generation=0,selection=0;
        Action? after=null,activate=null;
        void Finish(Action action){after=action;dialog.Close();}
        var previous=new Button{Content="Previous"};
        var next=new Button{Content="Next"};
        var close=Btn("Close",dialog.Close);
        close.IsCancel=true;
        foreach(var button in new[]{close,next,previous}){DockPanel.SetDock(button,Dock.Right);footer.Children.Add(button);}
        footer.Children.Add(count);
        var slider=new Slider{Minimum=48,Maximum=144,TickFrequency=16,IsSnapToTickEnabled=true,Width=110,
            Value=library.TileSize,VerticalAlignment=VerticalAlignment.Center,ToolTip="Thumbnail size"};
        var toggle=new Button();
        toggle.Click+=(_,_)=>{grid=!grid;DrawPage();};
        previous.Click+=(_,_)=>{offset-=size;DrawPage();};
        next.Click+=(_,_)=>{offset+=size;DrawPage();};
        filters.Children.Add(toggle);
        filters.Children.Add(slider);
        var timer=new DispatcherTimer{Interval=TimeSpan.FromMilliseconds(40)};
        System.Media.SoundPlayer? sample=null;
        void StopSample(){sample?.Stop();sample?.Dispose();sample=null;}
        Action<double>? animate=null;
        var time=new System.Diagnostics.Stopwatch();
        timer.Tick+=(_,_)=>animate?.Invoke(time.Elapsed.TotalSeconds);
        string Overrides(LibraryEntry row)=>row.Local && row.Basis!=""?PreviewSources(row.Id):"";
        async void Inspect(){
            int ticket=++selection;
            StopSample();
            timer.Stop();animate=null;
            viewer.Clear();
            details.Children.Clear();
            operations.Children.Clear();
            activate=null;
            var selected=list.SelectedItems.Cast<ListBoxItem>().Select(x=>(LibraryEntry)x.Tag).ToArray();
            if(selected.Length==0)return;
            void Offer(string name,Action action,bool primary=false){
                if(primary)activate=()=>Finish(action);
                operations.Children.Add(Btn(name,()=>Finish(action),primary));
            }
            var row=selected[0];
            if(selected.Length>1){
                details.Children.Add(Text(selected.Length+" selected",20,bold:true));
                bool same=selected.All(x=>x.Editable && x.Category==row.Category);
                foreach(var entry in selected){
                    var name=Text(entry.Name,15,bold:true);
                    name.Margin=new Thickness(0,14,0,2);
                    details.Children.Add(name);
                    details.Children.Add(Text(entry.Detail+" · "+entry.Source,13,"#53666C"));
                }
                if(same && row.Category=="Items")Offer("Edit together",()=>BulkEdit(selected.Select(x=>x.Id)),true);
                if(same && selected.Length==2 && row.Category is "Items" or "Skills")
                    Offer("Compare",()=>CompareEntries(row.Category,row.Id,selected[1].Id),activate==null);
                if(activate==null)details.Children.Add(Text("Select two items or two skills in your pack to compare them."));
                return;
            }
            details.Children.Add(Text(row.Name,21,bold:true));
            details.Children.Add(Text(row.Source+"  /  "+row.Category+"  /  "+row.Detail,13));
            if(row.Id!=row.Name)details.Children.Add(Text(row.Id,12,"#53666C"));
            if(pick!=null)Offer("Select",()=>pick(row),true);
            else if(row.Invoke!=null)Offer(row.ActionLabel,row.Invoke,true);
            else if(row.Editable){
                Offer("Open",()=>Navigate(row.Category,row.Id),true);
                Offer("New tab",()=>OpenTab(row.Category,row.Id));
                Offer("Where used",()=>FindReferences(row.Category,row.Id));
            }else if(row.Asset is {} asset)
                Offer("Copy into pack",()=>{var id=LocalAsset(asset);Changed();Navigate("Assets",id);},true);
            if(row.Description!="")details.Children.Add(Text(row.Description));
            if(IsCheck || row.Basis=="" && row.Asset==null && row.Icon==null)return;
            await Task.Delay(150);
            if(selection!=ticket)return;
            try{
                if(row.Basis!=""){
                    details.Children.Add(viewer);
                    viewer.SetItem(row.Basis,row.Name,Overrides(row));
                }else if(row.Asset is {} a){
                    var request=new JsonObject{["folder"]=a.Folder,["asset"]=a.Asset.DeepClone()};
                    string input=Pack.Print(request);
                    var bytes=await Task.Run(()=>Convert.FromBase64String(Pack.Compiler("asset",input)["compiled"]!.ToString()));
                    if(selection!=ticket)return;
                    var view=new Border{Height=300,ClipToBounds=true,Background=Ink("#182C37")};
                    details.Children.Add(view);
                    RenderAsset(view,a.Asset,bytes,frame=>{animate=frame;time.Restart();timer.Start();});
                    if(a.Asset["kind"]?.ToString()=="sound" && a.Asset["file"] is {} audio){
                        // Only play a source after the asset compiler validates it.
                        details.Children.Add(Btn("Play sound",()=>{
                            StopSample();
                            sample=new System.Media.SoundPlayer(System.IO.Path.Combine(a.Folder,"Assets",audio.ToString()));
                            sample.Play();
                        }));
                        details.Children.Add(Btn("Stop",StopSample));
                    }
                }else details.Children.Add(new Image{Source=row.Icon,Width=160,Height=160});
            }catch(Exception ex){if(selection==ticket)details.Children.Add(Text("Preview unavailable. "+ex.Message));}
        }
        async void DrawPage(){
            int ticket=++generation;
            toggle.Content=grid?"Show list":"Show grid";
            slider.Visibility=grid?Visibility.Visible:Visibility.Collapsed;
            bool Match(ComboBox box,string value)=>box.SelectedIndex==0 || value==box.SelectedItem?.ToString();
            var rows=SearchLibrary(entries.Where(x=>Match(category,x.Category) && Match(kind,x.Kind) && Match(source,x.Source)),search.Text).ToArray();
            if(current!="" && Array.FindIndex(rows,x=>x.Id==current) is int i && i>=0)offset=i/size*size;
            offset=Math.Clamp(offset,0,Math.Max(0,(rows.Length-1)/size*size));
            count.Text=rows.Length==0?"No matches. Try another filter.":$"{offset+1}–{Math.Min(offset+size,rows.Length)} of {rows.Length}";
            previous.IsEnabled=offset>0;next.IsEnabled=offset+size<rows.Length;
            list.Items.Clear();
            list.ItemsPanel=new ItemsPanelTemplate(new FrameworkElementFactory(grid?typeof(WrapPanel):typeof(StackPanel)));
            var art=new List<(ListBoxItem tile,Border border,LibraryEntry row)>();
            foreach(var row in rows.Skip(offset).Take(size)){
                double width=grid?slider.Value+62:double.NaN,height=grid?slider.Value:38;
                var body=new DockPanel{Width=width};
                var border=new Border{Height=height,Width=height,Background=ThemeBrush("FieldBrush"),CornerRadius=new CornerRadius(5),
                    Margin=new Thickness(0,0,grid?0:10,grid?5:0)};
                var tile=new ListBoxItem{Content=body,Tag=row,ToolTip=row.Source+" · "+row.Id,Padding=new Thickness(6)};
                void Apply(ImageSource image){
                    border.Child=new Image{Source=image,Stretch=Stretch.Uniform};
                    tile.ToolTip=LibraryTip(image,row.Name);
                }
                if((row.Icon??(row.Asset!=null?AssetThumbnail(row.Asset):null)) is {} image)Apply(image);
                else{
                    var mark=Text(row.Category switch{
                        "Items"=>"⚔","Skills"=>"ϟ","Shops"=>"¤","Actions"=>"→","Trees"=>"⑂",
                        _=>row.Category[..1]},18,"#215951",true);
                    mark.VerticalAlignment=VerticalAlignment.Center;mark.HorizontalAlignment=HorizontalAlignment.Center;
                    border.Child=mark;
                    if(row.Basis!="")art.Add((tile,border,row));
                }
                DockPanel.SetDock(border,grid?Dock.Top:Dock.Left);
                body.Children.Add(border);
                var copy=new StackPanel();
                foreach(var label in new[]{Text(row.Name,14,bold:true),Text(grid?row.Detail:row.Category+" · "+row.Detail+" · "+row.Source,12,"#53666C")}){
                    label.TextWrapping=TextWrapping.NoWrap;label.TextTrimming=TextTrimming.CharacterEllipsis;
                    copy.Children.Add(label);
                }
                body.Children.Add(copy);
                tile.MouseDoubleClick+=(_,e)=>{e.Handled=true;activate?.Invoke();};
                list.Items.Add(tile);
            }
            if(list.HasItems){
                list.SelectedIndex=current==""?0:Math.Max(0,Array.FindIndex(rows,x=>x.Id==current)-offset);
                list.ScrollIntoView(list.SelectedItem);
            }
            current="";
            if(IsCheck)return;
            await Task.Delay(180);
            foreach(var (tile,border,row) in art){
                if(ticket!=generation)return;
                string sources;
                try{sources=Overrides(row);}catch(Exception){continue;}
                var image=await reader.Read(row.Basis,sources,()=>ticket!=generation);
                if(image==null || ticket!=generation)continue;
                border.Child=new Image{Source=image,Stretch=Stretch.Uniform};
                tile.ToolTip=LibraryTip(image,row.Name);
            }
        }
        void Query(){offset=0;DrawPage();}
        foreach(var box in new[]{source,category,kind})box.SelectionChanged+=(_,_)=>Query();
        slider.ValueChanged+=(_,_)=>DrawPage();
        search.TextChanged+=(_,_)=>Query();
        list.SelectionChanged+=(_,_)=>Inspect();
        search.PreviewKeyDown+=(_,e)=>{
            if(list.HasItems && e.Key is Key.Up or Key.Down){
                list.SelectedIndex=Math.Clamp(list.SelectedIndex+(e.Key==Key.Up?-1:1),0,list.Items.Count-1);
                list.ScrollIntoView(list.SelectedItem);e.Handled=true;
            }
        };
        dialog.PreviewKeyDown+=(_,e)=>{
            if(e.Key==Key.Enter && (search.IsKeyboardFocused || list.IsKeyboardFocusWithin)){
                e.Handled=true;activate?.Invoke();
            }
        };
        dialog.Loaded+=(_,_)=>{DrawPage();search.Focus();};
        dialog.Closed+=(_,_)=>{
            selection++;generation++;timer.Stop();StopSample();viewer.Clear();reader.Dispose();
            if(library.TileSize!=(int)slider.Value){library.TileSize=(int)slider.Value;library.Save();}
        };
        if(IsCheck){
            DrawPage();
            panel.Measure(new Size(1100,730));
            panel.Arrange(new Rect(0,0,1100,730));
            panel.UpdateLayout();
            if(pick==null){
                list.SelectedItems.Add(list.Items[1]);
                if(!operations.Children.OfType<Button>().Any(b=>b.Content.ToString()=="Compare"))
                    throw new Exception("Compare unavailable for a pair of local items");
                if(inspect!=null){dialog.Content=null;inspect(panel);}
                search.Text="create skill";
                if(list.SelectedItem is not ListBoxItem {Tag:LibraryEntry {Name:"Create skill"}})
                    throw new Exception("Command search did not prioritize an exact match");
            }else{
                if(list.SelectedItem is not ListBoxItem {Tag:LibraryEntry {Id:"shortsword"}} || activate==null)
                    throw new Exception("Picker lost the current item");
                activate();
            }
            if(after==null)dialog.Close();
        }else dialog.ShowDialog();
        after?.Invoke();
    }
}
