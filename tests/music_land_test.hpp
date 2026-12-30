#pragma once
// Private D3D9On12 fixture. See tools/check_music_land.py for the asset layout.
// Reuse the original VS, and compare the PS on two independently animated panes.
static int check_music_land(IDirect3DDevice9* dev) {
    using namespace em2dx::scene;
    _setmode(_fileno(stdin),_O_BINARY);
    struct Vertex { float xyz[3]; DWORD color; float uv[2]; };
    static_assert(sizeof(Vertex)==24);
    float tint[4]={0,0,0,1};
    WORD indices[6];
    Vertex vertices[4];
    auto bytes=[](void* dst,size_t n) { return fread(dst,1,n,stdin)==n; };
    if (!bytes(tint,12) || !bytes(indices,sizeof(indices)) || !bytes(vertices,sizeof(vertices))) return 60;
    for (auto index:indices) if (index>=4) return 60;
    ComPtr<IDirect3DVertexBuffer9> vb;
    ComPtr<IDirect3DIndexBuffer9> ib;
    OK(dev->CreateVertexBuffer(sizeof(vertices),D3DUSAGE_WRITEONLY,0,D3DPOOL_DEFAULT,&vb,nullptr));
    OK(dev->CreateIndexBuffer(sizeof(indices),D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&ib,nullptr));
    void* dst=nullptr;
    OK(vb->Lock(0,0,&dst,0));
    memcpy(dst,vertices,sizeof(vertices));
    OK(vb->Unlock());
    OK(ib->Lock(0,0,&dst,0));
    memcpy(dst,indices,sizeof(indices));
    OK(ib->Unlock());
    OK(dev->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    OK(dev->SetStreamSource(0,vb.Get(),0,sizeof(Vertex)));
    OK(dev->SetIndices(ib.Get()));
    for (unsigned slot=0;slot<2;slot++) {
        ComPtr<IDirect3DTexture9> tex;
        OK(dev->CreateTexture(128,128,6,0,D3DFMT_DXT1,D3DPOOL_MANAGED,&tex,nullptr));
        for (UINT level=0;level<6;level++) {
            D3DLOCKED_RECT lock{};
            OK(tex->LockRect(level,&lock,nullptr,0));
            const int blocks=32>>level;
            for (int i=0;i<blocks;i++)
                if (!bytes(static_cast<char*>(lock.pBits)+i*lock.Pitch,blocks*8)) return 61;
            OK(tex->UnlockRect(level));
        }
        OK(dev->SetTexture(slot,tex.Get()));
        OK(dev->SetSamplerState(slot,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(slot,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(slot,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(slot,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        OK(dev->SetSamplerState(slot,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
    }
    std::vector<DWORD> psWords,vsWords;
    auto read=[&](std::vector<DWORD>& words,uint64_t id) {
        DWORD n=0;
        if (!bytes(&n,4) || n<8 || n%4 || n>16384) return false;
        words.resize(n/4);
        return bytes(words.data(),n) && words.back()==0xffff &&
            instruction_id({reinterpret_cast<const char*>(words.data()),n})==id;
    };
    constexpr uint64_t pixel=0xca656d933764645aull;
    if (!read(psWords,pixel) || !read(vsWords,0x3d0337cb0c6d42acull) || fgetc(stdin)!=EOF) return 62;
    const char* entry=fragment_entry(pixel);
    if (!entry || paired_pixel(pixel) || !fragment_code(entry)) return 63;
    ComPtr<IDirect3DVertexShader9> vs;
    ComPtr<IDirect3DPixelShader9> ps[2];
    OK(dev->CreateVertexShader(vsWords.data(),&vs));
    OK(dev->CreatePixelShader(psWords.data(),&ps[0]));
    OK(dev->CreatePixelShader(fragment_code(entry),&ps[1]));
    OK(dev->SetVertexShader(vs.Get()));
    OK(dev->SetPixelShaderConstantF(0,tint,1));
    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE));
    OK(dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA));
    OK(dev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
    constexpr UINT w=2560,h=1440;
    constexpr DWORD bg=0xff132039;
    ComPtr<IDirect3DSurface9> rt,sys;
    OK(dev->CreateRenderTarget(w,h,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&rt,nullptr));
    OK(dev->SetRenderTarget(0,rt.Get()));
    OK(dev->CreateOffscreenPlainSurface(w,h,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&sys,nullptr));
    auto draw=[&](int kernel,int frame)->int {
        OK(dev->BeginScene());
        for (int pane=0;pane<2;pane++) {
            D3DVIEWPORT9 view={UINT(pane)*w/2,0,w/2,h,0,1};
            OK(dev->SetViewport(&view));
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET,bg,1,0));
            // 41 draws per pane plus 16 extra across 120 frames. Fit the
            // original YZ plane into a 7x6 grid. Move only the mask UVs.
            const int n=41+(frame%15==0);
            const float phase=float((frame+pane*37)%120)/120.f;
            const float constants[][4]={{.12f+.5f*phase,0,0,0},{.8f+.15f*pane,0,0,0}};
            OK(dev->SetPixelShaderConstantF(1,constants[0],2));
            for (int j=0;j<n;j++) {
                const float matrix[][4]={
                    {0,.011f,0,(2*(j%7)+1)/7.f-1},{0,0,.011f,1-(2*(j/7)+1)/6.f},
                    {0,0,0,.5f},{0,0,0,1},{1,0,.2f*phase-.1f,0},{0,1,.1f*phase,0}};
                OK(dev->SetVertexShaderConstantF(0,matrix[0],6));
                OK(dev->SetPixelShader(ps[kernel].Get()));
                OK(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2));
                if (kernel) OK(dev->SetPixelShader(ps[0].Get()));
            }
        }
        OK(dev->EndScene());
        return 0;
    };
    std::vector<DWORD> reference(w*h);
    for (int frame:{0,34,67,119}) {
        unsigned covered[2]{};
        for (int k=0;k<2;k++) {
            if (draw(k,frame)) return 64;
            OK(dev->GetRenderTargetData(rt.Get(),sys.Get()));
            D3DLOCKED_RECT lock{};
            OK(sys->LockRect(&lock,nullptr,D3DLOCK_READONLY));
            bool same=true;
            for (UINT y=0;y<h;y++) {
                auto row=reinterpret_cast<const DWORD*>(static_cast<const char*>(lock.pBits)+y*lock.Pitch);
                auto ref=reference.data()+y*w;
                if (!k) memcpy(ref,row,w*4);
                else {
                    same&=memcmp(ref,row,w*4)==0;
                    for (UINT x=0;x<w;x++) covered[x/(w/2)]+=row[x]!=bg;
                }
            }
            OK(sys->UnlockRect());
            if (!same) return 65;
        }
        printf("Music Land frame %d matched RGBA, covered %u / %u\n",frame,covered[0],covered[1]);
        if (!covered[0] || !covered[1] || covered[0]==covered[1]) return 66;
    }
    LARGE_INTEGER freq{},start{},stop{};
    QueryPerformanceFrequency(&freq);
    // One readback at the end to include GPU completion. No per-draw waits.
    for (int k:{0,1,1,0}) {
        QueryPerformanceCounter(&start);
        for (int frame=0;frame<120;frame++) if (draw(k,frame)) return 67;
        OK(dev->GetRenderTargetData(rt.Get(),sys.Get()));
        QueryPerformanceCounter(&stop);
        printf("Music Land %s 9856 draws / 120 frames at 2560x1440, %.3f ms/frame\n",
            k?entry:"archive",1000.*(stop.QuadPart-start.QuadPart)/freq.QuadPart/120.);
    }
    return 0;
}
