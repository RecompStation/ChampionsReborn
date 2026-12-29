using System;
using System.Linq;
using System.Text.Json.Nodes;
using System.Windows;
using System.Windows.Controls;

namespace RebornEditor;

public partial class Editor
{
    void CombatForm(JsonObject skill,string template)
    {
        var schema=catalog["ruleFields"]!.AsObject();
        var rules=skill["rules"]?.AsArray();
        bool active=template is "fireRing" or "native" or "heal" or "diseaseBolt" or "fireWeapons";
        string[] Choices(string key)=>schema[key]!.AsArray().Select(v=>v!.ToString()).ToArray();
        FrameworkElement Select(JsonObject obj,string key,string label,string[]? options=null,Action? reset=null){
            var names=options??Choices(key);
            string? slot=ReferenceEquals(obj,skill["travel"])?key switch{
                "castFx"=>"cast",
                "flightFx" when ActionKey(skill) is "bolt" or "chain"=>"travel",
                "hitFx"=>"impact","impactSound"=>"impactSound",
                "lingerFx" when template=="fireRing"=>"end",_=>null
            }:null;
            return Field(label,ContentChoice(names.Select(Words),Words(obj[key]?.ToString()??names[0]),choice=>{
                obj[key]=names.First(x=>Words(x)==choice);
                reset?.Invoke();Changed();Draw(false);
            },slot));
        }
        FrameworkElement Value(JsonObject obj,string key,string label,Action? update=null){
            var bounds=schema[key]!.AsArray();
            var input=new TextBox{Text=(obj[key]??bounds[2])!.ToString()};
            input.TextChanged+=(_,_)=>{
                if(int.TryParse(input.Text,out var n))obj[key]=n;else obj[key]=input.Text;
                Changed();update?.Invoke();
            };
            return Field($"{label}  ·  {bounds[0]}–{bounds[1]}",input);
        }
        var intro=Card("Combat rules");
        intro.Children.Add(Text("Rules run in order. Hits include attacks and spells. Secondary blasts don’t trigger hits. 60 ticks = 1 second.",13));
        void Add(JsonObject rule){
            (skill["rules"]??=new JsonArray()).AsArray().Add(rule);Changed();Draw(false);
            Scroll.UpdateLayout();
            var card=Form.Children.OfType<Border>().LastOrDefault(b=>ReferenceEquals(b.Tag,rule));
            if(card!=null)Scroll.ScrollToVerticalOffset(card.TranslatePoint(new Point(),Form).Y);
        }
        if((rules?.Count??0)<8)Line(intro,
            Btn("Build a rule…",()=>GuideRule(Add),true),
            Btn("+ Hit explosion",()=>Add(new(){["event"]="onHit",["action"]="explosion",["visual"]="embers"})),
            Btn("+ Mastery",()=>Add(new(){["event"]="learned",["action"]="damagePercent",["weapon"]="sword"})),
            Btn("+ Rule",()=>Add(new(){["event"]="onHurt",["action"]="heal"})));
        if((rules?.Count??0)<8){
            Line(intro,
                Btn("+ Party buff",()=>Add(new(){["event"]=active?"onCast":"onHit",["action"]="damagePercent",["recipient"]="party",
                    ["origin"]="caster",["duration"]=300,["amount"]=10,["visual"]="nature"})),
                Btn("+ Enemy debuff",()=>Add(new(){["event"]="onHit",["action"]="damagePercent",["recipient"]="enemies",
                    ["origin"]="struckEnemy",["duration"]=180,["amount"]=20,["change"]="decrease",["visual"]="arcane"})));
            if(active)intro.Children.Add(Btn("+ Cast projectile",()=>Add(new(){["event"]="onCast",["action"]="explosion",
                ["origin"]="nearestEnemy",["reach"]=20,["delivery"]="projectile",["speed"]=30,["trail"]="frost",
                ["visual"]="embers",["radius"]=5,["amount"]=20})));
        }
        var actions=Choices("action");
        bool Modifier(string a)=>Array.IndexOf(actions,a) is >=10 and <=24 or >=28;
        foreach(var node in rules??new JsonArray()){
            var r=node!.AsObject();
            int i=rules!.IndexOf(r);
            var fields=schema;
            string Get(string key)=>r[key]?.ToString()??fields[key]![0]!.ToString();
            int N(string key)=>int.TryParse((r[key]??fields[key]![2])?.ToString(),out var n)?n:0;
            string trigger=Get("event"),action=Get("action");
            bool learned=trigger=="learned",buff=Modifier(action);
            bool enemy=trigger is "onHit" or "onCritical" or "onKill" or "onContact" or "onPetHit";
            bool area=!buff && action is not ("heal" or "mana" or "healParty");
            bool move=action is "dash" or "pull" or "knockback";
            bool repeat=area && !move;
            bool selectable=(buff || action is "heal" or "mana") && !learned;
            bool targeted=selectable && Get("recipient")!="self";
            var panel=Card($"Rule {i+1}   ·   {Words(trigger)}   →   {Words(action)}");
            ((Border)panel.Parent).Tag=r;
            var sentence=Text(RuleSummary(r),15,"#263E46",true);
            panel.Children.Add(sentence);
            panel.AddHandler(TextBox.TextChangedEvent,new TextChangedEventHandler((_,_)=>sentence.Text=RuleSummary(r)));
            void ResetDelivery(){
                r.Remove("delivery");r.Remove("trail");r.Remove("afterFx");
            }
            void ResetTrigger(){
                ResetDelivery();
                r.Remove("requires");r.Remove("sustain");
                if(Get("event")=="learned"){
                    r.Remove("recipient");r.Remove("change");r.Remove("footprint");
                    if(!Modifier(action))r["action"]="damagePercent";
                    foreach(string k in new[]{"chance","every","interval","visual","repeats"})r.Remove(k);
                }
                if(Get("action")=="dash")r["origin"]="nearestEnemy";
                if(Get("event")=="periodic" && N("interval")==0)r["interval"]=60;
                if(Get("event") is not ("onHit" or "onCritical" or "onKill" or "onContact" or "onPetHit")){
                    r["origin"]=Get("action")=="dash"?"nearestEnemy":"caster";r.Remove("enemyHealth");r.Remove("distance");r.Remove("status");
                }else r.Remove("origin");
            }
            var events=Choices("event").Where(v=>(v!="onContact" || template=="fireRing") && (v!="onCast" || active)).ToArray();
            Line(panel,Select(r,"event","When",events,ResetTrigger),
                Select(r,"action","Then",actions.Where(a=>!learned || Modifier(a)).ToArray(),()=>{
                    ResetDelivery();r.Remove("recipient");r.Remove("change");r.Remove("footprint");
                    r["amount"]=Get("action")=="freeze"?1:10;r.Remove("growth");
                    r["origin"]=Get("action")=="dash"?"nearestEnemy":enemy?"struckEnemy":"caster";
                    if(!enemy){r.Remove("enemyHealth");r.Remove("distance");r.Remove("status");}
                    r.Remove("sustain");r.Remove("repeats");r.Remove("stacking");r.Remove("stacks");
                }));
            if(!events.Contains(trigger))panel.Children.Add(Text("Choose a trigger for this skill type.",13,"#943B26"));
            if(trigger=="onBlock" || trigger=="onDodge" || trigger=="onCritical")
                panel.Children.Add(Text("Use the corresponding chance modifier for Reborn combat rolls. Critical hits can also come from a native weapon roll.",13));
            if(selectable){
                bool creature=action=="heal" || catalog["creatureStats"]!.AsArray().Any(v=>v!.ToString()==action);
                var recipients=Choices("recipient").Where(v=>creature || v is not ("enemies" or "companions")).ToArray();
                Line(panel,Select(r,"recipient","Apply to",recipients,()=>{
                    if(Get("recipient")=="self"){r.Remove("footprint");ResetDelivery();}
                    else if(!enemy && Get("origin")=="struckEnemy")r["origin"]="caster";
                }));
                if(action is "damagePercent" or "damageReduction" or "movementSpeed")Line(panel,Select(r,"change",Words(action)));
                if(targeted)panel.Children.Add(Text(Get("recipient") switch{
                    "party"=>"Party includes you. The target cap applies to everyone.",
                    "companions"=>"Applies to your active summons in the area.",
                    "nearestAlly"=>"Only the ally closest to the center is selected. You are excluded.",
                    "enemies"=>"Only enemies in the area are affected. Players and summons are excluded.",
                    _=>"Allies include other players in the area. You are excluded."
                },12));
            }
            if(area && action!="dash" || targeted && Get("recipient")=="enemies"){
                panel.Children.Add(new SkillDiagram(r));
                panel.Children.Add(Text("White marks the caster facing right. Red marks a sample enemy. The outline shows the impact area.",12));
            }
            if(area || targeted){
                string[] origins=Choices("origin").Where(v=>(enemy || trigger=="onPetDeath" || v!="struckEnemy") && (action!="dash" || v!="caster")).ToArray();
                Line(panel,Select(r,"origin",action=="dash"?"Destination":"Center",origins,()=>{
                    if(Get("origin")=="caster"){r.Remove("delivery");r.Remove("trail");}
                }));
                if(Get("origin") is "nearestEnemy" or "weakestEnemy")Line(panel,Value(r,"reach","Search (ft)"));
                if(action!="dash"){
                    if(Get("origin")!="caster"){
                        Line(panel,Select(r,"delivery","Delivery",null,()=>{
                            if(Get("delivery")=="instant")r.Remove("trail");
                        }));
                        if(Get("delivery")=="projectile"){
                            if(Get("origin")=="forward")Line(panel,Value(r,"reach","Travel (ft)"));
                            if(!move)Line(panel,Value(r,"speed","Travel speed (ft/s)"));
                            Line(panel,Select(r,"trail","Travel effect"));
                            panel.Children.Add(Text("A shot travels to the chosen point. The effect resolves on arrival. Previous success checks launch.",12));
                        }
                    }
                    Line(panel,Select(r,"afterFx","Lingering effect"));
                    if(Get("afterFx")!="none")Line(panel,Value(r,"afterTicks","Lingering ticks"));
                    Line(panel,Value(r,"radius",Get("footprint")=="circle"?"Radius (ft)":"Reach (ft)"),Value(r,"limit","Target cap"));
                    Line(panel,Select(r,"footprint","Area shape"));
                    if(Get("footprint")=="line")Line(panel,Value(r,"width","Width (ft)"));
                    if(Get("footprint")=="cone")Line(panel,Value(r,"arc","Arc (degrees)"));
                    if(Get("footprint")!="circle")panel.Children.Add(Text("The area extends along the direction you face on impact.",12));
                    if(enemy && (!targeted || Get("recipient")=="enemies"))Line(panel,Select(r,"primary","Original victim"));
                }
            }
            if(action=="healParty")Line(panel,Value(r,"radius","Range (ft)"));
            var summary=Text("",13);
            void PreviewRule(){
                int.TryParse(skill["maxRank"]?.ToString(),out var rank);
                summary.Text=$"Rank 1   {N("amount")}     ·     Rank {rank}   {N("amount")+(long)(rank-1)*N("growth")}"+(repeat?$"     ·     {N("repeats")} pulse(s)":"");
            }
            string unit=move?"Distance (ft)":action is "healthRegen" or "manaRegen"?"Per second":
                Array.IndexOf(actions,action) is >=10 and <=17 or 20 or 25 or 26 or 4 or >=31?"Amount (%)":"Amount";
            if(action!="freeze"){
                Line(panel,Value(r,"amount",unit,PreviewRule),Value(r,"growth","Per rank",PreviewRule));
                panel.Children.Add(summary);PreviewRule();
            }
            if(move)Line(panel,Value(r,"speed",Get("delivery")=="projectile"?"Shot and movement (ft/s)":"Travel speed (ft/s)"));
            if(!learned){
                Line(panel,Value(r,"chance","Chance (%)"),Value(r,"every","Every N events"),Value(r,"interval",trigger=="periodic"?"Period":"Cooldown"));
                Line(panel,Select(r,"requires","Prerequisite",Choices("requires").Where(v=>v!="previousSuccess" || i>0).ToArray()),Select(r,"visual","Burst effect"));
                if(buff || action is "freeze" or "slow" or "poison" or "burn" or "expose" or "weaken"){
                    Line(panel,Value(r,"duration","Duration"),Select(r,"stacking","Reapplication"));
                    if(Get("stacking") is "extend" or "stack")Line(panel,Value(r,"stacks","Stack cap"));
                }
                if(repeat){
                    var pulses=new StackPanel();
                    void RefreshPulses(){
                        pulses.Visibility=N("repeats")>1?Visibility.Visible:Visibility.Collapsed;
                        PreviewRule();
                    }
                    Line(panel,Value(r,"repeats","Total pulses",RefreshPulses));
                    Line(pulses,Value(r,"delay","Ticks between pulses"),Select(r,"sustain","Pulse behavior",Choices("sustain").Where(v=>v!="holdButton" || trigger is "onCast" or "onHit" or "onContact").ToArray()),Value(r,"upkeep","Mana per extra pulse"));
                    pulses.Children.Add(Text("Stationary ends when you move. Follow caster moves the area with you. Hold button requires keeping a face or shoulder button held from the first pulse.",12));
                    panel.Children.Add(pulses);RefreshPulses();
                }
            }
            panel.Children.Add(Text("Conditions   ·   Set a limit to 0 to turn it off.",13));
            Line(panel,Select(r,"match","Match"),Select(r,"weapon","Equipment"));
            if(Get("match") is "weaponAndAny" or "weaponOrAll")
                panel.Children.Add(Text(Get("match")=="weaponAndAny"?"Requires the selected equipment and at least one enabled threshold or status.":"Requires the selected equipment or every enabled threshold and status.",12));
            Line(panel,Value(r,"health","Owner HP ≤ %"),Value(r,"mana","Owner mana ≤ %"));
            if(enemy || (learned && action is "damagePercent" or "criticalChance" or "criticalDamage" or "lifeSteal" or "manaSteal")){
                Line(panel,Value(r,"enemyHealth","Enemy HP ≤ %"),Value(r,"distance","Within (ft)"),Select(r,"status","Enemy status"));
            }
            panel.Children.Add(Text($"Use {{rule{i+1}}} in Details or Rank text for this rule’s amount. Tokens follow rule order.",12));
            Line(panel,Btn("Move up",()=>{
                if(i==0)return;rules.RemoveAt(i);rules.Insert(i-1,r);Changed();Draw(false);
            }),Btn("Remove rule",()=>{
                rules.RemoveAt(i);if(rules.Count==0)skill.Remove("rules");Changed();Draw(false);
            }));
        }
        if(!active)return;
        schema=catalog["travelFields"]!.AsObject();
        var areaCard=Card("Targeting and impact");
        if(template!="fireRing"){
            areaCard.Children.Add(Text("Aim turns the caster. Use On cast for extra effects at another location.",13));
            var deliveries=new[]{"ring","cone","bolt","chain","cloud"};
            string delivery=deliveries[0];
            Line(areaCard,Field("Replacement delivery",Choice(deliveries.Select(Words),Words(delivery),v=>delivery=deliveries.Single(x=>Words(x)==v))),
                Btn("Replace action",()=>{
                    if(!Confirm("Replace the original behavior with a modular spell? This clears original columns, companion groups and rank overrides. The skill ID, slot and combat rules stay the same."))return;
                    skill.Remove("progression");
                    ConfigureAction(skill,delivery);
                    Changed();Navigate("Skills",selected);
                }));
        }
        if(skill["travel"] is not JsonObject t){
            areaCard.Children.Add(Btn("Customize targeting and visuals",()=>{skill["travel"]=new JsonObject();Changed();Draw(false);}));
            return;
        }
        Line(areaCard,Select(t,"facing","Face on cast"));
        if(skill["companions"]!=null){
            Line(areaCard,Select(t,"origin","Summon center"));
            areaCard.Children.Add(Text("The group keeps its formation around the selected point. Caster uses the original spawn position. Check forward placement near walls.",12));
        }
        if((t["facing"]?.ToString()??"unchanged")!="unchanged" ||
           (skill["companions"]!=null && (t["origin"]?.ToString()??"caster")!="caster"))
            Line(areaCard,Value(t,"aimRange","Aim / summon range (ft)"));
        Section(SkillPage.Art);
        var stages=Card("Visual stages");
        ((Border)stages.Parent).Tag=t;
        if(template=="fireRing")stages.Children.Add(Text("Automatic uses the particle preset. Cones follow the selected arc and each fan lane has a separate trail. Hidden hides only the travelling effect.",12));
        Line(stages,Select(t,"castFx","Cast burst"),Select(t,"lingerFx",template=="fireRing"?"End of travel":"After cast"));
        if((t["lingerFx"]?.ToString()??"none")!="none")Line(stages,Value(t,"lingerTicks","Lingering ticks"));
        areaCard.Children.Add(Btn("Restore targeting and visual defaults",()=>{skill.Remove("travel");Changed();Draw(false);}));
        if(template!="fireRing")return;
        Line(stages,Select(t,"flightFx","Travel effect"),Select(t,"hitFx","Impact burst"));
        Line(areaCard,Select(t,"origin","Origin"),Select(t,"impactSound","Override hit sound"));
        if(ActionKey(skill)=="cone")Line(areaCard,Value(t,"arc","Arc (degrees)"));
        if(ActionKey(skill) is not ("bolt" or "chain") && t["origin"]?.ToString() is "nearestEnemy" or "weakestEnemy" or "forward")
            Line(areaCard,Number(skill,"range","Range (1–40 ft)"));
        if(ActionKey(skill)=="bolt"){
            Line(areaCard,Select(t,"aim","Aim",null,()=>{
                if(t["aim"]!.ToString()!="straight"){t.Remove("count");t.Remove("spread");}
            }),Value(t,"lifetime","Lifetime"));
            Line(areaCard,Value(t,"pierce","Extra hits"));
            var bounce=new StackPanel();
            void ShowBounce(bool show){
                bounce.Children.Clear();
                if(show)Line(bounce,Value(t,"bounce","Bounces"));
                else t.Remove("bounce");
            }
            areaCard.Children.Add(bounce);
            if(t["aim"]?.ToString()!="straight")ShowBounce(true);
            if(t["aim"]?.ToString()=="straight"){
                var fan=new StackPanel();
                void RefreshFan(){
                    bool multi=int.TryParse(t["count"]?.ToString(),out int n) && n>1;
                    ShowBounce(!multi);
                    fan.Visibility=multi?Visibility.Visible:Visibility.Collapsed;
                }
                Line(areaCard,Value(t,"count","Fan lanes",RefreshFan));
                Line(fan,Value(t,"spread","Spread (degrees)"));areaCard.Children.Add(fan);RefreshFan();
                areaCard.Children.Add(Text("Each lane has its own trail and hit budget. Bounces require one lane.",12));
            }
        }

    }
}
