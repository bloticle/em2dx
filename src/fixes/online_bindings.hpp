#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace em2dx::coop::online::bindings {
// Steam InputAction::GetMapping at AED9B0 / AED9C0. The final bytes include
// mutable state for held, tapped and repeated events. Keep it with its device.
struct Slot {
    uint32_t player,device;
    uint8_t state[24];
    bool desktop() const {return (device&0x0c000000u)!=0;}
};
struct Action {
    const char* name;
    uint8_t fields[0x58-sizeof(name)];
    Slot slots[10];
    uint32_t count;
};
struct Context {
    const char* name;
    uint8_t fields[0x10-sizeof(name)];
    Action** actions;
    uint32_t count;
};
static_assert(sizeof(Slot)==32 && offsetof(Action,slots)==0x58 && offsetof(Action,count)==0x198);
static_assert(offsetof(Context,actions)==0x10);
enum class Role {Offline,Host,Guest,Companion,Wheel};

// A1C6E0 holds the input lock while A1C480 scans one context and queues
// action pointers. Restore every binding before the queued events dispatch.
// No device is disabled globally and no binding file is changed.
class Scope {
    struct Change {
        Action* action;
        uint16_t kept,redirected;
        uint8_t total,originalPlayer;
    };
    Change changes[256];
    unsigned used=0;
    // Borrow only mouse axes for Oswald. The scan updates mapping state,
    // so put the edited slots back on their source actions afterwards.
    struct Axes { Action *from,*to; unsigned start,count; } axes[3]{};
    unsigned pairs{};
    void borrow(Context& ctx,const char* one,const char* two) {
        Action *from=nullptr,*to=nullptr;
        for(unsigned i=0;i<ctx.count;++i) {
            auto a=ctx.actions[i];
            if(!a || !a->name || a->count>10) continue;
            if(!std::strcmp(a->name,one)) from=a;
            if(!std::strcmp(a->name,two)) to=a;
        }
        if(!from || !to || from->count<2 || to->count>8) return;
        unsigned start=from->count-2;
        if(!from->slots[start].desktop() || !from->slots[start+1].desktop()) return;
        axes[pairs++]={from,to,start,to->count};
        for(unsigned j=0;j<2;++j) std::swap(from->slots[start+j],to->slots[to->count++]);
        from->count=start;
    }
    void route(Action& a,Role role,bool gameplay,bool toolHidden) {
        if (!a.name || !a.count || a.count>10) return;
        // The Xbox bindings exist before the DBC pickup. Leave release
        // live so an in-flight beam can stop when the tool is put away.
        if (gameplay && toolHidden && (!std::strcmp(a.name,"Start Electric Stream2") ||
                                      !std::strcmp(a.name,"BlastElectric2"))) {
            changes[used++]={&a,0,0,uint8_t(a.count),0};
            a.count=0;
            return;
        }
        if (role==Role::Offline) return;
        const bool guest=role==Role::Guest || role==Role::Companion;
        const bool localUI=!gameplay || !std::strcmp(a.name,"PauseMenu");
        if (role==Role::Wheel && !localUI) {
            changes[used++]={&a,0,0,uint8_t(a.count),0};
            a.count=0;return;
        }
        if(guest && gameplay && (!std::strcmp(a.name,"MouseCursor2") ||
            !std::strcmp(a.name,"MouseCursorPush2") || !std::strcmp(a.name,"RotationFixed2"))) return;
        const bool wildcard=gameplay && (!std::strcmp(a.name,"DPadLeft") || !std::strcmp(a.name,"DPadRight"));
        if (!guest && !wildcard) return;
        // Keep native join detection separate from ordinary menu commands.
        if (!std::strcmp(a.name,"JoinPadOne") || !std::strcmp(a.name,"JoinPadTwo")) return;
        Change c{&a,0,0,uint8_t(a.count),uint8_t(wildcard?7:0)};
        unsigned n=0;
        for (unsigned i=0;i<a.count;++i) {
            auto& slot=a.slots[i];
            if (slot.desktop()) {
                if (guest && !localUI) continue;
            } else if ((guest && localUI && slot.player==0) || (wildcard && slot.player==7)) {
                c.redirected|=uint16_t(1u<<i);
                slot.player=wildcard?0:1;
            }
            c.kept|=uint16_t(1u<<i);
            if (n!=i) std::swap(slot,a.slots[n]);
            ++n;
        }
        if (n!=a.count || c.redirected) {
            changes[used++]=c;
            a.count=n;
        }
    }
public:
    Scope(Role role,Context* ctx,const char* mainGame,bool toolHidden=false,bool allowMouse=true) {
        if ((role==Role::Offline && !toolHidden) || !ctx || !ctx->name || !mainGame || !ctx->actions || ctx->count>256) return;
        const bool gameplay=ctx->name==mainGame;
        if (!gameplay && std::strcmp(ctx->name,"Menu") && std::strcmp(ctx->name,"UI_Global") &&
            std::strcmp(ctx->name,"CutScene") && std::strcmp(ctx->name,"WaitForPlayerInput")) return;
        if(gameplay && (role==Role::Companion || (role==Role::Guest && allowMouse))) {
            borrow(*ctx,"MouseCursor","MouseCursor2");
            borrow(*ctx,"MouseCursorPush","MouseCursorPush2");
            borrow(*ctx,"RotationFixed","RotationFixed2");
        }
        for (unsigned i=0;i<ctx->count;++i)
            if (auto a=ctx->actions[i]) route(*a,role,gameplay,toolHidden);
    }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
    ~Scope() {
        while (used) {
            const auto& c=changes[--used];
            auto& a=*c.action;
            auto n=a.count;
            for (unsigned i=c.total;i--;) {
                if (!(c.kept&(1u<<i))) continue;
                if (--n!=i) std::swap(a.slots[i],a.slots[n]);
                if (c.redirected&(1u<<i)) a.slots[i].player=c.originalPlayer;
            }
            a.count=c.total;
        }
        while(pairs) {
            const auto& p=axes[--pairs];
            for(unsigned j=0;j<2;++j) std::swap(p.from->slots[p.start+j],p.to->slots[p.count+j]);
            p.from->count=p.start+2;p.to->count=p.count;
        }
    }
};
}
