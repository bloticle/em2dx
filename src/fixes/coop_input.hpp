#pragma once
#include "../core/hook.hpp"
#include "../core/verified_addrs.hpp"
#include <windows.h>
#include <Xinput.h>
#include <cstdint>
#include <cstring>
#ifdef EM2DX_COOP_INPUT_TEST
#include "coop_input_test.hpp"
#endif

namespace em2dx::coop {

// PC 0xA19460 resolves the pad list for all six analog and digital readers.
// Keyboard and mouse are handled *before* that call. Keep UserManager's two
// entries distinct even when P1 uses the keyboard and P2 uses physical pad 0.
// Install once during startup. Join/leave on the game thread, immediately
// before AddSecondPlayer / after RemoveSecondPlayer respectively.
class Input {
    struct Users {
        void* vtable;
        unsigned slot[2];
        void** users;
        unsigned size, capacity, assigned;
        bool exclusive;
    };
    struct PadList { unsigned indices[8], count; };
    using Resolve = bool(__thiscall*)(void*, unsigned, unsigned, PadList*, bool);
    using Assign = void(__thiscall*)(Users*, unsigned, unsigned);
    using Release = void(__thiscall*)(Users*, unsigned, bool);
    using MonitorOff = void(__thiscall*)(void*, unsigned);
    using Present = bool(__thiscall*)(void*, unsigned);
    using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static constexpr unsigned empty = ~0u;
    inline static Input* instance_ = nullptr;
    unsigned primary_{};
    InlineHook resolver_;
    uint8_t* image_ = nullptr;
    Users* owner_ = nullptr;
    unsigned first_ = empty, second_ = empty, pad_ = empty;

    uint8_t* at(uintptr_t va) const { return image_ + (va - addrs::kImageBase); }
    template<class T> T read(uintptr_t va) const {
        T value;
        std::memcpy(&value, at(va), sizeof value);
        return value;
    }
    Users* manager() const { return read<Users*>(0x1424510); }
    void* input() const { return read<void*>(0x1424360); }
#ifdef EM2DX_COOP_INPUT_TEST
    PadTest test_;
    static bool selected(unsigned pad) {
        Input& in=*instance_;
        if (pad!=in.pad_) return false;
        auto* pm=in.read<uint8_t*>(0x1415aa8);
        auto* mgr=static_cast<uint8_t*>(in.input());
        if (!in.active() || !pm || !mgr || *reinterpret_cast<unsigned*>(pm+0x130)!=0 ||
            !in.read<void*>(0x1424370) ||
            *reinterpret_cast<void**>(mgr+0x10)!=in.read<void*>(0x1424370)) {
            in.test_.cancel("outside gameplay");
            return false;
        }
        return true;
    }
#endif
    bool verified() const {
        // Absolute operands relocate with the executable. Check both the
        // getter and the state poll rather than hardcoding import addresses.
        return !std::memcmp(at(0xa19460), "\x8b\x4c\x24\x08\x53\x56\x57\xbb\x01\x00\x00\x00\x83\xf9\x07",15)
            && !std::memcmp(at(0xa1950d), "\x80\x7c\x24\x1c\x00\x74\x1a",7)
            && read<void*>(0xa19530)==at(0x1424510)
            && !std::memcmp(at(0xa19571), "\x89\x04\x91\x01\x59\x20\x5f\x5e\x8a\xc3\x5b\xc2\x10\x00",14)
            && !std::memcmp(at(0xa22270), "\x53\x55\x8b\x6c\x24\x10\x56\x8b\xf1\x83\x7e\x20\xff",13)
            && !std::memcmp(at(0xa22290), "\x83\x7c\x9e\x04\xff\x75\x5b\x80\x7e\x1c\x00",11)
            && !std::memcmp(at(0xa222b1), "\x89\x6c\x9e\x04\x8b\x46\x0c\xff\x46\x18",10)
            && !std::memcmp(at(0xa22070), "\x56\x8b\x74\x24\x08\x57\x8b\xf9\x83\xfe\x01",11)
            && !std::memcmp(at(0xa220b4), "\xc7\x44\xb7\x04\xff\xff\xff\xff\xff\x4f\x18",11)
            && !std::memcmp(at(0xa19630), "\x8b\x44\x24\x04\x57\x8b\xf9\x8b\x0d",9)
            && read<void*>(0xa19639)==at(0x1424510)
            && !std::memcmp(at(0xa19653), "\x88\x44\x31\x14\x8b\x57\x34\x88\x44\x32\x15",11)
            && read<void*>(0xa1bae1)==at(0x1424360)
            && !std::memcmp(at(0xa19580), "\x8b\x44\x24\x04\x56\x83\xf8\x07\x77\x1c\x83\xf8\x08\x73\x3f",15)
            && !std::memcmp(at(0xa1958f), "\x8b\x49\x50\x8b\x44\x81\x48\x85\xc0",9)
            && !std::memcmp(at(0x110afb5), "\xff\x15",2)
            && read<void*>(0x110afb7)==at(0x143ddb0)
            && read<void*>(0x1109f17)==at(0x143ddb0);
    }
    static bool __fastcall resolve(void* self, void*, unsigned control, unsigned logical,
                                   PadList* list, bool raw) {
        auto& in=*instance_;
        const auto original=in.resolver_.original<Resolve>();
        // The original raw path appends one physical index, respecting the
        // existing count/capacity. Wildcard 7 and unassigned raw queries must
        // keep working for menus, join detection and disconnected devices.
        if (!raw && logical<2) {
            if (in.active()) {
                if (logical==1) return original(self,control,in.pad_,list,true);
                if (!in.primary_ && in.first_==in.pad_) return false;
            }
            if (!logical && in.primary_) {
                if (in.primary_>XUSER_MAX_COUNT || (in.active() && in.primary_-1==in.pad_)) return false;
                return original(self,control,in.primary_-1,list,true);
            }
        }
        return original(self,control,logical,list,raw);
    }
public:
    void primary(unsigned choice) { primary_=choice; }
    bool install(HMODULE game) {
        static_assert(offsetof(Users,exclusive)==0x1c);
        if (!game || instance_) return false;
        image_=reinterpret_cast<uint8_t*>(game);
        if (!verified()) { image_=nullptr; return false; }
        instance_=this;
        // mov ecx,[esp+8] / push ebx. No relative operands.
        if (resolver_.install(at(0xa19460),reinterpret_cast<void*>(&resolve),5)) {
#ifdef EM2DX_COOP_INPUT_TEST
            if (test_.install(at(0x110b100),selected)) return true;
            resolver_.uninstall();
#else
            return true;
#endif
        }
        instance_=nullptr;
        image_=nullptr;
        return false;
    }
    bool state(unsigned pad, XINPUT_STATE& out) const {
        out={};
        if (!image_ || pad>=XUSER_MAX_COUNT) return false;
        const auto poll=read<GetState>(0x143ddb0);
        return poll && poll(pad,&out)==ERROR_SUCCESS;
    }
    bool connected(unsigned pad=0) const {
        XINPUT_STATE s{};
        if (!state(pad,s)) return false;
        auto* self=static_cast<uint8_t*>(input());
        return self && *reinterpret_cast<void**>(self+0x50)
            && reinterpret_cast<Present>(at(0xa19580))(self,pad);
    }
    bool active() const {
        return owner_ && manager()==owner_ && owner_->slot[0]==first_ && owner_->slot[1]==second_;
    }
    bool join(unsigned pad=0) {
        if (owner_ || !connected(pad)) return false;
        Users* m=manager();
        if (!m || m->exclusive || m->assigned!=1 || m->size!=8 || !m->users ||
            m->slot[0]>=8 || m->slot[1]!=empty || !read<void*>(0x1415a9c)) return false;
        const unsigned first=m->slot[0];
        const unsigned user=pad!=first ? pad : (first==0 ? 1u : 0u);
        if (!m->users[first] || !m->users[user]) return false;
        reinterpret_cast<Assign>(at(0xa22270))(m,1,user);
        if (manager()!=m || m->slot[1]!=user) return false;
        first_=first;
        second_=user;
        pad_=pad;
        owner_=m;
        if (first!=m->slot[0]) { leave(); return false; }
        // Assign enables unplug notifications on the assigned user. Its
        // spare port is deliberately unused in keyboard + pad mode. Remove
        // that monitor through the same routine as native release, leaving
        // the physical port's monitor and the primary assignment intact.
        if (pad==first) reinterpret_cast<MonitorOff>(at(0xa19630))(input(),1);
        return true;
    }
    void leave() {
#ifdef EM2DX_COOP_INPUT_TEST
        test_.cancel("leave");
#endif
        auto* m=owner_;
        owner_=nullptr;
        // Native RemoveSecondPlayer normally already released slot 1. Also
        // handle failed joins. Never release someone else's replacement.
        if (m && manager()==m && m->slot[0]==first_ && m->slot[1]==second_ &&
            input() && read<void*>(0x1415a9c))
            reinterpret_cast<Release>(at(0xa22070))(m,1,true);
        first_=second_=pad_=empty;
    }
    void uninstall() {
        if (instance_!=this) return;
        leave();
#ifdef EM2DX_COOP_INPUT_TEST
        test_.uninstall();
#endif
        resolver_.uninstall();
        instance_=nullptr;
        image_=nullptr;
    }
};
} // namespace em2dx::coop
