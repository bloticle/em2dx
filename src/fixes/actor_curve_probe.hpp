#pragma once
#include "actor_pose_bridge.hpp"
#include "../render64/asset_arena.hpp"
#include <array>
#include <cstdio>

namespace em2dx::scene::curves {
// Read-only, opt-in probe. A depth prediction never replaces a live draw.
// Keep pose mirrors, not COM references to resources across device resets.
class LiveProbe {
    struct Entry {
        uint32_t mesh{};
        PoseBridge link;
        std::vector<Vertex> layout;
        std::span<const Vertex> predicted;
        unsigned depths{},colors{};
        float constants[40]{};
        bool captured{};
    };
    std::array<Entry,8> entries{};
    FILE* file=nullptr;
    long long start{};
    unsigned frame=0;
    unsigned attempts=0,identical=0,missing=0,late=0,changed=0,ambiguous=0,unsupported=0;
    static long long clockTick() {
        LARGE_INTEGER t{}; QueryPerformanceCounter(&t); return t.QuadPart;
    }
    void finishFrame() {
        for (auto& e:entries) if (e.mesh) {
            if (e.depths>1 || e.colors>1) ++ambiguous;
            if (e.depths && !e.colors) ++missing;
            e.depths=e.colors=0;
            e.predicted={};
        }
    }
public:
    unsigned exactCount() const {return identical;}
    unsigned missedCount() const {return missing;}
    unsigned lateCount() const {return late;}
    bool active() const {return file!=nullptr;}
    void close() {
        if (!file) return;
        fprintf(file,"summary frames=%u attempts=%u exact=%u missing=%u late=%u changed=%u ambiguous=%u unsupported=%u\n",
                frame,attempts,identical,missing,late,changed,ambiguous,unsupported);
        fclose(file);
        file=nullptr;
        for (auto& e:entries) e=Entry{};
    }
    void advance(bool request,FILE* output=nullptr) {
        if (file) {
            finishFrame();
            if (frame>=32) close();
        }
        if (!file && request) {
            if (output) file=output;
            else if (fopen_s(&file,"em2dx_curve_trace.txt","w")) return;
            frame=attempts=identical=missing=late=changed=ambiguous=unsupported=0;
        }
        if (file) {
            ++frame;
            start=clockTick();
        }
    }
    using IdFn=uint32_t(*)(IDirect3DResource9*);
    void observe(IDirect3DDevice9* dev,IdFn identify,uint32_t mesh,UINT vertices,UINT count,
                 const render_ipc::MeshAssetEntry* packed=nullptr,const uint8_t* data=nullptr,
                 const float* clip=nullptr,const float* ears=nullptr) {
        if (!file || !mesh || !vertices || vertices>65536 || !count || count>393216) return;
        Entry* slot=nullptr;
        for (auto& e:entries) {
            if (e.mesh==mesh) {slot=&e;break;}
            if (!slot && !e.mesh) slot=&e;
        }
        if (!slot) {++unsupported;return;}
        auto& state=*slot;
        state.mesh=mesh;
        if (packed) ++state.colors;
        else {++state.depths;state.predicted={};}
        Binding b{};
        b.mesh=mesh;b.vertices=vertices;b.count=count;
        Microsoft::WRL::ComPtr<IDirect3DIndexBuffer9> ib;
        Microsoft::WRL::ComPtr<IDirect3DVertexDeclaration9> decl;
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH+1]{};
        UINT length=MAXD3DDECLLENGTH+1;
        if (FAILED(dev->GetIndices(&ib)) || !ib || !(b.indices=identify(ib.Get())) ||
            FAILED(dev->GetVertexDeclaration(&decl)) || !decl ||
            FAILED(decl->GetDeclaration(elements,&length))) {++unsupported;return;}
        for (UINT k=0;k<length && k<=MAXD3DDECLLENGTH && elements[k].Stream!=0xff;++k) {
            const auto& el=elements[k];
            if (el.UsageIndex) continue;
            Microsoft::WRL::ComPtr<IDirect3DVertexBuffer9> vb;
            UINT offset=0,stride=0;
            if (FAILED(dev->GetStreamSource(el.Stream,&vb,&offset,&stride)) || !vb) continue;
            if (el.Usage==D3DDECLUSAGE_COLOR && el.Type==D3DDECLTYPE_UBYTE4N && !el.Offset && !offset)
                b.attributes=identify(vb.Get());
            Attribute* a=el.Usage==D3DDECLUSAGE_POSITION?&b.positions:
                         el.Usage==D3DDECLUSAGE_NORMAL?&b.normals:
                         el.Usage==D3DDECLUSAGE_TANGENT?&b.tangents:nullptr;
            if (a && el.Type==(a==&b.tangents?D3DDECLTYPE_FLOAT4:D3DDECLTYPE_FLOAT3) &&
                offset<=UINT_MAX-el.Offset)
                *a={skin::lookup(vb.Get()),offset+el.Offset,stride};
        }
        if (!packed) {
            // Archived depth VS reads ear rows at c0..5 and transposed WVP at c6..9.
            state.captured=SUCCEEDED(dev->GetVertexShaderConstantF(0,state.constants,10));
            if (state.depths==1 && !state.colors && state.link.predict(b,start,clockTick()))
                state.predicted=state.link.assemble(state.layout);
            fprintf(file,"depth frame=%u mesh=%08x ib=%u attributes=%u pos=%lld predicted=%zu\n",
                    frame,mesh,b.indices,b.attributes,b.positions.updated(),state.predicted.size());
            return;
        }
        if (!data || packed->ready!=2 || packed->vb_stride!=56 || packed->vb_bytes!=vertices*56 ||
            packed->ib_bytes!=count*(packed->ib_is_32bit?4:2) || (packed->flags&6) ||
            uint64_t(packed->vb_data_offset)+packed->vb_bytes>render_ipc::kAssetDataBytes) {
            ++unsupported;return;
        }
        const auto* bytes=data+packed->vb_data_offset;
        float wvpError=0,earError=0;
        bool valid=state.depths==1 && state.captured && clip && ears;
        for (int i=0;i<40 && valid;++i) {
            const int j=i-24;
            float value=i<24?ears[i]:clip[(j%4)*4+j/4];
            float delta=std::abs(value-state.constants[i]);
            if (!std::isfinite(delta)) valid=false;
            else if (i<24) earError=std::max(earError,delta);
            else wvpError=std::max(wvpError,delta);
        }
        if (!valid) ++unsupported;
        const char* result="learning";
        if (!state.layout.empty()) {
            ++attempts;
            if (state.depths!=1 || state.predicted.size()!=vertices) {++missing;result="missing";}
            else if (!state.link.unchanged(b)) {++late;result="rebound-or-late";}
            else if (!valid || earError || wvpError) {++changed;result="transform";}
            else if (memcmp(state.predicted.data(),bytes,packed->vb_bytes)) {++changed;result="changed";}
            else {++identical;result="exact";}
        }
        fprintf(file,"color frame=%u mesh=%08x ib=%u attributes=%u pos=%lld normal=%lld tangent=%lld wvp=%.9g ears=%.9g result=%s\n",
                frame,mesh,b.indices,b.attributes,b.positions.updated(),b.normals.updated(),b.tangents.updated(),wvpError,earError,result);
        state.layout.resize(vertices);
        memcpy(state.layout.data(),bytes,packed->vb_bytes);
        state.predicted={};
        state.link.learn(b);
    }
};
}
