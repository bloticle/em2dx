#pragma once
#include "../src/fixes/paint_sampler.hpp"

// Exercise the same GetSamplerState calls as the game on a private device.
static int check_paint_samplers(IDirect3DDevice9* dev) {
    using namespace em2dx::render_ipc;
    unsigned checks=0;
    for (unsigned i=0;i<24;++i) {
        SceneDrawCmd draw{};
        draw.surface.shader_flags=8192;
        uint32_t expected[2]{};
        for (unsigned stage=0;stage<2;++stage) {
            const UINT step=i+stage;
            const DWORD u=step%2?4:1,v=step%4==2?4:3,mip=step%3;
            const DWORD minify=1+step%2,magnify=3-minify;
            const float bias=stage?1.25f:-.75f;
            DWORD bits;
            memcpy(&bits,&bias,4);
            OK(dev->SetSamplerState(stage,D3DSAMP_ADDRESSU,u));
            OK(dev->SetSamplerState(stage,D3DSAMP_ADDRESSV,v));
            OK(dev->SetSamplerState(stage,D3DSAMP_MINFILTER,minify));
            OK(dev->SetSamplerState(stage,D3DSAMP_MAGFILTER,magnify));
            OK(dev->SetSamplerState(stage,D3DSAMP_MIPFILTER,mip));
            OK(dev->SetSamplerState(stage,D3DSAMP_MAXMIPLEVEL,step%6));
            OK(dev->SetSamplerState(stage,D3DSAMP_MIPMAPLODBIAS,bits));
            OK(dev->SetSamplerState(stage,D3DSAMP_BORDERCOLOR,stage?0xffffffffu:0x47239251u));
            expected[stage]=paint_sampler(u,v,minify,magnify,mip,1);
        }
        const auto a=em2dx::projection_sampler(dev,0),b=em2dx::projection_sampler(dev,1);
        draw.surface.projection_samplers(a,b);
        if (draw.surface.depth_source!=(expected[0]|(expected[1]<<16))) return 51;
        em2dx::projection_details(dev,0,a).store(draw);
        em2dx::projection_details(dev,1,b).store(draw,1);
        for (unsigned stage=0;stage<2;++stage) {
            const UINT step=i+stage;
            const auto state=MaskSampling::read(draw,stage);
            const DWORD border=step%4?(stage?0xffffffffu:0x47239251u):0;
            if (state.border!=border || state.level!=(step%3?step%6:0) ||
                state.bias!=(step%3?(stage?1.25f:-.75f):0.f)) return 52;
            ++checks;
        }
        draw.surface.shader_flags=512;
        if (MaskSampling::read(draw,1).border) return 53;
    }
    printf("Projected sampler capture: %u states matched\n",checks);
    return 0;
}
