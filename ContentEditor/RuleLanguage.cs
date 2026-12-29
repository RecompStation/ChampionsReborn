using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    string DescribeSkill(JsonObject skill)
    {
        string template=skill["template"]!.ToString();
        string power=skill["power"]?.ToString()??"—";
        string main=template switch{
            "fireRing"=>$"{Words(ActionKey(skill))} · {power} power · {skill["radius"]} ft",
            "heal"=>$"Restore {power}% health and heal nearby allies",
            "fireWeapons"=>$"Add fire damage for 10 seconds · {power} power",
            "riposte"=>$"10% chance to counterattack · {power} power",
            _ when template.StartsWith("passive")=>$"Add {power} {Words(template[7..]).ToLowerInvariant()} while learned",
            _=>SkillType(skill)
        };
        if(skill["progression"] is JsonObject table && table.Count>0)main=SkillType(skill)+" · custom rank values";
        else if(skill["mana"]!=null && skill["cooldown"]!=null && template is not ("trait" or "riposte") && !template.StartsWith("passive"))
            main+=$" · {skill["mana"]} mana · {CooldownText(skill["cooldown"])} cooldown";
        return $"{ClassLabel(skill)}   ·   Level {skill["level"]}   ·   Rank 1   ·   {main}";
    }

    static string RuleSummary(JsonObject rule)
    {
        string Get(string k,string fallback="")=>rule[k]?.ToString()??fallback;
        string Seconds(string key,int ticks)=>int.TryParse(Get(key,ticks.ToString()),out var n)?$"{n/(double)UpdatesPerSecond:0.###} s":"—";
        string trigger=Get("event","onHit"),action=Get("action","explosion"),amount=Get("amount","20");
        string start=trigger switch{
            "onHit"=>"When you hit", "onCritical"=>"When you land a critical hit", "onKill"=>"When you kill an enemy",
            "onHurt"=>"When you take damage", "onDodge"=>"When you dodge", "onBlock"=>"When you block",
            "onCast"=>"When you cast", "onContact"=>"When this skill hits", "periodic"=>"Every "+Seconds("interval",60),
            "onPetDeath"=>"When a summon dies", "onPetHit"=>"When a summon hits", "learned"=>"While learned",
            _=>Words(trigger)
        };
        var conditions=new List<string>();
        foreach(var (field,label) in new[]{("health","your health"),("mana","your mana"),("enemyHealth","enemy health")})
            if(Get(field,"0")!="0")conditions.Add($"{label} ≤ {Get(field)}%");
        if(Get("distance","0")!="0")conditions.Add($"enemy within {Get("distance")} ft");
        if(Get("status","any")!="any")conditions.Add("enemy "+Words(Get("status")).ToLowerInvariant());
        string weapon=Get("weapon","any")=="any"?"":Words(Get("weapon")).ToLowerInvariant();
        string match=Get("match","all");
        string condition=string.Join(match is "any" or "weaponAndAny"?" or ":" and ",conditions);
        if(weapon!="")condition=weapon+(condition==""?"":(match is "any" or "weaponOrAll"?" or (":" and (")+condition+")");
        if(condition!="")start+=" if "+condition;
        if(Get("requires")=="previousSuccess")start+=" after the previous rule succeeds";
        if(Get("requires")=="activeBuff")start+=" with an active buff";
        string recipient=Get("recipient","self");
        string target=recipient=="self"?"":" for "+Words(recipient).ToLowerInvariant();
        string duration=" for "+Seconds("duration",180);
        string unit=action is "maxHealth" or "maxMana" or "strength" or "intelligence" or "dexterity" or "stamina" or "armor"?""
            :action is "healthRegen" or "manaRegen"?"/s":"%";
        string effect=action switch{
            "heal"=>$"restore {amount} health"+target,"mana"=>$"restore {amount} mana"+target,
            "healParty"=>$"restore {amount} health for the party",
            "explosion"=>$"cause a {amount}-damage explosion","freeze"=>"freeze enemies"+duration,
            "burn" or "poison"=>action+" enemies"+duration,
            "expose" or "weaken" or "slow"=>$"{action} enemies by {amount}%"+duration,
            "knockback"=>$"push enemies back {amount} ft","pull"=>$"pull enemies {amount} ft","dash"=>$"dash {amount} ft",
            _=>Get("change","increase")+" "+(action=="damagePercent"?"damage":Words(action).ToLowerInvariant())+
               $" by {amount}{unit}"+target+(trigger=="learned"?"":duration)
        };
        if(trigger!="learned"){
            if(Get("chance","100")!="100")effect=Get("chance")+"% chance to "+effect;
            if(Get("every","1")!="1")effect+=" · once per "+Get("every")+" events";
            if(trigger!="periodic" && Get("interval","0")!="0")effect+=" · "+Seconds("interval",0)+" cooldown";
        }
        return start+", "+effect+".";
    }

    static JsonObject GuidedRule(string trigger,string action,string threshold,int limit,int amount,int chance)
    {
        var rule=new JsonObject{["event"]=trigger,["action"]=action,["amount"]=amount,["chance"]=chance};
        if(threshold!="")rule[threshold]=limit;
        if(action=="explosion" && trigger is "onHurt" or "onDodge" or "onBlock")rule["origin"]="caster";
        return rule;
    }

    void GuideRule(Action<JsonObject> add)
    {
        var body=new StackPanel{Margin=new Thickness(22)};
        var dialog=new Window{Owner=this,Title="Build a combat rule",Width=530,SizeToContent=SizeToContent.Height,
            WindowStartupLocation=WindowStartupLocation.CenterOwner,Background=ThemeBrush("SurfaceBrush"),
            Foreground=ThemeBrush("TextBrush"),Content=body};
        var when=Choice(["I hit an enemy","I defeat an enemy","I take damage","I dodge","I block"],"");
        var test=Choice(["No condition","My health is at or below","My mana is at or below"],"");
        var result=Choice(["Restore health","Restore mana","Cause an explosion"],"");
        var chance=new TextBox{Text="100"};
        var amount=new TextBox{Text="20"};
        var limit=new TextBox{Text="50"};
        var preview=Text("",16,"#263E46",true);
        body.Children.Add(Text("What should happen?",21,"#263E46",true));
        Line(body,Field("When",when),Field("Chance (%)",chance));
        Line(body,Field("If",test),Field("Threshold (%)",limit));
        Line(body,Field("Then",result),Field("Amount · 1–2000",amount));
        body.Children.Add(new Border{Child=preview,Padding=new Thickness(14),Margin=new Thickness(0,10,0,12),Background=ThemeBrush("PanelBrush")});
        body.Children.Add(Text("Adjust targets, timing and visuals after adding this rule.",13));
        var buttons=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Right,Margin=new Thickness(0,14,0,0)};
        var cancel=Btn("Cancel",dialog.Close);cancel.IsCancel=true;
        var commit=Btn("Add rule",()=>dialog.DialogResult=true,true);
        buttons.Children.Add(cancel);buttons.Children.Add(commit);body.Children.Add(buttons);
        JsonObject? rule=null;
        void Update(){
            limit.IsEnabled=test.SelectedIndex!=0;
            int.TryParse(limit.Text,out int value);
            commit.IsEnabled=false;
            if(!int.TryParse(chance.Text,out int percent) || percent is <1 or >100)preview.Text="Choose a chance from 1 to 100%.";
            else if(limit.IsEnabled && value is <1 or >100)preview.Text="Choose a threshold from 1 to 100%.";
            else if(!int.TryParse(amount.Text,out int strength) || strength is <1 or >2000)preview.Text="Enter a whole amount from 1 to 2000.";
            else{
                rule=GuidedRule(new[]{"onHit","onKill","onHurt","onDodge","onBlock"}[when.SelectedIndex],
                    new[]{"heal","mana","explosion"}[result.SelectedIndex],new[]{"","health","mana"}[test.SelectedIndex],
                    value,strength,percent);
                preview.Text=RuleSummary(rule);
                commit.IsEnabled=true;
            }
        }
        foreach(var input in new[]{chance,limit,amount})input.TextChanged+=(_,_)=>Update();
        foreach(var combo in new[]{when,test,result})combo.SelectionChanged+=(_,_)=>Update();
        Update();
        if(dialog.ShowDialog()==true && rule!=null)add(rule);
    }
}
