#pragma once
#include <d3d9.h>
#include "../render64/render_ipc.hpp"

namespace em2dx {
inline uint32_t projection_sampler(IDirect3DDevice9* dev,UINT stage) {
    DWORD u=0,v=0,minify=0,magnify=0,mip=0;
    if (FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSU,&u)) ||
        FAILED(dev->GetSamplerState(stage,D3DSAMP_ADDRESSV,&v)) ||
        FAILED(dev->GetSamplerState(stage,D3DSAMP_MINFILTER,&minify)) ||
        FAILED(dev->GetSamplerState(stage,D3DSAMP_MAGFILTER,&magnify)) ||
        FAILED(dev->GetSamplerState(stage,D3DSAMP_MIPFILTER,&mip))) return 0;
    DWORD aniso=1;
    if (minify==D3DTEXF_ANISOTROPIC || magnify==D3DTEXF_ANISOTROPIC) {
        dev->GetSamplerState(stage,D3DSAMP_MAXANISOTROPY,&aniso);
        minify=D3DTEXF_ANISOTROPIC;
    }
    return render_ipc::paint_sampler(u,v,minify,magnify,mip,aniso);
}

inline render_ipc::MaskSampling projection_details(IDirect3DDevice9* dev,UINT stage,uint32_t sampler) {
    render_ipc::MaskSampling state{};
    DWORD value=0;
    if (((sampler&7)==D3DTADDRESS_BORDER || ((sampler>>3)&7)==D3DTADDRESS_BORDER) &&
        SUCCEEDED(dev->GetSamplerState(stage,D3DSAMP_BORDERCOLOR,&value))) state.border=value;
    if (sampler&(3u<<9)) {
        if (SUCCEEDED(dev->GetSamplerState(stage,D3DSAMP_MAXMIPLEVEL,&value))) state.level=value;
        if (SUCCEEDED(dev->GetSamplerState(stage,D3DSAMP_MIPMAPLODBIAS,&value)))
            memcpy(&state.bias,&value,4);
    }
    return state;
}

}
