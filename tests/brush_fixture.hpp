#pragma once
#include <cmath>

// Render moving, overlapping strips into a 640x480 field. Use independent
// shader objects from the archive and the embedded replacement for both passes.
struct BrushFixture {
    struct Stage {
        ComPtr<IDirect3DVertexShader9> vs;
        ComPtr<IDirect3DPixelShader9> ps;
    };
    Stage programs[3][2]; // rigid paint, rigid thinner, final screen

    int run(IDirect3DDevice9* dev,IDirect3DSurface9* target,IDirect3DSurface9* read,int w,int h) {
        constexpr int fw=640,fh=480,maxSegments=42;
        for (auto& pair:programs) for (auto& s:pair) if (!s.vs || !s.ps) return 31;
        ComPtr<IDirect3DTexture9> field,profile;
        ComPtr<IDirect3DSurface9> surface;
        OK(dev->CreateTexture(fw,fh,1,D3DUSAGE_RENDERTARGET,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&field,nullptr));
        OK(field->GetSurfaceLevel(0,&surface));
        OK(dev->CreateTexture(32,64,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&profile,nullptr));
        D3DLOCKED_RECT lock{};
        OK(profile->LockRect(0,&lock,nullptr,0));
        for (int y=0;y<64;++y) {
            float v=(y+.5f)/64;
            auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            for (int x=0;x<32;++x) row[x]=D3DCOLOR_ARGB(255,int(255*4*v*(1-v)),0,0);
        }
        OK(profile->UnlockRect(0));
        D3DVERTEXELEMENT9 layout[]={
            {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
            {1,0,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
            {2,0,D3DDECLTYPE_UBYTE4N,0,D3DDECLUSAGE_COLOR,0},D3DDECL_END()};
        ComPtr<IDirect3DVertexDeclaration9> strip,quad;
        OK(dev->CreateVertexDeclaration(layout,&strip));
        layout[2]=layout[3];
        OK(dev->CreateVertexDeclaration(layout,&quad));
        constexpr UINT strides[]={12,8,4};
        ComPtr<IDirect3DVertexBuffer9> streams[3];
        for (int i=0;i<3;++i)
            OK(dev->CreateVertexBuffer(4*maxSegments*strides[i],D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&streams[i],nullptr));
        ComPtr<IDirect3DIndexBuffer9> index;
        OK(dev->CreateIndexBuffer(6*maxSegments*sizeof(WORD),D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&index,nullptr));
        void* data=nullptr;
        OK(index->Lock(0,0,&data,0));
        constexpr WORD face[]={0,1,2,2,1,3};
        for (int i=0;i<6*maxSegments;++i) static_cast<WORD*>(data)[i]=WORD(i/6*4+face[i%6]);
        OK(index->Unlock());
        OK(dev->SetIndices(index.Get()));
        OK(dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA));
        OK(dev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
        OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
        OK(dev->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        std::vector<DWORD> ref(w*h);
        for (int mode=0;mode<2;++mode) {
            int worst=0,missing=0,moving=0;
            std::vector<bool> previous(w*h);
            for (int frame=0;frame<8;++frame) for (int variant=0;variant<2;++variant) {
                for (int layer=0;layer<4;++layer) {
                    bool screen=layer==3;
                    // Match vertex and triangle counts in basis-paint/thinner draws 351..353.
                    int count=screen?1:mode?(layer?42:28):(layer?24:15);
                    auto& shader=programs[screen?2:mode][variant];
                    OK(dev->SetVertexShader(shader.vs.Get()));
                    OK(dev->SetPixelShader(shader.ps.Get()));
                    OK(dev->SetVertexDeclaration(screen?quad.Get():strip.Get()));
                    if (!layer || screen) {
                        OK(dev->SetTexture(0,nullptr));
                        OK(dev->SetRenderTarget(0,screen?target:surface.Get()));
                        OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET,screen?0:0x00808000,1,0));
                        OK(dev->SetRenderState(D3DRS_ALPHABLENDENABLE,!screen));
                        OK(dev->SetTexture(0,screen?field.Get():profile.Get()));
                    }
                    float vc[12][4]{},pc[2][4]{};
                    for (int i=0;i<12;++i) vc[i][i%4]=1;
                    if (screen) {
                        vc[0][0]=-1.f/w;vc[0][1]=1.f/h;
                        pc[0][0]=1.f/fw;pc[1][0]=1.f/fh;
                    } else {
                        pc[0][0]=.73f;pc[1][0]=18;
                        vc[mode?1:5][3]=.025f*(layer-1);
                    }
                    OK(dev->SetVertexShaderConstantF(0,vc[0],12));
                    OK(dev->SetPixelShaderConstantF(0,pc[0],2));
                    for (int i=0;i<(screen?2:3);++i) {
                        OK(streams[i]->Lock(0,4*count*strides[i],&data,0));
                        for (int j=0;j<count*4;++j) {
                            float u=float(j/4+(j&1))/count,v=float((j>>1)&1);
                            auto ptr=static_cast<float*>(data);
                            if (i==0) {
                                ptr[3*j]=screen?u:2*u-1;
                                ptr[3*j+1]=screen?v:.23f*std::sin(7*u+.31f*frame)+.28f*(v-.5f);
                                ptr[3*j+2]=.4f;
                            } else if (i==1) {
                                ptr[2*j]=u;ptr[2*j+1]=v;
                            } else static_cast<DWORD*>(data)[j]=0xd0ffffff;
                        }
                        OK(streams[i]->Unlock());
                        OK(dev->SetStreamSource(i,streams[i].Get(),0,strides[i]));
                    }
                    OK(dev->BeginScene());
                    OK(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,count*4,0,count*2));
                    OK(dev->EndScene());
                }
                OK(dev->GetRenderTargetData(target,read));
                OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
                std::vector<bool> covered(w,false);
                int active=0,changed=0;
                for (int y=0;y<h;++y) {
                    auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
                    for (int x=0;x<w;++x) {
                        if (!variant) {ref[y*w+x]=row[x];continue;}
                        bool visible=(row[x]>>24)!=0;
                        if (visible) {covered[x]=true;++active;}
                        changed+=previous[y*w+x]!=visible;
                        previous[y*w+x]=visible;
                        for (int b=0;b<32;b+=8)
                            worst=(std::max)(worst,abs(int((row[x]>>b)&255)-int((ref[y*w+x]>>b)&255)));
                    }
                }
                OK(read->UnlockRect());
                if (variant) {
                    missing+=int(std::count(covered.begin(),covered.end(),false));
                    if (active<w*h/20 || active>w*h/3) return 33;
                    if (frame && changed>w*h/100) ++moving;
                }
            }
            printf("Linked %s frames=8 max=%d missingColumns=%d moving=%d\n",mode?"thinner":"paint",worst,missing,moving);
            if (worst>1 || missing || moving!=7) return 32;
        }
        return 0;
    }
};
