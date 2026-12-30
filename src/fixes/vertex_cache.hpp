#pragma once
#include "retail_shaders.hpp"
#include <d3d9.h>
#include <wrl/client.h>
#include <cstdint>
#include <string_view>
#include <vector>

namespace em2dx::scene {

// Vertex shader bytecode is immutable. Keep a reference for the entire
// lifetime of each pointer key. Never cache constants or failed reads.
template<class Value, size_t Sets=32, class Shader=IDirect3DVertexShader9>
class VertexCache {
    static_assert(Sets && !(Sets&(Sets-1)));
    struct Entry {
        Microsoft::WRL::ComPtr<Shader> owner;
        Value value{};
    };
    struct Bucket {
        Entry entries[4];
        unsigned next=0;
    };
    Bucket buckets[Sets]{};
    IDirect3DDevice9* device=nullptr;
public:
    void clear() {
        for (auto& bucket:buckets) {
            for (auto& e:bucket.entries) e.owner.Reset();
            bucket.next=0;
        }
        device=nullptr;
    }

    template<class Decode>
    bool get(IDirect3DDevice9* dev,Shader* shader,Value& result,Decode decode) {
        if (!shader || !dev) return false;
        if (device!=dev) {
            if (device) clear();
            device=dev;
        }
        auto bits=reinterpret_cast<uintptr_t>(shader)>>4;
        bits^=bits>>7;
        bits^=bits>>13;
        auto& bucket=buckets[bits&(Sets-1)];
        for (const auto& e:bucket.entries) {
            if (e.owner.Get()==shader) {
                result=e.value;
                return true;
            }
        }
        UINT bytes=0;
        if (FAILED(shader->GetFunction(nullptr,&bytes)) || !bytes || bytes>=1024*1024) return false;
        std::vector<char> data(bytes);
        if (FAILED(shader->GetFunction(data.data(),&bytes)) || bytes!=data.size()) return false;
        result=decode(std::string_view(data.data(),bytes));
        auto& e=bucket.entries[bucket.next++&3u];
        e.owner=shader;
        e.value=result;
        return true;
    }
};

inline uint64_t vertex_program(IDirect3DDevice9* dev,IDirect3DVertexShader9* shader) {
    static thread_local VertexCache<uint64_t,64> cache;
    uint64_t id=0;
    cache.get(dev,shader,id,instruction_id);
    return id;
}

// A separate cache per decoder is required. Instruction IDs deliberately
// skip comments, while some bindings also depend on the constant table.
template<auto Decode,class Value>
bool vertex_metadata(IDirect3DDevice9* dev,Value& result) {
    static thread_local VertexCache<Value> cache;
    Microsoft::WRL::ComPtr<IDirect3DVertexShader9> vs;
    return SUCCEEDED(dev->GetVertexShader(&vs)) && cache.get(dev,vs.Get(),result,Decode);
}
}
