// Included by rta_scene.hpp inside ps2::scene. Read the player's local
// models without loading hostile AI or replacing the game's actor records.
namespace companions {
using Bytes=std::span<const std::uint8_t>;
using Rig=champions::animation::Rig;
using lmp::word;
using lmp::Archive;
// Companion proportions are cosmetic. Large bosses at full scale obscure
// the party and their collision still belongs to the friendly melee actor.
struct Definition {const char *name,*idle,*walk,*attack,*weapon;float scale=1.f;};
constexpr Definition choices[]={
    {"skeleton","1_idlea","1_run","1_ataka","swd1"},
    {"gooddog","idle1","charge","atak_front",""},
    {"amphian","idle_aggressive","run","attack_01",""},
    {"ant","idle_a","walk","attack1",""},
    {"antqueen","idle_a","walk","attack1","",.65f},
    {"archer1","idle","run","shoot",""},
    {"beetle","idle1a","walk","attack1",""},
    {"bubonian","idle1","run","attack1","sword"},
    {"cthulu","idle","run","atak_1","",.8f},
    {"cyclops","idle1","walk1","attack1","",.58f},
    {"cyclops2","idle1","walk1","attack1","",.58f},
    {"dozekar","idle1","run","attack_fnt","",.29f},
    {"drachnid","idle_01","run","attack_01","",.87f},
    {"droid","idle_aggressive","run","run",""},
    {"froglock","idle1","walk1","pokeatak","trident"},
    {"ghoul","idle1a","run1","attack1",""},
    {"goblin","idlea","run","attack1","g_sword1"},
    {"g_spawn","idle_01","walk","attack_spit","",.73f},
    {"hag","idle1","walk","large_atak",""},
    {"innoruuk","idle","walk1","hamtak1","hammer"},
    {"kobold","idle1","run","attack1",""},
    {"ldemon","idle1","run","attack1",""},
    {"minotaur","idle1","run","atak_f1","axe"},
    {"ogre","idle1","walk","attack1","hammer"},
    {"orc","idle","o1run","oattack1","osword1"},
    {"raloszek","idle","walk","attack1","sword",.6f},
    {"rat","idlea","rat_move","rat_move","",2.2f},
    {"rondo","idle","run","attack",""},
    {"samurai","idle1","run","attak1","sword1"},
    {"sant","idle_a","walk","attack1",""},
    {"scorpion","idle1","walk1","attack1","",.75f},
    {"sickcyc","idle1","walk1","attack1","",.58f},
    {"snobeast","idle","run","atak_f1","",.7f},
    {"spider","idle_1","run","attack1",""},
    {"udk","idlea","walk","attak1","sword"},
    {"ulthork","idle1","run","attack1","boneaxe",.77f},
    {"warboar","idle1","walk","atak_front",""},
    {"wraith","idle1","forward","attack1",""},
};
using Part=bridge::Models::Part;
inline Part mesh(Bytes vif,Bytes tex){
    Part part{};
    if(vif.size()<48 || tex.size()<768 || !vif[18] || vif[18]>64)return {};
    auto begin=word(vif,40),end=word(vif,40+4*vif[18]);
    if(end>vif.size() || end<begin || end-begin<64 || end-begin>1048576)return {};
    part.bytes=end-begin;
    std::memcpy(part.prefix,vif.data()+begin,64);
    part.variant=std::uint64_t(champions::content::check(tex.data()+512,256))<<32;
    return part;
}
struct Model {
    Part body{},hand{};
    engine::render::Socket socket{};
    Rig idle,walk,attack,longAttack,rise;
    bool attempted=false;
    void load(unsigned index){
        attempted=true;
        auto def=choices[index];
        Archive pack(index?def.name:"skelnorm");
        Archive extra(!index?"skelcom":index==24?"orc_weap":"");
        const Archive& motion=index?pack:extra;
        auto vif=pack.get(std::string(def.name)+".vif");
        if(!idle.load(motion.get(std::string(def.idle)+".anm")))return;
        body=mesh(vif,pack.get(std::string(def.name)+".tex"));
        walk.load(motion.get(std::string(def.walk)+".anm"));
        attack.load(motion.get(std::string(def.attack)+".anm"));
        if(!index){
            rise.load(extra.get("1_climbout.anm"));
            longAttack.load(extra.get("1_atakc.anm"));
        }
        if(*def.weapon){
            const auto& gear=(!index || index==24)?extra:pack;
            auto weapon=gear.get(std::string(def.weapon)+".vif");
            if(weapon.size()>=40 && vif.size()>=40 && weapon[19]<128){
                unsigned off=vif[34]*16+weapon[19]*52;
                if(off+52<=vif.size()){
                    socket.joint=word(vif,off);
                    std::memcpy(socket.local,vif.data()+off+4,48);
                    if(socket.valid(idle.bones.size()))hand=mesh(weapon,gear.get(std::string(def.weapon)+".tex"));
                }
            }
        }
    }
};
inline Model& get(unsigned index){
    static Model cache[std::size(choices)];
    auto& m=cache[index];
    if(!m.attempted){
        m.load(index);
        if(os::env("RTA_SKILL_TRACE")=="1")
            std::fprintf(stderr,"[pet-model] %s mesh=%u hand=%u idle=%u walk=%u attack=%u\n",choices[index].name,m.body.bytes,m.hand.bytes,m.idle.frames,m.walk.frames,m.attack.frames);
    }
    return m;
}
inline unsigned record(unsigned p){
    if(ld32(0x40400)!=0x314b4252 || !(ld32(p+12)&0x4000) || ld8(p+90)>=4 ||
       !(ld32(p+168)&0x400000) || !(std::bit_cast<float>(ld32(p+552))>0))return 0;
    for(unsigned i=0;i<6;i++){
        auto r=0x5b000+1024*ld8(p+90)+256+48*i;
        if(ld32(r)==p && ld32(r+4)==ld32(p+72) &&
           ld32(r+8)==ld32((g_options.pal?0x4da3f0:0x4d8af0)+ld8(p+90)*0x4c30+0x43d8))return r;
    }
    return 0;
}
inline bool submit(unsigned r,unsigned p,unsigned model,float (&local)[12],const float (&camera)[16]){
    auto id=ld32(r+40);
    unsigned index=id==11?0:id==90?1:id>=101?id-99:999;
    if(index>=std::size(choices))return false;
    static const bool audit=os::env("RTA_COMPANION_AUDIT")=="1";
    if(audit){
        static const bool checked=[]{
            for(unsigned j=0;j<std::size(choices);j++){
                auto& m=get(j);
                bool ok=m.body.bytes && (!*choices[j].weapon || m.hand.bytes);
                champions::Transform pose[64];
                for(auto clip:{&m.idle,&m.walk,&m.attack}){
                    ok=ok && clip->frames && clip->bones.size()==m.idle.bones.size();
                    for(unsigned f=0;ok && f<clip->frames;f++)ok=clip->evaluate(float(f),pose);
                }
                std::fprintf(stderr,"[pet-audit] %s %s\n",choices[j].name,ok?"ok":"failed");
            }
            return true;
        }();
        (void)checked;
    }
    auto& m=get(index);
    if(!m.body.bytes || !models.fits(unsigned(m.idle.bones.size())))return false;
    auto now=ld32(0x40000+3600+4*ld8(p+90)),age=now-ld32(r+20);
    // The melee actor keeps walking on layer zero while the weapon swings
    // on a separate channel. Inactive slots retain old pointers and clocks.
    unsigned layer=0, length=0;
    bool striking=false;
    static const unsigned shortAttack=[]{
        Archive source("skele_b");
        auto clip=source.get("atak1.anm");
        return word(clip,word(clip,8));
    }();
    const unsigned layers=ld8(p+280);
    for(unsigned i=0;i<layers && i<8;i++){
        const unsigned clip=ld32(p+284+32*i);
        if(!valid(clip,80))continue;
        const unsigned frames=ld32(clip+4);
        if(!i)length=frames;
        // Both idle and the short sword attack have 59 frames.
        const bool attack=id==90 ? frames==59 && ld32(clip)==32 :
            ld32(clip)==26 && (frames==119 || (frames==59 && shortAttack &&
            valid(clip,356) && ld32(clip+352)==shortAttack));
        if(attack){
            striking=true;
            length=frames;
            layer=i;
        }
    }
    float clock=std::bit_cast<float>(ld32(p+308+32*layer));
    if(!std::isfinite(clock))clock=0;
    bool moving=length==(id==90?19:41);
    bool rising=!striking && age<133 && id!=90 && (length==133 || age<12);
    auto& swing=length==119 && m.longAttack.frames?m.longAttack:m.attack;
    auto rig=rising && m.rise.frames?&m.rise:striking?&swing:moving?&m.walk:&m.idle;
    if(!rig->frames || rig->bones.size()!=m.idle.bones.size())rig=&m.idle;
    float time=std::fmod(float(age),float(rig->frames));
    if(rising && rig==&m.rise)time=age*(rig->frames-1)/133.f;
    else if((moving || striking) && length)time=std::clamp(clock/length,0.f,1.f)*(rig->frames-1);
    if(audit && frame_count()%5==0)
        std::fprintf(stderr,"[pet-pose] frame=%u p=%x layer=%u len=%u pose=%s time=%.1f\n",
            unsigned(frame_count()),p,layer,length,rig==&swing?"attack":rig==&m.walk?"walk":rig==&m.rise?"rise":"idle",time);
    Rig::Local state[64];champions::Transform palette[64];
    if(!rig->sample(time,state))return false;
    state[0].t[0]=state[0].t[1]=0;
    if(!rig->compose(state,palette) || !storePalette(std::span(palette).first(rig->bones.size())))return false;
    if(rising && !m.rise.frames)local[11]-=48.f*std::pow(1.f-age/133.f,2.f);
    unsigned i=models.poses++;
    auto& parent=models.pose[i];
    for(unsigned k=0;k<9;k++)local[k]*=choices[index].scale;
    bridge::Models::project(parent,local,camera);
    parent.first=models.joints;parent.count=unsigned(rig->bones.size());
    models.joints+=parent.count;
    models.identity[i]=actorIdentity(p,model);
    models.entity[i].origin={local[9],local[10],local[11]};
    models.classify(i,champions::EntityKind::enemy);
    auto add=[](Part part,unsigned owner){part.pose=owner;models.part[models.parts++]=part;};
    add(m.body,i);
    if(m.hand.bytes && models.poses<std::size(models.pose) && models.parts<256){
        unsigned j=models.poses++;
        auto& hand=models.pose[j];
        float bone[12];
        for(unsigned k=0;k<12;k++)bone[k]=models.joint[parent.first+m.socket.joint].m[k]/(k%4==3?64.f:4096.f);
        m.socket.compose(parent.base,bone,hand.base);
        hand.first=hand.count=0;
        models.entity[j].socket=m.socket;
        models.entity[j].gripAsset=m.hand.variant;
        models.classify(j,champions::EntityKind::equipment,i);
        add(m.hand,j);
    }
    return true;
}
}
