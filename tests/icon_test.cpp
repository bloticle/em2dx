#include "../src/ui/controller_icons.hpp"
#include <cstdio>
#include <fcntl.h>
#include <io.h>
using namespace em2dx::glyph;
#define REQUIRE(x) do { if(!(x)) {std::fprintf(stderr,"Icon check failed on line %d\n",__LINE__);return 1;} } while(0)
// Optional retail data is piped in by tools/check_icons.py. Validate the
// actual texture creation and caching path on a hidden D3D9 device.
static int strips() {
    _setmode(_fileno(stdin),_O_BINARY);
    auto window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,256,256,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
    REQUIRE(window);
    ComPtr<IDirect3D9> api;
    api.Attach(Direct3DCreate9(D3D_SDK_VERSION));
    REQUIRE(api);
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=window;
    ComPtr<IDirect3DDevice9> dev;
    REQUIRE(SUCCEEDED(api->CreateDevice(0,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev)));
    unsigned header[2],total=0;
    while(fread(header,sizeof(header),1,stdin)==1) {
        unsigned h=header[0],code=header[1];
        REQUIRE(h==128 || h==64 || h==32);
        Texture src;
        unsigned levels=h==128?6:h==64?5:4;
        REQUIRE(SUCCEEDED(dev->CreateTexture(h*8,h,levels,0,D3DFMT_DXT5,D3DPOOL_MANAGED,&src,nullptr)));
        for(unsigned level=0;level<levels;++level) {
            D3DLOCKED_RECT r{};
            REQUIRE(SUCCEEDED(src->LockRect(level,&r,nullptr,0)));
            const unsigned side=h>>level;
            REQUIRE(r.Pitch>=int(32*side));
            for(unsigned j=0;j<side/4;++j)
                REQUIRE(fread(static_cast<uint8_t*>(r.pBits)+j*r.Pitch,1,32*side,stdin)==32*side);
            REQUIRE(SUCCEEDED(src->UnlockRect(level)));
        }
        REQUIRE(inspect(src.Get())==code);
        preference[1]=Switch;
        auto other=icon(dev.Get(),src.Get(),Button(code),1,true,VK_SPACE,true);
        REQUIRE(other);
        for(unsigned f=DualShock;f<Count;++f) {
            REQUIRE(icon(dev.Get(),src.Get(),Button(code),1,true,VK_SPACE,true).Get()==other.Get());
            preference[0]=f;
            auto result=icon(dev.Get(),src.Get(),Button(code),0,true,VK_SPACE);
            REQUIRE(result && result->GetLevelCount()==levels);
            REQUIRE(icon(dev.Get(),src.Get(),Button(code),0,true,VK_SPACE).Get()==result.Get());
            D3DLOCKED_RECT r{};
            REQUIRE(SUCCEEDED(result->LockRect(0,&r,nullptr,D3DLOCK_READONLY)));
            REQUIRE(static_cast<uint8_t*>(r.pBits)[r.Pitch*(h/2)+4*(h+h/2)+3]>=200);
            REQUIRE(SUCCEEDED(result->UnlockRect(0)));
        }
        preference[0]=Xbox;
        REQUIRE(!icon(dev.Get(),src.Get(),Button(code),0,true,VK_SPACE));
        ++total;
    }
    REQUIRE(total==30);
    std::puts("10 retail strips, three resolution levels and five alternate mappings passed");
    return 0;
}
int main(int argc,char** argv) {
    if(argc==2 && !strcmp(argv[1],"--strips")) return strips();
    activity(0,0,0,0,17000,0,0,0);
    activity(1,4096,0,0,0,0,0,0);
    activity(0,0,0,0,8200,0,0,0);
    activity(0,0,0,0,16000,0,0,0);
    REQUIRE(menuPad()==1);
    preview=3;
    REQUIRE(menuPad()==3);
    preview=4;
    activity(0,0,0,0,-18000,0,0,0);
    REQUIRE(menuPad()==0);
    em2dx::ButtonLayout remap{};
    remap.swapKeys(1,2,5);
    em2dx::buttonLayouts[2]=remap.pack();
    REQUIRE(physical(R3,2)==Left && physical(R3,0)==R3);
    REQUIRE(identify(0x54c,0xce6)==DualSense && identify(0x54c,0x9cc)==DualShock);
    REQUIRE(identify(0x57e,0x2009)==Switch && identify(0x28de,0x1205)==Deck);
    REQUIRE(identify(0,0)==Xbox && style(99)==Xbox);
    detected[1]=Switch;
    REQUIRE(style(1)==Switch && style(0)==Xbox);
    preference[1]=DualSense;
    REQUIRE(style(1)==DualSense && style(0)==Xbox);
    REQUIRE(!std::strcmp(label(Switch,A),"B") && !std::strcmp(label(Switch,X),"Y"));
    REQUIRE(!std::strcmp(label(DualShock,A),"Cross") && !std::strcmp(label(Deck,RT),"R2"));
    REQUIRE(recognize(0x60230838,32,32)==A && recognize(0x60230838,64,64)==Unknown);
    REQUIRE(recognize(0x60230839,32,32)==Unknown && recognize(0,32,32)==Unknown);
    REQUIRE(recognize(0xd59cc593,1024,128)==A && recognize(0x59a1bf4a,256,32)==B);
    em2dx::StickProfile profile{};
    profile.triggers.swap=true;
    em2dx::stickProfiles[1]=profile.pack();
    REQUIRE(physical(RT,1)==LT && physical(LT,1)==RT && physical(RT,0)==RT);
    FILE* file=argc==2?std::fopen(argv[1],"wb"):nullptr;
    if(argc==2) REQUIRE(file);
    for (unsigned f=Xbox;f<Count;++f) for(unsigned k=A;k<Unknown;++k) {
        Art art;
        REQUIRE(art.build(Style(f),Button(k)));
        if(file) REQUIRE(fwrite(art.pixels,1,sizeof art.pixels,file)==sizeof art.pixels);
        for(int size=4;size<=128;size*=2) {
            uint8_t output[128][520]{};
            art.write(&output[0][0],520,size);
            for(int y=0;y<size;++y) REQUIRE(output[y][4*size]==0);
            REQUIRE(output[size/2][4*(size/2)+3]>200);
        }
    }
    if(file) fclose(file);
}
