#pragma once
#include <cmath>

// Isolate the actual embedded electric-ball pixels on a neutral sphere.
// Synthetic inputs exercise transmission, Fresnel, the four fade slots
// and a moving light without relying on a game session or a camera save.
static int check_ball(IDirect3DDevice9* dev,const char* file) {
    using namespace em2dx::scene;
    constexpr int size=320;
    ComPtr<IDirect3DSurface9> target,read;
    OK(dev->SetDepthStencilSurface(nullptr));
    OK(dev->SetRenderState(D3DRS_ZENABLE,FALSE));
    OK(dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE));
    OK(dev->CreateRenderTarget(size,size,D3DFMT_A8R8G8B8,D3DMULTISAMPLE_NONE,0,FALSE,&target,nullptr));
    OK(dev->SetRenderTarget(0,target.Get()));
    OK(dev->CreateOffscreenPlainSurface(size,size,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&read,nullptr));
    const char vs[]=R"(
    struct Shell {
        float4 clip:POSITION0;float2 uv:TEXCOORD0;float4 p:TEXCOORD1;
        float4 n:TEXCOORD2;float4 t:TEXCOORD3;float3 v:TEXCOORD4;
        float4 q:TEXCOORD5;float4 l:TEXCOORD6;
    };
    Shell main(float3 n:POSITION0) {
        Shell s;
        s.clip=float4(n.xy*.925,.5,1);
        s.uv=n.xy*.5+.5;
        float3 t=normalize(cross(float3(0,1,0),n));
        float3 b=cross(n,t);
        s.p=float4(n,b.x);s.n=float4(n,b.y);s.t=float4(t,b.z);
        s.v=float3(0,0,1);s.q=s.clip;s.l=float4(.85,.68,.47,1);
        return s;
    })";
    ComPtr<ID3DBlob> code;
    OK(D3DCompile(vs,sizeof(vs),nullptr,nullptr,nullptr,"main","vs_3_0",0,0,&code,nullptr));
    ComPtr<IDirect3DVertexShader9> vertex;
    OK(dev->CreateVertexShader(static_cast<DWORD*>(code->GetBufferPointer()),&vertex));
    OK(dev->SetVertexShader(vertex.Get()));
    OK(dev->SetFVF(D3DFVF_XYZ));
    struct Point {float x,y,z;};
    auto point=[](int i,int j) {
        const float u=i*6.28318531f/96, v=j*1.5704f/32;
        return Point{cosf(u)*sinf(v),sinf(u)*sinf(v),cosf(v)};
    };
    std::vector<Point> mesh;
    for (int j=0;j<32;++j) for (int i=0;i<96;++i) {
        Point a=point(i,j),b=point(i+1,j),c=point(i,j+1),d=point(i+1,j+1);
        mesh.insert(mesh.end(),{a,b,c,c,b,d});
    }
    for (int s=0;s<6;++s) {
        ComPtr<IDirect3DTexture9> tex;
        OK(dev->CreateTexture(64,64,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&tex,nullptr));
        D3DLOCKED_RECT lock{};
        OK(tex->LockRect(0,&lock,nullptr,0));
        for (int y=0;y<64;++y) for (int x=0;x<64;++x) {
            auto row=reinterpret_cast<DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            DWORD env=y>34?0xff512228:y>26?0xffd37d52:y>12?0xff92769c:0xffb3dae4;
            if (x>35 && y>14 && x<46 && y<25) env=0xffffebe0;
            const DWORD samples[]={0xff86b7c6,0xff8080ff,0xff878787,env,0xffffffff,0};
            row[x]=samples[s];
        }
        OK(tex->UnlockRect(0));
        OK(dev->SetTexture(s,tex.Get()));
        OK(dev->SetSamplerState(s,D3DSAMP_MINFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR));
        OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        OK(dev->SetSamplerState(s,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
    }
    float k[26][4]{};
    k[0][0]=k[1][1]=k[2][2]=k[6][0]=k[7][1]=k[11][2]=1;
    k[4][0]=k[5][0]=k[5][1]=.5f;
    k[8][0]=20;k[9][0]=.5f;k[10][1]=.5f;k[10][2]=.65f;
    std::vector<DWORD> ref(size*size),pixels(size*size);
    const char* names[]={"worldBall","worldBall","worldBallFade","worldBallFade0","worldBallFade1","worldBallFade2"};
    const int slots[]={0,0,25,13,16,19};
    for (int pass=0;pass<6;++pass) {
        ComPtr<IDirect3DPixelShader9> ps;
        OK(dev->CreatePixelShader(fragment_code(names[pass]),&ps));
        OK(dev->SetPixelShader(ps.Get()));
        k[10][0]=pass==1?.55f:-.55f;
        for (int i=2;i<6;++i) for (float& v:k[slots[i]]) v=i==pass?.5f:0;
        OK(dev->SetPixelShaderConstantF(0,k[0],26));
        OK(dev->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0));
        OK(dev->BeginScene());
        OK(dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST,UINT(mesh.size()/3),mesh.data(),sizeof(Point)));
        OK(dev->EndScene());
        OK(dev->GetRenderTargetData(target.Get(),read.Get()));
        D3DLOCKED_RECT lock{};
        OK(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
        for (int y=0;y<size;++y)
            memcpy(&pixels[y*size],static_cast<char*>(lock.pBits)+y*lock.Pitch,4*size);
        OK(read->UnlockRect());
        if (!pass) {
            ref=pixels;
            unsigned center=ref[160*size+160]>>24,rim=ref[160*size+306]>>24;
            printf("Ball center alpha %u rim %u\n",center,rim);
            if (center<10 || center>76 || rim<center+55) return 70;
        } else if (pass==1) {
            int changes=0;
            for (size_t j=0;j<ref.size();++j) changes+=abs(int(pixels[j]>>24)-int(ref[j]>>24))>5;
            printf("Light moved on %d pixels\n",changes);
            if (changes<300) return 71;
        } else {
            for (size_t j=0;j<ref.size();++j)
                if (abs(2*int(pixels[j]>>24)-int(ref[j]>>24))>2) return 72;
        }
    }
    if (file) {
        // Visualize source-over transmission against a warm painted backdrop.
        for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
            auto& value=ref[y*size+x];
            int a=value>>24;
            DWORD bg=(x+y/4)%63<3?0xff40253a:y<142?0xff875038:y<260?0xff5c3542:0xff301e34;
            if ((x-160)*(x-160)+(y-160)*(y-160)<20*20) bg=0xff59faff;
            DWORD rgb=0xff000000;
            for (int bit:{0,8,16})
                rgb|=((((value>>bit)&255)*a+((bg>>bit)&255)*(255-a))/255)<<bit;
            value=rgb;
        }
        FILE* out=fopen(file,"wb");
        if (!out) return 73;
        BITMAPFILEHEADER head{0x4d42,54+4*size*size,0,0,54};
        BITMAPINFOHEADER info{40,size,-size,1,32,BI_RGB};
        fwrite(&head,1,sizeof(head),out);fwrite(&info,1,sizeof(info),out);
        fwrite(ref.data(),4,ref.size(),out);
        if (fclose(out)) return 73;
    }
    return 0;
}
