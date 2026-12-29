using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;

namespace RebornEditor;

internal static class Pack
{
    public static readonly string Root = FindRoot();
    static string FindRoot()
    {
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir != null; dir = dir.Parent)
            if (File.Exists(Path.Combine(dir.FullName,"ContentEditor","compiler.py")))
                return dir.FullName;
        throw new IOException("Keep RebornEditor.exe in the ChampionsReborn checkout.");
    }
    public static string At(string path) => Path.GetFullPath(path,Root);
    public static JsonObject Compiler(string action, string input = "")
    {
        string portable = At("engine/tools/portable/python/python.exe");
        var start = new ProcessStartInfo(File.Exists(portable) ? portable : "python") {
            WorkingDirectory = Root, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true,
            StandardInputEncoding = new UTF8Encoding(false),
            ArgumentList = {"-I","-B",At("ContentEditor/compiler.py"),action}
        };
        using var p = Process.Start(start)!;
        var stdout = p.StandardOutput.ReadToEndAsync();
        var stderr = p.StandardError.ReadToEndAsync();
        p.StandardInput.Write(input);
        p.StandardInput.Close();
        if (!p.WaitForExit(action=="library"?90000:15000)) { p.Kill(); throw new IOException("Content compiler timed out."); }
        if (p.ExitCode != 0) throw new IOException(stderr.Result);
        var result = JsonNode.Parse(stdout.Result)!.AsObject();
        if (result["error"] != null) throw new InvalidDataException(result["error"]!.ToString());
        return result;
    }
    public static string Print(JsonObject doc) => doc.ToJsonString(new JsonSerializerOptions {WriteIndented=true}) + "\n";
    public static JsonObject New(string id) => new() {
        ["schema"]=1, ["id"]=id, ["version"]=1, ["requires"]=new JsonObject { ["reborn"]=1 },
        ["definitions"]=new JsonArray(), ["labels"]=new JsonObject(), ["merchants"]=new JsonObject()
    };
    public static JsonObject Read(string path)
    {
        if (new FileInfo(path).Length > 131072) throw new IOException("Maximum manifest size is 128 KiB.");
        var doc = JsonNode.Parse(File.ReadAllText(path, new UTF8Encoding(false,true)),
            documentOptions:new JsonDocumentOptions { AllowDuplicateProperties=false })!.AsObject();
        if (doc["schema"]?.ToString()!="1" || doc["id"] is null || doc["version"] is null ||
            doc["requires"] is not JsonObject || doc["labels"] is not JsonObject || doc["definitions"] is not JsonArray defs)
            throw new InvalidDataException("Expected a schema 1 gameplay manifest.");
        var ids = new HashSet<string>();
        foreach (var node in defs) {
            var rule = node!.AsObject();
            if (rule["id"] is null || !ids.Add(rule["id"]!.GetValue<string>()))
                throw new InvalidDataException("Missing or duplicate definition ID.");
            foreach(var k in new[]{"effects","requirements"}) rule[k]?.AsObject();
            rule["lootAreas"]?.AsArray();
        }
        foreach(var entry in doc["merchants"]?.AsObject() ?? new JsonObject())
            foreach(var offer in entry.Value!.AsArray()) offer!.AsObject();
        foreach(var entry in doc["sets"]?.AsObject() ?? new JsonObject()) entry.Value!.AsObject();
        foreach(var node in doc["skills"]?.AsArray() ?? new JsonArray()){
            var skill=node!.AsObject();
            if(skill["id"] is null || !ids.Add(skill["id"]!.GetValue<string>()) ||
               skill["displayName"] is null || skill["template"] is null || skill["tree"] is null ||
               skill["slot"] is not JsonValue slot || !slot.TryGetValue<int>(out _) ||
               (skill["icon"] is JsonValue icon && !icon.TryGetValue<int>(out _)))
                throw new InvalidDataException("Missing or invalid skill identity, slot or icon.");
        }
        foreach(var node in doc["specializations"]?.AsArray()??new JsonArray()){
            var spec=node!.AsObject();
            if(spec["id"] is null || !ids.Add(spec["id"]!.ToString()) ||
               spec["class"] is null || spec["displayName"] is null ||
               spec["slot"] is not JsonValue slot || !slot.TryGetValue<int>(out _))
                throw new InvalidDataException("Missing or invalid specialization identity, class, name or slot.");
        }
        foreach(var entry in doc["assets"]?.AsObject()??new JsonObject()){
            var asset=entry.Value!.AsObject();
            if(asset["kind"] is not JsonValue)throw new InvalidDataException("Missing asset type for "+entry.Key);
        }
        foreach(var entry in doc["bindings"]?.AsObject()??new JsonObject())entry.Value!.AsObject();
        return doc;
    }
    public static void CheckId(string id, int max=31)
    {
        if (!Regex.IsMatch(id, @"\A[a-z][a-z0-9_]*\z") || id.Length > max)
            throw new InvalidDataException($"Use 1–{max} lowercase letters, digits or underscores. Start with a letter.");
    }
    public static void GearRef(JsonObject doc,string oldId,string? newId)
    {
        var profiles=(doc["classes"]?.AsArray().OfType<JsonObject>()??[])
            .Concat(doc["classOverrides"]?.AsObject().Select(p=>p.Value!.AsObject())??[]);
        foreach(var profile in profiles)
            foreach(var slot in new[]{"weapon","shield","chest","boots","gloves","helmet","leggings"})
                if(profile[slot]?.ToString()==oldId){
                    if(newId==null)profile.Remove(slot);
                    else profile[slot]=newId;
                }
    }
    public static void Ref(JsonObject doc, string oldId, string newId)
    {
        GearRef(doc,oldId,newId);
        foreach(var entry in doc["merchants"]?.AsObject() ?? new JsonObject())
            foreach(var offer in entry.Value!.AsArray())
                if(offer!["item"]?.ToString()==oldId) offer["item"]=newId;
        foreach(var rule in doc["definitions"]!.AsArray())
            if(rule!["set"]?.ToString()==oldId) rule["set"]=newId;
    }
    public static void RenamePack(JsonObject doc,string id)
    {
        CheckId(id);
        string old=doc["id"]!.ToString();
        if(id==old) return;
        if(id is "base" or "reborn") throw new InvalidDataException("Base and Reborn are reserved pack IDs.");
        string Rename(string key) => key.StartsWith(old+".",StringComparison.Ordinal) ? id+key[old.Length..] : key;
        foreach(var rule in doc["definitions"]!.AsArray()) {
            string key=rule!["id"]!.ToString();
            rule["id"]=Rename(key);
            Ref(doc,key,Rename(key));
        }
        foreach(var section in new[]{"sets","labels","skillTrees","assets","bindings"})
            if(doc[section] is JsonObject map)
                foreach(string key in map.Select(p=>p.Key).ToArray()) {
                    var value=map[key];
                    map.Remove(key);
                    map.Add(Rename(key),value);
                    if(section=="bindings" && value is JsonObject slots)
                        foreach(var slot in slots.Select(p=>p.Key).ToArray())slots[slot]=Rename(slots[slot]!.ToString());
                    if(section=="sets") Ref(doc,key,Rename(key));
                }
        foreach(var skill in doc["skills"]?.AsArray() ?? new JsonArray())
        {
            skill!["id"]=Rename(skill["id"]!.ToString());
            if(skill["tree"] is JsonArray jobs){
                for(int i=0;i<jobs.Count;i++)jobs[i]=Rename(jobs[i]!.ToString());
            }else if(skill["tree"] is JsonValue job)skill["tree"]=Rename(job.ToString());
        }
        foreach(var profile in doc["classes"]?.AsArray() ?? new JsonArray())
            profile!["id"]=Rename(profile["id"]!.ToString());
        foreach(var spec in doc["specializations"]?.AsArray()??new JsonArray()){
            spec!["id"]=Rename(spec["id"]!.ToString());
            spec["class"]=Rename(spec["class"]!.ToString());
        }
        doc["id"]=id;
    }
    public static void MoveFolder(string manifest,string target,byte[] original)
    {
        string source=Path.GetDirectoryName(manifest)!;
        string parent=Path.GetDirectoryName(target)!;
        Directory.CreateDirectory(parent);
        foreach(string path in new[]{manifest,source,Path.GetDirectoryName(source)!,parent})
            if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)
                throw new IOException("Cannot move linked pack paths.");
        if(File.Exists(target) || (Directory.Exists(target) &&
            ((File.GetAttributes(target)&FileAttributes.ReparsePoint)!=0 || Directory.EnumerateFileSystemEntries(target).Any())))
            throw new IOException("A folder or file already exists at the destination.");
        if(!File.ReadAllBytes(manifest).SequenceEqual(original))
            throw new IOException("The manifest changed on disk. Reopen it before moving.");
        // Only an empty placeholder may be replaced. Nonrecursive deletion
        // also fails if another process populated it during the checks.
        if(Directory.Exists(target))Directory.Delete(target,recursive:false);
        Directory.Move(source,target);
    }
    public static void Write(string path, string json, byte[]? previous)
    {
        string dir=Path.GetDirectoryName(path)!;
        Directory.CreateDirectory(dir);
        string temp=Path.Combine(dir,"."+Guid.NewGuid()+".tmp");
        try {
            File.WriteAllText(temp,json,new UTF8Encoding(false));
            if(previous==null) File.Move(temp,path);
            else {
                if(!File.ReadAllBytes(path).SequenceEqual(previous))
                    throw new IOException("This file changed on disk. Reopen it or save a separate copy.");
                File.Replace(temp,path,null);
            }
        } finally { if(File.Exists(temp)) File.Delete(temp); }
    }
}
