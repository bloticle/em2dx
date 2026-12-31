#include "world_shader.hpp"
#include "surface_bindings.hpp"
#include "asset_arena.hpp"
#include "live_renderer.hpp"
#include "render_ipc.hpp"
#include "shm_transport.hpp"
#include "swapchain.hpp"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <DirectXMath.h>
#include <wrl/client.h>
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace {

constexpr UINT kWidth = 1280;
constexpr UINT kHeight = 720;
constexpr UINT kFrameCount = 2;

struct Vertex {
    XMFLOAT3 pos;
    XMFLOAT3 nrm;
    XMFLOAT2 uv;
    XMFLOAT4 color{1,1,1,1};
    DirectX::XMFLOAT2 uv2{};
};

using namespace em2dx::render64::bindings;

bool compile_shader(const wchar_t* path, const char* entry, const char* target, ComPtr<ID3DBlob>& out) {
    ComPtr<ID3DBlob> errors;
    HRESULT hr = world_shader(path,entry,target,&out, &errors);
    if (FAILED(hr)) {
        fprintf(stderr, "em2dx_render64: shader %s (%s) failed:\n%s\n",
                entry, target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "(no log)");
        return false;
    }
    printf("em2dx_render64: compiled %s (%s) -> %zu bytes.\n", entry, target, out->GetBufferSize());
    return true;
}

bool create_pbr_toon_pso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps, DXGI_FORMAT rtv_fmt,
                         ComPtr<ID3D12RootSignature>& out_rs, ComPtr<ID3D12PipelineState>& out_pso) {
    D3D12_DESCRIPTOR_RANGE tex_range{};
    tex_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    tex_range.NumDescriptors = textureCount+5; // World grid, three masks and the original albedo.
    tex_range.BaseShaderRegister = 0;

    D3D12_ROOT_PARAMETER params[4]{};
    params[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[3].Descriptor.ShaderRegister=2;
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].Descriptor.ShaderRegister = 1;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &tex_range;

    D3D12_ROOT_SIGNATURE_DESC rs_desc{};
    rs_desc.NumParameters = 4;
    rs_desc.pParameters = params;
    D3D12_STATIC_SAMPLER_DESC samplers[12]{};
    D3D12_STATIC_SAMPLER_DESC base[8]{};
    init_samplers(base);
    memcpy(samplers,base,sizeof(base));
    for (UINT i=8;i<11;++i) {
        samplers[i]=base[0];
        samplers[i].ShaderRegister=i;
    }
    samplers[11]=field_sampler(base[1]);
    rs_desc.NumStaticSamplers = _countof(samplers);
    rs_desc.pStaticSamplers = samplers;
    rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> sig_blob, err_blob;
    if (FAILED(D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig_blob, &err_blob))) {
        return false;
    }
    if (FAILED(device->CreateRootSignature(0, sig_blob->GetBufferPointer(), sig_blob->GetBufferSize(),
                                           IID_PPV_ARGS(&out_rs)))) {
        return false;
    }

    static D3D12_INPUT_ELEMENT_DESC layout[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        // Unused on standard meshes. Alias the color attribute to keep the 56-byte stride.
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };

    D3D12_RASTERIZER_DESC rast{};
    rast.FillMode = D3D12_FILL_MODE_SOLID;
    rast.CullMode = D3D12_CULL_MODE_BACK;
    rast.DepthClipEnable = TRUE;

    D3D12_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;

    D3D12_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso_desc{};
    pso_desc.pRootSignature = out_rs.Get();
    pso_desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pso_desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pso_desc.BlendState = blend;
    pso_desc.SampleMask = UINT_MAX;
    pso_desc.RasterizerState = rast;
    pso_desc.DepthStencilState = depth;
    pso_desc.InputLayout = {layout, 7};
    pso_desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso_desc.NumRenderTargets = 1;
    pso_desc.RTVFormats[0] = rtv_fmt;
    pso_desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pso_desc.SampleDesc.Count = 1;

    return SUCCEEDED(device->CreateGraphicsPipelineState(&pso_desc, IID_PPV_ARGS(&out_pso)));
}

void build_cube(std::vector<Vertex>& verts, std::vector<uint16_t>& idx) {
    struct Face { XMFLOAT3 n; XMFLOAT3 u; XMFLOAT3 v; };
    const Face faces[] = {
        {{ 0, 0, 1}, { 1, 0, 0}, {0, 1, 0}},
        {{ 0, 0,-1}, {-1, 0, 0}, {0, 1, 0}},
        {{ 1, 0, 0}, { 0, 0,-1}, {0, 1, 0}},
        {{-1, 0, 0}, { 0, 0, 1}, {0, 1, 0}},
        {{ 0, 1, 0}, { 1, 0, 0}, {0, 0,-1}},
        {{ 0,-1, 0}, { 1, 0, 0}, {0, 0, 1}},
    };
    verts.clear();
    idx.clear();
    for (const auto& f : faces) {
        uint16_t base = static_cast<uint16_t>(verts.size());
        XMVECTOR n = XMLoadFloat3(&f.n), u = XMLoadFloat3(&f.u), v = XMLoadFloat3(&f.v);
        const XMFLOAT2 corners[4] = {{-1,-1}, {1,-1}, {1,1}, {-1,1}};
        const XMFLOAT2 uvs[4] = {{0,1}, {1,1}, {1,0}, {0,0}};
        for (int i = 0; i < 4; ++i) {
            XMFLOAT3 p{};
            XMStoreFloat3(&p, n + u * corners[i].x + v * corners[i].y);
            verts.push_back({p, f.n, uvs[i]});
        }
        idx.insert(idx.end(), {base, static_cast<uint16_t>(base + 2), static_cast<uint16_t>(base + 1),
                               base, static_cast<uint16_t>(base + 3), static_cast<uint16_t>(base + 2)});
    }
}

bool create_upload_buf(ID3D12Device* dev, UINT64 size, const void* init_data, ComPtr<ID3D12Resource>& out) {
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&out)))) {
        return false;
    }
    if (init_data) {
        void* p = nullptr;
        out->Map(0, nullptr, &p);
        memcpy(p, init_data, static_cast<size_t>(size));
        out->Unmap(0, nullptr);
    }
    return true;
}

bool save_bmp(const char* path, UINT w, UINT h, const uint8_t* rgba, UINT row_pitch) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    UINT bmp_row = ((w * 3 + 3) & ~3u);
    UINT img_sz = bmp_row * h;
    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    bfh.bfSize = bfh.bfOffBits + img_sz;
    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = static_cast<LONG>(w);
    bih.biHeight = -static_cast<LONG>(h); // top-down
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biSizeImage = img_sz;
    fwrite(&bfh, sizeof(bfh), 1, f);
    fwrite(&bih, sizeof(bih), 1, f);
    std::vector<uint8_t> row(bmp_row, 0);
    for (UINT y = 0; y < h; ++y) {
        const uint8_t* src = rgba + y * row_pitch;
        for (UINT x = 0; x < w; ++x) {
            row[x * 3 + 0] = src[x * 4 + 2];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 0];
        }
        fwrite(row.data(), 1, bmp_row, f);
    }
    fclose(f);
    return true;
}

bool render_preview_frame(ID3D12Device* dev, ID3D12CommandQueue* queue,
                          ID3D12RootSignature* rs, ID3D12PipelineState* pso,
                          const char* out_bmp) {
    // Offscreen RGBA8 color target + D32 depth target (vertical 2P split-screen preview!)
    D3D12_HEAP_PROPERTIES def_hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC rt_desc{};
    rt_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rt_desc.Width = kWidth;
    rt_desc.Height = kHeight;
    rt_desc.DepthOrArraySize = 1;
    rt_desc.MipLevels = 1;
    rt_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rt_desc.SampleDesc.Count = 1;
    rt_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

    D3D12_CLEAR_VALUE cv{};
    cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cv.Color[0] = 0.03f; cv.Color[1] = 0.04f; cv.Color[2] = 0.09f; cv.Color[3] = 1.0f;

    ComPtr<ID3D12Resource> rt, dsv_res;
    if (FAILED(dev->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &rt_desc,
                                            D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&rt)))) return false;

    D3D12_RESOURCE_DESC ds_desc = rt_desc;
    ds_desc.Format = DXGI_FORMAT_D32_FLOAT;
    ds_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE dcv{};
    dcv.Format = DXGI_FORMAT_D32_FLOAT;
    dcv.DepthStencil.Depth = 1.0f;
    if (FAILED(dev->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &ds_desc,
                                            D3D12_RESOURCE_STATE_DEPTH_WRITE, &dcv, IID_PPV_ARGS(&dsv_res)))) return false;

    ComPtr<ID3D12DescriptorHeap> rtv_heap, dsv_heap, srv_heap;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap));
    dev->CreateRenderTargetView(rt.Get(), nullptr, rtv_heap->GetCPUDescriptorHandleForHeapStart());

    D3D12_DESCRIPTOR_HEAP_DESC dhd{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
    dev->CreateDescriptorHeap(&dhd, IID_PPV_ARGS(&dsv_heap));
    dev->CreateDepthStencilView(dsv_res.Get(), nullptr, dsv_heap->GetCPUDescriptorHandleForHeapStart());

    D3D12_DESCRIPTOR_HEAP_DESC shd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, textureCount+5, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    dev->CreateDescriptorHeap(&shd, IID_PPV_ARGS(&srv_heap));

    // Create 3 procedural 64x64 textures (albedo checkerboard, flat normal, ORM)
    const UINT ts = 64;
    std::vector<uint32_t> albedo_px(ts * ts), nrm_px(ts * ts, 0xFFFF8080u), orm_px(ts * ts, 0x001055FFu);
    for (UINT y = 0; y < ts; ++y) {
        for (UINT x = 0; x < ts; ++x) {
            bool checker = ((x / 8) ^ (y / 8)) & 1;
            albedo_px[y * ts + x] = checker ? 0xFFF8EEE6u : 0xFFF8B48Au; // Little-endian RGBA: light / cool blue
        }
    }
    ComPtr<ID3D12Resource> tex[3], tex_up[3];
    const uint32_t* tex_src[3] = {albedo_px.data(), nrm_px.data(), orm_px.data()};
    UINT srv_inc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc));
    dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), pso, IID_PPV_ARGS(&cmd));

    D3D12_CPU_DESCRIPTOR_HANDLE srv_h = srv_heap->GetCPUDescriptorHandleForHeapStart();
    for (int i = 0; i < 3; ++i) {
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = ts; td.Height = ts; td.DepthOrArraySize = 1; td.MipLevels = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
        dev->CreateCommittedResource(&def_hp, D3D12_HEAP_FLAG_NONE, &td,
                                     D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&tex[i]));
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT64 total_bytes = 0;
        dev->GetCopyableFootprints(&td, 0, 1, 0, &fp, nullptr, nullptr, &total_bytes);
        create_upload_buf(dev, total_bytes, nullptr, tex_up[i]);
        uint8_t* dst = nullptr;
        tex_up[i]->Map(0, nullptr, reinterpret_cast<void**>(&dst));
        for (UINT y = 0; y < ts; ++y) {
            memcpy(dst + y * fp.Footprint.RowPitch, tex_src[i] + y * ts, ts * 4);
        }
        tex_up[i]->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION cl_dst{tex[i].Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {0}};
        D3D12_TEXTURE_COPY_LOCATION cl_src{tex_up[i].Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        cl_src.PlacedFootprint = fp;
        cmd->CopyTextureRegion(&cl_dst, 0, 0, 0, &cl_src, nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {tex[i].Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        cmd->ResourceBarrier(1, &b);
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(tex[i].Get(), &sv, srv_h);
        srv_h.ptr += srv_inc;
    }

    // Valid shadow, projection, emission and surface field descriptors for the cube probe.
    for (unsigned i=3;i<textureCount;++i) {
        dev->CreateShaderResourceView(tex[0].Get(),nullptr,srv_h);
        srv_h.ptr+=srv_inc;
    }
    // The standalone cube has no nearby scene. Use a typed null volume.
    D3D12_SHADER_RESOURCE_VIEW_DESC grid{};
    grid.Format=DXGI_FORMAT_R8_UNORM;
    grid.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;
    grid.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    grid.Texture3D.MipLevels=1;
    dev->CreateShaderResourceView(nullptr,&grid,srv_h);
    for (unsigned i=0;i<4;++i) {
        srv_h.ptr+=srv_inc;
        dev->CreateShaderResourceView(tex[0].Get(),nullptr,srv_h);
    }

    // Geometry
    std::vector<Vertex> verts;
    std::vector<uint16_t> inds;
    build_cube(verts, inds);
    ComPtr<ID3D12Resource> vb, ib;
    create_upload_buf(dev, verts.size() * sizeof(Vertex), verts.data(), vb);
    create_upload_buf(dev, inds.size() * sizeof(uint16_t), inds.data(), ib);
    D3D12_VERTEX_BUFFER_VIEW vbv{vb->GetGPUVirtualAddress(), static_cast<UINT>(verts.size() * sizeof(Vertex)), sizeof(Vertex)};
    D3D12_INDEX_BUFFER_VIEW ibv{ib->GetGPUVirtualAddress(), static_cast<UINT>(inds.size() * sizeof(uint16_t)), DXGI_FORMAT_R16_UINT};

    // Constant buffers for 2 split-screen views + 3 cubes each
    ComPtr<ID3D12Resource> fcb[2], dcb[2][3], lights;
    alignas(256) unsigned char neutralLights[1024]{};
    if (!create_upload_buf(dev,sizeof(neutralLights),neutralLights,lights)) return false;
    for (int v = 0; v < 2; ++v) {
        FrameCBData fdata{};
        float eye_x = (v == 0) ? -3.2f : 3.2f;
        float eye_z = (v == 0) ? -7.2f : -6.6f;
        XMVECTOR eye = XMVectorSet(eye_x, 2.4f, eye_z, 1.0f);
        XMVECTOR at = XMVectorSet(0.0f, 0.1f, 0.0f, 1.0f);
        XMMATRIX view = XMMatrixLookAtLH(eye, at, XMVectorSet(0, 1, 0, 0));
        XMMATRIX proj = XMMatrixPerspectiveFovLH(XMConvertToRadians(52.0f), (kWidth * 0.5f) / kHeight, 0.1f, 100.0f);
        XMStoreFloat4x4(&fdata.view_proj, XMMatrixTranspose(view * proj));
        fdata.camera_pos = {eye_x, 2.4f, eye_z, 1.0f};
        fdata.sun_dir = {0.45f, 0.8f, -0.55f, 2.2f};
        fdata.sun_color = {1.0f, 0.96f, 0.88f, 1.0f};
        fdata.time = 1.0f;
        create_upload_buf(dev, sizeof(FrameCBData), &fdata, fcb[v]);

        for (int c = 0; c < 3; ++c) {
            DrawCBData dd{};
            float x = (c - 1) * 2.35f;
            float ry = (c == 0 ? 0.55f : c == 1 ? -0.45f : 0.95f) + (v == 1 ? 0.25f : 0.0f);
            float rx = 0.28f + 0.12f * c;
            float sc = (c == 1) ? 1.05f : 0.78f;
            XMMATRIX w = XMMatrixScaling(sc, sc, sc) * XMMatrixRotationX(rx) * XMMatrixRotationY(ry) *
                         XMMatrixTranslation(x, (c == 1 ? 0.25f : -0.1f), c * 0.35f);
            XMStoreFloat4x4(&dd.world, XMMatrixTranspose(w));
            dd.toon_state = (c == 0) ? 1.0f : (c == 1 ? 0.82f : 0.25f); // Paint blue vs mixed vs Thinner green
            dd.material_kind = 1; // ToonPaintable
            create_upload_buf(dev, sizeof(DrawCBData), &dd, dcb[v][c]);
        }
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv_h = rtv_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_CPU_DESCRIPTOR_HANDLE dsv_h = dsv_heap->GetCPUDescriptorHandleForHeapStart();
    const float clear_col[4] = {0.03f, 0.04f, 0.09f, 1.0f};
    cmd->ClearRenderTargetView(rtv_h, clear_col, 0, nullptr);
    cmd->ClearDepthStencilView(dsv_h, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    cmd->OMSetRenderTargets(1, &rtv_h, FALSE, &dsv_h);

    cmd->SetGraphicsRootSignature(rs);
    ID3D12DescriptorHeap* heaps[] = {srv_heap.Get()};
    cmd->SetDescriptorHeaps(1, heaps);
    cmd->SetGraphicsRootConstantBufferView(3,lights->GetGPUVirtualAddress());
    cmd->SetGraphicsRootDescriptorTable(2, srv_heap->GetGPUDescriptorHandleForHeapStart());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->IASetVertexBuffers(0, 1, &vbv);
    cmd->IASetIndexBuffer(&ibv);

    // Draw 2 vertical split-screen viewports (P1 left, P2 right)
    for (int v = 0; v < 2; ++v) {
        UINT vx = v * (kWidth / 2);
        UINT vw = (kWidth / 2) - 2; // 2px split divider
        D3D12_VIEWPORT vp{static_cast<float>(vx + (v == 1 ? 2 : 0)), 0.0f, static_cast<float>(vw), static_cast<float>(kHeight), 0.0f, 1.0f};
        D3D12_RECT sc{static_cast<LONG>(vp.TopLeftX), 0, static_cast<LONG>(vp.TopLeftX + vp.Width), static_cast<LONG>(kHeight)};
        cmd->RSSetViewports(1, &vp);
        cmd->RSSetScissorRects(1, &sc);
        cmd->SetGraphicsRootConstantBufferView(0, fcb[v]->GetGPUVirtualAddress());
        for (int c = 0; c < 3; ++c) {
            cmd->SetGraphicsRootConstantBufferView(1, dcb[v][c]->GetGPUVirtualAddress());
            cmd->DrawIndexedInstanced(static_cast<UINT>(inds.size()), 1, 0, 0, 0);
        }
    }

    // Readback
    D3D12_RESOURCE_BARRIER rb{};
    rb.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    rb.Transition = {rt.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                     D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    cmd->ResourceBarrier(1, &rb);

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT rfp{};
    UINT64 read_sz = 0;
    dev->GetCopyableFootprints(&rt_desc, 0, 1, 0, &rfp, nullptr, nullptr, &read_sz);
    ComPtr<ID3D12Resource> readback;
    D3D12_HEAP_PROPERTIES rb_hp{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC rbd{};
    rbd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rbd.Width = read_sz; rbd.Height = 1; rbd.DepthOrArraySize = 1; rbd.MipLevels = 1;
    rbd.SampleDesc.Count = 1; rbd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    dev->CreateCommittedResource(&rb_hp, D3D12_HEAP_FLAG_NONE, &rbd,
                                 D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));

    D3D12_TEXTURE_COPY_LOCATION rc_dst{readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    rc_dst.PlacedFootprint = rfp;
    D3D12_TEXTURE_COPY_LOCATION rc_src{rt.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {0}};
    cmd->CopyTextureRegion(&rc_dst, 0, 0, 0, &rc_src, nullptr);

    cmd->Close();
    ID3D12CommandList* lists[] = {cmd.Get()};
    queue->ExecuteCommandLists(1, lists);

    ComPtr<ID3D12Fence> fence;
    dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    queue->Signal(fence.Get(), 1);
    fence->SetEventOnCompletion(1, ev);
    WaitForSingleObject(ev, INFINITE);
    CloseHandle(ev);

    uint8_t* pixels = nullptr;
    readback->Map(0, nullptr, reinterpret_cast<void**>(&pixels));
    bool ok = save_bmp(out_bmp, kWidth, kHeight, pixels, rfp.Footprint.RowPitch);
    readback->Unmap(0, nullptr);
    if (ok) printf("em2dx_render64: rendered live 2P split-screen PBR/Toon frame -> %s\n", out_bmp);
    return ok;
}

bool init_d3d12_device(ComPtr<ID3D12Device>& device, ComPtr<ID3D12CommandQueue>& queue) {
    ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;

    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                   IID_PPV_ARGS(&adapter)))) {
        return false;
    }

    DXGI_ADAPTER_DESC1 desc{};
    adapter->GetDesc1(&desc);
    wprintf(L"em2dx_render64: selected GPU: %ls (VRAM: %llu MB)\n",
            desc.Description, static_cast<unsigned long long>(desc.DedicatedVideoMemory / (1024 * 1024)));

    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) {
        return false;
    }

    D3D12_COMMAND_QUEUE_DESC qdesc{};
    qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    qdesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    return SUCCEEDED(device->CreateCommandQueue(&qdesc, IID_PPV_ARGS(&queue)));
}

volatile LONG g_stop_consume = 0;

BOOL WINAPI consume_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT || ctrl_type == CTRL_CLOSE_EVENT) {
        InterlockedExchange(&g_stop_consume, 1);
        return TRUE;
    }
    return FALSE;
}

bool vec3_changed(const float a[3], const float b[3], float eps = 1e-3f) {
    return fabsf(a[0] - b[0]) > eps || fabsf(a[1] - b[1]) > eps || fabsf(a[2] - b[2]) > eps;
}

int run_consume_shm(em2dx::render_ipc::ShmTransport& shm, uint64_t max_frames, uint32_t timeout_ms, uint32_t poll_ms) {
    using namespace em2dx::render_ipc;
    InterlockedExchange(&g_stop_consume, 0);
    SetConsoleCtrlHandler(consume_ctrl_handler, TRUE);

    wprintf(L"em2dx_render64: consuming SHM '%ls' (max_frames=%llu, timeout_ms=%u, poll_ms=%u)...\n",
            kShmName, static_cast<unsigned long long>(max_frames), timeout_ms, poll_ms);
    fflush(stdout);

    uint64_t frames_consumed = 0;
    uint64_t last_frame_index = 0;
    uint32_t last_draw_count = 0;
    float last_cam[3] = {0.0f, 0.0f, 0.0f};
    bool has_prev = false;

    const ULONGLONG start_tick = GetTickCount64();

    while (InterlockedCompareExchange(&g_stop_consume, 0, 0) == 0) {
        uint32_t slot_idx = 0;
        shm.observe();
        SharedSlot* slot = shm.begin_read(slot_idx);
        if (slot) {
            const SceneSnapshotHeader hdr = slot->header;
            shm.end_read(slot_idx);

            if (hdr.magic != kMagic || hdr.version != kVersion) {
                fprintf(stderr, "em2dx_render64: SHM slot %u bad magic/version (0x%08X v%u)\n",
                        slot_idx, hdr.magic, hdr.version);
                fflush(stderr);
                continue;
            }

            const float cam[3] = {
                hdr.views[0].camera_pos[0],
                hdr.views[0].camera_pos[1],
                hdr.views[0].camera_pos[2]
            };

            const bool frame_changed = !has_prev || (hdr.frame_index != last_frame_index);
            const bool draws_changed = !has_prev || (hdr.draw_count != last_draw_count);
            const bool cam_changed = !has_prev || vec3_changed(cam, last_cam);

            if (frame_changed || draws_changed || cam_changed) {
                printf("em2dx_render64: [slot=%u] frame=%llu dt=%.3fs (%.2fms) draws=%u views=%u cam=(%.2f, %.2f, %.2f)%s%s\n",
                       slot_idx,
                       static_cast<unsigned long long>(hdr.frame_index),
                       hdr.frame_dt,
                       hdr.frame_dt * 1000.0f,
                       hdr.draw_count,
                       hdr.view_count,
                       cam[0], cam[1], cam[2],
                       draws_changed ? " [draws*]" : "",
                       cam_changed ? " [cam*]" : "");
                fflush(stdout);

                last_frame_index = hdr.frame_index;
                last_draw_count = hdr.draw_count;
                last_cam[0] = cam[0];
                last_cam[1] = cam[1];
                last_cam[2] = cam[2];
                has_prev = true;
            }

            ++frames_consumed;
            if (max_frames > 0 && frames_consumed >= max_frames) {
                break;
            }
        } else {
            if (poll_ms > 0) {
                Sleep(poll_ms);
            } else {
                YieldProcessor();
            }
        }

        if (timeout_ms > 0 && (GetTickCount64() - start_tick) >= timeout_ms) {
            break;
        }
    }

    SetConsoleCtrlHandler(consume_ctrl_handler, FALSE);
    printf("em2dx_render64: --consume-shm done (consumed=%llu, last_frame=%llu, produced_total=%llu, consumed_total=%llu).\n",
           static_cast<unsigned long long>(frames_consumed),
           static_cast<unsigned long long>(last_frame_index),
           static_cast<unsigned long long>(shm.channel()->produced_frames),
           static_cast<unsigned long long>(shm.channel()->consumed_frames));
    fflush(stdout);
    return 0;
}

} // namespace

int audit_shaders(const char*,const char*);
int test_transitions(ID3DBlob* vs,ID3DBlob* ps,const char* samples);

int main(int argc, char** argv) {
    if (argc==4 && !strcmp(argv[1],"--audit-shaders")) return audit_shaders(argv[2],argv[3]);
    const bool transitions=(argc==2 || argc==3) && !strcmp(argv[1],"--test-transitions");
    bool probe_only = false;
    bool compile_shaders = false;
    bool test_pso = false;
    bool consume_shm = false;
    bool live_window = false;
    DWORD gamePid=0;
    bool wireframe = false;
    uint64_t max_frames = 0;
    uint32_t timeout_ms = 0;
    uint32_t poll_ms = 1;
    const char* preview_path = nullptr;
    const char* capture_live_path = nullptr;
    const char* replay=nullptr;
    bool handoff=false;
    unsigned reliefAge=180, replayFrames=1;
    bool fieldTrial=false,profileHandoff=false,streamReplay=false,replayTextures=false,surfaceStats=false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i],"--replay-stream")) streamReplay=true;
        if (!strcmp(argv[i],"--replay-surface-stats")) surfaceStats=true;
        if (!strcmp(argv[i],"--replay-textures")) replayTextures=true;
        if (strcmp(argv[i], "--replay-relief-ms")==0 && i+1<argc) reliefAge=unsigned(strtoul(argv[++i],nullptr,10));
        if (strcmp(argv[i],"--profile-handoff")==0) { profileHandoff=true; continue; }
        if (strcmp(argv[i],"--replay-field-trial")==0) { fieldTrial=true; continue; }
        if (strcmp(argv[i], "--replay-frames")==0) {
            if (++i>=argc) return 8;
            char* end=nullptr;
            replayFrames=unsigned(strtoul(argv[i],&end,10));
            if (*end || !replayFrames || replayFrames>1800) return 8;
            continue;
        }
        if (strcmp(argv[i],"--replay-handoff")==0) handoff=true;
        if (strcmp(argv[i], "--replay-mode")==0 && i+1<argc) replay=argv[++i];
        if (strcmp(argv[i], "--probe") == 0) probe_only = true;
        if (strcmp(argv[i], "--compile-shaders") == 0) compile_shaders = true;
        if (strcmp(argv[i], "--test-pso") == 0) test_pso = true;
        if (strcmp(argv[i], "--consume-shm") == 0) consume_shm = true;
        if (!strcmp(argv[i],"--game-pid")) {
            if (gamePid || ++i==argc || !*argv[i] || strspn(argv[i],"0123456789")!=strlen(argv[i])) return 8;
            const auto pid=_strtoui64(argv[i],nullptr,10);
            if (!pid || pid>MAXDWORD) return 8;
            gamePid=DWORD(pid);
            continue;
        }
        if (strcmp(argv[i], "--live-window") == 0) live_window = true;
        if (strcmp(argv[i], "--wireframe") == 0) wireframe = true;
        if (strcmp(argv[i], "--max-frames") == 0 && i + 1 < argc) max_frames = _strtoui64(argv[++i], nullptr, 10);
        if (strcmp(argv[i], "--timeout-ms") == 0 && i + 1 < argc) timeout_ms = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 10));
        if (strcmp(argv[i], "--poll-ms") == 0 && i + 1 < argc) poll_ms = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 10));
        if (strcmp(argv[i], "--render-preview") == 0 && i + 1 < argc) preview_path = argv[++i];
        if (strcmp(argv[i], "--capture-live") == 0 && i + 1 < argc) capture_live_path = argv[++i];
    }

    if (profileHandoff && (!handoff || replayFrames<2)) return 8;
    if (gamePid && (!live_window || capture_live_path || replay || handoff)) return 8;
    if (handoff) {
        if (live_window || (replay && strcmp(replay,"18")!=0) || capture_live_path) return 8;
        if (!replay) replay="0";
        capture_live_path="";
    }
    ComPtr<ID3DBlob> vs_blob, ps_blob;
    if (transitions || compile_shaders || test_pso || preview_path || live_window || capture_live_path) {
        wchar_t exe_path[MAX_PATH]{};
        wchar_t hlsl_path[MAX_PATH]{L"shaders\\em2dx_pbr_toon.hlsl"};
        DWORD n = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            wchar_t* slash = wcsrchr(exe_path, L'\\');
            if (slash) {
                slash[1] = L'\0';
                wchar_t cand[MAX_PATH]{};
                swprintf_s(cand, L"%sshaders\\em2dx_pbr_toon.hlsl", exe_path);
                if (GetFileAttributesW(cand) != INVALID_FILE_ATTRIBUTES) {
                    wcscpy_s(hlsl_path, cand);
                }
            }
        }
        if (GetFileAttributesW(hlsl_path) == INVALID_FILE_ATTRIBUTES) {
            wcscpy_s(hlsl_path, L"d:\\Repos\\em2++\\shaders\\em2dx_pbr_toon.hlsl");
        }
        if (!compile_shader(hlsl_path, "VSMain", "vs_5_0", vs_blob) ||
            !compile_shader(hlsl_path, "PSMain", "ps_5_0", ps_blob)) {
            return 3;
        }
        if (transitions) return test_transitions(vs_blob.Get(),ps_blob.Get(),argc==3?argv[2]:nullptr);
        if (probe_only && !test_pso && !preview_path && !consume_shm && !live_window && !capture_live_path) return 0;
    }

    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    if (!init_d3d12_device(device, queue)) {
        fprintf(stderr, "em2dx_render64: D3D12 init failed.\n");
        return 1;
    }

    if (test_pso || preview_path) {
        DXGI_FORMAT fmt = preview_path ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT;
        ComPtr<ID3D12RootSignature> rs;
        ComPtr<ID3D12PipelineState> pso;
        if (!create_pbr_toon_pso(device.Get(), vs_blob.Get(), ps_blob.Get(), fmt, rs, pso)) {
            fprintf(stderr, "em2dx_render64: PBR/Toon PSO creation failed.\n");
            return 4;
        }
        printf("em2dx_render64: PBR/Toon PSO + 16x AF RootSignature created OK.\n");
        if (preview_path) {
            if (!render_preview_frame(device.Get(), queue.Get(), rs.Get(), pso.Get(), preview_path)) {
                return 5;
            }
        }
    }

    em2dx::render_ipc::ShmTransport shm;
    if (replayFrames>1 && !replay) return 8;
    if (fieldTrial && (!replay || replayFrames<110 || (replayFrames-30)%80)) return 8;
    if (replay && (!capture_live_path || live_window)) return 8;
    using em2dx::render_ipc::sessionName;
    if (!shm.create_or_open(replay?L"Local\\EM2DX_ReplayScene":sessionName(em2dx::render_ipc::kShmName,gamePid).c_str())) {
        fprintf(stderr, "em2dx_render64: ShmTransport open failed.\n");
        return 2;
    }

    printf("em2dx_render64: D3D12 + SHM IPC ready (magic=0x%08X v%u, channel=%u, max_views=%u, ring=%u).\n",
           em2dx::render_ipc::kMagic, em2dx::render_ipc::kVersion, em2dx::render_ipc::kChannelVersion,
           em2dx::render_ipc::kMaxViews, em2dx::render_ipc::kRingSlots);

    if (live_window || capture_live_path) {
        em2dx::render_ipc::AssetArenaHandle arena;
        if (!arena.open_or_create(replay?L"Local\\EM2DX_ReplayMesh":sessionName(em2dx::render_ipc::kAssetArenaName,gamePid).c_str(),!replay && gamePid)) {
            fprintf(stderr, "em2dx_render64: AssetArenaHandle open failed.\n");
            return 6;
        }
        em2dx::render_ipc::TexArenaHandle tex_arena;
        if (!tex_arena.open_or_create(replay?L"Local\\EM2DX_ReplayTex":sessionName(em2dx::render_ipc::kTexArenaName,gamePid).c_str(),!replay && gamePid)) {
            fprintf(stderr, "em2dx_render64: TexArenaHandle open failed (continuing with default white).\n");
        }
        em2dx::render64::LiveRenderer renderer;
        if (live_window || (replay && replayTextures)) renderer.load_texture_filter();
        if (!renderer.init(device.Get(), queue.Get(), vs_blob.Get(), ps_blob.Get(), DXGI_FORMAT_R8G8B8A8_UNORM)) {
            fprintf(stderr, "em2dx_render64: LiveRenderer init failed.\n");
            return 7;
        }
        if (capture_live_path) {
            if (replay) {
                renderer.set_replay_mode(unsigned(strtoul(replay,nullptr,10)));
                renderer.set_capture_relief_age(reliefAge,streamReplay);
            }
            if (handoff) {
                // Private replay maps only. Leave raw depth for the D3D9On12
                // composite test, which applies the shared-plane allowance.
                auto* ch=shm.channel();
                auto& slot=ch->slots[0];
                // Keep uploads resident across successive private replay submissions.
                // The writer waits for readback before touching the next pose.
                for (unsigned frame=0;frame<replayFrames;++frame) {
                    if (replayFrames>1 && std::getchar()!='F') return 8;
                    if (ch->latest_frame_slot || slot.state!=2 || slot.header.game_hwnd ||
                        slot.header.request || slot.header.width!=2560 || slot.header.height!=1440 ||
                        slot.header.magic!=em2dx::render_ipc::kMagic || slot.header.version!=em2dx::render_ipc::kVersion ||
                        !slot.header.draw_count || slot.header.draw_count>em2dx::render_ipc::kMaxDrawCommands) return 8;
                    renderer.poll_shm_frame(shm);
                    em2dx::render64::LiveRenderer::ReplayProfile timing{};
                    timing.save=true;
                    if (!renderer.capture_bmp(shm,arena,tex_arena,nullptr,2560,1440,false,
                        profileHandoff?&timing:nullptr)) return 8;
                    if (profileHandoff) {
                        const auto& t=timing.gpu;
                        printf("FIELD_PROFILE %u %u %llu %.6f %.6f %.6f\n",frame,timing.fieldCalls,
                            timing.fieldTriangles,timing.parts[1],t[1],t[0]+t[1]+t[2]+t[3]+t[4]);
                    }
                    if (replayFrames>1) {
                        using Channel=em2dx::render_ipc::SharedChannel;
                        printf("HANDOFF %u %zu %zu\n",frame,offsetof(Channel,rgba),offsetof(Channel,depth));
                        fflush(stdout);
                    }
                }
                return 0;
            }
            for (unsigned j=0;j<replayFrames;++j) {
                em2dx::render64::LiveRenderer::ReplayProfile timing{};
                timing.save=j+1==replayFrames;
                timing.countSurfaces=surfaceStats && timing.save;
                timing.rebuildField=fieldTrial;
                const auto block=j<30?0:((j-30)/20)%4;
                timing.wholeField=fieldTrial && (block==1 || block==2);
                if (!renderer.capture_bmp(shm, arena, tex_arena, capture_live_path,
                    replay?2560:kWidth, replay?1440:kHeight, wireframe,(replayFrames>1 || (replay && surfaceStats))?&timing:nullptr)) {
                    fprintf(stderr, "em2dx_render64: --capture-live failed.\n");
                    return 8;
                }
                if (replayFrames>1) {
                    if (fieldTrial) printf("FIELD_TRIAL %u %d %u %llu\n",j,int(timing.wholeField),
                        timing.fieldCalls,timing.fieldTriangles);
                    const auto& a=timing.parts;
                    printf("REPLAY_PARTS %u %.6f %.6f %.6f %.6f %.6f %.6f\n",j,a[0],a[1],a[2],a[3],a[4],a[5]);
                    const auto& v=timing.gpu;
                    printf("REPLAY_GPU %u %.6f %.6f %.6f %.6f %.6f %.6f\n",j,v[0],v[1],v[2],v[3],v[4],v[5]);
                }
            }
            if (!live_window) return 0;
        }
        if (live_window) {
            return renderer.run_window(shm, arena, tex_arena, kWidth, kHeight, wireframe, gamePid);
        }
    }

    if (consume_shm) {
        return run_consume_shm(shm, max_frames, timeout_ms, poll_ms);
    }
    return 0;
}
