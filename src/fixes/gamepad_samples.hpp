#pragma once
#include "../core/stick_profile.hpp"
#include "online_bindings.hpp"
#include <windows.h>
#include <Xinput.h>
#include <cstring>

namespace em2dx::coop {
// Retail sends motor speeds to its XInput port, which is a virtual
// player index online. Route only our own player's feedback to pad zero.
// Keep track of successful nonzero writes so a role switch cannot strand
// a running motor. Never restart an old effect when raising a slider.
struct GamepadMotors {
    using Role=online::bindings::Role;
    using Write=DWORD(WINAPI*)(DWORD,XINPUT_VIBRATION*);
    Write device{};
    Role previous=Role::Offline;
    unsigned active[XUSER_MAX_COUNT]{};

    void refresh(Role role) {
        if(!device) return;
        for(unsigned i=0;i<XUSER_MAX_COUNT;++i) {
            if(active[i] && (role!=previous || active[i]!=vibrationPercent[i].load())) {
                XINPUT_VIBRATION stop{};
                device(i,&stop);
                active[i]=0;
            }
        }
        previous=role;
    }
    DWORD send(Role role,DWORD slot,const XINPUT_VIBRATION* request) {
        if(!device || slot>=XUSER_MAX_COUNT || !request) return ERROR_BAD_ARGUMENTS;
        refresh(role);
        if(role!=Role::Offline && slot<2) {
            if(slot==unsigned(role==Role::Host)) return ERROR_SUCCESS;
            slot=0;
        }
        const auto gain=vibrationPercent[slot].load();
        auto scale=[&](WORD n){return WORD((n*gain+50)/100);};
        XINPUT_VIBRATION out{scale(request->wLeftMotorSpeed),scale(request->wRightMotorSpeed)};
        auto result=device(slot,&out);
        active[slot]=result==ERROR_SUCCESS && (out.wLeftMotorSpeed || out.wRightMotorSpeed)?gain:0;
        return result;
    }
};

// Gamebryo checks only dwPacketNumber at 110F161 before reading any
// buttons or axes. Keep a generation per *logical* port across role changes.
// A local poll for transmission never advances a remote player's counter.
struct GamepadSamples {
    XINPUT_STATE last[XUSER_MAX_COUNT]{};
    bool seen[XUSER_MAX_COUNT]{};

    DWORD publish(DWORD port,DWORD result,XINPUT_STATE* sample) {
        if(port>=XUSER_MAX_COUNT || !sample) return result;
        auto& cached=last[port];
        if(result!=ERROR_SUCCESS) {
            seen[port]=false;
            return result;
        }
        if(!seen[port] || std::memcmp(&cached.Gamepad,&sample->Gamepad,sizeof(sample->Gamepad))) {
            seen[port]=true;
            cached.Gamepad=sample->Gamepad;
            ++cached.dwPacketNumber;
        }
        sample->dwPacketNumber=cached.dwPacketNumber;
        return result;
    }
    static void tune(DWORD physical,DWORD result,XINPUT_STATE* sample,bool gameplay) {
        if(!gameplay || result!=ERROR_SUCCESS || !sample || physical>=StickProfile::slots) return;
        if(auto layout=buttonLayouts[physical].load())
            sample->Gamepad.wButtons=ButtonLayout::unpack(layout).apply(sample->Gamepad.wButtons);
        if(auto profile=stickProfiles[physical].load())
            StickProfile::unpack(profile).apply(sample->Gamepad);
    }
};
}
