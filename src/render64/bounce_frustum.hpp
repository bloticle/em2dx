#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace em2dx::render64 {
// Row-vector D3D clip inequalities. Maximum distance outside any single
// plane is a lower bound on distance to the visible volume, even at corners.
struct BounceFrustum {
    DirectX::XMFLOAT4 planes[6]{};

    explicit BounceFrustum(DirectX::FXMMATRIX viewProjection) {
        using namespace DirectX;
        const auto c=XMMatrixTranspose(viewProjection);
        const XMVECTOR p[]={c.r[3]+c.r[0],c.r[3]-c.r[0],c.r[3]+c.r[1],
                            c.r[3]-c.r[1],c.r[2],c.r[3]-c.r[2]};
        for (unsigned i=0;i<6;++i) {
            float length=XMVectorGetX(XMVector3Length(p[i]));
            if (length>1.e-8f && std::isfinite(length))
                XMStoreFloat4(&planes[i],XMVectorScale(p[i],1.f/length));
        }
    }

    float influence(float x,float y,float z,float radius) const {
        float outside=0;
        for (const auto& p:planes)
            outside=(std::max)(outside,-(x*p.x+y*p.y+z*p.z+p.w));
        if (outside<=0) return 1;
        // Relative upper bound from radianceAt for a baked emitter.
        const float range=.60f*radius;
        if (outside>=range) return 0;
        const float r=outside/range, r2=r*r, window=1-r2*r2;
        return window*window*.38f/(.38f+3*r2);
    }
};
}
