#pragma once
#include "online_game.hpp"
#include "coop_armor.hpp"
#include <vector>

namespace em2dx::coop::online::scripts {
inline uint64_t nameKey(Object);
}
namespace em2dx::coop::online::mechanisms {
// PC GetCurrentRotation / GetTotalRotation and SetReversed. The pointer
// in the entity component array is the secondary base at component+8.
inline bool supported() {
    const auto& g=players::game();
    static const bool ok=g.base &&
        g.match(0x100bfb8,"\xd9\x40\x64") && g.match(0x100c048,"\xd9\x40\x68") &&
        g.match(0xaa3486,"\x88\x51\x4c\xc2\x04\x00") &&
        g.match(0x100bf98,"\x0f\xb6\x15") && g.get<uintptr_t>(0x100bf9b)==g.at(0x1426198) &&
        g.match(0x100c64d,"\xe8\x7e\x75\xa9\xff") &&
        g.match(0xaa3bd0,"\x83\xec\x18\xd9\xee\x56\x8b\xf1") &&
        g.match(0x9cb9cf,"\x0f\xb6\x15") && g.get<uintptr_t>(0x9cb9d2)==g.at(0x1426230) &&
        g.match(0xaa5d10,"\x8b\x44\x24\x04\xd9\x44\x24\x0c") &&
        g.match(0xaa5d5a,"\xd9\x41\x74") && g.match(0xaa5530,"\x8b\x54\x24\x04\xd9\x02") &&
        g.match(0xaa5829,"\x88\x51\x44\xc2\x04\x00");
    return ok;
}
inline Object component(Object obj,bool spline) {
    const auto& g=players::game();
    auto indices=obj?field<Object>(obj,0x4c):nullptr;
    auto parts=obj?field<Object*>(obj,0x20):nullptr;
    if (!indices || !parts) return nullptr;
    auto type=g.get<uint8_t>(spline?0x1426230:0x1426198);
    if (type==255 || indices[type]==255) return nullptr;
    auto p=parts[indices[type]];
    return p && field<uintptr_t>(p,0)==g.at(spline?0x12aeae0:0x12ae438) &&
        field<uintptr_t>(p-8,0)==g.at(spline?0x12aec70:0x12ae5c8) ? p-8 : nullptr;
}
inline Mechanism rotation(Object p,uint64_t name) {
    return {name,0,field<float>(p,0x64),field<float>(p,0x68),p[0x4c]};
}
// The Vita receiver (8112BD4E) stores angle, accumulated angle and reverse.
// PC also stores a relative transform. Apply the angular difference through
// InstantRotateToPosition and preserve acceleration between snapshots.
inline bool rotate(Object p,const Mechanism& s,bool exact) {
    if (!p || !s.valid() || s.segment || !field<Object>(p,0x24)) return false;
    auto a=rotation(p,s.name);
    if (!a.valid()) return false;
    float diff=std::remainder(s.position-a.position,6.28318530718f);
    if (!exact && std::abs(diff)<.035f && s.reversed==a.reversed &&
        std::abs(s.motion-a.motion)<.035f) return true;
    if (std::abs(diff)>.0001f) {
        const float speed=field<float>(p,0x58);
        using Instant=void(__thiscall*)(Object,float);
        reinterpret_cast<Instant>(players::game().at(0xaa3bd0))(p,s.position);
        memcpy(p+0x58,&speed,4);
    }
    memcpy(p+0x64,&s.position,4);
    memcpy(p+0x68,&s.motion,4);
    p[0x4c]=uint8_t(s.reversed);
    return true;
}
inline Mechanism spline(Object p,uint64_t name,const std::vector<Object>& live) {
    auto a=field<Object>(p,0x80),b=field<Object>(p,0x84);
    if (!a || !b || a==b) return {};
    // A knot can be detached before its follower during streaming. Never
    // call GetName on a pointer absent from this pass's entity table.
    if (std::find(live.begin(),live.end(),a)==live.end() ||
        std::find(live.begin(),live.end(),b)==live.end()) return {};
    const auto first=scripts::nameKey(a),second=scripts::nameKey(b);
    if (!first || !second || first==second) return {};
    auto segment=fingerprint(reinterpret_cast<const char*>(&second),8,first);
    if (!segment) return {};
    // +98 can be uninitialized unless the pending stop is for this pair.
    const bool stopping=p[0x89] && a==field<Object>(p,0x90) && b==field<Object>(p,0x94);
    return {name,segment,field<float>(p,0x74),field<float>(p,0x3c),p[0x44],
        stopping?field<float>(p,0x98):-1.f};
}
inline void follow(Object p,const Mechanism& here,const Mechanism& s) {
    const auto& g=players::game();
    if (s.motion!=here.motion) {
        using Speed=void(__thiscall*)(Object,const float*);
        reinterpret_cast<Speed>(g.at(0xaa5530))(p,&s.motion);
    }
    if (s.reversed!=here.reversed) {
        const uint8_t v=uint8_t(s.reversed);
        using Reverse=void(__thiscall*)(Object,const uint8_t*);
        reinterpret_cast<Reverse>(g.at(0xaa5810))(p,&v);
    }
    if (s.stop>=0 && here.stop!=s.stop) {
        using Stop=bool(__thiscall*)(Object,Object,Object,float);
        reinterpret_cast<Stop>(g.at(0xaa5d10))(p,field<Object>(p,0x80),field<Object>(p,0x84),s.stop);
    }
    auto offset=s.phaseCorrection(here);
    if (offset) {
        auto phase=here.position+offset;
        memcpy(p+0x74,&phase,4);
    }
}
struct Sync {
    PathDrift drift{};
    bool needsReload{};
    uint64_t next{},trace{};
    unsigned cursor{};
    struct Local {Mechanism state;Object part;};
    // Only retain local pointers inside the current simulation-thread call.
    template<class Send> bool tick(Replication& peer,uint64_t now,Send send) {
        if (!supported()) return true;
        auto& incoming=peer.mechanisms;
        if (peer.host) {
            if (now<next) return true;
            next=now+80;
        } else {
            if (!incoming.count) return true;
            if (incoming.generation!=peer.scripts.generation || incoming.h.level!=peer.level ||
                incoming.session!=peer.session) {incoming.count=0;return true;}
        }
        struct Node {uint32_t id;Object obj;Node* next;};
        auto entities=players::game().get<Object>(0x1415928);
        auto table=entities?field<Node**>(entities,8):nullptr;
        if (!table) return true;
        const auto n=field<unsigned>(entities,12);
        if (n>1000000) return true;
        std::vector<Local> found;
        found.reserve(32);
        std::vector<Object> live;
        live.reserve((std::min)(n,4096u));
        unsigned visited=0;
        for (unsigned i=0;i<n;++i) for (auto node=table[i];node;node=node->next) {
            if (++visited>100000) return true;
            if (!node->id || !node->obj) continue;
            live.push_back(node->obj);
        }
        for (auto obj:live) {
            for (bool path:{false,true}) {
                auto p=component(obj,path);
                if (!p || (path && !field<Object>(p,0x80))) continue;
                auto name=scripts::nameKey(obj);
                if (name<=2) continue;
#ifdef EM2DX_NET_TEST
                if (path && twinTest() && !peer.host && peer.level==CastleState::room &&
                    field<float>(p,0x74)>.3f && field<float>(p,0x74)<.5f && DeleteFileW(L"em2dx-qa-phase.flag")) {
                    const float shifted=field<float>(p,0x74)+.12f;
                    memcpy(p+0x74,&shifted,4);
                    log_line("TWIN: forced guest spline lead=0.12 phase=%.4f",shifted);
                }
#endif
                auto s=path?spline(p,name,live):rotation(p,name);
                if (s.valid()) found.push_back({s,p});
            }
        }
        std::sort(found.begin(),found.end(),[](const Local& a,const Local& b){
            return a.state.name==b.state.name?bool(a.state.segment)<bool(b.state.segment):a.state.name<b.state.name;
        });
        auto same=[](const Local& a,const Local& b) {
            return a.state.name==b.state.name && bool(a.state.segment)==bool(b.state.segment);
        };
        MechanismPacket out{};
        unsigned matched=0,paths=0;
        for (unsigned j=0;j<found.size();++j) {
            auto i=(cursor+j)%found.size();
            auto& obj=found[i];
            if ((i && same(obj,found[i-1])) || (i+1<found.size() && same(obj,found[i+1]))) continue;
            if (peer.host) {
                out.objects[out.count++]=obj.state;
                paths+=obj.state.segment!=0;
                if (out.count==out.capacity) {cursor=unsigned(i+1);break;}
            } else for (unsigned k=0;k<incoming.count;++k) {
                auto& s=incoming.objects[k];
                if (!s.matches(obj.state)) continue;
                if (s.segment) {
                    follow(obj.part,obj.state,s);++paths;
#ifdef EM2DX_NET_TEST
                    if (twinTest() && peer.level==CastleState::room && obj.state.position!=s.position)
                        log_line("TWIN: spline target=%.4f before=%.4f after=%.4f",s.position,obj.state.position,field<float>(obj.part,0x74));
#endif
                }
                else if (!rotate(obj.part,s,false)) continue;
                ++matched;
                break;
            }
        }
#ifdef EM2DX_NET_TEST
        if (twinTest() && now>=trace) {
            log_line("TWIN: components host=%u found=%u samples=%u splines=%u",unsigned(peer.host),
                unsigned(found.size()),peer.host?out.count:matched,paths);
            trace=now+3000;
        }
#endif
        if (!peer.host) {
            for (unsigned k=0;k<incoming.count;++k) {
                const auto& remote=incoming.objects[k];
                if (!remote.segment) continue;
                unsigned named=0;
                bool wrong=false;
                for (const auto& local:found) {
                    if (local.state.name!=remote.name || !local.state.segment) continue;
                    ++named;
                    wrong=!remote.matches(local.state);
                }
                // Unloaded scenery elsewhere in the room is normal. Only
                // recover a unique, live follower on the wrong path.
                if (now-drift.last>1500) {drift={};needsReload=false;}
                if (drift.observe(remote.name,named==1 && wrong,now)) needsReload=true;
                if (!drift.name) needsReload=false;
            }
            incoming.count=0;
        }
        if (!out.count) return true;
        peer.stamp(out);
        return send(&out,out.bytes());
    }
};
}
