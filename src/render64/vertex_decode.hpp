#pragma once
#include <d3d9types.h>
#include <cstdint>
#include <cstring>
namespace em2dx::vertex {
inline float half_to_float(uint16_t h) {
    uint32_t sign = (static_cast<uint32_t>(h & 0x8000u)) << 16;
    uint32_t exp  = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x03FFu;
    uint32_t f;
    if (exp == 0) {
        if (mant == 0) {
            f = sign;
        } else {
            exp = 1;
            while ((mant & 0x0400u) == 0) { mant <<= 1; --exp; }
            mant &= 0x03FFu;
            f = sign | ((exp + 112u) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        f = sign | 0x7F800000u | (mant << 13);
    } else {
        f = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float out;
    memcpy(&out, &f, sizeof(out));
    return out;
}

// Match the actual declaration width, including the final packed vertex
// at the end of a stream. Zero means the decoder has no implementation.
inline unsigned attr_bytes(unsigned type) {
    switch (type) {
        case D3DDECLTYPE_FLOAT1: case D3DDECLTYPE_SHORT2: case D3DDECLTYPE_SHORT2N:
        case D3DDECLTYPE_FLOAT16_2: case D3DDECLTYPE_D3DCOLOR: case D3DDECLTYPE_UBYTE4N: return 4;
        case D3DDECLTYPE_FLOAT2: case D3DDECLTYPE_SHORT4: case D3DDECLTYPE_SHORT4N:
        case D3DDECLTYPE_FLOAT16_4: return 8;
        case D3DDECLTYPE_FLOAT3: return 12;
        case D3DDECLTYPE_FLOAT4: return 16;
        default: return 0;
    }
}

inline bool decode_attr_f(const uint8_t* p, uint32_t type, bool is_normal, int max_comps, float* out) {
    for (int i = 0; i < max_comps; ++i) out[i] = 0.0f;
    switch (type) {
        case D3DDECLTYPE_FLOAT1:
            memcpy(out, p, 4);
            return true;
        case D3DDECLTYPE_FLOAT2:
            memcpy(out, p, max_comps >= 2 ? 8 : 4);
            return true;
        case D3DDECLTYPE_FLOAT3:
            memcpy(out, p, (max_comps >= 3 ? 3 : max_comps) * 4);
            return true;
        case D3DDECLTYPE_FLOAT4:
            memcpy(out, p, (max_comps >= 4 ? 4 : max_comps) * 4);
            return true;
        case D3DDECLTYPE_UBYTE4N: {
            for (int i = 0; i < max_comps && i < 4; ++i) {
                float v = static_cast<float>(p[i]) / 255.0f;
                out[i] = is_normal ? (v * 2.0f - 1.0f) : v;
            }
            return true;
        }
        case D3DDECLTYPE_D3DCOLOR: {
            // BGRA byte order in memory
            float r = static_cast<float>(p[2]) / 255.0f;
            float g = static_cast<float>(p[1]) / 255.0f;
            float b = static_cast<float>(p[0]) / 255.0f;
            if (max_comps >= 1) out[0] = is_normal ? (r * 2.0f - 1.0f) : r;
            if (max_comps >= 2) out[1] = is_normal ? (g * 2.0f - 1.0f) : g;
            if (max_comps >= 3) out[2] = is_normal ? (b * 2.0f - 1.0f) : b;
            if (max_comps >= 4) out[3] = float(p[3])/255.0f;
            return true;
        }
        case D3DDECLTYPE_SHORT2: {
            int16_t s[2]{};
            memcpy(s, p, 4);
            if (max_comps >= 1) out[0] = static_cast<float>(s[0]);
            if (max_comps >= 2) out[1] = static_cast<float>(s[1]);
            return true;
        }
        case D3DDECLTYPE_SHORT4: {
            int16_t s[4]{};
            memcpy(s, p, 8);
            for (int i = 0; i < max_comps && i < 4; ++i) out[i] = static_cast<float>(s[i]);
            return true;
        }
        case D3DDECLTYPE_SHORT2N: {
            int16_t s[2]{};
            memcpy(s, p, 4);
            if (max_comps >= 1) out[0] = static_cast<float>(s[0]) / 32767.0f;
            if (max_comps >= 2) out[1] = static_cast<float>(s[1]) / 32767.0f;
            return true;
        }
        case D3DDECLTYPE_SHORT4N: {
            int16_t s[4]{};
            memcpy(s, p, 8);
            for (int i = 0; i < max_comps && i < 4; ++i) out[i] = static_cast<float>(s[i]) / 32767.0f;
            return true;
        }
        case D3DDECLTYPE_FLOAT16_2: {
            uint16_t h[2]{};
            memcpy(h, p, 4);
            if (max_comps >= 1) out[0] = half_to_float(h[0]);
            if (max_comps >= 2) out[1] = half_to_float(h[1]);
            return true;
        }
        case D3DDECLTYPE_FLOAT16_4: {
            uint16_t h[4]{};
            memcpy(h, p, 8);
            for (int i = 0; i < max_comps && i < 4; ++i) out[i] = half_to_float(h[i]);
            return true;
        }
        default:
            return false;
    }
}

}
