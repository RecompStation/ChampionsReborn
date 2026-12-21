#include "ps2/content.hpp"
#include <cassert>
using namespace ps2::content;
int main(){
    Registry rules;
    auto pickup=[&](unsigned n){return rules.apply(Event::pickup,Stat::gold,n,99999999);};
    assert(rules.load("1|") && pickup(100)==100);
    assert(rules.load("1|reborn.test,3,500") && pickup(100)==108);
    assert(rules.load("1|base.a,3,500;reborn.b,-3,0") && pickup(100)==105);
    assert(!rules.load("1|x.a,1,0;x.a,1,0") && pickup(100)==105);
    assert(!rules.load("1|other.b,0,10001"));
    assert(pickup(0)==0 && pickup(99999998)==99999996);
}
