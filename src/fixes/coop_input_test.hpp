#pragma once
// Local fixture builds only. No XInput shim, OS events, device emulation or
// changes to the physical pad record. Give only the selected DEM2 NiGamePad
// update a private copy of the sample while a joined session is in gameplay.
#ifdef EM2DX_COOP_INPUT_TEST
#include "../core/flight_recorder.hpp"
#include "../core/hook.hpp"
#include <windows.h>
#include <Xinput.h>
#include <cstring>
#include <cstdint>

namespace em2dx::coop {
class PadTest {
    using Sample=XINPUT_STATE*(__thiscall*)(void*,unsigned,unsigned);
    InlineHook tap_;
    using Selected=bool(*)(unsigned);
    Selected selected_=nullptr;
    inline static PadTest* instance_=nullptr;
    DWORD lastCheck_=0, start_=0, phase_=0, packet_=0;
    bool running_=false,electric_=false;
    XINPUT_STATE synthetic_{};
    static XINPUT_STATE* __fastcall poll(void* self,void*,unsigned pad,unsigned flags) {
        auto& t=*instance_;
        auto* live=t.tap_.original<Sample>()(self,pad,flags);
        if (live && pad<XUSER_MAX_COUNT && t.selected_(pad)) return t.sample(pad,live);
        return live;
    }
    XINPUT_STATE* sample(unsigned pad,XINPUT_STATE* live) {
        const auto now=GetTickCount();
        if (!running_) {
            if (now-lastCheck_<250) return live;
            lastCheck_=now;
            electric_=DeleteFileW(L"em2dx_coop_remote.flag")!=FALSE;
            if (!electric_ && !DeleteFileW(L"em2dx_coop_test.flag")) return live;
            running_=true;
            start_=now;
            packet_=live->dwPacketNumber;
            phase_=~0u;
            log_line("COOP_TEST: begin pad=%u",pad);
        }
        const auto& g=live->Gamepad;
        const auto moved=[](int v){return v < -8000 || v > 8000;};
        if (g.wButtons || g.bLeftTrigger>30 || g.bRightTrigger>30 ||
            moved(g.sThumbLX) || moved(g.sThumbLY) || moved(g.sThumbRX) || moved(g.sThumbRY)) {
            cancel("physical input");
            return live;
        }
        const DWORD ms=now-start_;
        if (ms>=5000) { cancel("complete"); return live; }
        synthetic_={};
        synthetic_.dwPacketNumber=++packet_;
        auto& b=synthetic_.Gamepad;
        unsigned phase=0;
        if (electric_) {
            if (ms>=450 && ms<900) {phase=5; b.sThumbRX=17500;}
            if (ms>=950 && ms<4600) {phase=6; b.bRightTrigger=255;}
        } else if (ms>=400 && ms<550) { phase=1; b.wButtons=XINPUT_GAMEPAD_A; }
        if (!electric_ && ms>=1500 && ms<2000) { phase=2; b.sThumbLY=24576; }
        if (!electric_ && ms>=2500 && ms<3100) { phase=3; b.wButtons=XINPUT_GAMEPAD_DPAD_RIGHT; }
        if (!electric_ && ms>=3600 && ms<4400) { phase=4; b.sThumbRX=24000; }
        if (phase_!=phase) {
            phase_=phase;
            log_line("COOP_TEST: ms=%lu phase=%u buttons=%04x leftY=%d rightX=%d",ms,phase,
                     unsigned(b.wButtons),int(b.sThumbLY),int(b.sThumbRX));
        }
        return &synthetic_;
    }
public:
    bool install(void* target,Selected selected) {
        // 110F1C4 -> 110B100(port,0) -> 110AF90; returns XINPUT_STATE*
        // at ni+0x1EC+40*port. First six bytes span three instructions.
        if (!selected || instance_ ||
            std::memcmp(target,"\x56\x57\x8b\x7c\x24\x0c\x57\x8b\xf1\xe8\x82\xfe\xff\xff"
                               "\x8d\x04\xbf\x5f\x8d\x84\xc6\xec\x01\x00\x00\x5e\xc2\x08\x00",29))
            return false;
        instance_=this;
        selected_=selected;
        if (tap_.install(target,reinterpret_cast<void*>(&poll),6)) return true;
        instance_=nullptr;
        return false;
    }
    void cancel(const char* reason) {
        if (running_) log_line("COOP_TEST: end %s",reason);
        running_=false;
    }
    void uninstall() {
        if (instance_!=this) return;
        cancel("uninstall");
        tap_.uninstall();
        instance_=nullptr;
    }
};
} // namespace em2dx::coop
#endif
