#include "../src/fixes/ngp_tv_render.hpp"
#include "../src/fixes/kpete_show.hpp"
#include <cstdio>
#include <d3d9on12.h>
#include <algorithm>
using namespace em2dx;
using Microsoft::WRL::ComPtr;
#define CHECK(c) do { if (!(c)) { printf("failed line %d: %s\n",__LINE__,#c); return 1; } } while (0)
#define OK(c) do { HRESULT hr=(c); if(FAILED(hr)) { printf("HR %08x ",unsigned(hr)); CHECK(false); } } while (0)

int wmain(int argc,wchar_t** argv) {
    radio::Show show;
    show.tune(100);
    CHECK(show.due==750);
    for(unsigned i=0;i<5;++i) {
        show.begin((1u<<i)-1,i==4);
        CHECK(show.episode==i);
        for(unsigned line=radio::Show::start[i];line<radio::Show::start[i+1];++line) {
            CHECK(show.line==line);
            CHECK(show.ended(900)==(line+1==radio::Show::start[i+1]));
        }
        CHECK(show.due==30900);
    }
    show.begin(15,false);CHECK(show.line<16);
    show.tune(800);CHECK(!show.line && !show.ended(900));
    statue::Use button;
    CHECK(!button.update(true,true,0));
    CHECK(!button.update(true,false,1));
    CHECK(button.update(true,true,2));
    CHECK(!button.update(true,true,3000));
    CHECK(!button.update(false,false,3001));
    CHECK(!button.update(true,true,3002));
    CHECK(!button.update(true,false,3003));
    CHECK(button.update(true,true,3004));
    CHECK(statue::Use::inReach(4,-3.91f,-103));
    CHECK(!statue::Use::inReach(4,0,-103));
    CHECK(!statue::Use::inReach(4,-3.91f,-102));
    statue::Confirmation pending;
    pending.open(2,0,30,0);
    CHECK(!pending.observe(2,1,true,30,true,250)); // no Yes
    CHECK(!pending.observe(2,0,false,30,false,300)); // left
    CHECK(!pending.observe(2,1,true,31,false,400));
    pending.open(0,1,34,1000);
    CHECK(!pending.observe(1,2,true,35,true,1001)); // another slot
    CHECK(!pending.observe(0,2,true,35,true,1002));
    pending.open(1,0,35,2000);
    CHECK(!pending.observe(1,0,false,36,true,2100)); // request alone
    CHECK(!pending.observe(1,0,true,36,false,2200)); // no increment
    CHECK(pending.observe(1,1,true,36,false,2300));
    CHECK(!pending.observe(1,1,true,36,false,2400));
    pending.open(0,3,41,3000);
    CHECK(!pending.observe(0,4,true,42,true,304000));
    if (argc==1) return 0;
    constexpr unsigned w=512,h=512;
    auto window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,w,h,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
    CHECK(window);
    auto lib=LoadLibraryExW(L"d3d9.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=lib?reinterpret_cast<PFN_Direct3DCreate9On12>(GetProcAddress(lib,"Direct3DCreate9On12")):nullptr;
    auto native=lib?reinterpret_cast<decltype(&Direct3DCreate9)>(GetProcAddress(lib,"Direct3DCreate9")):nullptr;
    CHECK(native);
    D3D9ON12_ARGS opts{}; opts.Enable9On12=TRUE;
    ComPtr<IDirect3D9> api; api.Attach(argc>3 && create?create(D3D_SDK_VERSION,&opts,1):native(D3D_SDK_VERSION)); CHECK(api);
    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed=TRUE; pp.SwapEffect=D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow=window; pp.BackBufferWidth=w; pp.BackBufferHeight=h;

    pp.BackBufferFormat=D3DFMT_X8R8G8B8;
    pp.EnableAutoDepthStencil=TRUE; pp.AutoDepthStencilFormat=D3DFMT_D24S8;
    ComPtr<IDirect3DDevice9> dev;
    OK(api->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING,&pp,&dev));
    statue::Renderer tv;
    CHECK(tv.init(dev.Get(),argv[1]));
    ComPtr<IDirect3DSurface9> back,read;
    OK(dev->GetRenderTarget(0,&back));
    OK(dev->CreateOffscreenPlainSurface(w,h,pp.BackBufferFormat,D3DPOOL_SYSTEMMEM,&read,nullptr));
    for (int pass=0;pass<4;++pass) {
        render_ipc::SceneView v{};
        v.flags=1;
        const float sign=pass==1?-1.f:1.f;
        v.camera_pos[0]=statue::x;v.camera_pos[1]=statue::y+1;v.camera_pos[2]=statue::z+sign*3;
        v.view_proj[0]=-.8f*sign;v.view_proj[5]=.8f;v.view_proj[10]=-.1f*sign;v.view_proj[15]=1;
        for (int i=0;i<3;++i) v.view_proj[12+i]=-v.camera_pos[i]*v.view_proj[5*i];
        OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff182137,pass==2?.01f:1.f,0));
        OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,0));
        OK(dev->BeginScene());
        CHECK(tv.draw(dev.Get(),v,w,h,pass==3));
        OK(dev->EndScene());
        DWORD writes=0;
        OK(dev->GetRenderState(D3DRS_ZWRITEENABLE,&writes)); CHECK(writes==0);
        OK(dev->GetRenderTargetData(back.Get(),read.Get()));
        D3DLOCKED_RECT r{};
        OK(read->LockRect(&r,nullptr,D3DLOCK_READONLY));
        unsigned pixels=0;
        FILE* f=nullptr;
        if (argc>=3 && pass<2) {
            std::wstring path=std::wstring(argv[2])+std::to_wstring(pass)+L".bmp";
            f=_wfopen(path.c_str(),L"wb"); CHECK(f);
            BITMAPFILEHEADER file{0x4d42,54+4*w*h,0,0,54};
            BITMAPINFOHEADER info{40,w,-LONG(h),1,32};
            fwrite(&file,14,1,f); fwrite(&info,40,1,f);
        }
        for (unsigned i=0;i<h;++i) {
            auto row=reinterpret_cast<const DWORD*>(static_cast<const char*>(r.pBits)+i*r.Pitch);
            for (unsigned j=0;j<w;++j) if ((row[j]&0xffffff)!=0x182137) ++pixels;
            if (f) fwrite(row,w*4,1,f);
        }
        if (f) fclose(f);
        OK(read->UnlockRect());
        printf("View %d: %u TV pixels\n",pass,pixels);
        CHECK(pass==2?pixels==0:pixels>20000);
    }
    tv.reset(); back.Reset(); read.Reset();
    OK(dev->Reset(&pp));
    CHECK(tv.init(dev.Get(),argv[1]));
    tv.reset();
    puts("TV input, original PAK, both directions, occlusion, state restoration and reset passed");
}
