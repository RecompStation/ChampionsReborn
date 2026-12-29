using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;

namespace RebornEditor;

public partial class Editor
{
    sealed class LibraryPreferences
    {
        public HashSet<string> Stars { get; init; } = new();
        public List<string> Recent { get; init; } = new();
        public HashSet<string> Tiles { get; init; } = new();
        public Dictionary<string,Dictionary<string,string>> Saved {get;init;}=new();
        public int TileSize {get;set;}=88;
        static readonly string file=Path.Combine(EditorHome,"library.json");

        public static LibraryPreferences Load()
        {
            if(!IsCheck && File.Exists(file)){
                try{
                    if(new FileInfo(file).Length<1048576 &&
                       JsonSerializer.Deserialize<LibraryPreferences>(File.ReadAllBytes(file))
                        is { Stars:not null, Recent:not null, Tiles:not null, Saved:not null } data)return data;
                }catch(Exception e) when(e is IOException or UnauthorizedAccessException or JsonException){}
            }
            return new();
        }
        public void Save()
        {
            if(IsCheck)return;
            try{
                Directory.CreateDirectory(EditorHome);
                AtomicText(file,JsonSerializer.Serialize(this));
            }catch(Exception e) when(e is IOException or UnauthorizedAccessException){
                // A read-only profile should not prevent selecting or editing content.
            }
        }
    }
    readonly LibraryPreferences library=LibraryPreferences.Load();
    readonly Dictionary<string,string> filters=new();
    ItemsPanelTemplate? normalPanel,tilePanel;
    bool Browsable=>page is "Items" or "Assets" or "Sets" or "Shops";
    bool HasBrowseFilter()=>Browsable && filters.Count>0;
    void ClearBrowseFilters()=>filters.Clear();
    string LibraryKey(string key)=>Id+"/"+page+"/"+key;
    void RememberRecord()
    {
        if(!Browsable || selected.Length==0)return;
        string key=LibraryKey(selected);
        var recent=library.Recent;
        if(recent.FirstOrDefault()==key)return;
        recent.Remove(key);
        recent.Insert(0,key);
        if(recent.Count>100)recent.RemoveRange(100,recent.Count-100);
        library.Save();
    }

    bool MatchesClass(JsonObject item,string job)
    {
        int slot=Array.IndexOf(Jobs,job),equipment=slot;
        if(slot<0){
            var custom=AllClasses.FirstOrDefault(c=>c["displayName"]?.ToString()==job);
            if(custom==null)return false;
            slot=(int)custom["slot"]!;
            equipment=custom["equipment"]?.GetValue<int>()??Array.IndexOf(NativeJobs,custom["base"]!.ToString());
        }
        // Match the pack's class restrictions, not level or attribute requirements.
        if(int.TryParse(item["requirements"]?["class"]?.ToString(),out int required) && required!=equipment)return false;
        if(!int.TryParse(item["classMask"]?.ToString(),out int mask)||mask==0)return true;
        int index=(mask&128)!=0?slot:equipment;
        return index>=0 && (index<16 ? (mask&(1<<index))!=0 :
            item["classSlots"]?.AsArray().Any(s=>s?.GetValue<int>()==index)==true);
    }

    // Filter a pack's own records. Other packs stay available in the asset
    // chooser, but must never become editable just by switching a filter.
    void ConfigureBrowser()
    {
        StartLibraryThumbnails();
        BrowseTools.Children.Clear();
        normalPanel??=Records.ItemsPanel;
        Records.ItemsPanel=normalPanel;
        if(!Browsable)return;
        Search.Visibility=Visibility.Visible;
        Search.ToolTip="Search "+page.ToLowerInvariant()+" by name or ID (Ctrl+F)";
        bool tiles=library.Tiles.Contains(page);
        if(tiles){
            if(tilePanel==null){
                var grid=new FrameworkElementFactory(typeof(UniformGrid));
                grid.SetValue(UniformGrid.ColumnsProperty,2);
                tilePanel=new ItemsPanelTemplate(grid);
            }
            Records.ItemsPanel=tilePanel;
        }
        var items=Items.DistinctBy(i=>i["id"]!.ToString()).ToDictionary(i=>i["id"]!.ToString());
        var rows=Records.Items.OfType<ListBoxItem>().ToArray();
        string[] types=page switch {
            "Assets"=>AssetLibrary.Select(a=>a.Value!["kind"]!.ToString()).Distinct().Order().ToArray(),
            "Items"=>items.Values.Select(i=>i["type"]!.ToString()).Distinct().Order().ToArray(),
            "Shops"=>["With offers","Without offers"],
            _=>["With items","Without items"]
        };
        var toolbar=new DockPanel{Margin=new Thickness(0,0,0,8)};
        BrowseTools.Children.Add(toolbar);
        var filterMenu=new ContextMenu();
        var filter=Btn(filters.Count>0?$"Filters ({filters.Count})  ▾":"Filter  ▾",()=>filterMenu.IsOpen=true);
        filterMenu.PlacementTarget=filter;
        filterMenu.Placement=PlacementMode.Bottom;
        filter.ContextMenu=filterMenu;
        filter.Padding=new Thickness(3,6,3,6);
        var mode=Btn(tiles?"List":"Grid",()=>{
            if(!library.Tiles.Add(page))library.Tiles.Remove(page);
            library.Save();
            Refresh(false);
        });
        mode.Padding=filter.Padding;
        mode.Width=60;
        mode.ToolTip=tiles?"Show details":"Show two columns";
        DockPanel.SetDock(mode,Dock.Right);
        toolbar.Children.Add(mode);toolbar.Children.Add(filter);

        void Group(string label,IEnumerable<string> options){
            var section=new MenuItem{Header=label};
            foreach(string value in options){
                var pick=new MenuItem{Header=Pretty(value),IsCheckable=true,IsChecked=filters.GetValueOrDefault(label)==value};
                pick.Click+=(_,_)=>{
                    if(pick.IsChecked)filters[label]=value;
                    else filters.Remove(label);
                    Refresh();
                };
                section.Items.Add(pick);
            }
            if(section.Items.Count>0)filterMenu.Items.Add(section);
        }
        Group("Show",["Favorites","Recent"]);
        Group(page is "Items" or "Assets"?"Type":"Contents",types);
        if(page=="Items"){
            Group("Rarity",Keys("tiers"));
            Group("Class",Jobs.Concat(AllClasses.Select(c=>c["displayName"]!.ToString())));
        }
        if(page=="Assets")Group("Links",["Used","Unused"]);
        SavedFilterMenu(filterMenu);
        if(filters.Count>0){
            var clear=Btn("Clear filters  ×",()=>{ClearBrowseFilters();Refresh();});
            clear.Content=new TextBlock{Text=string.Join(" · ",filters.Values.Select(Pretty))+"  ×",
                FontSize=12,TextTrimming=TextTrimming.CharacterEllipsis};
            clear.ToolTip="Clear filters: "+string.Join(", ",filters.Values.Select(Pretty));
            clear.Margin=new Thickness(0,0,0,6);
            clear.Padding=new Thickness(4);
            BrowseTools.Children.Add(clear);
        }

        bool Matches(string key){
            string id=LibraryKey(key);
            if(filters.GetValueOrDefault("Show")=="Favorites" && !library.Stars.Contains(id))return false;
            if(filters.GetValueOrDefault("Show")=="Recent" && !library.Recent.Contains(id))return false;
            bool Match(string field,string value)=>!filters.TryGetValue(field,out var target) || target==value;
            if(page=="Items"){
                var item=items[key];
                return Match("Type",item["type"]!.ToString()) && Match("Rarity",item["rarity"]!.ToString()) &&
                    (!filters.TryGetValue("Class",out var job)||MatchesClass(item,job));
            }
            if(page=="Assets")
                return Match("Type",AssetLibrary[key]!["kind"]!.ToString()) &&
                    Match("Links",Uses(key).Any()?"Used":"Unused");
            if(!(key+" "+(page=="Sets"?SetTitle(key):key=="hub"?"Firiona":""))
                .Contains(Search.Text,StringComparison.OrdinalIgnoreCase))return false;
            if(page=="Sets")return Match("Contents",items.Values.Any(i=>i["set"]?.ToString()==key)?"With items":"Without items");
            return Match("Contents",doc["merchants"]?[key]?.AsArray().Count>0?"With offers":"Without offers");
        }
        Records.Items.Clear();
        var visible=rows.Where(x=>Matches((string)x.Tag));
        if(filters.GetValueOrDefault("Show")=="Recent")
            visible=visible.OrderBy(x=>library.Recent.IndexOf(LibraryKey((string)x.Tag)));
        foreach(var row in visible){
            string key=(string)row.Tag;
            LibraryRow(row,key,items.GetValueOrDefault(key),tiles);
            Records.Items.Add(row);
        }
        ListTitle.Text=page.ToUpperInvariant()+"   ·   "+Records.Items.Count;
        ShowLibraryThumbnails(sidebarRows,sidebarGeneration);
    }

    void LibraryRow(ListBoxItem row,string key,JsonObject? item,bool tiles)
    {
        string id=LibraryKey(key);
        var card=new DockPanel();
        var star=Btn(library.Stars.Contains(id)?"★":"☆",()=>{
            if(!library.Stars.Add(id))library.Stars.Remove(id);
            library.Save();
            Refresh(false);
        });
        star.FontSize=17;
        star.Margin=new Thickness(0);
        star.Padding=new Thickness(3,1,3,1);
        star.VerticalAlignment=VerticalAlignment.Center;
        star.Background=star.BorderBrush=Brushes.Transparent;
        star.SetResourceReference(ForegroundProperty,library.Stars.Contains(id)?"AccentBrush":"MutedBrush");
        star.ToolTip=library.Stars.Contains(id)?"Remove from favorites":"Add to favorites";
        System.Windows.Automation.AutomationProperties.SetName(star,star.ToolTip+" · "+key);
        var art=Thumbnail(key,item,tiles?40:30);
        art.Margin=tiles?new Thickness(0,0,0,5):new Thickness(0,0,7,0);
        if(tiles){
            var top=new Grid();
            top.Children.Add(art);
            star.HorizontalAlignment=HorizontalAlignment.Right;
            star.VerticalAlignment=VerticalAlignment.Top;
            top.Children.Add(star);
            DockPanel.SetDock(top,Dock.Top);
            card.Children.Add(top);
        }else{
            DockPanel.SetDock(star,Dock.Right);
            card.Children.Add(star);
            card.Children.Add(art);
        }
        string title=page switch{
            "Items"=>ItemTitle(item!), "Sets"=>SetTitle(key),
            "Shops"=>key=="hub"?"Hub · Firiona":Pretty(key),_=>Pretty(key)};
        int count=page switch{
            "Sets"=>Items.Count(i=>i["set"]?.ToString()==key),
            "Shops"=>doc["merchants"]?[key]?.AsArray().Count??0,
            "Assets"=>Uses(key).Count(),_=>0};
        string detail=page switch{
            "Items"=>Pretty(item!["rarity"]!.ToString())+" · "+item["base"],
            "Sets"=>count+(count==1?" item":" items"),
            "Shops"=>count+(count==1?" offer":" offers"),
            _=>Pretty(AssetLibrary[key]!["kind"]!.ToString())+" · "+count+(count==1?" use":" uses")
        };
        var labels=new StackPanel{VerticalAlignment=VerticalAlignment.Center};
        void Label(string value,int size,string brush,bool bold){
            var text=new TextBlock{Text=value,TextWrapping=TextWrapping.NoWrap,TextTrimming=TextTrimming.CharacterEllipsis,
                TextAlignment=tiles?TextAlignment.Center:TextAlignment.Left,FontSize=size,FontWeight=bold?FontWeights.SemiBold:FontWeights.Normal};
            text.SetResourceReference(TextBlock.ForegroundProperty,brush);
            labels.Children.Add(text);
        }
        Label(title,tiles?12:14,"TextBrush",true);
        if(!tiles)Label(detail,12,"MutedBrush",false);
        card.Children.Add(labels);
        row.Content=card;
        row.ToolTip=title+"\n"+detail+"\n"+key;
        if(art.Child is Image thumbnail)row.ToolTip=LibraryTip(thumbnail.Source,title+"\n"+detail);
        if(page=="Items" && item?["base"] is JsonNode basis)sidebarRows.Add((row,art,basis.ToString(),key));
    }
    Border Thumbnail(string key,JsonObject? item,int size)
    {
        string? imageKey=page=="Assets"?key:page=="Items" && Links[key] is JsonObject bindings?
            bindings.FirstOrDefault(pair=>pair.Key.StartsWith("texture",StringComparison.Ordinal)).Value?.ToString():null;
        ImageSource? image=null;
        if(imageKey!=null && AssetLibrary[imageKey] is JsonObject asset && asset["file"]?.ToString().EndsWith(".png")==true){
            try{image=AssetThumbnail(new(imageKey,asset,AssetFolder(asset),false));}
            catch(InvalidDataException){} // A damaged record must still be selectable for repair.
        }
        string kind=page=="Items"?item!["type"]!.ToString():page=="Assets"?AssetLibrary[key]!["kind"]!.ToString():page;
        string symbol=kind switch{
            "weapon" or "throwing weapon"=>"⚔","shield" or "armor"=>"⬟","sound"=>"♫","animation"=>"▶",
            "Shops"=>"¤","particle"=>"✦","Sets"=>"❖","ammunition"=>"➶",_=>"◇"};
        var art=new Border{Width=size,Height=size,CornerRadius=new CornerRadius(5),
            Background=new SolidColorBrush(Color.FromRgb(31,46,54))};
        if(image!=null)art.Child=new Image{Source=image,Stretch=Stretch.Uniform};
        else art.Child=new TextBlock{Text=symbol,FontFamily=new FontFamily("Segoe UI Symbol"),
            FontSize=size*.55,Foreground=page=="Items"?Ink(RarityColor(item!["rarity"]!.ToString())):Brushes.Wheat,
            VerticalAlignment=VerticalAlignment.Center,HorizontalAlignment=HorizontalAlignment.Center};
        return art;
    }

    void CheckBrowser()
    {
        if(!TryWeight("1.25",out int amount)||amount!=125||!TryWeight("0,01",out amount)||
           amount!=1||TryWeight("0.001",out _)||TryWeight("100.01",out _))
            throw new Exception("Incorrect weight conversion");
        var before=doc.ToJsonString();
        var star=LibraryKey("reborn.briar");
        library.Stars.Add(star);
        filters["Show"]="Favorites";
        library.Tiles.Add(page);
        Refresh();
        if(Records.Items.Count!=1 || selected!="reborn.briar" || Records.ItemsPanel!=tilePanel)
            throw new Exception("Starred grid view failed");
        library.Stars.Remove(star);
        library.Tiles.Remove(page);
        library.Recent.Clear();
        RememberRecord();
        filters["Show"]="Recent";
        Refresh();
        if(Records.Items.Count!=1 || selected!="reborn.briar")throw new Exception("Recent records failed");
        filters["Rarity"]="epic";
        Refresh();
        if(Records.Items.Count!=0 || selected!="")throw new Exception("Combined filters failed");
        ClearBrowseFilters();
        Refresh();
        if(Records.Items.Count!=Items.Count() || doc.ToJsonString()!=before)
            throw new Exception("Browsing edited the pack or lost records");
    }
}
