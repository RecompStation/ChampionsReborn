#pragma once
#include "ps2/os.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <deque>
#include <fstream>
#include <string>
#include <vector>

namespace ps2::achievements {
// This is a presentation cache. Only the library can issue an unlock.
// No title, point total or menu input is part of the synchronized simulation.
struct Entry {
    std::string id,name,description,category,icon,reward,date,summary,race,scope;
    int points{},job{-1};
    std::uint64_t progress{},target{};
    bool hidden{},below{};
    bool earned()const{return !date.empty();}
};
template<class T> inline bool number(const std::string& s,T& value){
    auto end=s.data()+s.size();
    auto r=std::from_chars(s.data(),end,value);
    return r.ec==std::errc{} && r.ptr==end;
}
inline bool parse(std::string line,Entry& e){
    // Legacy rows and above-name rewards use the original 15 columns.
    e.below=line.ends_with("\tbelow") && std::count(line.begin(),line.end(),'\t')==15;
    if(e.below)line.resize(line.size()-6);
    std::array<std::string,15> a;
    std::size_t start=0;
    for(auto& s:a){
        auto end=line.find('\t',start);
        if((end==line.npos)!=(&s==&a.back()))return false;
        s=line.substr(start,end-start);
        if(s.find_first_of("\r\n")!=s.npos)return false;
        start=end+1;
    }
    if(!number(a[5],e.points) || e.points<0 || e.points>9999 ||
       !number(a[7],e.progress) || !number(a[8],e.target) ||
       !number(a[13],e.job) || e.job < -1 || e.job>255 ||
       a[0].empty() || a[0].size()>48 || a[1].size()>24 || a[6].size()>20)return false;
    e.id=a[0];e.name=a[1];e.description=a[2];e.category=a[3];e.icon=a[4];e.reward=a[6];
    e.date=a[9];e.hidden=a[10]=="1";e.summary=a[11];e.race=a[12];e.scope=a[14];
    if(e.hidden){
        e=Entry{};
        e.id=a[0];e.hidden=true;e.name="Hidden Achievement";
    }
    return true;
}
struct Profile {
    using Clock=std::chrono::steady_clock;
    std::filesystem::path root;
    std::filesystem::file_time_type stamp{};
    std::vector<Entry> entries;
    std::deque<std::string> pending;
    std::string selected,equipped;
    Clock::time_point check{},until{};
    bool loaded=false,below=false;
    void refresh(bool initial=false){
        if(initial){
            auto path=os::path(os::env("RTA_SAVES"));
            if(os::env("RTA_READONLY")=="1" && !os::env("RTA_LOBBY_LIBRARY").empty())
                path=os::path(os::env("RTA_LOBBY_LIBRARY"));
            if(root!=path){*this=Profile{};root=path;}
        }
        if(root.empty())return;
        std::error_code ec;
        auto file=root/"achievements.tsv";
        auto time=std::filesystem::last_write_time(file,ec);
        if(ec || (!initial && loaded && time==stamp))return;
        std::ifstream input(file);
        std::string line;
        std::vector<Entry> next;
        while(std::getline(input,line)){
            if(!line.empty() && line.back()=='\r')line.pop_back();
            if(line.size()>4096 || next.size()>=200 || !parse(line,next.emplace_back()))return;
        }
        if(!input.eof() || input.bad())return;
        if(loaded)for(auto& row:next){
            if(row.earned() && row.date!="Retroactive" && std::any_of(entries.begin(),entries.end(),
                [&](auto& old){return old.id==row.id && !old.earned();}))pending.push_back(row.name);
        }
        entries=std::move(next);stamp=time;loaded=true;
        selected.clear();equipped.clear();below=false;
        std::ifstream choice(root/"achievement-title.txt");
        if(std::getline(choice,selected))
            for(auto& row:entries)if(row.id==selected && row.earned()){equipped=row.reward;below=row.below;}
    }
    bool toggle(const Entry& e){
        if(!e.earned() || e.reward.empty() || root.empty() || os::env("RTA_READONLY")=="1")return false;
        std::string id=e.id==selected?"":e.id;
        if(!os::replace_file(os::utf8(root/"achievement-title.txt"),id.data(),id.size()))return false;
        selected=id;equipped=id.empty()?"":e.reward;below=!id.empty() && e.below;
        return true;
    }
    std::string toast(){
        auto now=Clock::now();
        if(now>=check){check=now+std::chrono::seconds(1);refresh(root.empty());}
        if(pending.empty())return {};
        if(until!=Clock::time_point{} && now>=until){
            pending.pop_front();until={};
            return {};
        }
        if(until==Clock::time_point{})until=now+std::chrono::seconds(4);
        return "Achievement unlocked - "+pending.front();
    }
};
inline Profile profile;
inline std::string notification(){return profile.toast();}
inline std::string title(){return profile.equipped;}
}
