#pragma once
#include "../net/replication.hpp"
#include <windows.h>
#include <Xinput.h>
#include <string_view>

namespace em2dx::coop::mapping {
// Only the local MainGame actions that have equivalents on the virtual
// gameplay ports. Never transmit key codes, mouse coordinates, or menu keys.
class HostActions {
    using S=std::string_view;
    enum Action { Forward, Backward, Left, Right, Jump, Spin, Use, Paint, Thin,
                  Sketch, Guardian, Shoulder, Snap, TargetLeft, TargetRight,
                  DriveForward, DriveBackward, DriveLeft, DriveRight, Accelerate, Brake,
                  HandBrake, Nitro, Reorient, Count };
    struct Binding { int key; Action action; };
    Binding bindings[64]{};
    unsigned count{};
    static int key(S device) {
        if (device=="ID_MouseLButton") return VK_LBUTTON;
        if (device=="ID_MouseRButton") return VK_RBUTTON;
        if (device=="ID_MouseMButton") return VK_MBUTTON;
        if (device.substr(0,12)!="ID_Keyboard_") return 0;
        S k=device.substr(12);
        if (k.size()==1 && ((k[0]>='A' && k[0]<='Z') || (k[0]>='0' && k[0]<='9'))) return k[0];
        if (k.size()==7 && k.substr(0,6)=="NUMPAD" && k[6]>='0' && k[6]<='9')
            return VK_NUMPAD0+k[6]-'0';
        if (k.size()==2 && k[0]=='F' && k[1]>='1' && k[1]<='9') return VK_F1+k[1]-'1';
        if (k.size()==3 && k.substr(0,2)=="F1" && k[2]>='0' && k[2]<='5') return VK_F10+k[2]-'0';
        constexpr struct { S name; int vk; } keys[]={
            {"SPACE",VK_SPACE},{"UP",VK_UP},{"DOWN",VK_DOWN},{"LEFT",VK_LEFT},{"RIGHT",VK_RIGHT},
            {"LMENU",VK_LMENU},{"RMENU",VK_RMENU},{"TAB",VK_TAB},{"CAPITAL",VK_CAPITAL},
            {"RETURN",VK_RETURN},{"BACK",VK_BACK},{"INSERT",VK_INSERT},{"DELETE",VK_DELETE},
            {"HOME",VK_HOME},{"END",VK_END},{"PRIOR",VK_PRIOR},{"NEXT",VK_NEXT},
            {"ADD",VK_ADD},{"SUBTRACT",VK_SUBTRACT},{"MULTIPLY",VK_MULTIPLY},
            {"DIVIDE",VK_DIVIDE},{"DECIMAL",VK_DECIMAL},{"MINUS",VK_OEM_MINUS},
            {"EQUALS",VK_OEM_PLUS},{"LBRACKET",VK_OEM_4},{"RBRACKET",VK_OEM_6},
            {"BACKSLASH",VK_OEM_5},{"APOSTROPHE",VK_OEM_7},{"SEMICOLON",VK_OEM_1},
            {"COMMA",VK_OEM_COMMA},{"PERIOD",VK_OEM_PERIOD},{"SLASH",VK_OEM_2},
            {"GRAVE",VK_OEM_3},{"OEM_102",VK_OEM_102},
            {"LSHIFT",VK_LSHIFT},{"RSHIFT",VK_RSHIFT},{"LCONTROL",VK_LCONTROL},{"RCONTROL",VK_RCONTROL}};
        for (auto entry:keys) if (k==entry.name) return entry.vk;
        return 0;
    }
    static S attr(S tag,S field) {
        auto i=tag.find(field);
        if (i==S::npos) return {};
        tag.remove_prefix(i+field.size());
        auto end=tag.find('"');
        return end==S::npos?S{}:tag.substr(0,end);
    }
public:
    void load(S xml) {
        count=0;
        auto main=xml.find("<context name=\"MainGame\"");
        if (main==S::npos) return;
        auto end=xml.find("</context>",main);
        if (end==S::npos) return;
        xml=xml.substr(main,end-main);
        for (size_t pos=0;(pos=xml.find("<action ",pos))!=S::npos;) {
            auto stop=xml.find("</action>",pos);
            if (stop==S::npos) return;
            S act=xml.substr(pos,stop-pos);
            pos=stop+9;
            S name=attr(act,"name=\"");
            Action action=Count;
            constexpr struct { S name; Action id; } names[]={
                {"VehicleAccelerate",Accelerate},{"VehicleBrake",Brake},{"VehicleHandBrake",HandBrake},
                {"VehicleNitro",Nitro},{"VehicleReorient",Reorient},
                {"Jump",Jump},{"SpinAttack",Spin},{"CoopGrantPermission",Use},
                {"Start Paint Brush",Paint},{"Start Thinner Brush",Thin},{"Start Sketching",Sketch},
                {"ChangeTargetLeft",TargetLeft},{"ChangeTargetRight",TargetRight},
                {"DPadLeft",TargetLeft},{"DPadRight",TargetRight},{"ToggleAutoTarget",Snap},
                {"UnleashOneGuardian",Guardian},{"OverShoulderCameraToggle",Shoulder},{"SnapCameraNow",Snap}};
            for (auto entry:names) if (name==entry.name) action=entry.id;
            if (action==Count && name!="Movement" && name!="VehicleSteer") continue;
            auto win=act.find("<win32 ");
            if (win==S::npos) continue;
            act=act.substr(win,act.find("</win32>",win)-win);
            for (size_t p=0;(p=act.find("<mapping ",p))!=S::npos;) {
                auto last=act.find('>',p);
                if (last==S::npos) break;
                S tag=act.substr(p,last-p);p=last+1;
                auto player=attr(tag,"player=\"");
                if (player!="PlayerOne" && player!="PlayerAll") continue;
                int vk=key(attr(tag,"device=\""));
                if (!vk) continue;
                if (name=="Movement" || name=="VehicleSteer") {
                    auto direction=attr(tag,"valueIndex=\"");
                    action=direction=="VI_ValueNegX"?Forward:direction=="VI_ValuePosX"?Backward:
                           direction=="VI_ValueNegY"?Left:direction=="VI_ValuePosY"?Right:Count;
                    if (action!=Count && attr(tag,"invert=\"")=="true") action=Action(unsigned(action)^1);
                    if (name=="VehicleSteer" && action!=Count) action=Action(DriveForward+unsigned(action));
                }
                if (action!=Count && count<64) bindings[count++]={vk,action};
            }
        }
    }
    int jumpKey() const {
        for (unsigned i=0;i<count;++i) if (bindings[i].action==Jump) return bindings[i].key;
        return 0;
    }
    int useKey() const {
        for (unsigned i=0;i<count;++i) if (bindings[i].action==Use) return bindings[i].key;
        return 0;
    }
    template<class Down> void merge(net::Pad& pad,Down down,bool driving=false,bool hacking=false) const {
        if (hacking && !driving) {
            const int x=int(down(VK_RIGHT))-int(down(VK_LEFT));
            const int y=int(down(VK_UP))-int(down(VK_DOWN));
            if (x || y) {
                const int speed=x && y?23170:32767;
                pad.rx=int16_t(x*speed);pad.ry=int16_t(y*speed);
            }
        }
        bool held[Count]{};
        for (unsigned i=0;i<count;++i) {
            const auto& b=bindings[i];
            // Steam binds arrows to movement too. Don't rotate both dials.
            if (hacking && !driving && b.key>=VK_LEFT && b.key<=VK_DOWN) continue;
            if ((b.action>=DriveForward)==driving && down(b.key)) held[b.action]=true;
        }
        const unsigned base=driving?DriveForward:Forward;
        int x=int(held[base+Right])-held[base+Left], y=int(held[base+Forward])-held[base+Backward];
        if (x || y) {
            int speed=x && y?23170:32767;
            pad.lx=int16_t(x*speed);pad.ly=int16_t(y*speed);
        }
        // VehicleSteer and the pedals have separate XML mappings. In
        // particular Up steers forward but only W presses the gas on Steam.
        if (driving) {
            if (held[Accelerate]) pad.right=255;
            if (held[Brake]) pad.left=255;
            if (held[HandBrake]) pad.buttons|=XINPUT_GAMEPAD_Y;
            if (held[Nitro]) pad.buttons|=XINPUT_GAMEPAD_A;
            if (held[Reorient]) pad.buttons|=XINPUT_GAMEPAD_X;
            return;
        }
        if (held[Jump]) pad.buttons|=XINPUT_GAMEPAD_A;
        if (held[Spin]) pad.buttons|=XINPUT_GAMEPAD_X;
        if (held[Use]) pad.buttons|=XINPUT_GAMEPAD_B;
        if (held[Shoulder]) pad.buttons|=XINPUT_GAMEPAD_Y;
        if (held[Sketch]) pad.buttons|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if (held[Snap]) pad.buttons|=XINPUT_GAMEPAD_LEFT_SHOULDER;
        if (held[Guardian]) pad.buttons|=XINPUT_GAMEPAD_RIGHT_THUMB;
        if (held[TargetLeft]!=held[TargetRight])
            pad.buttons|=held[TargetLeft]?XINPUT_GAMEPAD_DPAD_LEFT:XINPUT_GAMEPAD_DPAD_RIGHT;
        if (held[Paint]) pad.right=255;
        if (held[Thin]) pad.left=255;
    }
};
inline HostActions hostActions;
}
