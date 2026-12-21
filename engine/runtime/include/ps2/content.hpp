#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ps2::content {
// Version 1 has one event/stat pair. No time, floats or unordered traversal.
enum class Event { pickup };
enum class Stat { gold };
struct Modifier {
    std::string_view id;
    Event event;
    Stat stat;
    int add, basisPoints;
};
class Registry {
    std::vector<Modifier> rules;
    static bool number(std::string_view s, int &v) {
        auto result = std::from_chars(s.data(), s.data()+s.size(), v);
        return result.ec == std::errc{} && result.ptr == s.data()+s.size() &&
               v >= -10000 && v <= 10000;
    }
public:
    // Blob storage must outlive the registry.
    bool load(std::string_view blob) {
        if (blob.substr(0,2) != "1|" || blob.back()==';') return false;
        blob.remove_prefix(2);
        std::vector<Modifier> next;
        while (!blob.empty()) {
            auto end = blob.find(';');
            auto row = blob.substr(0,end);
            auto a = row.find(','), b = row.rfind(',');
            if (a==b || next.size()>=64) return false;
            auto id = row.substr(0,a);
            auto dot = id.find('.');
            if (dot==0 || dot>31 || dot+1==id.size() || id.size()-dot>32 ||
                id.find('.',dot+1)!=id.npos || id.front()<'a' || id[dot+1]<'a' ||
                id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.")!=id.npos ||
                (!next.empty() && next.back().id>=id)) return false;
            Modifier m{id, Event::pickup, Stat::gold, 0, 0};
            if (!number(row.substr(a+1,b-a-1),m.add) || !number(row.substr(b+1),m.basisPoints)) return false;
            next.push_back(m);
            if (end==blob.npos) break;
            blob.remove_prefix(end+1);
        }
        rules.swap(next);
        return true;
    }
    unsigned apply(Event event, Stat stat, unsigned amount, unsigned cap) const {
        if (!amount || amount>cap) return amount;
        for (auto &m:rules) if (m.event==event && m.stat==stat) {
            auto scaled = (int64_t(amount)+m.add)*(10000+m.basisPoints)/10000;
            amount = unsigned(std::clamp<int64_t>(scaled,1,cap));
        }
        return amount;
    }
};
}
