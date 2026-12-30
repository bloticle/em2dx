#pragma once
#include "options_movie.hpp"

namespace em2dx::ui {
// Preserve the original class boundaries, guard jumps, graphics and linkage.
// Build one more instance of the exported ink-swipe button in TopMenu.
inline bool extendTop(uint8_t* b,unsigned size) {
    if(size!=103722 || movieCrc(b+0xc80a,0xe0b3-0xc80a)!=0x7952a325) return false;
    Bytes out;
    auto copy=[&](unsigned lo,unsigned hi){out.insert(out.end(),b+lo,b+hi);};
    auto byte=[&](unsigned v){out.push_back(uint8_t(v));};
    auto word=[&](unsigned v){byte(v);byte(v>>8);};
    auto patch=[&](size_t i){auto n=out.size()-i;out[i-2]=uint8_t(n);out[i-1]=uint8_t(n>>8);};
    auto num=[&](int n){byte(0x96);word(5);byte(7);word(n);word(n>>16);};
    auto str=[&](const char* s){byte(0x96);word(unsigned(strlen(s))+2);byte(0);while(*s)byte(*s++);byte(0);};
    auto reg=[&](int r){byte(0x96);word(2);byte(4);byte(r);};
    auto pool=[&](int i){byte(0x96);word(2);byte(8);byte(i);};
    auto item=[&](int index){reg(1);if(index)pool(index);else str("mp");byte(0x4e);};
    auto ctrl=[&](int key){num(1);item(0);pool(key);byte(0x52);byte(0x17);};
    auto start=[&](){word(0);return out.size();};
    auto pad=[&](size_t n) {
        if(out.size()+5>n) return false;
        byte(0x96);word(unsigned(n-out.size()-3));byte(0);
        out.resize(n-2,' ');byte(0);byte(0x17);
        return true;
    };
    constexpr unsigned base=0xcf23,end=0xd98b;
    auto init=start();
    copy(0xcf25,0xcfbf);
    num(512);str("mp");str("TopMenuButton");num(3);reg(1);str("attachMovie");byte(0x52);byte(0x17);

    pool(117);ctrl(118);str("Online Multiplayer");ctrl(108);
    // Both the idle and masked rollover labels share the same origin.
    item(0);byte(0x87);word(1);byte(0);byte(0x17);
    for(auto label:{"labelclip","labelclip2"}) {
        byte(0x96);word(unsigned(strlen(label))+4);byte(4);byte(0);byte(0);
        while(*label)byte(*label++);byte(0);byte(0x4e);
        byte(0x96);word(14);byte(0);for(auto c:"_xscale")byte(c);
        byte(7);word(82);word(0);byte(0x4f);
    }
    item(0);pool(44);item(27);pool(44);byte(0x4e);num(26);byte(0x0b);byte(0x4f);
    copy(0xcfbf,0xcfe3);item(0);copy(0xcfe3,0xcff3);num(7);
    copy(0xcffb,0xcffd);
    // Fit the new row between New Game and Options while retaining the
    // original first row and controller footer. Use authored movie units.
    auto store=[&](){byte(0x87);word(1);byte(0);};
    auto row=[&](){item(23);reg(0);byte(0x4e);};
    num(1);store();byte(0x17);
    const auto place=out.size();
    row();pool(47);item(29);pool(47);byte(0x4e);reg(0);num(42);byte(0x0c);byte(0x47);byte(0x4f);
    reg(0);byte(0x50);store();num(7);byte(0x48);byte(0x9d);word(2);word(unsigned(place-out.size()-2));
    copy(0xcffd,0xd189);patch(init);
    copy(0xd189,0xd19a);auto select=start();
    copy(0xd1ce,0xd1e9);item(0);byte(0x66);byte(0x12);byte(0x9d);word(2);auto stock=start();
    pool(20);byte(0x1c);str("dxmp");num(1);byte(0x4f);
    copy(0xde43,0xde82);byte(0x96);word(1);byte(3);byte(0x3e);
    patch(stock);reg(0);copy(0xd1e9,0xd2d6);patch(select);
    const auto enable=out.size()+(0xd3c0-0xd2d6);
    copy(0xd2d6,0xd44b);copy(0xd475,0xd555);copy(0xd581,0xd592);
    patch(enable);
    copy(0xd592,0xd5ed);auto show=start();
    // Consume before setting _visible or starting the entrance tween.
    // _goMainAction is the authored handler for the Continue button.
    pool(20);byte(0x1c);str("dxResume");byte(0x4e);byte(0x12);byte(0x9d);word(2);auto normal=start();
    pool(20);byte(0x1c);str("dxResume");num(0);byte(0x4f);
    num(0);pool(20);byte(0x1c);pool(77);byte(0x52);byte(0x12);byte(0x9d);word(2);auto noSave=start();
    num(0);reg(1);pool(58);byte(0x52);byte(0x17);
    byte(0x96);word(1);byte(3);byte(0x3e);
    patch(normal);patch(noSave);
    copy(0xd603,0xd60d);copy(0xd637,0xd65a);
    // Same TweenLite animation for every row. Iterate the live item array
    // in place of the five copies of the retail animation.
    num(1);store();byte(0x17);
    auto loop=out.size();
    copy(0xd65a,0xd679);
    // The preceding push ends with this,b_1. Discard both before indexing.
    byte(0x17);byte(0x17);row();copy(0xd67a,0xd680);row();copy(0xd688,0xd6c1);
    num(0);row();copy(0xd6d2,0xd6f0);
    reg(0);byte(0x50);store();num(7);byte(0x48);byte(0x9d);word(2);word(unsigned(loop-out.size()-2));
    copy(0xd948,0xd98b);
    if(!pad(end-base))return false;
    patch(show);
    memcpy(b+base,out.data(),out.size());
    return true;
}
inline bool extendPause(uint8_t* b,unsigned size) {
    if(size!=99520 || movieCrc(b+0x12928,0x15312-0x12928)!=0x5d198e08)return false;
    // Replace only the label in the controller footer and an unused trace.
    // Open the same pause panel from Esc and the map. Set up the spacer
    // before _goOptions hides the navigation buttons.
    uint8_t open[18];
    memcpy(open,b+0x138ab,sizeof(open));
    open[15]=32; // _goOptions
    memmove(b+0x138ab,b+0x138bd,0x13905-0x138bd);
    memcpy(b+0x13905-sizeof(open),open,sizeof(open));
    b[0x151ac]=0; // no map load in progress on the first entry
    b[0x134c5]=1; // the map used to be the only page calling show()
    const char text[]="Pause Menu";
    uint8_t* p=b+0x13918;
    memmove(p+sizeof(text)+7,b+0x1391d,0x13ac2-0x1391d);
    *p++=0x96;*p++=sizeof(text)+1;*p++=0;*p++=0;
    memcpy(p,text,sizeof(text));p+=sizeof(text);
    *p++=0x96;*p++=9;*p++=0;
    p+=0x13ac2-0x1391d;
    const auto n=b+0x13ae6-p;
    *p++=0x96;*p++=uint8_t(n-4);*p++=0;*p++=0;
    memset(p,' ',n-6);p[n-6]=0;p[n-5]=0x17;
    // Reuse the original dialog and menu-load callbacks. Resolve the
    // loaded clip once for init/enable/show, leaving space for dispatch
    // after the map takes back its listeners. Keep Quit's stock dialog.
    Bytes code;
    auto copy=[&](unsigned a,unsigned z){code.insert(code.end(),b+a,b+z);};
    auto emit=[&](std::initializer_list<uint8_t> v){code.insert(code.end(),v);};
    auto skip=[&](){emit({0x9d,2,0,0,0});return code.size();};
    auto patch=[&](size_t i,size_t dest){code[i-2]=uint8_t(dest-i);code[i-1]=uint8_t((dest-i)>>8);};
    copy(0x146cf,0x146f4);
    auto sub=skip();
    copy(0x146f9,0x146fe);auto other=code.size();
    copy(0x146fe,0x147c3);copy(0x147d7,0x147f8);auto dialog=code.size();
    patch(sub,code.size());
    copy(0x147f8,0x1480f);
    copy(0x1480f,0x14827);
    copy(0x14827,0x14847);
    emit({0x87,1,0,0});
    copy(0x14847,0x1484e);
    for(uint8_t method:{199,140})emit({0x96,9,0,7,0,0,0,0,4,0,8,method,0x52,0x17});
    copy(0x1489c,0x14a6c);
    // Consume the queued action before dispatch to avoid re-entry.
    emit({0x96,2,0,8,98,0x1c,0x4c,0x96,4,0,0,'d','g',0,0x4e,0x87,1,0,0,0x17,
          0x96,6,0,0,'d','g',0,5,0,0x4f,
          0x96,7,0,4,0,7,1,0,0,0,0x66,0x12});
    auto keep=skip();emit({0x96,7,0,7,0,0,0,0,8,98,0x1c,0x96,2,0,8,130,0x52,0x17});patch(keep,code.size());
    emit({0x96,7,0,4,0,7,3,0,0,0,0x66,0x12});
    auto stay=skip();emit({0x96,9,0,7,0,0,0,0,4,1,8,34,0x52,0x17});patch(stay,code.size());
    const size_t len=0x14a71-0x146ac;
    if(code.size()+6>len)return false;
    auto gap=len-code.size();
    emit({0x96,uint8_t(gap-4),0,0});
    code.resize(len-2,' ');emit({0,0x17});
    patch(other,len);patch(dialog,len);
    memcpy(b+0x146ac,code.data(),len);
    return true;
}
} // namespace em2dx::ui
