using System;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;

namespace RebornEditor;

// Filter an independent results list. Filtering the ComboBox collection directly
// clears its selection and can fire edits while the user is still typing.
internal static class DropdownSearch
{
    static string Fold(string s)=>new(s.Where(char.IsLetterOrDigit).Select(char.ToLowerInvariant).ToArray());
    internal static int Score(string label,string query)
    {
        string text=Fold(label),needle=Fold(query);
        if(needle.Length==0)return 0;
        if(text==needle)return 0;
        int offset=text.IndexOf(needle,StringComparison.Ordinal);
        if(offset>=0)return offset==0?1:2+offset;
        int first=-1,at=-1;
        foreach(char c in needle){
            at=text.IndexOf(c,at+1);
            if(at<0)break;
            if(first<0)first=at;
        }
        if(at>=0)return 100+at-first-needle.Length+first/2;
        // One insertion, deletion or substitution anywhere in a longer term.
        if(needle.Length<4 || needle.Length>text.Length+1)return -1;
        var row=Enumerable.Range(0,needle.Length+1).ToArray();
        foreach(char c in text){
            int prev=0;
            for(int i=1;i<=needle.Length;i++){
                int old=row[i];
                row[i]=Math.Min(prev+(needle[i-1]==c?0:1),Math.Min(old,row[i-1])+1);
                prev=old;
            }
            if(row[^1]<=1)return 1000;
        }
        return -1;
    }
    internal static Popup? Active {get;private set;}
    internal static void Install()
    {
        WeakReference<ComboBox>? pressed=null;
        EventManager.RegisterClassHandler(typeof(Window),UIElement.PreviewMouseDownEvent,
            new MouseButtonEventHandler((_,e)=>{if(e.ChangedButton==MouseButton.Left)pressed=null;}),true);
        EventManager.RegisterClassHandler(typeof(ComboBox),UIElement.PreviewMouseDownEvent,
            new MouseButtonEventHandler((o,e)=>{
                if(e.ChangedButton!=MouseButton.Left || o is not ComboBox b || b.IsDropDownOpen || b.IsEditable)return;
                // A light-dismiss Popup captures the mouse. Opening on press lets
                // the release over the original control dismiss it immediately.
                e.Handled=true;
                b.Focus();
                pressed=new(b);
            }));
        EventManager.RegisterClassHandler(typeof(ComboBox),UIElement.PreviewMouseUpEvent,
            new MouseButtonEventHandler((o,e)=>{
                if(e.ChangedButton!=MouseButton.Left || o is not ComboBox b ||
                   pressed==null || !pressed.TryGetTarget(out var start) || start!=b)return;
                pressed=null;
                e.Handled=true;
                b.Dispatcher.InvokeAsync(()=>{
                    if(b.IsLoaded && b.IsEnabled && !b.IsEditable && !b.IsDropDownOpen)Open(b);
                },DispatcherPriority.Input);
            }));
        EventManager.RegisterClassHandler(typeof(ComboBox),UIElement.PreviewKeyDownEvent,
            new KeyEventHandler((o,e)=>{
                if(o is not ComboBox b || b.IsDropDownOpen || b.IsEditable)return;
                var key=e.Key==Key.System?e.SystemKey:e.Key;
                if(key is Key.F4 or Key.Space or Key.Enter || key==Key.Down && Keyboard.Modifiers==ModifierKeys.Alt){
                    e.Handled=true;Open(b);
                }
            }));
        EventManager.RegisterClassHandler(typeof(ComboBox),UIElement.PreviewTextInputEvent,
            new TextCompositionEventHandler((o,e)=>{
                if(o is ComboBox b && !b.IsEditable && !b.IsDropDownOpen && e.Text.Any(char.IsLetterOrDigit)){
                    e.Handled=true;Open(b,e.Text);
                }
            }));
    }
    static TextBox SearchField()=>new(){
        Height=34,Padding=new Thickness(7,3,7,3),VerticalContentAlignment=VerticalAlignment.Center,
        Margin=new Thickness(4),MaxLength=100,ToolTip="Type to filter. Use arrows and Enter to choose, Esc to cancel."
    };
    static string Label(ComboBox b,object value){
        if(value is ComboBoxItem entry)return entry.Content?.ToString()??"";
        string key=TextSearch.GetTextPath(b);
        if(string.IsNullOrEmpty(key))key=b.DisplayMemberPath;
        return (string.IsNullOrEmpty(key)?null:value.GetType().GetProperty(key)?.GetValue(value))?.ToString()
            ??value.ToString()??"";
    }
    internal static Popup Open(ComboBox box,string initial="")
    {
        var search=SearchField();
        var hint=new TextBlock{Text="Search…",Margin=new Thickness(14,0,0,0),Foreground=Editor.ThemeBrush("MutedBrush"),
            VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        var header=new Grid();header.Children.Add(search);header.Children.Add(hint);
        var list=new ListBox{BorderThickness=new Thickness(0),IsTextSearchEnabled=false,
            MaxHeight=Math.Clamp(box.MaxDropDownHeight,90,340),ItemTemplate=box.ItemTemplate};
        ScrollViewer.SetHorizontalScrollBarVisibility(list,ScrollBarVisibility.Auto);
        var status=new TextBlock{Text="No matches",Margin=new Thickness(12,6,12,10),Foreground=Editor.ThemeBrush("MutedBrush")};
        var panel=new StackPanel{Width=Math.Max(280,box.ActualWidth)};
        panel.Children.Add(header);panel.Children.Add(list);panel.Children.Add(status);
        var popup=new Popup{PlacementTarget=box,Placement=PlacementMode.Bottom,StaysOpen=false,
            Child=new Border{Background=Editor.ThemeBrush("PanelBrush"),BorderBrush=Editor.ThemeBrush("MutedBrush"),BorderThickness=new Thickness(1),Child=panel}};
        var options=box.Items.Cast<object>().Select((item,i)=>(item,i,label:Label(box,item))).ToArray();
        int[] indices=[];
        void Filter(){
            var query=search.Text.Trim();
            hint.Visibility=query.Length==0?Visibility.Visible:Visibility.Collapsed;
            var matches=options.Select(x=>(x,score:Score(x.label,query))).Where(m=>m.score>=0)
                .OrderBy(m=>m.score).Select(m=>m.x).ToArray();
            indices=matches.Select(m=>m.i).ToArray();
            list.ItemsSource=matches.Select(m=>box.ItemTemplate==null?(object)m.label:m.item).ToArray();
            status.Visibility=indices.Length==0?Visibility.Visible:Visibility.Collapsed;
            if(indices.Length==0)return;
            list.SelectedIndex=query.Length==0?Math.Max(0,Array.IndexOf(indices,box.SelectedIndex)):0;
            list.ScrollIntoView(list.SelectedItem);
        }
        void Finish(bool commit){
            int pos=list.SelectedIndex;
            popup.IsOpen=false;
            box.Focus();
            if(commit && pos>=0 && pos<indices.Length){
                int i=indices[pos];
                if(i<box.Items.Count && Equals(box.Items[i],options[i].item))box.SelectedIndex=i;
            }
        }
        search.TextChanged+=(_,_)=>Filter();
        panel.PreviewKeyDown+=(_,e)=>{
            if(e.Key is Key.Down or Key.Up or Key.PageUp or Key.PageDown){
                if(indices.Length>0){
                    int step=e.Key switch{Key.Down=>1,Key.Up=>-1,Key.PageUp=>-8,_=>8};
                    list.SelectedIndex=Math.Clamp(list.SelectedIndex+step,0,indices.Length-1);
                    list.ScrollIntoView(list.SelectedItem);
                }
            }else if(e.Key==Key.Enter){if(list.SelectedIndex>=0)Finish(true);}
            else if(e.Key==Key.Escape)Finish(false);
            else if(e.Key==Key.Tab){
                Finish(false);
                box.MoveFocus(new TraversalRequest(Keyboard.Modifiers.HasFlag(ModifierKeys.Shift)?
                    FocusNavigationDirection.Previous:FocusNavigationDirection.Next));
            }else return;
            e.Handled=true;
        };
        list.PreviewMouseLeftButtonUp+=(_,e)=>{
            if(ItemsControl.ContainerFromElement(list,e.OriginalSource as DependencyObject) is ListBoxItem row){
                list.SelectedIndex=list.ItemContainerGenerator.IndexFromContainer(row);
                e.Handled=true;Finish(true);
            }
        };
        void Close(object sender,RoutedEventArgs e)=>popup.IsOpen=false;
        box.Unloaded+=Close;
        if(Active!=null)Active.IsOpen=false;
        Active=popup;
        popup.Closed+=(_,_)=>{
            box.Unloaded-=Close;
            if(Active==popup)Active=null;
        };
        popup.Opened+=(_,_)=>{
            search.Focus();search.CaretIndex=search.Text.Length;
            if(list.SelectedIndex>=0)list.ScrollIntoView(list.SelectedItem);
        };
        if(initial.Length>0)search.Text=initial;else Filter();
        popup.IsOpen=true;
        return popup;
    }

    internal static ContextMenu Menu()
    {
        var menu=new ContextMenu{Placement=PlacementMode.Bottom,IsTextSearchEnabled=false};
        var search=SearchField();search.MinWidth=195;
        var field=new Grid();
        var hint=new TextBlock{Text="Search...",Margin=new Thickness(14,0,0,0),Foreground=Editor.ThemeBrush("MutedBrush"),
            VerticalAlignment=VerticalAlignment.Center,IsHitTestVisible=false};
        field.Children.Add(search);field.Children.Add(hint);
        var header=new MenuItem{Header=field,StaysOpenOnClick=true,Focusable=false};
        search.TextChanged+=(_,_)=>{
            hint.Visibility=search.Text.Length==0?Visibility.Visible:Visibility.Collapsed;
            foreach(var item in menu.Items.OfType<MenuItem>().Where(m=>m!=header))
                item.Visibility=Score(item.Header?.ToString()??"",search.Text)>=0?Visibility.Visible:Visibility.Collapsed;
        };
        search.PreviewKeyDown+=(_,e)=>{
            if(e.Key==Key.Down){
                menu.Items.OfType<MenuItem>().FirstOrDefault(m=>m!=header && m.IsEnabled && m.Visibility==Visibility.Visible)?.Focus();
                e.Handled=true;
            }
        };
        menu.Opened+=(_,_)=>{
            if(!menu.IsOpen)return;
            if(!menu.Items.Contains(header))menu.Items.Insert(0,header);
            search.Dispatcher.BeginInvoke(DispatcherPriority.Input,new Action(()=>{if(menu.IsOpen)search.Focus();}));
        };
        menu.Closed+=(_,_)=>{
            search.Clear();
            if(menu.Items.Contains(header))menu.Items.Remove(header);
        };
        return menu;
    }
}
