using System;
using System.IO;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;

namespace RebornEditor;

public partial class Editor
{
    static JsonObject? ObjectIn(JsonObject source,string section,string key){
        string member=section switch{
            "Items"=>"definitions","Sets"=>"sets","Skills"=>"skills","Trees"=>"specializations",
            "Classes"=>"classes","Assets"=>"assets",_=>""};
        if(source[member] is JsonObject map)return map[key] as JsonObject;
        return (source[member] as JsonArray)?.OfType<JsonObject>().FirstOrDefault(x=>x["id"]?.ToString()==key);
    }
    JsonObject? ObjectAt(string section,string key)=>ObjectIn(doc,section,key);
    bool CanRename(string section,string key)=>section!="Assets" && ObjectAt(section,key)!=null;
    bool CanDuplicate(string section,string key)=>ObjectAt(section,key)!=null || (section=="Classes" && NativeJobs.Contains(key));
    bool CanDelete(string section,string key)=>ObjectAt(section,key)!=null;

    void RenameCurrent(){
        var item=ObjectAt(page,selected);
        if(item==null || !CanRename(page,selected))return;
        var old=EntryName(page,selected);
        string? name=Ask("Rename "+old,"Display name",old);
        if(name==null || name==old)return;
        name=name.Trim();
        if(page is "Items" or "Sets")SetDisplayName(item,name,old);
        else{
            int max=page=="Skills"?27:22;
            if(name.Length==0 || name.Length>max || name.Any(c=>c<' ' || c>'~'))
                throw new InvalidDataException($"Use 1 to {max} printable characters.");
            item["displayName"]=name;
        }
        Refresh(false);
    }
    void RemoveCurrent(){
        var item=ObjectAt(page,selected);
        if(item==null)return;
        string key=selected;
        switch(page){
            case "Items":RemoveItem(item);break;
            case "Sets":RemoveSet(key);break;
            case "Skills":RemoveSkill(item);break;
            case "Trees":ConfirmRemoval("Trees",key,()=>DeleteSpecialization(item));break;
            case "Classes":RemoveClassEntry(key,item);break;
            case "Assets":RemoveAssetEntry(key);break;
        }
    }
    void RemoveAssetEntry(string key)=>ConfirmRemoval("Assets",key,()=>{
        AssetLibrary.Remove(key);Changed();Navigate("Assets");
    });
    void EquipmentActions(ContextMenu menu,string key,JsonObject item){
        if(item["type"]?.ToString() is "consumable" or "enhancement" || item.ContainsKey("damage"))return;
        var sets=new MenuItem{Header="Add to set"};
        foreach(string id in Sets.Where(s=>s!=item["set"]?.ToString())){
            var option=new MenuItem{Header=SetTitle(id),ToolTip=id};
            option.Click+=(_,_)=>Run(()=>{
                if(item["set"]!=null && !Confirm("Move "+ItemTitle(item)+" to "+SetTitle(id)+"?"))return;
                var draft=doc.DeepClone().AsObject();
                ObjectIn(draft,"Items",key)!["set"]=id;
                CommitBatch(draft,"Items",key);
            });
            sets.Items.Add(option);
        }
        if(sets.HasItems)menu.Items.Add(sets);
        foreach(var (slot,choices) in catalog["startGear"]!.AsObject()){
            if(!choices!.AsObject().Any(p=>p.Value?.ToString()==item["base"]?.ToString()))continue;
            var starters=new MenuItem{Header="Set starting "+slot+" for"};
            foreach(string job in NativeJobs.Concat(Classes.Select(c=>c["id"]!.ToString()))){
                string name=EntryName("Classes",job);
                var option=new MenuItem{Header=name,ToolTip=job};
                option.Click+=(_,_)=>Run(()=>{
                    if(!Confirm($"Replace the starting {slot} for new {name} characters with {ItemTitle(item)}?"))return;
                    var draft=doc.DeepClone().AsObject();
                    var target=ObjectIn(draft,"Classes",job);
                    if(target==null){
                        var overrides=(draft["classOverrides"]??=new JsonObject()).AsObject();
                        target=(overrides[job]??=DefaultClass(job)).AsObject();
                    }
                    target[slot]=key;
                    CommitBatch(draft,"Classes",job);
                });
                starters.Items.Add(option);
            }
            menu.Items.Add(starters);
        }
    }
    void WireRecords(){
        foreach(ListBoxItem row in Records.Items){
            var section=page;
            string key=(string)row.Tag;
            row.PreviewMouseDown+=(_,e)=>{
                if(e.ChangedButton==MouseButton.Middle){
                    e.Handled=true;Run(()=>OpenTab(section,key));
                }else if(e.ChangedButton==MouseButton.Right){
                    row.IsSelected=true;row.Focus();
                }
            };
            row.ContextMenuOpening+=(_,e)=>{
                e.Handled=true;Run(()=>RecordMenu(row,section,key));
            };
            row.ContextMenu=new ContextMenu();
        }
    }
    void RecordMenu(FrameworkElement anchor,string section,string key){
        var menu=new ContextMenu{PlacementTarget=anchor,Placement=anchor==recordTools?PlacementMode.Bottom:PlacementMode.MousePoint};
        void ActionEntry(string title,Action action,string gesture=""){
            var option=new MenuItem{Header=title,InputGestureText=gesture};
            option.Click+=(_,_)=>Run(action);
            menu.Items.Add(option);
        }
        void OnRow(Action action){
            if(page!=section || selected!=key)Navigate(section,key);
            if(selected==key)action();
        }
        var value=ObjectAt(section,key);
        if(key!="" && section!="Pack"){
            ActionEntry("Edit",()=>OnRow(()=>Form.BringIntoView()));
            ActionEntry("Open in new tab",()=>OpenTab(section,key),"Middle click");
            if(CanDuplicate(section,key))ActionEntry("Duplicate…",()=>OnRow(DuplicateCurrent),"Ctrl+D");
            if(CanRename(section,key))ActionEntry("Rename…",()=>OnRow(RenameCurrent),"F2");
            if(section=="Items" && value!=null){
                ActionEntry("Show preview",()=>OnRow(()=>{prefs.HidePreview=false;LayoutWorkspace();}));
                ActionEntry("Create variation…",()=>CreateItemWizard(source:value));
                EquipmentActions(menu,key,value);
                var shops=new MenuItem{Header="Add to shop"};
                foreach(var shop in Keys("shops")){
                    var target=new MenuItem{Header=shop=="hub"?"Hub / Firiona":Pretty(shop)};
                    target.Click+=(_,_)=>Run(()=>AddOffer(shop,key));shops.Items.Add(target);
                }
                menu.Items.Add(shops);
                ActionEntry("Bulk edit…",()=>BulkEdit());
            }
            if(section=="Classes"){
                ActionEntry("Edit skill tree",()=>OpenTab("Trees",key));
                ActionEntry("Add specialization…",()=>NewSpecialization(key));
            }
            if(section=="Skills" && value!=null){
                foreach(string tree in Assigned(value).Where(t=>JobKeys.Contains(t)||Specializations.Any(s=>s["id"]!.ToString()==t))){
                    ActionEntry("Open "+EntryName("Trees",tree)+" tree",()=>{
                        CurrentTab.Current=CapturePlace();
                        OpenTab("Trees",tree);treeFocus="s"+value["slot"];Draw(false);
                    });
                }
            }
            menu.Items.Add(new Separator());
            if(section is "Items" or "Skills" or "Classes" or "Trees" or "Assets" or "Sets")
                ActionEntry("Find references…",()=>FindReferences(section,key));
            if(value!=null){
                ActionEntry("Properties & changes…",()=>CompareEntries(section,key,key));
                if(copiedProperty is {} clip && clip.Section==section && clip.Kind==KindOf(section,value))
                    ActionEntry("Paste "+PropertyName(clip.Name),()=>PasteProperty(section,key));
                if(section is "Items" or "Skills")ActionEntry("Compare with…",()=>ChooseComparison(section,key));
            }
            if(Browsable){
                var id=LibraryKey(key);
                ActionEntry(library.Stars.Contains(id)?"Remove from favorites":"Add to favorites",()=>{
                    if(!library.Stars.Add(id))library.Stars.Remove(id);
                    library.Save();Refresh(false);
                });
            }
            ActionEntry("Copy ID",()=>Clipboard.SetText(key));
            if(CanDelete(section,key))ActionEntry("Delete…",()=>OnRow(RemoveCurrent),"Delete");
            menu.Items.Add(new Separator());
        }
        ActionEntry("Recent projects…",RecentProjects);
        ActionEntry(prefs.Dense?"Standard spacing":"Compact mode",()=>{prefs.Dense=!prefs.Dense;ApplyDensity();SaveWorkspace();});
        menu.IsOpen=true;
    }
}
