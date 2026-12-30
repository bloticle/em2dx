#include "swapchain.hpp"
#include <cstdio>

namespace em2dx::render64 {

FlipSwapChain::~FlipSwapChain() {
    shutdown();
}

bool FlipSwapChain::init(ID3D12Device* device, ID3D12CommandQueue* queue, HWND hwnd,
                         UINT width, UINT height, UINT buffer_count, DXGI_FORMAT format) {
    shutdown();
    if (!device || !queue || !hwnd || width == 0 || height == 0 || buffer_count < 2) {
        return false;
    }

    device_ = device;
    width_ = width;
    height_ = height;
    buffer_count_ = buffer_count;
    format_ = format;

    Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        shutdown();
        return false;
    }

    BOOL allow_tearing = FALSE;
    if (SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                &allow_tearing, sizeof(allow_tearing)))) {
        tearing_supported_ = (allow_tearing == TRUE);
    } else {
        tearing_supported_ = false;
    }

    swapchain_flags_ = tearing_supported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    DXGI_SWAP_CHAIN_DESC1 sc_desc{};
    sc_desc.Width = width_;
    sc_desc.Height = height_;
    sc_desc.Format = format_;
    sc_desc.Stereo = FALSE;
    sc_desc.SampleDesc.Count = 1;
    sc_desc.SampleDesc.Quality = 0;
    sc_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc_desc.BufferCount = buffer_count_;
    sc_desc.Scaling = DXGI_SCALING_STRETCH;
    sc_desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sc_desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
    sc_desc.Flags = swapchain_flags_;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> sc1;
    HRESULT hr = factory->CreateSwapChainForHwnd(queue, hwnd, &sc_desc, nullptr, nullptr, &sc1);
    if (FAILED(hr)) {
        fprintf(stderr, "em2dx_render64: CreateSwapChainForHwnd failed (hr=0x%08lX)\n",
                static_cast<unsigned long>(hr));
        shutdown();
        return false;
    }

    // Disable legacy Alt+Enter fullscreen transition so caller controls window mode.
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    if (FAILED(sc1.As(&swapchain_))) {
        shutdown();
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap_desc.NumDescriptors = buffer_count_;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&rtv_heap_)))) {
        shutdown();
        return false;
    }

    rtv_stride_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    back_buffers_.resize(buffer_count_);

    if (!create_rtvs()) {
        shutdown();
        return false;
    }

    return true;
}

bool FlipSwapChain::resize(UINT width, UINT height) {
    if (!swapchain_ || !device_ || width == 0 || height == 0) {
        return false;
    }
    if (width == width_ && height == height_) {
        return true;
    }

    release_back_buffers();

    HRESULT hr = swapchain_->ResizeBuffers(buffer_count_, width, height, format_, swapchain_flags_);
    if (FAILED(hr)) {
        fprintf(stderr, "em2dx_render64: ResizeBuffers(%ux%u) failed (hr=0x%08lX)\n",
                width, height, static_cast<unsigned long>(hr));
        return false;
    }

    width_ = width;
    height_ = height;
    return create_rtvs();
}

HRESULT FlipSwapChain::present(UINT sync_interval) {
    if (!swapchain_) {
        return E_FAIL;
    }
    UINT flags = (sync_interval == 0 && tearing_supported_) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    return swapchain_->Present(sync_interval, flags);
}

void FlipSwapChain::shutdown() {
    release_back_buffers();
    back_buffers_.clear();
    rtv_heap_.Reset();
    swapchain_.Reset();
    device_ = nullptr;
    rtv_stride_ = 0;
    width_ = 0;
    height_ = 0;
    buffer_count_ = 0;
    swapchain_flags_ = 0;
    tearing_supported_ = false;
}

UINT FlipSwapChain::current_back_buffer_index() const {
    return swapchain_ ? swapchain_->GetCurrentBackBufferIndex() : 0;
}

ID3D12Resource* FlipSwapChain::current_back_buffer() const {
    return back_buffer(current_back_buffer_index());
}

D3D12_CPU_DESCRIPTOR_HANDLE FlipSwapChain::current_rtv() const {
    return rtv(current_back_buffer_index());
}

ID3D12Resource* FlipSwapChain::back_buffer(UINT index) const {
    if (index >= back_buffers_.size()) return nullptr;
    return back_buffers_[index].Get();
}

D3D12_CPU_DESCRIPTOR_HANDLE FlipSwapChain::rtv(UINT index) const {
    D3D12_CPU_DESCRIPTOR_HANDLE h{};
    if (!rtv_heap_ || index >= buffer_count_) return h;
    h = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    h.ptr += static_cast<SIZE_T>(index) * rtv_stride_;
    return h;
}

bool FlipSwapChain::create_rtvs() {
    if (!swapchain_ || !device_ || !rtv_heap_) return false;
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < buffer_count_; ++i) {
        if (FAILED(swapchain_->GetBuffer(i, IID_PPV_ARGS(&back_buffers_[i])))) {
            return false;
        }
        device_->CreateRenderTargetView(back_buffers_[i].Get(), nullptr, handle);
        handle.ptr += rtv_stride_;
    }
    return true;
}

void FlipSwapChain::release_back_buffers() {
    for (auto& bb : back_buffers_) {
        bb.Reset();
    }
}

} // namespace em2dx::render64
