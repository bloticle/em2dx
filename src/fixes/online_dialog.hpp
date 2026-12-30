#pragma once
#include "online_game.hpp"
#include "../net/train.hpp"

namespace em2dx::coop::online {
// Scaleform access follows UIInterface::GetVariable and the movie invoking
// StartPrimaryConversation at 997D97. No dialog objects survive a tick.
struct QuestionHud {
    struct Value {unsigned type;char* text;double number;};
    static_assert(sizeof(Value)==16);
    const players::Game& g=players::game();
    Object ui{};
    char* empty{};
    QuestionHud() {
        static const bool ok=g.base &&
            g.match(0xa0ab00,"\x83\xec\x28\x8b\x41\x04\x33\xd2") &&
            g.match(0xa0a4c0,"\x83\xec\x18\x56\x8d\x44\x24\x04") &&
            g.match(0x401050,"\x53\x8b\x5c\x24\x08\x8b\x03") &&
            g.match(0xa0a6bf,"\x8b\x89\xa0\0\0\0\x6a\x01\x50\x8b\x44\x24\x10\x6a\0\x50\xe8\x4c\x87\x1e\0") &&
            g.match(0xbf2e20,"\x8b\x49\x0c\x8b\x01\x8b\x80\xd0\0\0\0\xff\xe0");
        if (ok) {
            ui=g.get<Object>(0x141825c);
            empty=g.get<char*>(0x11fce7c);
        }
    }
    double read(const char* name,uint64_t* hash=nullptr,Train* train=nullptr,
                unsigned index=0,bool enabled=false) const {
        // The retail empty string at 11FCE7C can itself be null. A
        // zero-init Value is valid for the UIInterface getter in that case.
        if (!ui) return -2;
        Value v{0,empty,0};
        using Read=void(__thiscall*)(Object,const char*,Value*);
        using Release=void(__cdecl*)(char**);
        reinterpret_cast<Read>(g.at(0xa0ab00))(ui,name,&v);
        if (train && v.type==1 && v.text) {
            auto n=strnlen(v.text,32);
            if (n<32) train->add(index,{v.text,n},enabled);
        }
        if (hash && v.type==1 && v.text && *v.text) {
            auto n=strnlen(v.text,4096);
            if (n<4096) *hash=fingerprint(v.text,n+1,*hash);
        }
        if (v.text && v.text!=empty) reinterpret_cast<Release>(g.at(0x401050))(&v.text);
        return v.type==2 || v.type==3?v.number:-2;
    }
    bool set(const char* name,double number,unsigned type=3) const {
        if (!ui || !empty) return false;
        using Write=void(__thiscall*)(Object,const char*,const Value*);
        Value value{type,empty,number};
        reinterpret_cast<Write>(g.at(0xa0a4c0))(ui,name,&value);
        return read(name)==number;
    }
    bool invoke(const char* path,int id=-1) const {
        auto state=ui?field<Object>(ui,4):nullptr;
        auto movie=state?field<Object>(state,0xa0):nullptr;
        if (!movie || !field<Object>(movie,12)) return false;
        struct Arg {void* api;unsigned kind;double number;unsigned pad[2];};
        static_assert(sizeof(Arg)==24);
        Arg arg{nullptr,5,double(id),{}};
        using Invoke=bool(__thiscall*)(Object,const char*,void*,const Arg*,unsigned);
        return reinterpret_cast<Invoke>(g.at(0xbf2e20))(movie,path,nullptr,id<0?nullptr:&arg,id<0?0:1);
    }
    bool tickets(Train& train) const {
        if (!train.source || read("_level0.container._isTrainStation")!=1) return false;
        for (unsigned i=0;i<3;++i) {
            char base[64];
            auto get=[&](const char* key,Train* card=nullptr,bool enabled=false) {
                sprintf_s(base,"_level0.container.b%u.%s",i+1,key);
                return read(base,nullptr,card,i,enabled);
            };
            if (get("_visible")!=1) continue;
            auto enabled=get("canPurchase");
            if ((enabled!=0 && enabled!=1) || get("id")!=double(i)) return false;
            get("name",&train,enabled==1);
            if (!train.cards[i]) return false;
        }
        return train.key()!=0;
    }
    bool trainLock(bool on,bool host) const {
        if (read("_level0.container._isTrainStation")!=1 || read("_level0.dxt")<0) return false;
        auto guest=set("_level0.dxg",on && !host);
        auto locked=set("_level0.dxl",on);
        if (on && !(guest && locked)) trainLock(false,host);
        return guest && locked;
    }
    bool depart(const Train& train,unsigned action,bool host) const {
        const auto item=train.index(action);
        if ((item<0 && action!=Train::back) || !trainLock(false,host) ||
            !set("_level0.dxt",-1,2)) return false;
        return action==Train::back ? invoke("ExitShop") : invoke("_level0.container._itemPurchased",item);
    }
    void release() const {
        if (read("_level0.dxt")>=0) trainLock(false,false);
        else lock(false);
    }
#define EM2DX_CHOICE "_level0.container.notifications.choices."
    double answer() const {return read(EM2DX_CHOICE "dx");}
    bool resetChoice(bool station) const {
        return set(station?"_level0.dxt":EM2DX_CHOICE "dx",0,2);
    }
    bool lock(bool on) const {
        if (!ui || !empty || read(EM2DX_CHOICE "_type")!=4) return false;
        return set(EM2DX_CHOICE "dxl",on);
    }
    uint64_t identity() const {
        // Match what each player actually sees. Fail closed if translations
        // or available answers differ, even when both actors stand together.
        uint64_t h=14695981039346656037ull;
        for (auto name:{EM2DX_CHOICE "_data.dialogText",EM2DX_CHOICE "_data.aText",
                        EM2DX_CHOICE "_data.bText"}) {
            auto before=h;
            read(name,&h);
            if (before==h) return 0;
        }
        read(EM2DX_CHOICE "_data.speakerName",&h);
        auto enabled=read(EM2DX_CHOICE "b_A.isActive");
        if (enabled!=0 && enabled!=1) return 0;
        return fingerprint(enabled?"A":"-",1,h);
    }
    bool apply(unsigned action) const {
        if ((action!=1 && action!=2) || answer()<0 ||
            read(action==1 ? EM2DX_CHOICE "b_A.isActive" : EM2DX_CHOICE "b_B.isActive")!=1 ||
            !lock(false)) return false;
        return invoke(action==1 ? EM2DX_CHOICE "_handleA" : EM2DX_CHOICE "_handleB");
    }
#undef EM2DX_CHOICE
};
}
