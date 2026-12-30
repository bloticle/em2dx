// Standalone shader QA. Never creates a window, game mapping or hardware device.
// Input is generated locally by tools/shader_warp.py. Each translated shader
// writes its own output registers into a UAV in its original graphics stage.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>
#include <io.h>
#include <fcntl.h>

using Microsoft::WRL::ComPtr;
#define CHECK(call) do { HRESULT hr_=(call); if(FAILED(hr_)) { fprintf(stderr,"WARP probe line %d: %08lx\n",__LINE__,hr_); return 1; } } while(false)

static HRESULT compile(const std::string& text,bool vertex,ID3DBlob** blob) {
    ComPtr<ID3DBlob> error;
    HRESULT result=D3DCompile(text.data(),text.size(),"EM2DX-test",nullptr,nullptr,"main",
        vertex?"vs_5_0":"ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL2|D3DCOMPILE_IEEE_STRICTNESS,0,blob,&error);
    if (FAILED(result) && error) fprintf(stderr,"%s\n",static_cast<const char*>(error->GetBufferPointer()));
    return result;
}

int main() {
    SetPriorityClass(GetCurrentProcess(),BELOW_NORMAL_PRIORITY_CLASS);
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    CHECK(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    CHECK(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> alloc;
    CHECK(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
    ComPtr<ID3D12GraphicsCommandList> list;
    CHECK(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
    CHECK(list->Close());
    ComPtr<ID3D12Fence> fence;
    CHECK(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if (!done) return 2;
    D3D12_ROOT_PARAMETER root[3]{};
    root[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
    root[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    root[1].DescriptorTable={1,&range};
    root[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    root[2].Constants={0,0,1};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.MaxAnisotropy=1;
    sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters=3; desc.pParameters=root;
    desc.NumStaticSamplers=1; desc.pStaticSamplers=&sampler;
    ComPtr<ID3DBlob> bytes,vs;
    ComPtr<ID3D12RootSignature> signature;
    CHECK(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr));
    CHECK(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&signature)));
    CHECK(compile("float4 main(uint i:SV_VertexID):SV_Position {return float4(i==1?3:-1,i==2?3:-1,0,1);}",true,&vs));
    // Two fixture inputs, sixteen float4 outputs each.
    constexpr UINT stride=2*16*16,batch=16,maxDraws=256;
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width=stride*batch*maxDraws; buffer.Height=1; buffer.DepthOrArraySize=1; buffer.MipLevels=1;
    buffer.SampleDesc.Count=1; buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    buffer.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    ComPtr<ID3D12Resource> gpu,cpu;
    CHECK(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&gpu)));
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    buffer.Flags=D3D12_RESOURCE_FLAG_NONE;
    CHECK(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&cpu)));
    // A different 16x16, single-mip float texture for each retail sampler
    // slot. Each 256-byte scanline meets D3D12 copy alignment.
    constexpr UINT layers=9;
    D3D12_RESOURCE_DESC tex{};
    tex.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width=tex.Height=16; tex.DepthOrArraySize=layers; tex.MipLevels=1;
    tex.Format=DXGI_FORMAT_R32G32B32A32_FLOAT; tex.SampleDesc.Count=1;
    ComPtr<ID3D12Resource> image,upload;
    heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    CHECK(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&tex,
        D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&image)));
    buffer.Width=4096*layers;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    CHECK(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
        D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
    void* pixels=nullptr;
    CHECK(upload->Map(0,nullptr,&pixels));
    if (!std::cin.read(static_cast<char*>(pixels),buffer.Width)) return 8;
    upload->Unmap(0,nullptr);
    ComPtr<ID3D12DescriptorHeap> heapSRV;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    CHECK(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heapSRV)));
    device->CreateShaderResourceView(image.Get(),nullptr,heapSRV->GetCPUDescriptorHandleForHeapStart());
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature=signature.Get();
    pipeline.SampleMask=UINT_MAX;
    pipeline.SampleDesc.Count=1;
    pipeline.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.DepthClipEnable=TRUE;
    pipeline.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    const D3D12_VIEWPORT viewport={0,0,2,1,0,1};
    const RECT scissor={0,0,2,1};
    UINT count=0;
    if (!std::cin.read(reinterpret_cast<char*>(&count),4) || count>4096 || !count) return 3;
    UINT serial=0;
    for (UINT base=0;base<count;base+=batch) {
        const UINT n=count-base<batch?count-base:batch;
        UINT issued=0;
        ComPtr<ID3D12PipelineState> states[batch];
        CHECK(alloc->Reset());
        CHECK(list->Reset(alloc.Get(),nullptr));
        if (!base) {
            for (UINT k=0;k<layers;++k) {
                D3D12_TEXTURE_COPY_LOCATION dst{image.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
                dst.SubresourceIndex=k;
                D3D12_TEXTURE_COPY_LOCATION src{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                src.PlacedFootprint={4096ull*k,{tex.Format,16,16,1,256}};
                list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            D3D12_RESOURCE_BARRIER ready{};
            ready.Transition={image.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE};
            list->ResourceBarrier(1,&ready);
        }
        ID3D12DescriptorHeap* heaps[]={heapSRV.Get()};
        list->SetDescriptorHeaps(1,heaps);
        list->SetGraphicsRootSignature(signature.Get());
        list->SetGraphicsRootDescriptorTable(1,heapSRV->GetGPUDescriptorHandleForHeapStart());
        list->RSSetViewports(1,&viewport);
        list->RSSetScissorRects(1,&scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (UINT j=0;j<n;++j) {
            UINT header[3]{};
            if (!std::cin.read(reinterpret_cast<char*>(header),12) || header[1]>1024*1024) return 4;
            std::string source(header[1],0);
            if (!std::cin.read(source.data(),header[1])) return 5;
            const bool vertex=header[0]!=0;
            ComPtr<ID3DBlob> code;
            if (FAILED(compile(source,vertex,&code))) {
                fprintf(stderr,"Compilation failed at sequence %u\n",base+j);
                return 6;
            }
            auto* v=vertex?code.Get():vs.Get();
            pipeline.VS={v->GetBufferPointer(),v->GetBufferSize()};
            pipeline.PS=vertex?D3D12_SHADER_BYTECODE{}:D3D12_SHADER_BYTECODE{code->GetBufferPointer(),code->GetBufferSize()};
            CHECK(device->CreateGraphicsPipelineState(&pipeline,IID_PPV_ARGS(&states[j])));
            list->SetPipelineState(states[j].Get());
            if (!header[2] || header[2]>maxDraws) return 9;
            // Each draw returns two samples. The stage suite pairs a fixed
            // baseline draw with a second draw using varying inputs.
            for (UINT occurrence=0;occurrence<header[2];++occurrence) {
                if (issued>=batch*maxDraws) return 10;
                list->SetGraphicsRoot32BitConstant(2,++serial,0);
                list->SetGraphicsRootUnorderedAccessView(0,gpu->GetGPUVirtualAddress()+issued*stride);
                list->DrawInstanced(3,1,0,0);
                ++issued;
            }
        }
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition={gpu.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&barrier);
        list->CopyBufferRegion(cpu.Get(),0,gpu.Get(),0,issued*stride);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        list->ResourceBarrier(1,&barrier);
        CHECK(list->Close());
        ID3D12CommandList* submit[]={list.Get()};
        queue->ExecuteCommandLists(1,submit);
        CHECK(queue->Signal(fence.Get(),base+1));
        CHECK(fence->SetEventOnCompletion(base+1,done));
        if (WaitForSingleObject(done,30000)!=WAIT_OBJECT_0) return 7;
        void* mapped=nullptr;
        CHECK(cpu->Map(0,nullptr,&mapped));
        std::cout.write(static_cast<char*>(mapped),issued*stride);
        cpu->Unmap(0,nullptr);
    }
    CloseHandle(done);
    return 0;
}
