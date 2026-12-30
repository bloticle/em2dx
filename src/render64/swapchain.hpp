#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <windows.h>
#include <cstdint>
#include <vector>

namespace em2dx::render64 {

// Flip-model DXGI swapchain (DXGI_SWAP_EFFECT_FLIP_DISCARD) for live HWND presentation.
class FlipSwapChain {
public:
    FlipSwapChain() = default;
    ~FlipSwapChain();

    FlipSwapChain(const FlipSwapChain&) = delete;
    FlipSwapChain& operator=(const FlipSwapChain&) = delete;

    bool init(ID3D12Device* device, ID3D12CommandQueue* queue, HWND hwnd,
              UINT width, UINT height, UINT buffer_count = 3,
              DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM);
    bool resize(UINT width, UINT height);
    HRESULT present(UINT sync_interval = 0);
    void shutdown();

    bool is_valid() const { return swapchain_ != nullptr; }
    bool tearing_supported() const { return tearing_supported_; }

    UINT width() const { return width_; }
    UINT height() const { return height_; }
    UINT buffer_count() const { return buffer_count_; }
    DXGI_FORMAT format() const { return format_; }

    IDXGISwapChain4* swapchain() const { return swapchain_.Get(); }
    UINT current_back_buffer_index() const;
    ID3D12Resource* current_back_buffer() const;
    D3D12_CPU_DESCRIPTOR_HANDLE current_rtv() const;
    ID3D12Resource* back_buffer(UINT index) const;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv(UINT index) const;

private:
    bool create_rtvs();
    void release_back_buffers();

    ID3D12Device* device_ = nullptr; // Non-owning
    Microsoft::WRL::ComPtr<IDXGISwapChain4> swapchain_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> back_buffers_;

    UINT rtv_stride_ = 0;
    UINT width_ = 0;
    UINT height_ = 0;
    UINT buffer_count_ = 0;
    DXGI_FORMAT format_ = DXGI_FORMAT_R8G8B8A8_UNORM;
    UINT swapchain_flags_ = 0;
    bool tearing_supported_ = false;
};

} // namespace em2dx::render64
