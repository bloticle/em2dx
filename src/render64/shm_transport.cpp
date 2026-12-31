#include <string>
#include "shm_transport.hpp"
#include "completion_wait.hpp"

namespace em2dx::render_ipc {

ShmTransport::~ShmTransport() {
    close();
}

bool ShmTransport::create_or_open(const wchar_t* name) {
    close();
    DWORD size = static_cast<DWORD>(sizeof(SharedChannel));
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name);
    if (!mapping_) return false;
    bool created = (GetLastError() != ERROR_ALREADY_EXISTS);

    void* view = MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, size);
    if (!view) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
        return false;
    }

    channel_ = static_cast<SharedChannel*>(view);
    if (created) {
        channel_->magic = kMagic;
        channel_->version = kChannelVersion;
        channel_->latest_frame_slot = 0;
        channel_->produced_frames = 0;
        channel_->consumed_frames = 0;
        for (uint32_t i = 0; i < kRingSlots; ++i) {
            channel_->slots[i].state = 0;
        }
    } else if (channel_->magic != kMagic || channel_->version != kChannelVersion) {
        close();
        return false;
    }
    requested_ = CreateEventW(nullptr,FALSE,FALSE,(std::wstring(name)+L"_submit").c_str());
    ready_ = CreateEventW(nullptr,FALSE,FALSE,(std::wstring(name)+L"_return").c_str());
    if (!requested_ || !ready_) { close(); return false; }
    return true;
}

void ShmTransport::close() {
    if (requested_) CloseHandle(requested_);
    if (ready_) CloseHandle(ready_);
    requested_ = ready_ = nullptr;
    if (channel_) {
        UnmapViewOfFile(channel_);
        channel_ = nullptr;
    }
    if (mapping_) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
}

void ShmTransport::respond(uint32_t request, bool success) {
    InterlockedExchange(&channel_->render_ok,success ? 1 : 0);
    InterlockedExchange(&channel_->completed,LONG(request));
    SetEvent(ready_);
}

static Completion replyStatus(SharedChannel* channel,uint32_t request) {
    if (InterlockedCompareExchange(&channel->completed,0,0)!=LONG(request))
        return Completion::Pending;
    return InterlockedCompareExchange(&channel->render_ok,0,0)?Completion::Ready:Completion::Failed;
}

// Completion is authoritative. A timeout is recoverable even if the
// producer publishes between the wait and the caller handling its result.
ShmTransport::Reply ShmTransport::await_frame(uint32_t request,bool first) const {
    if (!channel_ || !ready_ || !request) return Reply::Failed;
    const auto check=[&] { return replyStatus(channel_,request); };
    // Initial resource creation can take much longer than a normal frame.
    auto result=wait_completion(ready_,80,check);
    if(result==Completion::Pending && (first || live()))
        result=wait_completion(ready_,first?1920:120,check);
    if (result==Completion::Pending) return Reply::Late;
    return result==Completion::Ready?Reply::Ready:Reply::Failed;
}

bool ShmTransport::await_response(uint32_t request, DWORD timeout_ms) const {
    if (!channel_ || !ready_ || !request) return false;
    return wait_completion(ready_,timeout_ms,[&] {
        return replyStatus(channel_,request);
    })==Completion::Ready;
}

SharedSlot* ShmTransport::begin_write(uint32_t slot_idx) {
    if (!channel_ || slot_idx >= kRingSlots) return nullptr;
    SharedSlot& slot = channel_->slots[slot_idx];
    auto* state = reinterpret_cast<volatile LONG*>(&slot.state);
    if (InterlockedCompareExchange(state, 1, 0) != 0 &&
        InterlockedCompareExchange(state, 1, 2) != 2) return nullptr;
    slot.fluidTag=slot.fluidCount=slot.fluidBase=0;
    return &slot;
}

void ShmTransport::end_write(uint32_t slot_idx) {
    if (!channel_ || slot_idx >= kRingSlots) return;
    SharedSlot& slot = channel_->slots[slot_idx];
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&slot.state), 2);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&channel_->latest_frame_slot), static_cast<LONG>(slot_idx));
    InterlockedIncrement64(reinterpret_cast<volatile LONG64*>(&channel_->produced_frames));
}

SharedSlot* ShmTransport::begin_read(uint32_t& out_slot_idx) {
    if (!channel_) return nullptr;
    uint32_t idx = static_cast<uint32_t>(
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&channel_->latest_frame_slot), 0, 0));
    if (idx >= kRingSlots) return nullptr;
    SharedSlot& slot = channel_->slots[idx];
    if (InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&slot.state), 3, 2) == 2) {
        out_slot_idx = idx;
        return &slot;
    }
    return nullptr;
}

void ShmTransport::end_read(uint32_t slot_idx) {
    if (!channel_ || slot_idx >= kRingSlots) return;
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&channel_->slots[slot_idx].state), 0);
    InterlockedIncrement64(reinterpret_cast<volatile LONG64*>(&channel_->consumed_frames));
}

} // namespace em2dx::render_ipc
