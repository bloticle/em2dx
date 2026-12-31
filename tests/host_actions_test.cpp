#include "../src/fixes/host_actions.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"failed at %d: %s\n",__LINE__,#x);return 1;} } while(0)
int main(int argc,char** argv) {
    using namespace em2dx;
    coop::mapping::HostActions bindings;
    auto poll=[&](std::initializer_list<int> keys,bool driving=false,bool tuning=false) {
        net::Pad p{};
        bindings.merge(p,[&](int k) {return std::find(keys.begin(),keys.end(),k)!=keys.end();},driving,tuning);
        return p;
    };
    bindings.load(R"(<context name="Menu"><action name="Jump"><win32 event="test"><mapping player="PlayerOne" device="ID_Keyboard_SPACE" /></win32></action></context>
    <context name="MainGame">
      <action name="Jump"><win32 event="test"><mapping device="ID_Keyboard_K" player="PlayerOne" /><mapping device="ID_Keyboard_J" player="PlayerTwo" /></win32></action>
      <action name="Movement"><win32 event="test"><mapping device="ID_Keyboard_UP" valueIndex="VI_ValueNegX" invert="true" player="PlayerAll" /></win32></action>
      <action name="Pause"><win32 event="test"><mapping device="ID_Keyboard_P" player="PlayerOne" /></win32></action>
    </context>)");
    CHECK(bindings.jumpKey()=='K');
    CHECK(!poll({VK_SPACE,'J','P'}).buttons);
    CHECK(poll({'K'}).buttons==XINPUT_GAMEPAD_A);
    CHECK(poll({VK_UP}).ly==-32767);
    auto up=poll({VK_UP},false,true);
    CHECK(!up.ly && up.ry==32767 && !up.rx);
    auto diagonal=poll({VK_LEFT,VK_DOWN},false,true);
    CHECK(diagonal.rx==-23170 && diagonal.ry==-23170);
    CHECK(!poll({VK_LEFT,VK_RIGHT},false,true).rx);
    CHECK(!poll({VK_RIGHT},true,true).rx && !poll({VK_UP}).ry);
    net::Pad device{0,0,0,1234,0,456,789};
    auto combined=net::localControls(&device,up);
    CHECK(combined.lx==1234 && !combined.rx && combined.ry==32767);
    CHECK(net::localControls(&device,{}).rx==456);
    bindings.load(R"(<context name="MainGame">
      <action name="ChangeTargetLeft"><win32 event="IE_Pressed"><mapping device="ID_Keyboard_LBRACKET" player="PlayerOne" /></win32></action>
      <action name="ChangeTargetRight"><win32 event="IE_Pressed"><mapping device="ID_Keyboard_RBRACKET" player="PlayerOne" /></win32></action>
      <action name="Jump"><win32 event="IE_Pressed"><mapping device="ID_Keyboard_NUMPAD7" player="PlayerOne" /></win32></action>
      <action name="SpinAttack"><win32 event="IE_Pressed"><mapping device="ID_Keyboard_F12" player="PlayerOne" /></win32></action>
      <action name="Start Paint Brush"><win32 event="IE_Held"><mapping device="ID_Keyboard_LMENU" player="PlayerOne" /></win32></action>
      <action name="ToggleAutoTarget"><win32 event="IE_Held"><mapping device="ID_Keyboard_TAB" player="PlayerOne" /></win32></action>
    </context>)");
    CHECK(poll({VK_OEM_4}).buttons==XINPUT_GAMEPAD_DPAD_LEFT);
    CHECK(poll({VK_OEM_6}).buttons==XINPUT_GAMEPAD_DPAD_RIGHT);
    CHECK(!poll({VK_OEM_4,VK_OEM_6}).buttons);
    CHECK(poll({VK_NUMPAD7,VK_F12}).buttons==(XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X));
    CHECK(poll({VK_LMENU}).right==255 && poll({VK_TAB}).buttons==XINPUT_GAMEPAD_LEFT_SHOULDER);
    CHECK(!poll({'7','K',VK_SPACE,VK_RMENU,VK_F11}).buttons);
    bindings.load("");
    CHECK(!poll({'K',VK_NUMPAD7}).buttons);
    bindings.load(R"(<context name="MainGame">
      <action name="VehicleAccelerate"><win32 event="IE_Poll"><mapping player="PlayerOne" device="ID_Keyboard_P" /></win32></action>
      <action name="VehicleBrake"><win32 event="IE_Poll"><mapping player="PlayerOne" device="ID_Keyboard_O" /></win32></action>
      <action name="VehicleHandBrake"><win32 event="IE_Pressed"><mapping player="PlayerOne" device="ID_Keyboard_I" /></win32></action>
      <action name="VehicleNitro"><win32 event="IE_Pressed"><mapping player="PlayerOne" device="ID_Keyboard_J" /></win32></action>
      <action name="VehicleReorient"><win32 event="IE_Pressed"><mapping player="PlayerOne" device="ID_Keyboard_K" /></win32></action>
      <action name="VehicleSteer"><win32 event="IE_Poll"><mapping player="PlayerOne" device="ID_Keyboard_L" valueIndex="VI_ValuePosY" invert="true" /></win32></action>
    </context>)");
    auto car=poll({'P','O','I','J','K','L'},true);
    CHECK(car.left==255 && car.right==255 && car.buttons==0xd000 && car.lx==-32767 && !car.ly);
    CHECK(!poll({'P','O','I','J','K','L'}).buttons && !poll({'P'}).right);
    if (argc>1) {
        std::ifstream file(argv[1]);
        CHECK(file.good());
        std::string xml((std::istreambuf_iterator<char>(file)),{});
        bindings.load(xml);
        auto both=poll({'W','D',VK_SPACE});
        CHECK(both.lx==23170 && both.ly==23170 && (both.buttons&XINPUT_GAMEPAD_A));
        CHECK(!poll({'W','S'}).ly && poll({VK_LEFT}).lx==-32767);
        auto tune=poll({'W',VK_RIGHT,VK_SPACE},false,true);
        CHECK(!tune.lx && tune.ly==32767 && tune.rx==32767 && !tune.ry && (tune.buttons&XINPUT_GAMEPAD_A));
        CHECK(poll({VK_LBUTTON}).right==255 && poll({VK_RBUTTON}).left==255);
        CHECK(!poll({'W'}).right && !poll({'S'}).left);
        CHECK(poll({'Q'}).buttons==XINPUT_GAMEPAD_X && poll({'E'}).buttons==XINPUT_GAMEPAD_B);
        CHECK(poll({'G'}).buttons==XINPUT_GAMEPAD_RIGHT_THUMB && poll({'R'}).buttons==XINPUT_GAMEPAD_Y);
        CHECK(poll({'F'}).buttons==XINPUT_GAMEPAD_RIGHT_SHOULDER && poll({VK_MBUTTON}).buttons==XINPUT_GAMEPAD_RIGHT_SHOULDER);
        CHECK(poll({'C'}).buttons==XINPUT_GAMEPAD_LEFT_SHOULDER);
        CHECK(!poll({VK_ESCAPE}).buttons);
        auto turn=poll({'W','A'},true);
        CHECK(turn.right==255 && !turn.left && turn.lx==-23170 && turn.ly==23170);
        CHECK(poll({'S'},true).left==255 && !poll({'S'},true).right);
        CHECK(poll({VK_UP},true).ly==32767 && !poll({VK_UP},true).right);
        CHECK(poll({'R',VK_SPACE,'Q'},true).buttons==0xd000);
        auto walk=poll({'F','G','C','E',VK_RBUTTON,VK_LBUTTON},true);
        CHECK(!walk.buttons && !walk.left && !walk.right);
        std::puts("Vehicle pedal, steering, handbrake, nitro, reset and brush isolation checks passed");
        std::printf("MainGame movement, actions, brush, sketch, guardian and pause checks passed for %s\n",argv[1]);
    }
}
