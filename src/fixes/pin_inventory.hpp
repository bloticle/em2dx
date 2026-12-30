#pragma once
#include <intrin.h>
namespace em2dx::coop::online::trader::collection {
// Steam discards CLB pins >=200 at 9839CD. Adding them to the serialized
// hash table would shift subsequent bytes on existing saves (982740).
// Expose the six records to retail name queries and the two Pin Collection
// enumerators, without changing the serialized list or ordinary shop stock.
struct Pin {
    uintptr_t table;
    const char *kind,*key,*icon;
    unsigned owned,id;
    const char* area;
};
static_assert(sizeof(Pin)==28 && offsetof(Pin,owned)==0x10);
struct List {Object* entries;unsigned size,capacity;};
inline Pin records[6]{};
inline std::atomic<unsigned> mask{};
inline InlineHook lookupHook,listHook,countHook;
using Lookup=Object(__thiscall*)(Object,const char**);
using Enumerate=void(__thiscall*)(Object,const char**,List*);
using Count=unsigned(__thiscall*)(Object,const char**);
inline Object __fastcall lookup(Object inv,void*,const char** key) {
    auto result=lookupHook.original<Lookup>()(inv,key);
    unsigned bits=mask.load();
    if(result || !bits || !key || !*key) return result;
    for(unsigned i=0;i<6;++i)
        if((bits&(1u<<i)) && !strcmp(*key,records[i].key)) return reinterpret_cast<Object>(&records[i]);
    return nullptr;
}
inline unsigned __fastcall count(Object inv,void*,const char** key) {
    auto n=countHook.original<Count>()(inv,key);
    auto pc=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const auto& g=players::game();
    unsigned bits=mask.load();
    if(bits && key && *key==records[0].kind && (pc==g.at(0xfdfb41) || pc==g.at(0xfe5845)))
        while(bits) {bits&=bits-1;++n;}
    return n;
}
inline void append(List* out,unsigned bits) {
    using Push=void(__thiscall*)(List*,unsigned,Object*);
    auto push=reinterpret_cast<Push>(players::game().at(0xffb400));
    for(unsigned i=0;i<6;++i) if(bits&(1u<<i)) {
        auto item=reinterpret_cast<Object>(&records[i]);
        push(out,out->size,&item);
    }
}
inline void __fastcall enumerate(Object inv,void*,const char** key,List* out) {
    listHook.original<Enumerate>()(inv,key,out);
    auto pc=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const auto& g=players::game();
    unsigned bits=mask.load();
    if(pins::menu.active) bits=63;
    if(!bits || !key || *key!=records[0].kind || !out || (pc!=g.at(0xfe36c7) && pc!=g.at(0xfe3fe7))) return;
    if(pins::menu.active) out->size=0;
    append(out,bits);
    log_line("PINS: board requested mask=%x total=%u",bits,out->size);
}
inline void publish(const pins::Wallet& w) {
    unsigned bits=0;
    if(w.linked) for(unsigned i=0;i<6;++i) if(w.count(i)) bits|=1u<<i;
    if(mask==bits && records[0].table) return;
    const auto& g=players::game();
    // Own one reference per interned field for the life of the game.
    auto intern=reinterpret_cast<const char*(__cdecl*)(const char*)>(g.at(0x47ac30));
    for(unsigned i=0;i<6;++i) {
        auto& p=records[i];
        if(p.table) continue;
        char path[64];sprintf_s(path,"ui\\Icons\\Pins\\pin_%u_tex.nif",200+i);
        p={g.at(0x1287b7c),intern("CollectiblePin"),intern(pins::catalog[i].key),intern(path),1,200+i,intern("MS")};
    }
    mask=bits;
    log_line("PINS: published collection mask=%x",bits);
}
inline bool install() {
    const auto& g=players::game();
    if(!g.match(0x9839cd,"\x81\x7c\x24\x14\xc8\x00\x00\x00\x0f\x8c") ||
       !g.match(0x9836d0,"\x83\xec\x14\x53\x55\x56\x57") ||
       !g.match(0x9816a0,"\x83\xec\x10\x53\x55\x56\x57") ||
       !g.match(0xffb400,"\x53\x56\x8b\xf1\x8b\x5e\x04") ||
       !g.match(0xfe37b2,"\x8b\x4f\x18\x8b\x54\x24\x28") ||
       g.get<uintptr_t>(0x1287b7c)!=g.at(0x985c30)) return false;
    if(!listHook.install(reinterpret_cast<void*>(g.at(0x9836d0)),enumerate,7)) return false;
    if(!countHook.install(reinterpret_cast<void*>(g.at(0x9816a0)),count,7)) {listHook.uninstall();return false;}
    if(lookupHook.install(reinterpret_cast<void*>(g.at(0x97fd90)),lookup,7)) return true;
    countHook.uninstall();listHook.uninstall();return false;
}
}
