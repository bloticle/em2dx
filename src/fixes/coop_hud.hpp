#pragma once
#include "../ui/options_movie.hpp"
#include "choice_movie.hpp"
#if defined(_M_IX86)
#include "../core/flight_recorder.hpp"
#include "../core/hook.hpp"
#include <windows.h>
#endif

namespace em2dx::coop {
#if defined(_M_IX86)
namespace hud_cursor {
inline InlineHook hook;
inline void* resume=nullptr;
// Cursor3DComponent resolves the owner into [esp+0xc] at F08D5E and
// rejects all but P1 and an assigned P2. The PC port then hardcodes
// MouseIndex=0 for both. Replace only this argument of SendMouseInput.
// Preserve ECX (UIInterface), the x87 stack with Y, and the next two
// float argument slots. The menu and the hide-cursor call stay untouched.
__declspec(naked) inline void mouseIndex() {
    __asm {
        push dword ptr [esp+0ch]
        sub esp,8
        jmp dword ptr [resume]
    }
}
} // namespace hud_cursor
inline bool installHudCursor() {
    if(hud_cursor::hook.is_installed()) return true;
    auto image=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto at=[&](unsigned va){return image+(va-0x400000u);};
    if (!image ||
        std::memcmp(at(0xf08d76),"\x8b\x44\x24\x0c\x85\xc0",6) ||
        std::memcmp(at(0xf08dad),"\x83\xf8\x01\x75\x31",5) ||
        std::memcmp(at(0xf08db8),"\xe8\x63\xeb\xa6\xff\x83\xf8\x01\x76\x21\xdb\x46\x6c\x8b\x0d",15) ||
        std::memcmp(at(0xf08dcb),"\x6a\x00\x83\xec\x08\xd9\x5c\x24\x04\xdb\x46\x68"
                                "\xd9\x1c\x24\x6a\x01\x6a\x01\xe8\xed\x19\xb0\xff",24) ||
        std::memcmp(at(0xa0a7ef),"\x8b\x4c\x24\x30\xd9\x5c\x24\x08",8)) return false;
    auto* ui=at(0x141825c);
    if (std::memcmp(at(0xf08dc7),&ui,sizeof(ui))) return false;
    hud_cursor::resume=at(0xf08dd0);
    return hud_cursor::hook.install(at(0xf08dcb),hud_cursor::mouseIndex,5);
}
inline void uninstallHudCursor() { hud_cursor::hook.uninstall(); }

// Called on the game thread after a completed join or leave. PC game code
// only sends the false property in 97A165 and 97B0B8. F2D070 can provide
// its true value at initial binding, but it isn't polled on later joins.
inline bool notifyHud(bool joined,int view=0,bool probe=false) {
    auto image=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto at=[&](unsigned va){return image+(va-0x400000u);};
    auto read=[](const void* p){uint8_t* v;std::memcpy(&v,p,sizeof(v));return v;};
    if (!image || std::memcmp(at(0xa1f040),"\x8b\x0d",2) ||
        read(at(0xa1f042))!=at(0x1427008) ||
        std::memcmp(at(0xa1f046),"\xe9\x05\x94\x0c\x00",5) ||
        std::memcmp(at(0xae8450),"\x8b\x44\x24\x04\x83\xec\x10\x56\x57\x8b\xf1",11) ||
        std::memcmp(at(0xa0ab00),"\x83\xec\x28\x8b\x41\x04\x33\xd2",8) ||
        std::memcmp(at(0xa0a4c0),"\x83\xec\x18\x56\x8d\x44\x24\x04",8) ||
        std::memcmp(at(0x401050),"\x53\x8b\x5c\x24\x08\x8b\x03",7)) return false;
    auto* properties=read(at(0x1424400));
    auto* empty=read(at(0x11fce7c));
    if (!properties || !read(at(0x1427008))) return false;
    const auto key=read(properties+0x24);
    if (!key || key==empty || std::strcmp(reinterpret_cast<const char*>(key),"OswaldIsPlayerControlled")) return false;
    struct Value { unsigned type; uint8_t* text; double number; };
    static_assert(sizeof(Value)==16);
    using Write=void(__thiscall*)(void*,const void*,const Value*);
    using Read=void(__thiscall*)(void*,const char*,Value*);
    using Release=void(__cdecl*)(void*);
    const Value value{3,empty,joined?1.0:0.0};
    if (!probe) reinterpret_cast<Write>(at(0xa1f040))(properties,properties+0x24,&value);
    // This only marks the native property dirty. For an already loaded
    // HUD, also invoke its AVM1 setter directly. Never set a sticky GFx
    // variable on a menu, pause screen, or unloaded movie.
    auto* ui=read(at(0x141825c));
    if (!ui) return !probe;
    auto query=[&](const char* name){
        Value v{0,empty,0.0};
        reinterpret_cast<Read>(at(0xa0ab00))(ui,name,&v);
        if(v.text!=empty) reinterpret_cast<Release>(at(0x401050))(&v.text);
        return v.type==2 || v.type==3?v.number:-1.0;
    };
    const char* state="_level0.container._oswaldControlled";
    const double before=query(state);
    if (probe) {
        if(before<0 || query("_level0.container.p2cursor._x")<0) return false;
        return !view || (before==value.number && query("_level0.container.dxv")==view);
    }
    const bool relayout=before==1 && joined && query("_level0.container.dxv")!=view;
    if (before>=0) {
        const Value mode{2,empty,double(view)}; // UIInterface type 2 is numeric. 3 is Boolean.
        reinterpret_cast<Write>(at(0xa0a4c0))(ui,"_level0.container.dxv",&mode);
    }
    if (before>=0 && (relayout || before!=value.number) && query("_level0.container.p2cursor._x")>=0) {
        // The movie ignores an unchanged controller flag. Invalidate the
        // backing value so its setter also rebuilds cursor and pane positions.
        auto write=reinterpret_cast<Write>(at(0xa0a4c0));
        if(relayout) {
            const Value unset{3,empty,0.0};
            write(ui,state,&unset);
        }
        write(ui,"_level0.container.oswaldControlled",&value);
    }
    log_line("NI_COOP: HUD join=%d controlled=%g->%g oswald=%g p1x=%g p2x=%g",
             joined,before,query(state),query("_level0.container.oswald._visible"),
             query("_level0.container.p1cursor._x"),query("_level0.container.p2cursor._x"));
    return true;
}
#endif
// tools/coop_hud_x360.py imports the original stage clips and their
// dependencies before the PC Hud class. Rewrite only HUD control logic
// in the loader buffer. All artwork, status bindings and timeline actions
// remain in the converted pack. Unmodified and unknown movies pass through.
// Both photo sprites contain the original showsplit timeline. The Xbox
// sprite has no full-screen "show" label and names its fourth button
// b_back instead of b_toggle. Dispatch inside show so re-entry after a
// pause uses the current view as well. Called after the full movie CRC.
inline bool patchPhotoMode(uint8_t* movie) {
    constexpr unsigned start=173309,end=173666;
    ui::Bytes code;
    auto emit=[&](std::initializer_list<uint8_t> bytes){code.insert(code.end(),bytes);};
    auto field=[&](const char* name) {
        auto len=std::strlen(name);
        emit({0x96,uint8_t(len+2),0,0});
        code.insert(code.end(),name,name+len+1);
        emit({0x4e});
    };
    auto self=[&](){emit({0x96,2,0,4,1});};
    auto call=[&](uint8_t key){emit({0x96,9,0,7,0,0,0,0,4,1,8,key,0x52,0x17});};
    auto branch=[&](){emit({0x9d,2,0,0,0});return code.size();};
    auto finish=[&](size_t at){
        code[at-2]=uint8_t(code.size()-at);
        code[at-1]=uint8_t((code.size()-at)>>8);
    };
    auto copy=[&](unsigned a,unsigned b){code.insert(code.end(),movie+a,movie+b);};
    self();field("b_back");emit({0x12});
    auto mickey=branch();
    self();field("b_back");emit({0x96,4,0,8,6,5,0,0x4f}); // _visible=false
    call(34); // showSplit
    emit({0x96,1,0,3,0x3e});
    finish(mickey);
    self();field("_parent");field("_oswaldControlled");emit({0x12});
    auto solo=branch();
    self();field("_parent");field("dxv");
    auto full=branch();
    call(34);
    emit({0x96,1,0,3,0x3e});
    finish(solo);finish(full);
    copy(start,173379); // show, brackets and marker visibility
    call(36); // init already assigns all four native input designations
    copy(173592,end); // restore prompts and clear _isSplit
    if(code.size()>end-start) return false;
    code.resize(end-start,0);
    std::memcpy(movie+start,code.data(),code.size());
    return true;
}
inline constexpr unsigned kDiscHudSize=195904;
inline bool extendHud(uint8_t* data, unsigned size, bool horizontal=false) {
    if (!data || size!=kDiscHudSize || ui::movieCrc(data,size)!=0x014f156eu) return false;
    constexpr unsigned shift=0x2c06, first=0x291cc,last=0x2beb5;
    auto* pc=data+shift;
    if (ui::movieCrc(pc+first,last-first)!=0x8beaa0c5u) return false;
    ui::Bytes out;
    out.reserve(last-first);
    auto copy=[&](unsigned i,unsigned end){out.insert(out.end(),pc+i,pc+end);};
    auto byte=[&](unsigned n){out.push_back(uint8_t(n));};
    auto word=[&](unsigned n){byte(n);byte(n>>8);};
    auto patch=[&](size_t i,size_t n){out[i]=uint8_t(n);out[i+1]=uint8_t(n>>8);};
    copy(first,0x2b2bc);
    // Hud._setGeometry computes Mickey's left inset as offsetWidth +
    // offsetX. Mirror that inset at the right edge, including the quest
    // timer. noOswald inherits its position from oswald._x below.
    // Both instructions are in the unchanged prefix covered by the CRC.
    for(unsigned op:{0x2b137u,0x2b1e0u}) {
        if(out[op-first]!=0x47) return false;
        out[op-first]=0x0b; // screenWidth - offsetWidth - offsetX
    }
    constexpr size_t skip=0x29df3-first;
    // Operand indices refer to the unchanged Hud constant pool.
    enum {
        camera=5,visible=6,secondCamera=7,screenCenter=11,initVars=12,oswald=15,mickey=17,
        global=0,playingOswald=108,update=117,hideCursor=119,networkPause=121,
        noOswald=136,minimal=139,x=142,y=145,screenHeight=149,
        cursor1=152,cursor2=153,showing=156,cutscene=157,mickeyCamera=160,
        oswaldCamera=161,cursorOnly=170,oswaldPause=172,mickeyPause=173,controlled=174
    };
    auto push=[&](std::initializer_list<int> args){
        byte(0x96);word(unsigned(args.size())*2);
        for(int a:args){byte(a<0?4:8);byte(a<0?-a:a);}
    };
    auto number=[&](int n){byte(0x96);word(5);byte(7);word(n);word(0);};
    auto field=[&](int key){push({-1,key});byte(0x4e);};
    auto get=[&](int key){push({key});byte(0x4e);};
    auto branch=[&](unsigned op=0x9d){byte(op);word(2);word(0);return out.size();};
    auto finish=[&](size_t start){patch(start-2,out.size()-start);};
    auto half=[&](){number(2);byte(0x0d);};
    auto center=[&](int key){
        if(key==y){push({global});byte(0x1c);get(initVars);get(screenHeight);half();}
        else field(screenCenter);
    };
    const int axis=horizontal?y:x;
    auto onlineView=[&](){
        byte(0x96);word(7);byte(4);byte(1);byte(0);byte('d');byte('x');byte('v');byte(0);byte(0x4e);
    };
    auto localView=[&](int other){
        onlineView();number(other);byte(0x49);byte(0x12);byte(0x10);
    };
    // Mouse events still carry each player's full-frame PC coordinates.
    // In split, transform just the split axis into that player's viewport.
    word(0);const auto mouse=out.size();
    copy(0x2b2be,0x2b2de); // null/undefined events return
    for(int player=0;player<2;++player){
        push({-4});number(player);byte(0x66);byte(0x12);auto next=branch();
        for(int key:{x,y}) {
            field(player?cursor2:cursor1);push({key,key==x?-3:-2});
            if(key==axis) {
                field(controlled);byte(0x12);auto solo=branch();
                onlineView();auto full=branch();half();
                if(player){center(axis);byte(0x0a);}
                finish(full);finish(solo);
            }
            byte(0x4f);
        }
        finish(next);
    }
    finish(mouse);
    copy(0x2b358,0x2b562);
    // Use the existing one-argument setter ABI (this=r1, value=r2).
    copy(0x2a945,0x2a955);
    if(horizontal) out[out.size()-10]=4; // DefineFunction2 reserves r3 for half-height
    word(0);const auto setter=out.size();
    field(controlled);push({-2});byte(0x49);auto unchanged=branch();
    push({-1,controlled,-2});byte(0x4f);
    // Repeating the height expression for each clip overflows the fixed
    // Hud class tag in horizontal mode and rejects the entire HUD patch.
    if(horizontal) {
        center(y);byte(0x87);word(1);byte(3);byte(0x17);
    }
    auto middle=[&](){if(horizontal) push({-3}); else center(x);};
    for(int clip:{camera,secondCamera,cursor1,cursor2}) {
        field(clip);push({axis});
        middle();
        push({-2});byte(0x12);auto solo=branch();
        onlineView();auto full=branch();half();if(clip==cursor2 || clip==secondCamera){middle();byte(0x0a);}
        finish(full);finish(solo);byte(0x4f);
        if(clip==cursor1 || clip==cursor2){
            const int other=horizontal?x:y;
            field(clip);push({other});center(other);byte(0x4f);
        }
    }
    if(horizontal) {
        field(oswald);push({y});field(mickey);get(y);
        push({-2});byte(0x12);auto solo=branch();
        onlineView();auto full=branch();middle();byte(0x0a);finish(full);finish(solo);byte(0x4f);
    }
    number(0);push({-1,update});byte(0x52);byte(0x17);
    finish(unchanged);push({-2});byte(0x3e);finish(setter);
    copy(0x2b587,0x2b7a2);
    word(0);const auto visibility=out.size();
    auto startVisible=[&](int clip){field(clip);push({visible});};
    auto neg=[&](int key){field(key);byte(0x12);};
    auto andOp=[&](){byte(0x10);};
    auto orOp=[&](){byte(0x11);};
    // r2 = normal gameplay. Keep story Oswald, pause and cursor-only
    // states independent from a second controller joining or leaving.
    field(showing);neg(cutscene);andOp();byte(0x87);word(1);byte(2);byte(0x17);
    startVisible(mickey);push({-2});neg(playingOswald);andOp();neg(mickeyCamera);andOp();localView(2);byte(0x4f);
    startVisible(oswald);push({-2});neg(noOswald);andOp();
    field(playingOswald);field(minimal);neg(oswaldCamera);orOp();andOp();
    field(controlled);neg(oswaldCamera);andOp();orOp();andOp();localView(1);byte(0x4f);
    startVisible(cursor1);neg(hideCursor);neg(cutscene);andOp();neg(noOswald);andOp();
    field(showing);neg(minimal);andOp();field(playingOswald);neg(mickeyCamera);orOp();andOp();
    neg(showing);field(cursorOnly);andOp();orOp();andOp();localView(2);byte(0x4f);
    startVisible(cursor2);push({-2});field(controlled);andOp();
    for(int key:{minimal,hideCursor,playingOswald,oswaldCamera,noOswald}){neg(key);andOp();}
    localView(1);byte(0x4f);
    copy(0x2bb4a,0x2bba3); // pause badges
    copy(0x2bbd1,0x2bbf7); // questtimer.hide() during movies
    finish(visibility);
    copy(0x2bbf7,0x2beb3);
    patch(skip,out.size()-skip-2); // branch around already-defined class
    copy(0x2beb3,0x2beb5);
    if(out.size()>last-first) return false;
    out.resize(last-first,0); // padding after ActionEnd, before next GFx tag
    if (!patchPhotoMode(data) || !extendChoices(data)) return false;
    std::memcpy(pc+first,out.data(),out.size());
    return true;
}
} // namespace em2dx::coop
