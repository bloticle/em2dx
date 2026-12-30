#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace em2dx::blotling {
// Steam globalscripts.ACH_Friended, DBC_DefeatCourtSpatter and
// VTL_Oasis_BlotlingEnemies distinguish team 3 (painted) from 2 (hostile).
constexpr unsigned friendly=3, hostile=2;
constexpr unsigned thinner=0, paint=1, physical=2, slow=11;

inline bool model(std::string_view path) {
    constexpr std::string_view bodies[]={
        "spatter/spatter1.nif","spatterafrica/spatterafrica.nif",
        "spatterasia/spatterasia.nif","spatterdarkbeauty/spatterdarkbeauty.nif",
        "spatterflower/spatterflower.nif","spatterhauntedmansion/spatterhauntedmansion.nif",
        "spatterpirates/spatterpirates1.nif","sweeper/sweeper1.nif",
        "spladoosh/spladoosh.nif","slobber/slobber1.nif","dropwing/dropwing.nif"
    };
    auto same=[](std::string_view a,std::string_view b) {
        if (a.size()!=b.size()) return false;
        for (size_t i=0;i<a.size();++i) {
            char c=a[i];
            if (c=='\\') c='/';
            if (c>='A' && c<='Z') c+=32;
            if (c!=b[i]) return false;
        }
        return true;
    };
    constexpr std::string_view root="characters/";
    // The runtime can return a mounted path instead of the pack-relative one.
    // Require the whole characters directory and body, including the boundary.
    for (std::string_view body:bodies) {
        const auto length=root.size()+body.size();
        if(path.size()<length) continue;
        auto start=path.size()-length;
        if(start && path[start-1]!='/' && path[start-1]!='\\') continue;
        if(same(path.substr(start,root.size()),root) && same(path.substr(start+root.size()),body)) return true;
    }
    return false;
}

// A projectile may report both a parent attachment and the actor that
// fired it. Search both links, closest first, at most four hops (blast, projectile, weapon, attachment). A hostile
// Blotling is still an owner and must stop the search just like a friendly.
template<class Actor,class Body,class Link>
Actor attacker(Actor source,Actor target,Body body,Link link) {
    if (!source || source==target) return {};
    if (body(source)) return source;
    constexpr unsigned hops=4;
    Actor queue[(1u<<(hops+1))-1]={source};
    unsigned end=1;
    for (unsigned depth=0,start=0;depth<hops && start<end;++depth) {
        const unsigned next=end;
        for (unsigned i=start;i<next;++i) {
            for (unsigned kind=0;kind<2;++kind) {
                auto a=link(queue[i],kind);
                if (!a || a==target) continue;
                unsigned j=0;
                while (j<end && queue[j]!=a) ++j;
                if (j!=end) continue;
                if (body(a)) return a;
                queue[end++]=a;
            }
        }
        start=next;
    }
    return {};
}

struct Hit {
    unsigned* types;
    float* amounts;
    unsigned count;
    bool damaging(unsigned i) const {
        return amounts[i]>0 && std::isfinite(amounts[i]);
    }
    bool candidate() const {
        if (!types || !amounts || !count || count>64) return false;
        for (unsigned i=0;i<count;++i)
            if ((types[i]==thinner || types[i]==physical) && damaging(i)) return true;
        return false;
    }
    // Steam's counter (9F4F96 -> 9858E0) consumes the first paint slot.
    // A zero or weak slot can hide the converted attack. Take the strongest
    // damage channel once, without stacking parallel damage on one contact.
    bool convert(unsigned source,unsigned target,float power=1) {
        if (source!=friendly || target!=hostile || !candidate()) return false;
        if (!(power>0) || !std::isfinite(power)) return false;
        unsigned out=0,slot=count;
        for (unsigned i=0;i<count;++i) {
            const auto kind=types[i];
            if (kind==paint || ((kind==thinner || kind==physical) && damaging(i))) {
                // Never rescale native paint already present in the event.
                float value=damaging(i)?amounts[i]:0.f;
                if (kind!=paint && std::isfinite(value*power)) value*=power;
                if (slot==count) {
                    slot=out++;
                    types[slot]=paint;
                    amounts[slot]=value;
                } else if (value>amounts[slot]) amounts[slot]=value;
            } else {
                types[out]=kind;
                amounts[out++]=amounts[i];
            }
        }
        count=out;
        return true;
    }
};
#if defined(_M_IX86)
// Steam stimulus immediately before the vulnerability calculation. The
// arrays are owned by the event. Leave the handles, impact data
// and any previously computed effective damage alone.
struct Contact {
    uintptr_t vtable;
    uint16_t kind,flags;
    uint32_t target,source;
    uint8_t impact[0x40];
    unsigned* types;
    unsigned count,capacity;
    float* amounts;
    unsigned amountCount,amountCapacity;
    const float* effective;
    unsigned effectiveCount;

    template<class Engine,class Team,class Link,class Append>
    bool route(uintptr_t expected,const Engine& engine,Team team,Link link,
               const float* paintSlow,Append append,float power=1,float slowScale=1) {
        if (vtable!=expected || kind!=14 || !source || !target || source==target ||
            count!=amountCount || count>capacity || amountCount>amountCapacity || effectiveCount) return false;
        Hit hit{types,amounts,count};
        if (!hit.candidate() || !engine.models_ready()) return false;
        auto victim=engine.resolve(target);
        if (!victim || team(victim)!=hostile || !engine.model(victim,model)) return false;
        auto actor=attacker(engine.resolve(source),victim,
            [&](auto object){ return engine.model(object,model)!=0; },link);
        if (!actor || !hit.convert(team(actor),hostile,power)) return false;
        count=amountCount=hit.count;
        // A08F20 adds the configured slow to native paint. Conversion happens
        // later, with a known recipient and all parts of the attack available.
        // Preserve an authored slow and add at most one per contact.
        const float added=paintSlow?*paintSlow*slowScale:0.f;
        if (added>0 && std::isfinite(added) && count<64) {
            for (unsigned i=0;i<count;++i) if (types[i]==slow) return true;
            // The engine may reallocate both arrays. Do not reuse hit afterwards.
            append(slow,added);
        }
        return true;
    }
};
static_assert(offsetof(Contact,target)==8 && offsetof(Contact,source)==12 &&
              offsetof(Contact,types)==0x50 && offsetof(Contact,amounts)==0x5c &&
              offsetof(Contact,effectiveCount)==0x6c && sizeof(Contact)==0x70);
#endif
} // namespace em2dx::blotling
