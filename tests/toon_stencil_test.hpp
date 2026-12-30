#pragma once
// Compare the embedded pair against the archive on the private D3D9On12 device.
static int check_toon_stencil(IDirect3DDevice9* dev,IDirect3DSurface9* target,
                              IDirect3DSurface9* read,UINT w,UINT h,bool depthPass=false) {
    _setmode(_fileno(stdin),_O_BINARY);
    auto load=[](std::vector<DWORD>& code,uint64_t id) {
        DWORD bytes=0;
        if (fread(&bytes,4,1,stdin)!=1 || !bytes || bytes>8192 || bytes%4) return false;
        code.resize(bytes/4);
        return fread(code.data(),1,bytes,stdin)==bytes && code.back()==0xffff &&
            em2dx::scene::instruction_id({reinterpret_cast<const char*>(code.data()),bytes})==id;
    };
    std::vector<DWORD> vs,ps;
    const uint64_t vsId=depthPass?0x73a671e29e3c5b3eull:0x60305c0ff383b1d4ull;
    const uint64_t psId=depthPass?0x52ecb887281b1529ull:0xd4e934f3f219753bull;
    if (!load(vs,vsId) || !load(ps,psId)) return 40;
    ComPtr<IDirect3DVertexShader9> vert,paired;
    ComPtr<IDirect3DPixelShader9> frag[2],white;
    OK(dev->CreateVertexShader(vs.data(),&vert));
    OK(dev->CreatePixelShader(ps.data(),&frag[0]));
    using namespace em2dx::scene;
    unsigned slot=paired_slot(psId,vsId);
    if (!slot || paired_slot(psId,positionOnlyId)) return 43;
    OK(dev->CreateVertexShader(fragment_code(stagePairs[slot-1].entry),&paired));
    OK(dev->CreatePixelShader(fragment_code(fragment_entry(psId)),&frag[1]));
    const char solid[]="float4 solid():COLOR0 { return 1; }";
    ComPtr<ID3DBlob> blob;
    OK(D3DCompile(solid,sizeof(solid)-1,nullptr,nullptr,nullptr,"solid","ps_3_0",0,0,&blob,nullptr));
    OK(dev->CreatePixelShader(static_cast<DWORD*>(blob->GetBufferPointer()),&white));
    D3DVERTEXELEMENT9 layout[]={
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,28,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
    ComPtr<IDirect3DVertexDeclaration9> decl;
    OK(dev->CreateVertexDeclaration(layout,&decl));
    OK(dev->SetVertexDeclaration(decl.Get()));
    ComPtr<IDirect3DVertexBuffer9> buffers[2];
    for (int s=0;s<2;++s) {
        UINT stride=s?36:12;
        OK(dev->CreateVertexBuffer(4*stride,D3DUSAGE_WRITEONLY,0,D3DPOOL_MANAGED,&buffers[s],nullptr));
        void* data=nullptr;
        OK(buffers[s]->Lock(0,0,&data,0));
        memset(data,0,stride*4);
        for (int j=0;j<4;++j) {
            auto v=static_cast<float*>(data)+j*stride/4;
            if (s) {v[7]=float(j&1);v[8]=float(j>>1);}
            else {v[0]=(j&1)?1.f:-1.f;v[1]=(j&2)?-1.f:1.f;v[2]=.5f;}
        }
        OK(buffers[s]->Unlock());
        OK(dev->SetStreamSource(s,buffers[s].Get(),0,stride));
    }
    ComPtr<IDirect3DIndexBuffer9> index;
    WORD faces[]={0,1,2,2,1,3};
    OK(dev->CreateIndexBuffer(sizeof(faces),D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&index,nullptr));
    void* data=nullptr;
    OK(index->Lock(0,0,&data,0));
    memcpy(data,faces,sizeof(faces));
    OK(index->Unlock());
    OK(dev->SetIndices(index.Get()));
    ComPtr<IDirect3DTexture9> mask;
    OK(dev->CreateTexture(128,128,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&mask,nullptr));
    D3DLOCKED_RECT lock{};
    OK(mask->LockRect(0,&lock,nullptr,0));
    for (int y=0;y<128;++y) {
        auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
        for (int x=0;x<128;++x) row[x]=D3DCOLOR_ARGB((x*2+y/3)%256,0,0,0);
    }
    OK(mask->UnlockRect(0));
    OK(dev->SetTexture(0,mask.Get()));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->SetRenderState(D3DRS_ZENABLE,TRUE));
    OK(dev->SetRenderState(D3DRS_ZWRITEENABLE,depthPass));
    OK(dev->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL));
    OK(dev->SetRenderState(D3DRS_STENCILENABLE,!depthPass));
    OK(dev->SetRenderState(D3DRS_ALPHAREF,127));
    float vc[7][4]{};
    for (int j=0;j<4;++j) vc[j][j]=1;
    for (int j=0;j<3;++j) vc[j+4][j]=1;
    if (depthPass) {
        // Vary fragment depth while the four corners still span the target.
        vc[2][0]=.18f;vc[2][1]=-.23f;
    }
    OK(dev->SetVertexShaderConstantF(0,vc[0],7));
    std::vector<DWORD> reference(w*h);
    unsigned failures=0;
    for (int pass=0;pass<64;++pass) {
        const int mode=pass/16;
        const DWORD funcs[]={D3DCMP_GREATER,D3DCMP_LESSEQUAL,D3DCMP_NOTEQUAL,D3DCMP_ALWAYS};
        float pc[7][4]{};
        pc[0][0]=.5f;pc[1][1]=-.5f;pc[3][3]=1;
        pc[4][0]=.1f+.21f*(pass%4);pc[5][0]=5;pc[6][0]=float((pass>>2)&1);
        OK(dev->SetPixelShaderConstantF(0,pc[0],7));
        for (auto state:{D3DSAMP_MINFILTER,D3DSAMP_MAGFILTER})
            OK(dev->SetSamplerState(0,state,pass&8?D3DTEXF_LINEAR:D3DTEXF_POINT));
        for (int i=0;i<2;++i) {
            printf("%s pass=%d candidate=%d\n",depthPass?"paint depth":"stencil",pass,i);fflush(stdout);
            OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER|D3DCLEAR_STENCIL,0,1,0));
            OK(dev->SetVertexShader(i?paired.Get():vert.Get()));
            OK(dev->SetPixelShader(frag[i].Get()));
            OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,depthPass?15:0));
            OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,mode!=3));
            OK(dev->SetRenderState(D3DRS_ALPHAREF,mode==2?0:127));
            OK(dev->SetRenderState(D3DRS_ALPHAFUNC,funcs[mode]));
            OK(dev->SetRenderState(D3DRS_STENCILREF,255));
            OK(dev->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_ALWAYS));
            OK(dev->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_REPLACE));
            OK(dev->BeginScene());
            OK(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2));
            if (!depthPass) {
                OK(dev->SetVertexShader(vert.Get()));
                OK(dev->SetPixelShader(white.Get()));
                OK(dev->SetRenderState(D3DRS_COLORWRITEENABLE,15));
                OK(dev->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE));
                OK(dev->SetRenderState(D3DRS_STENCILREF,0));
                OK(dev->SetRenderState(D3DRS_STENCILFUNC,D3DCMP_NOTEQUAL));
                OK(dev->SetRenderState(D3DRS_STENCILPASS,D3DSTENCILOP_KEEP));
                OK(dev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,4,0,2));
            }
            OK(dev->EndScene());
            OK(dev->GetRenderTargetData(target,read));
            OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
            unsigned lit=0;
            for (UINT y=0;y<h;++y) {
                auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
                for (UINT x=0;x<w;++x) {
                    lit+=row[x]!=0;
                    if (!i) reference[y*w+x]=row[x];
                    else failures+=reference[y*w+x]!=row[x];
                }
            }
            OK(read->UnlockRect());
            if (mode==3 ? lit!=w*h : lit<w*h/20 || lit>w*h*19/20) return 41;
        }
    }
    printf("%s %ux%u passes=64 differences=%u\n",depthPass?"Paint depth":"Stencil",w,h,failures);
    return failures?42:0;
}
