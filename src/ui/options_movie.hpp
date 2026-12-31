#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

// Structural delta for the shared em2.options.Options DoInitAction in the
// Steam UIOptions and UIPauseOptions movies. No packed assets on disk change.
namespace em2dx::ui {
using Bytes=std::vector<uint8_t>;
inline uint32_t movieCrc(const uint8_t* p,unsigned n) {
    // Movie identification runs on the game thread at HUD creation.
    // Fold four bytes at once, retaining the exact reflected CRC-32.
    struct Tables {
        uint32_t at[4][256]{};
        constexpr Tables() {
            for (unsigned i=0;i<256;++i) {
                uint32_t x=i;
                for (auto& table:at) {
                    for (int bit=0;bit<8;++bit) x=(x>>1)^((x&1)?0xedb88320u:0u);
                    table[i]=x;
                }
            }
        }
    };
    static constexpr Tables tables{};
    const auto& t=tables.at;
    uint32_t c=~0u;
    while (n>=4) {
        uint32_t word;
        std::memcpy(&word,p,4); // Unaligned little-endian movie data.
        c^=word;
        c=t[3][c&255]^t[2][(c>>8)&255]^t[1][(c>>16)&255]^t[0][c>>24];
        p+=4;
        n-=4;
    }
    while (n--) c=(c>>8)^t[0][(c^*p++)&255];
    return ~c;
}
inline bool extendOptions(uint8_t* data,unsigned size) {
    if ((size!=83158 && size!=83121) || memcmp(data,"GFX\x0b",4)) return false;
    constexpr unsigned first=0xdb03, length=0x2e62;
    auto* pool=data+first+(size==83158?0:18);
    if (movieCrc(pool,length)!=0x85652c86u) return false;
    auto* a=pool-first; // offsets below refer to the main movie
    Bytes out;
    auto copy=[&](unsigned i,unsigned end){out.insert(out.end(),a+i,a+end);};
    auto byte=[&](unsigned n){out.push_back(uint8_t(n));};
    auto word=[&](unsigned n){byte(n);byte(n>>8);};
    auto patch=[&](size_t offset,size_t n){out[offset]=uint8_t(n);out[offset+1]=uint8_t(n>>8);};
    // AVM1 ActionPush can carry several differently typed operands.
    // Ordinary numbers below are indices in the verified Options pool.
    // 200..211 are instance names of the additional native controls.
    struct Arg {
        int kind,n;
        const char* s;
        Arg(int poolIndex):kind(8),n(poolIndex),s(nullptr){}
        Arg(const char* literal):kind(0),n(0),s(literal){}
        Arg(int type,int v):kind(type),n(v),s(nullptr){}
    };
    auto reg=[](int v){return Arg(4,v);};
    auto num=[](int v){return Arg(7,v);};
    auto value=[](bool v){return Arg(5,int(v));};
    constexpr int instances[]={76,82,93,101,106,107,108,109,120,123,124,125};
    auto push=[&](std::initializer_list<Arg> values) {
        byte(0x96);word(0);auto start=out.size();
        for(auto x:values) {
            if(x.kind==8 && x.n>=200) {
                byte(8);byte(instances[x.n-200]);
            } else {
                byte(x.kind);
                if(x.kind==0) {while(*x.s) byte(*x.s++);byte(0);}
                else if(x.kind==7) {word(x.n);word(x.n>>16);}
                else if(x.kind!=3) byte(x.n);
            }
        }
        patch(start-2,out.size()-start);
    };
    auto store=[&](int n){byte(0x87);word(1);byte(n);};
    auto branch=[&](unsigned op=0x9d){byte(op);word(2);word(0);return out.size();};
    auto finish=[&](size_t label){patch(label-2,out.size()-label);};
    auto unless=[&](){byte(0x12);return branch();};
    auto ret=[&](){push({Arg(3,0)});byte(0x3e);};
    const Arg self=reg(1);
    auto field=[&](Arg key){push({self,key});byte(0x4e);};
    auto get=[&](Arg key){push({key});byte(0x4e);};
    auto dataField=[&](Arg key){field(121);get(key);};
    auto invoke=[&](){byte(0x52);byte(0x17);};
    auto call=[&](int method,int count=0){push({num(count),self,method});invoke();};
    auto on=[&](int control,int method,int count=0){
        push({num(count),self,control});byte(0x4e);push({method});invoke();
    };
    auto property=[&](int control,Arg key,Arg v){field(control);push({key,v});byte(0x4f);};
    auto label=[&](int control,Arg v){push({v});on(control,144,1);};
    auto visible=[&](int control,bool flag){property(control,9,value(flag));};
    auto action=[&](unsigned firstByte,unsigned sizeOffset,int registers=0) {
        copy(firstByte,sizeOffset);word(0);
        if(registers) out[out.size()-5]=uint8_t(registers);
        return out.size();
    };
    auto sendCommand=[&](){
        push({num(150),num(2),19});byte(0x1c);push({110});invoke();
    };
    auto reload=[&]() {
        on(16,94);call(139);call(32);dataField("focus");on(16,95,1);
    };
    constexpr int toggles[]={28,27,200,201,202};
    constexpr int sliders[]={26,25,24,23};
    constexpr int buttons[]={206,207,208,209,204,205};

    // Build the additional items from symbols exported by this movie.
    // They have the same hit areas, mouse events, sounds and text style.
    // Retain the original pool indices. Empty only trace strings whose
    // actions were removed. Rebase the jump over this class definition.
    copy(first,first+5);
    unsigned at=first+5;
    for(int i=0;i<199;++i) {
        unsigned end=at+unsigned(strlen(reinterpret_cast<const char*>(a+at)))+1;
        int index=0;
        while(index<12 && instances[index]!=i) ++index;
        if(index<12) {
            byte('z');if(index>=10)byte('1');byte('0'+index%10);byte(0);
        }
        else if(i==196 || (i>=125 && i<=127) || (i>=178 && i<=181)) byte(0);
        else copy(at,end);
        at=end;
    }
    if(at!=0xe4e0) return false;
    patch(1,out.size()-3);
    copy(at,0xe561);word(0);
    patch(out.size()-2,0x10963-first-out.size());
    copy(0xe563,0xe609);
    auto init=action(0xe609,0xe612,7);
    copy(0xe614,0xe694);
    // Attach three native checkboxes and nine native buttons. The
    // instance name is also used by the native mouse event dispatcher.
    push({num(0)});store(4);byte(0x17);
    const auto attachLoop=out.size();
    push({reg(4),num(3)});byte(0x48);store(5);byte(0x17);
    push({reg(4),num(600)});byte(0x47);push({"z",reg(4)});byte(0x47);
    push({reg(5)});auto generic=unless();push({"SettingToggle"});auto ready=branch(0x99);
    finish(generic);push({"GenericButton"});finish(ready);
    push({num(3),self,"attachMovie"});byte(0x52);store(6);byte(0x17);
    push({reg(5)});auto button=unless();
    push({reg(6),"_x",num(695)});byte(0x4f);
    push({reg(6),42,reg(4),num(44)});byte(0x0c);push({num(248)});byte(0x47);byte(0x4f);
    auto proceed=branch(0x99);
    finish(button);push({47,num(1),reg(6),48});invoke();finish(proceed);
    push({reg(4)});byte(0x50);store(4);push({num(12)});byte(0x48);
    auto again=branch();patch(again-2,attachLoop-again);
    // GFx can keep individual glyphs at their previous coordinates after
    // moving a hidden GenericButton. Every button has one permanent home.
    for(int k:{203,204,206,208,22}) property(k,"_x",num(339));
    for(int k:{205,207,209,30,21}) property(k,"_x",num(632));
    for(int k:{22,30,204,205}) property(k,42,num(431));
    for(int k:{203,21}) property(k,42,num(469));
    property(210,"_x",num(339));property(210,42,num(179));
    for(int k:{206,207}) property(k,42,num(263));
    for(int k:{208,209}) property(k,42,num(347));
    property(211,"_x",num(632));property(211,42,num(179));
    push({self,"widgets"});
    field(211);field(210);
    for(int i=5;i>=0;--i) field(buttons[i]);
    for(int i=3;i>=0;--i) field(sliders[i]);
    for(int i=4;i>=0;--i) field(toggles[i]);
    push({num(17)});byte(0x42);byte(0x4f);
    if(size==83121) {push({num(23)});sendCommand();}
    else {
        push({19});byte(0x1c);get("dxmp");auto ordinary=unless();
        push({19});byte(0x1c);push({"dxmp",value(false)});byte(0x4f);
        push({num(0),19});byte(0x1c);push({"IsSavedGamePresent"});byte(0x52);
        auto saved=branch();push({num(24)});auto go=branch(0x99);
        finish(saved);push({num(9)});finish(go);sendCommand();finish(ordinary);
    }
    // _showGeneralOptions resets the spacer and adds both buttons after
    // init. Keep its registration point but drop the redundant first add.
    copy(0xe85b,0xe901);copy(0xe951,0xe9a9);
    // Share Delegate.create and ROLL_OVER between the retail listeners.
    copy(0xe9a9,0xe9d0);store(4);byte(0x17);
    copy(0xe9d0,0xe9e2);store(5);byte(0x17);
    // Reuse the widget array for hover listeners on every generated item.
    for(int k:{22,21,30,203}) {push({reg(4),reg(5)});on(k,56,2);}
    for(unsigned pos:{0xecb3,0xed06,0xed59,0xedac}) {
        push({reg(4),reg(5)});copy(pos,pos+26);
    }
    push({num(0)});store(6);byte(0x17);
    auto bindLoop=out.size();
    push({reg(4),reg(5),num(2),self,"widgets"});byte(0x4e);push({reg(6)});byte(0x4e);push({56});invoke();
    push({reg(6)});byte(0x50);store(6);push({num(17)});byte(0x48);
    auto bindNext=branch();patch(bindNext-2,bindLoop-bindNext);
    copy(0xee74,0xef24);finish(init);

    // Select by active native item. Keep the stock TV and 3D handlers.
    auto select=action(0xef24,0xef35);
    // A native APressed delegate may have already handled the press.
    // Consume its pending release before the active page can change.
    push({self,"dk",value(false)});byte(0x4f);
    copy(0xef54,0xef7f);
    field(80);field(81);byte(0x49);auto other=unless();
    copy(0xefc8,0xefe3);byte(0x17); // r0 = _list.activeItem
    auto is=[&](int k){push({reg(0),self,k});byte(0x4e);byte(0x66);};
    auto either=[&](auto& items){
        bool more=false;
        for(int k:items) {is(k);if(more)byte(0x11);more=true;}
    };
    either(sliders);auto noSlider=unless();push({reg(0)});call(85,1);ret();finish(noSlider);
    either(toggles);auto noToggle=unless();push({reg(0)});call(88,1);ret();finish(noToggle);
    dataField("pg");is(203);byte(0x11);auto retailButton=unless();
    push({reg(0),61});byte(0x4e);sendCommand();reload();
    dataField("go");auto stay=unless();
    if(size==83121) {
        call(177);
    } else {
        // Resume belongs to TopMenu. Its listener is inactive until
        // the options movie has returned control to the title.
        push({19});byte(0x1c);push({"dxResume",value(true)});byte(0x4f);call(177);
    }
    finish(stay);ret();
    finish(retailButton);
    for(int k:{22,30,21}) {
        is(k);auto next=unless();
        if(k==21) call(91);
        else {field(k==22?86:90);call(89,1);}
        ret();finish(next);
    }
    ret();
    finish(other);
    auto active=[&](int pageId) {
        push({num(0),self,pageId});byte(0x4e);get(16);push({83});byte(0x52);store(0);byte(0x17);
    };
    auto matches=[&](int pageId,int k) {
        push({reg(0),self,pageId});byte(0x4e);get(k);byte(0x66);return unless();
    };
    for (int pageId:{8,15}) {
        field(80);field(pageId==8?86:87);byte(0x49);auto next=unless();
        active(pageId);
        auto otherItem=matches(pageId,pageId==8?58:60);
        push({reg(0)});call(85,1);ret();finish(otherItem);
        auto skip=matches(pageId,pageId==8?57:59);
        if(pageId==8) {
            push({num(0),self,8});byte(0x4e);push({92});byte(0x52);
            auto disabled=unless();field(87);call(89,1);finish(disabled);
        } else {push({reg(0)});call(88,1);}
        finish(skip);ret();finish(next);
    }
    finish(select);

    // Remove debug traces from release and slider activation.
    auto released=action(0xf4da,0xf4eb);copy(0xf50a,0xf535);finish(released);
    auto activate=action(0xf535,0xf554);copy(0xf570,0xf6a4);finish(activate);
    auto stop=action(0xf6a4,0xf6b5);copy(0xf6d4,0xf81f);finish(stop);
    copy(0xf81f,0xf827);
    auto toggle=action(0xf827,0xf838);
    copy(0xf83a,0xf872);copy(0xf8ce,0xf8f1);
    field(61);push({num(100)});byte(0x48);auto preview=unless();
    copy(0xf8f1,0xf907);finish(preview);finish(toggle);
    copy(0xf907,0xf949);
    auto slider=action(0xf949,0xf955);
    copy(0xf957,0xf975);copy(0xf9b3,0xf9e1);
    field(113);get(61);push({num(100)});byte(0x48);auto customSlider=unless();
    copy(0xf9e1,0xf9f7);ret();finish(customSlider);
    field(113);get("caption");field(113);get(114);byte(0x47);push({"%"});byte(0x47);
    on(113,144,1);finish(slider);
    copy(0xf9f7,0xfb59);
    auto read=action(0xfb59,0xfb62,5);
    copy(0xfb78,0xfb92);
    auto row=[&](int left,int right){
        field(right);
        if(left==right)byte(0x4c);else field(left);
        push({num(2)});byte(0x42);
    };
    auto matrix=[&](int rows){push({num(rows)});byte(0x42);on(16,29,1);};
    // Native text fields align a two-line explanation with each action.
    push({num(0)});store(3);byte(0x17);
    auto hints=out.size();
    push({self,"h",reg(3)});byte(0x47);byte(0x4e);auto exists=branch();
    push({num(64),num(350),reg(3),num(84)});byte(0x0c);push({num(179)});byte(0x47);
    push({num(650),num(550),reg(3)});byte(0x47);
    push({"h",reg(3)});byte(0x47);push({num(6),self,"createTextField"});invoke();
    finish(exists);
    push({self,"h",reg(3)});byte(0x47);byte(0x4e);store(4);
    push({"html",value(true)});byte(0x4f);
    push({reg(4),"selectable",value(false)});byte(0x4f);
    push({reg(4),"embedFonts",value(true)});byte(0x4f);
    
    push({reg(4),"_x"});dataField("hx");byte(0x4f);
    push({reg(4),"htmlText"});field(121);push({"h",reg(3)});byte(0x47);byte(0x4e);byte(0x4f);
    push({reg(3)});byte(0x50);store(3);push({num(4)});byte(0x48);
    auto hintNext=branch();patch(hintNext-2,hints-hintNext);
    dataField("pg");auto custom=branch();
    // Native Options with a dedicated em2dx entry next to Reset.
    // Hide generated controls, then expose the two permanent entries.
    push({num(0)});store(3);byte(0x17);
    const auto clear=out.size();
    push({self,"z",reg(3)});byte(0x47);byte(0x4e);push({9,value(false)});byte(0x4f);
    push({reg(3)});byte(0x50);store(3);push({num(12)});byte(0x48);
    auto more=branch();patch(more-2,clear-more);
    for(int k:{203,28,27,22,30,21}) visible(k,true);
    for(int k:sliders) visible(k,true);

    dataField("em2dx");on(203,144,1);property(203,61,num(8));
    push({1});byte(0x1c);get(6);store(3);byte(0x17);
    int option=62;
    for(int k:{28,27,25,26,24,23}) {
        field(k);push({61,reg(3),option++});byte(0x4e);byte(0x4f);
    }
    copy(0xfc31,0xfd75);
    row(203,21);
    copy(0xe694,0xe6a9); // IsGCluster
    auto pc=unless();
    visible(30,false);row(22,22);auto endCluster=branch(0x99);
    finish(pc);row(22,30);finish(endCluster);
    row(24,23);row(26,25);row(27,27);row(28,28);
    matrix(6);ret();
    finish(custom);
    for(int k:{22,30,203,21}) visible(k,false);
    field(140);push({141});dataField("heading");byte(0x4f);
    dataField("back");on(45,144,1);
    // The bridge describes the items in display order. Reuse the same
    // bytecode for every row so the verified GFx tag never has to grow.
    push({num(0)});store(3);byte(0x17);
    auto itemLoop=out.size();
    field("widgets");push({reg(3)});byte(0x4e);store(4);byte(0x17);
    auto itemData=[&](const char* key) {
        field(121);push({key,reg(3)});byte(0x47);byte(0x4e);
    };
    push({reg(4),9});itemData("v");byte(0x4f);
    push({reg(4),61});itemData("i");byte(0x4f);
    itemData("l");push({num(1),reg(4),144});invoke();
    push({reg(3),num(5)});byte(0x48);auto notToggle=unless();
    itemData("d");push({num(1),reg(4),129});invoke();
    auto nextItem=branch(0x99);
    finish(notToggle);
    push({reg(3),num(9)});byte(0x48);auto notSlider=unless();
    push({reg(4),"caption"});itemData("l");byte(0x4f);
    itemData("d");push({num(1),reg(4),132});invoke();
    itemData("l");itemData("d");byte(0x47);push({"%"});byte(0x47);
    push({num(1),reg(4),144});invoke();
    finish(notSlider);finish(nextItem);
    push({reg(3)});byte(0x50);store(3);push({num(17)});byte(0x48);
    auto repeatItem=branch();patch(repeatItem-2,itemLoop-repeatItem);
    // The native settings session supplies each page's visible controls in
    // stack order. Do not let hidden controls keep a controller focus slot.
    push({num(0)});store(3);byte(0x17);
    auto focusLoop=out.size();
    for(const char* side:{"b","a"}) {
        field("widgets");itemData(side);byte(0x4e);
    }
    push({num(2)});byte(0x42);
    push({reg(3)});byte(0x50);store(3);dataField("rows");byte(0x48);
    auto repeatFocus=branch();patch(repeatFocus-2,focusLoop-repeatFocus);
    dataField("rows");byte(0x42);on(16,29,1);
    finish(read);
    copy(0xfd75,0x101e0);
    auto back=action(0x101e0,0x101f1);
    dataField("pg");auto normal=unless();
    if(size==83121) {
        push({19});byte(0x1c);push({"dg"});dataField("dg");byte(0x4f);
    }
    dataField("returnTo");sendCommand();reload();
    dataField("exit");auto close=branch();ret();finish(normal);
    for(int k:{90,86,87}) {
        field(80);field(k);byte(0x49);auto next=unless();
        field(k==87?86:81);call(89,1);ret();finish(next);
    }
    finish(close);copy(0x102d7,0x102ff);finish(back);
    auto update=action(0x10304,0x1031f);
    copy(0x10321,0x1032b);
    for(int k:{183,159,162,184})call(k);
    for(int k:{90,86,87}) {
        push({reg(2),self,k});byte(0x4e);byte(0x66);auto next=unless();
        call(k==90?160:k==86?155:186);ret();finish(next);
    }
    copy(0x1041e,0x10442);finish(update);copy(0x10442,0x1044a);
    auto hide=action(0x1044a,0x10453);
    visible(203,false);
    for(int k:{22,30,21})visible(k,false);
    push({num(0)});store(0);byte(0x17);
    auto hideLoop=out.size();
    field("widgets");push({reg(0)});byte(0x4e);push({9,value(false)});byte(0x4f);
    push({reg(0)});byte(0x50);store(0);push({num(17)});byte(0x48);
    auto hideNext=branch();patch(hideNext-2,hideLoop-hideNext);
    copy(0x104e5,0x10527);finish(hide);
    auto show=action(0x10527,0x10538);
    copy(0x1053a,0x1054a);call(32);
    copy(0x105f6,0x106ff);finish(show);
    copy(0x106ff,0x107d8);
    // Replace the empty onKeyDown with a method using the same "this"
    // register as onKeyUp. Require matching down/up in this clip so the
    // key that opened Pause cannot immediately dismiss it.
    auto code=[&](){push({num(0),193});byte(0x1c);push({194});byte(0x52);};
    auto down=action(0x107e8,0x107f1);
    push({self,"dk"});code();byte(0x4f);finish(down);
    auto up=action(0x107e1,0x107f1);
    code();store(0);field("dk");byte(0x66);auto ignore=unless();
    push({self,"dk",value(false)});byte(0x4f);
    // em2.Input KEY_B and KEY_2 are the Menu Back and Two actions.
    // Two is Escape/Start. KEY_A covers Space, Enter and gamepad A.
    auto key=[&](int n){push({reg(0),num(n)});byte(0x66);};
    key(66);key(98);byte(0x11);auto confirm=unless();
    copy(0x10846,0x10883);
    auto done=branch(0x99);
    finish(confirm);key(65);auto skip=unless();
    dataField("pg");auto native=unless();
    call(71);
    finish(native);finish(skip);finish(done);finish(ignore);finish(up);
    constexpr unsigned tail=0x10888;
    if(out.size()+6>tail-first) return false;
    unsigned pad=unsigned(tail-first-out.size()-4);
    byte(0x96);word(pad);byte(0);out.insert(out.end(),pad-2,' ');byte(0);byte(0x17);
    if (out.size()!=tail-first) return false;
    memcpy(pool,out.data(),out.size());
    return true;
}
}
