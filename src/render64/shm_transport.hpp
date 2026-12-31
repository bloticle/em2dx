#pragma once
#include "render_ipc.hpp"
#include <windows.h>
#include <cstdint>
#include <string>

namespace em2dx::render_ipc {

// A helper that outlives its game must not lend its allocation cursors,
// response events or draw IDs to the next producer.
inline std::wstring sessionName(const wchar_t* base,DWORD pid) {
    if (!pid) return base;
    return std::wstring(base)+L"_"+std::to_wstring(pid);
}

constexpr wchar_t kShmName[] = L"Local\\EM2DX_SceneIPC_v13";

// The command header stays v36. Only the transport stride and return offsets change.
constexpr uint32_t kChannelVersion = 37;
constexpr uint32_t kScreenPixels = 2560u*1440u;
constexpr bool screen_fits(uint32_t width,uint32_t height) {
    return width && height && width<=16384 && height<=16384 &&
           uint64_t(width)*height<=kScreenPixels;
}
static_assert(screen_fits(2560,1440) && !screen_fits(2560,1441));
static_assert(!screen_fits(0,1440) && !screen_fits(0xffffffffu,0xffffffffu));

// Optional per-frame extension in the otherwise unused tail of the draw
// array. Never overlap a command or reduce the maximum scene capacity.
constexpr uint32_t kFluidTag=0x31584c46, kMaxFluids=96, kFluidBase=kMaxDrawCommands-4;
// brush selects 0 = pipe, 1 = paint or thinner, 2 = remote discharge.
struct FluidSource {
    float a[3],radius,b[3],gain,rgb[3],brush;
};
static_assert(sizeof(FluidSource)==48 && kMaxFluids*sizeof(FluidSource)<=4*sizeof(SceneDrawCmd));

struct alignas(16) SharedSlot {
    volatile uint32_t state = 0; // 0 = empty/free, 1 = writing, 2 = ready, 3 = reading
    uint32_t fluidTag{},fluidCount{},fluidBase{};
    SceneSnapshotHeader header{};
    SceneDrawCmd draws[kMaxDrawCommands];
    uint32_t shadow[kScreenPixels];
};

static_assert(offsetof(SharedSlot,header)==16);
static_assert(sizeof(SharedSlot)==512+4096*1152+4*kScreenPixels);
struct alignas(16) SharedChannel {
    uint32_t magic = kMagic;
    uint32_t version = kChannelVersion;
    volatile uint32_t latest_frame_slot = 0;
    // Reuses alignment padding. Only the matching opaque reply may publish
    // extra depth for procedural geometry absent from the retail prepass.
    volatile LONG ink_depth_request = 0;
    volatile uint64_t produced_frames = 0;
    volatile uint64_t consumed_frames = 0;
    SharedSlot slots[kRingSlots];
    // Single outstanding same-frame return, never sampled after a timeout.
    volatile LONG helper_tick, completed, observer_tick, render_ok;
    volatile LONG world_lighting;
    volatile LONG gpu_serial, gpu_reply;
    static constexpr uint32_t max_pixels = 3840*2160;
    SketchTile sketches[kSketchLimit]{};
    RECT color_region{}; // Exclusive bounds published before completed.
    uint32_t rgba[max_pixels];
    // Effect-only requests have no returned depth. Reuse that plane for
    // the companion layer, with independent bounds and no extra mapping.
    RECT companion_region{};
    union {
        float depth[max_pixels];
        uint32_t companion[max_pixels];
    };
};

// The offline replay tool provisions a 160 MiB scene mapping.
static_assert(offsetof(SharedChannel,produced_frames)==16);
static_assert(sizeof(SharedChannel)<=160u*1024*1024);

class ShmTransport {
public:
    ShmTransport() = default;
    ~ShmTransport();

    ShmTransport(const ShmTransport&) = delete;
    ShmTransport& operator=(const ShmTransport&) = delete;

    bool create_or_open(const wchar_t* name = kShmName);
    void close();

    bool is_open() const { return channel_ != nullptr; }
    bool live() const {
        if (!channel_) return false;
        const DWORD tick=DWORD(channel_->helper_tick);
        return tick && GetTickCount()-tick<=500;
    }
    bool wants_scene() const {
        if (!channel_) return false;
        const DWORD tick=DWORD(channel_->observer_tick);
        return live() || (tick && GetTickCount()-tick<=500);
    }
    void observe() { InterlockedExchange(&channel_->observer_tick,LONG(GetTickCount())); }
    HANDLE requested() const { return requested_; }
    HANDLE ready() const { return ready_; }
    SharedChannel* channel() const { return channel_; }

    // Late work may signal ready after a newer submission. Only consume
    // the image and status published for the requested sequence.
    enum class Reply { Ready, Late, Failed };
    Reply await_frame(uint32_t request,bool first) const;
    bool await_response(uint32_t request, DWORD timeout_ms) const;
    void respond(uint32_t request, bool success);

    // Producer (x86 game): acquire a writable slot, then publish.
    SharedSlot* begin_write(uint32_t slot_idx);
    void end_write(uint32_t slot_idx);

    // Consumer (x64 renderer): acquire latest ready slot, then release.
    SharedSlot* begin_read(uint32_t& out_slot_idx);
    void end_read(uint32_t slot_idx);

private:
    HANDLE requested_ = nullptr, ready_ = nullptr;
    HANDLE mapping_ = nullptr;
    SharedChannel* channel_ = nullptr;
};

} // namespace em2dx::render_ipc
