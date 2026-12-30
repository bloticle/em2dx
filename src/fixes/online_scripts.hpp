#pragma once
#include "online_game.hpp"
#include "coop_armor.hpp"
#include "online_mechanisms.hpp"
#include <array>
#include <string>

namespace em2dx::coop::online::scripts {
using Native=int(__cdecl*)(Object);
using Load=bool(__thiscall*)(Object,const void*,unsigned,const char*);
using Compile=int(__cdecl*)(Object,const void*,unsigned,const char*);
using Call=void(__cdecl*)(Object,int,int);
struct Asset {const char* name;uint64_t original,overlay;};
inline constexpr Asset catalog[]={
#include "vita_scripts.inc"
};
inline std::array<std::string,std::size(catalog)> data;
inline InlineHook chunks,waitHook,playerHook;
inline Replication* active{};
inline bool supported{},overlay{},broken{};
inline Object bound{};
inline unsigned failures{};
inline bool changed{},guestRole{};
inline bool enabled() {return active && active->hosted && active->ready && active->together() &&
    active->scripts.room==active->level && active->scripts.generation && !active->party.pending;}

struct Value {unsigned kind,bits;};
inline Value* base(Object vm) {return field<Value*>(vm,0x28);}
inline Value* top(Object vm) {return field<Value*>(vm,0x24);}
#if defined(EM2DX_NET_TEST)
inline int __cdecl traceStep(Object vm) {
    if (top(vm)>base(vm) && base(vm)->kind==4) {
        auto p=reinterpret_cast<const char*>(base(vm)->bits+12);
        log_line("TWIN: coroutine %.90s",p);
    }
    return 0;
}
inline InlineHook errorHook;
inline int __cdecl panic(Object vm) {
    log_line("HKS: panic vm=%p depth=%d kind=%x",vm,int(top(vm)-base(vm)),
        top(vm)>base(vm)?top(vm)[-1].kind:0);
    if (top(vm)>base(vm) && top(vm)[-1].kind==4)
        log_line("HKS: fatal %.450s",reinterpret_cast<const char*>(top(vm)[-1].bits+12));
    return errorHook.original<Native>()(vm);
}
inline InlineHook failuresHook[2];
template <unsigned N> int __cdecl exception(Object vm,int code) {
    auto t=top(vm);
    log_line("HKS: exception=%d vm=%p depth=%d kind=%x",code,vm,int(t-base(vm)),t[-1].kind);
    if ((t[-1].kind&15)==4) log_line("HKS: reason %.450s",reinterpret_cast<const char*>(t[-1].bits+12));
    return failuresHook[N].original<int(__cdecl*)(Object,int)>()(vm,code);
}
#endif
inline void setTop(Object vm,Value* p) {memcpy(vm+0x24,&p,sizeof(p));}
inline void push(Object vm,unsigned kind,unsigned v) {
    auto p=top(vm);
    *p={kind,v};
    setTop(vm,p+1);
}
inline int boolean(Object vm,bool b) {push(vm,1,b);return 1;}
inline int __cdecl connected(Object vm) {return boolean(vm,enabled());}
// Keep the client's local copies of host-authored triggers suppressed
// through holds and socket replacement while the alternate scripts run.
inline int __cdecl client(Object vm) {return boolean(vm,guestRole);}
inline int __cdecl server(Object vm) {return boolean(vm,enabled() && active->host);}
inline int __cdecl networkPlayer(Object vm) {
    auto pm=players::manager();
    if (!enabled() || active->host || !pm || !field<unsigned>(pm,0x124))
        return playerHook.original<Native>()(vm);
    push(vm,2,field<unsigned>(pm,0x124));
    return 1;
}
// Match the calling script's constants and call offset. HKS specializes
// opcodes in place, so instruction bytes alone are not a stable identifier.
inline unsigned site(Object vm) {
    auto frame=field<Object>(vm,0x14);
    if (!frame || frame<=field<Object>(vm,0xc) || frame>=field<Object>(vm,0x10)) return 0;
    auto stack=field<Value*>(frame,0);
    if (!stack || (stack[-1].kind&15)!=9) return 0;
    auto closure=reinterpret_cast<Object>(stack[-1].bits);
    auto first=field<unsigned>(closure,0x15),next=field<unsigned>(frame,4);
    if (!first || next<=first+8 || next-first>65536 || (next-first)%4) return 0;
    auto code=reinterpret_cast<unsigned*>(next);
    auto idx=(code[-3]>>8)&0x1ffff;
    if (idx>2048) return 0;
    auto k=field<Value*>(closure,0x11);
    if (!k || (k[idx].kind&15)!=4) return 0;
    uint64_t hash=next-first;
    for (unsigned i=0;i<=idx;++i) if ((k[i].kind&15)==4 && k[i].bits) {
        auto str=reinterpret_cast<Object>(k[i].bits);
        auto len=field<unsigned>(str,4)&0x3fffffff;
        if (len && len<512) hash=fingerprint(reinterpret_cast<char*>(str+12),len,hash);
    }
    return unsigned(hash)|1;
}
inline int __cdecl wait(Object vm) {
    if (!enabled()) return waitHook.original<Native>()(vm);
    unsigned source{};
    __try {source=site(vm);} __except(EXCEPTION_EXECUTE_HANDLER) {source=0;}
    if (!source) source=1;
    auto& sync=active->scripts;
    const bool entering=!sync.gate.since || sync.gate.complete;
    bool ok=sync.poll(active->host,source,GetTickCount64());
    if (entering || ok) log_line("ONLINE: stream gate=%x host=%u ready=%u",source,unsigned(active->host),unsigned(ok));
    return boolean(vm,ok);
}

inline uint64_t nameKey(Object obj) {
    if (!obj) return 0;
    // Steam GetName, 958D7A. Borrow the string for the duration of this call.
    using Name=const char**(__thiscall*)(Object);
    auto s=field<Name>(field<Object>(obj,0),0x18)(obj);
    if (!s || !*s) return 0;
    auto n=strnlen(*s,256);
    return n && n<256?travel::key({*s,n}):0;
}
inline uint64_t encode(unsigned handle) {
    if (!handle) return 0;
    auto pm=players::manager();
    if (pm && handle==field<unsigned>(pm,0x14)) return 1;
    if (pm && handle==field<unsigned>(pm,0x124)) return 2;
    const auto& g=players::game();
    armor::Engine world{g,nullptr,g.get<Object>(0x1415928),nullptr,nullptr};
    return world.entities?nameKey(world.resolve(handle)):0;
}
inline unsigned resolve(uint64_t key) {
    if (!key) return 0;
    auto pm=players::manager();
    if (key<=2) return pm?field<unsigned>(pm,key==1?0x14:0x124):0;
    struct Node {unsigned id;Object actor;Node* next;};
    auto entities=players::game().get<Object>(0x1415928);
    if (!entities) return 0;
    auto buckets=field<Node**>(entities,8);
    auto count=field<unsigned>(entities,12);
    if (!buckets || count>1000000) return 0;
    unsigned id=0,seen=0;
    for (unsigned i=0;i<count;i++) for (auto n=buckets[i];n;n=n->next) {
        if (++seen>100000) return 0;
        if (!n->id || !n->actor || nameKey(n->actor)!=key) continue;
        if (id) return 0; // Ambiguous local name. Do not choose a random instance.
        id=n->id;
    }
    return id;
}
inline int __cdecl missing(Object) {
    if (++failures<=8) log_line("ONLINE: unrecognized local script operation");
    if (enabled()) active->scripts.failed=true;
    return 0;
}
inline bool handle(Value v) {return v.kind==0 || v.kind==2;}
// Vita NetworkSyncRotateToPosition calls 8112BCE8 only on the server.
// Use Steam's own GetCurrentRotation argument reader (100BF60) so group
// names and _self() handles both resolve the same way as in the script.
inline int __cdecl syncRotation(Object vm) {
    if (!enabled() || !active->host || !mechanisms::supported() || top(vm)-base(vm)!=1) return 0;
    const auto& g=players::game();
    unsigned char args[0x60]{};
    memcpy(args+4,&vm,4);
    using Setup=void(__thiscall*)(Object);
    using Read=void(__thiscall*)(Object,Object*);
    Object actor{};
    reinterpret_cast<Setup>(g.at(0x932180))(args+8);
    reinterpret_cast<Read>(g.at(0x90d7e0))(args,&actor);
    reinterpret_cast<Setup>(g.at(0x90b660))(args);
    auto p=mechanisms::component(actor,false);
    if (!p) return 0;
    const auto state=mechanisms::rotation(p,nameKey(actor));
    if (!state.valid() || !active->scripts.submit({state.name,0,508,state.position,state.motion,state.reversed}))
        return missing(vm);
#ifdef EM2DX_NET_TEST
    if (twinTest()) log_line("TWIN: submitted rotation id=508 angle=%.3f travel=%.3f",state.position,state.motion);
#endif
    return 0;
}
inline int __cdecl send(Object vm) {
    auto a=base(vm);
    if (!enabled() || !active->host || top(vm)-a!=4 || a[0].kind!=3 || a[1].kind!=3 ||
        !handle(a[2]) || !handle(a[3])) return missing(vm);
    float id{},v{};
    memcpy(&id,&a[0].bits,4);memcpy(&v,&a[1].bits,4);
    if (!(id>=1 && id<=1024 && id==std::floor(id))) return missing(vm);
    const auto self=encode(a[2].kind?a[2].bits:0);
    const auto actor=encode(a[3].kind?a[3].bits:0);
    if ((!self && a[2].kind) || (!actor && a[3].kind) ||
        !active->scripts.submit({self,actor,unsigned(id),v})) return missing(vm);
    log_line("ONLINE: authored action=%u sent=%u",unsigned(id),active->scripts.queued);
    return 0;
}
// FireThread copies the current event context when scheduling a coroutine.
// Restore it immediately so unrelated scripts retain their own activators.
inline int __cdecl thread(Object vm) {
    auto a=base(vm);
    auto mgr=players::game().get<Object>(0x1415910);
    if (!mgr || top(vm)-a!=3 || (a[0].kind&15)!=9 || !handle(a[1]) || !handle(a[2]))
        return boolean(vm,false);
    unsigned saved[2],context[]{a[1].kind?a[1].bits:0,a[2].kind?a[2].bits:0};
    memcpy(saved,mgr+12,8);
    memcpy(mgr+12,context,8);
    setTop(vm,a+1);
    reinterpret_cast<Native>(players::game().at(0x95af40))(vm);
    memcpy(mgr+12,saved,8);
    return boolean(vm,true);
}

inline bool compile(Object vm,const char* code,unsigned size) {
    int status=reinterpret_cast<Compile>(players::game().at(0x947060))(vm,code,size,"=EM2DX");
    if (!status) return true;
    log_line("ONLINE: HKS compile failed status=%d",status);
    return false;
}
inline bool defined(Object vm,std::string_view name) {
    auto t=field<Object>(vm,0x3c);
    if (!t || field<unsigned>(vm,0x38)!=5) return false;
    auto slots=field<Value*>(t,0x14);
    auto count=field<unsigned>(t,0x10)+1;
    if (!slots || count>131072) return false;
    for (unsigned i=0;i<count;i++) {
        const Value& key=slots[i*2];
        if (key.kind!=4 || !key.bits) continue;
        auto s=reinterpret_cast<Object>(key.bits);
        if ((field<unsigned>(s,4)&0x3fffffff)==name.size() && !memcmp(s+12,name.data(),name.size()))
            return slots[i*2+1].kind!=0;
    }
    return false;
}
inline bool init(Object mgr) {
    auto vm=field<Object>(mgr,4);
    if (bound==vm && bound && defined(vm,"__EM2DXDispatch")) return true;
    const auto& g=players::game();
    using Register=void(__thiscall*)(Object,const char*,Native);
    auto reg=reinterpret_cast<Register>(g.at(0x90c190));
    reg(mgr,"IsNetworkConnected",connected);
    reg(mgr,"IsNetworkClient",client);
    reg(mgr,"IsNetworkServer",server);
    reg(mgr,"NetworkSyncRotateToPosition",syncRotation);
    reg(mgr,"__EM2DXSend",send);
    reg(mgr,"__EM2DXThread",thread);
    reg(mgr,"__EM2DXMissing",missing);
#if defined(EM2DX_NET_TEST)
    if (twinTest()) reg(mgr,"__EM2DXStep",traceStep);
#endif
    auto depth=top(vm)-base(vm);
    if (compile(vm,data[0].data(),unsigned(data[0].size()))) {
        reinterpret_cast<Call>(g.at(0x9299c0))(vm,0,0);
        if (top(vm)-base(vm)==depth) {
            bound=vm;
            log_line("ONLINE: HKS script bridge initialized dispatch=%d role=%d",int(defined(vm,"__EM2DXDispatch")),int(defined(vm,"IsNetworkClient")));
            return defined(vm,"__EM2DXDispatch");
        }
    }
    setTop(vm,base(vm)+depth);
    broken=true;
    return false;
}

inline bool __fastcall load(Object mgr,void*,const void* bytes,unsigned size,const char* name) {
    auto original=chunks.original<Load>();
    if (!overlay || broken || !name || !bytes || !size) return original(mgr,bytes,size,name);
    std::string_view path{name};
    path.remove_prefix(path.find_last_of("/\\")+1);
    for (unsigned i=1;i<data.size();i++) {
        auto& m=catalog[i];
        if (_stricmp(m.name,path.data())) continue;
        if (fingerprint(static_cast<const char*>(bytes),size)!=m.original) {
            log_line("ONLINE: unexpected script version %s",m.name);
            broken=true;
            break;
        }
        auto& b=data[i];
        bool ok=original(mgr,b.data(),unsigned(b.size()),name);
        changed=true;
        log_line("ONLINE: mounted %s ok=%d",m.name,int(ok));
        if (ok) return true;
        broken=true;
        break;
    }
    return original(mgr,bytes,size,name);
}

// The retail loader first runs each module in a private table, then
// publishes named closures. Do all writes through HKS. Its incremental
// collector can already have marked one side of a pair at activation time.
struct Pair { unsigned pc,online; };
inline std::array<Pair,128> selected{};
inline unsigned selectedCount{};
inline bool wasOnline{};
inline void select(bool online) {
    guestRole=online && active && !active->host;
    if (!overlay || broken) return;
    auto mgr=players::game().get<Object>(0x1415700);
    auto vm=mgr?field<Object>(mgr,4):nullptr;
    if (vm!=bound) {
        selectedCount=0;bound=nullptr;wasOnline=false;
    }
    if (!vm || (!changed && online==wasOnline)) return;
    if (online && !init(mgr)) {broken=true;return;}
    if (!bound || field<Object>(mgr,4)!=bound) return;
    auto t=field<Object>(bound,0x3c);
    if (!t || field<unsigned>(bound,0x38)!=5) return;
    auto slots=field<Value*>(t,0x14);
    auto n=field<unsigned>(t,0x10)+1;
    if (!slots || !n || n>131072) return;
    auto name=[](Value k)->std::string_view {
        if (k.kind!=4 || !k.bits) return {};
        auto p=reinterpret_cast<Object>(k.bits);
        return {reinterpret_cast<const char*>(p+12),field<unsigned>(p,4)&0x3fffffff};
    };
    std::array<Pair,128> next{};
    std::string swap;
    unsigned count=0;
    constexpr std::string_view prefix="EM2DXOnline_";
    for (unsigned i=0;i<n;i++) {
        auto& alt=slots[2*i+1];
        if ((alt.kind&15)!=9) continue;
        auto key=name(slots[2*i]);
        if (!key.starts_with(prefix)) continue;
        key.remove_prefix(prefix.size());
        for (unsigned j=0;j<n;++j) {
            auto& original=slots[2*j+1];
            if ((original.kind&15)!=9 || name(slots[2*j])!=key) continue;
            bool swapped=false;
            for (unsigned k=0;k<selectedCount;++k)
                if (selected[k].pc==alt.bits && selected[k].online==original.bits) swapped=true;
            if (count==next.size()) {broken=true;return;}
            if (swapped!=online) {
                if (key.empty() || key.size()>128 || key.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=std::string_view::npos) {
                    broken=true;return;
                }
                const std::string pc(key),other=std::string(prefix)+pc;
                swap+=pc+","+other+"="+other+","+pc+"\n";
            }
            next[count++]=swapped?Pair{alt.bits,original.bits}:Pair{original.bits,alt.bits};
            break;
        }
    }
    if (!swap.empty()) {
        auto depth=top(bound)-base(bound);
        if (!compile(bound,swap.data(),unsigned(swap.size()))) {
            setTop(bound,base(bound)+depth);broken=true;return;
        }
        reinterpret_cast<Call>(players::game().at(0x9299c0))(bound,0,0);
    }
    selected=next;selectedCount=online?count:0;
    changed=false;wasOnline=online;
    log_line("ONLINE: HKS activation=%d pairs=%u",int(online),count);
}
inline bool deliver(const ScriptAction& action) {
    auto mgr=players::game().get<Object>(0x1415700);
    if (!bound || !mgr || field<Object>(mgr,4)!=bound || broken) return false;
    unsigned self=resolve(action.self),actor=resolve(action.activator);
    if ((action.self && !self) || (action.activator && !actor)) return false;
    if (action.id==508) {
        const auto& g=players::game();
        armor::Engine engine{g,nullptr,g.get<Object>(0x1415928),nullptr,nullptr};
        if (!mechanisms::supported() || !engine.entities || !action.valid()) return false;
        auto rot=mechanisms::component(engine.resolve(self),false);
        const auto ok=mechanisms::rotate(rot,{action.self,0,action.value,action.travel,action.reversed},true);
#ifdef EM2DX_NET_TEST
        if (ok && twinTest()) log_line("TWIN: applied rotation id=508 angle=%.3f travel=%.3f",field<float>(rot,0x64),field<float>(rot,0x68));
#endif
        return ok;
    }
    auto vm=bound;
    const auto depth=top(vm)-base(vm);
    constexpr char dispatcher[]="return __EM2DXDispatch(...)";
    bool ok=false;
    if (compile(vm,dispatcher,sizeof(dispatcher)-1)) {
        float id=float(action.id);
        unsigned i{},v{};
        memcpy(&i,&id,4);memcpy(&v,&action.value,4);
        push(vm,3,i);push(vm,3,v);
        push(vm,self?2:0,self);push(vm,actor?2:0,actor);
        reinterpret_cast<Call>(players::game().at(0x9299c0))(vm,4,1);
        ok=top(vm)-base(vm)==depth+1 && top(vm)[-1].kind==1 && top(vm)[-1].bits;
    }
    setTop(vm,base(vm)+depth);
    return ok;
}
inline bool install() {
    const auto& g=players::game();
#if defined(EM2DX_NET_TEST)
    if (g.match(0x931fe0,"\x81\xec\x3c\x02\x00\x00"))
        errorHook.install(reinterpret_cast<void*>(g.at(0x931fe0)),panic,6);
    if (g.match(0x932250,"\x56\x8b\x74\x24\x08") && g.match(0x9322a0,"\x56\x8b\x74\x24\x08")) {
        failuresHook[0].install(reinterpret_cast<void*>(g.at(0x932250)),exception<0>,5);
        failuresHook[1].install(reinterpret_cast<void*>(g.at(0x9322a0)),exception<1>,5);
    }
#endif
    if (!g.match(0xec6600,"\x83\xec\x60\x8b\x44\x24\x64") ||
        !g.match(0x9980e0,"\xb0\x01\xc3") ||
        !g.match(0x100bf76,"\xe8\x05\x62\x92\xff") ||
        !g.match(0x100bf84,"\xe8\x57\x18\x90\xff") ||
        !g.match(0x100bfcb,"\xe8\x90\xf6\x8f\xff") ||
        !g.match(0x955c10,"\x83\xec\x60\x8b\x44\x24\x64") ||
        !g.match(0x955c2b,"\x6a\x00\x8d\x4c\x24\x68") ||
        !g.match(0x976d00,"\x8b\x44\x24\x08\x69\xc0\x10\x01\x00\x00") ||
        !g.match(0x90d330,"\x8b\x44\x24\x0c\x8b\x54\x24\x08\x8b\x49\x04") ||
        !g.match(0x947060,"\x8b\x44\x24\x10\x8b\x4c\x24\x0c\x8b\x54\x24\x08") ||
        !g.match(0x9299c0,"\x8b\x44\x24\x0c\x8b\x4c\x24\x08\x8b\x54\x24\x04") ||
        !g.match(0x90c190,"\x8b\x44\x24\x04\x56\x57\x50\x8b\xf1") ||
        !g.match(0x958d7a,"\x8b\x10\x8b\xc8\x8b\x42\x18\xff\xd0") ||
        !g.match(0x95af40,"\x83\xec\x60\x8b\x44\x24\x64\x56") ||
        g.get<uintptr_t>(0x95afa2)!=g.at(0x1415910)) return false;
    for (unsigned i=0;i<data.size();i++) {
        std::ifstream in(std::string("em2dx/online/")+catalog[i].name,std::ios::binary|std::ios::ate);
        if (!i && !in) break;
        if (!in || in.tellg()<=0 || in.tellg()>4*1024*1024) {broken=true;return false;}
        auto& b=data[i];
        b.resize(size_t(in.tellg()));
        in.seekg(0);
        if (!in.read(b.data(),b.size()) || fingerprint(b.data(),b.size())!=catalog[i].overlay) {
            log_line("ONLINE: incompatible overlay %s",catalog[i].name);
            broken=true;
            return false;
        }
        if (i+1==data.size()) overlay=true;
    }
    if (waitHook.install(reinterpret_cast<void*>(g.at(0xec6600)),wait,7) &&
        playerHook.install(reinterpret_cast<void*>(g.at(0x955c10)),networkPlayer,7) &&
        (!overlay || chunks.install(reinterpret_cast<void*>(g.at(0x90d330)),load,8))) {
        supported=true;
        return true;
    }
    waitHook.uninstall();playerHook.uninstall();
    return false;
}
} // namespace em2dx::coop::online::scripts
