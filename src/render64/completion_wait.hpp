#pragma once
#include <windows.h>
#include <d3d12.h>
#include <cstdint>

namespace em2dx::render_ipc {

enum class Completion { Pending, Ready, Failed };

// Auto-reset events are only notifications. An old registration can wake a
// new waiter, and a publisher commits its result before calling SetEvent.
template<class Check>
Completion wait_completion(HANDLE event,DWORD budget,Check check) {
    const auto initial=check();
    if (initial!=Completion::Pending || !budget) return initial;
    LARGE_INTEGER frequency,start,now;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    DWORD remaining=budget;
    for (;;) {
        const DWORD wake=WaitForSingleObject(event,remaining);
        const auto state=check();
        if (state!=Completion::Pending || wake==WAIT_TIMEOUT) return state;
        if (wake!=WAIT_OBJECT_0) return Completion::Failed;
        QueryPerformanceCounter(&now);
        const auto elapsed=(now.QuadPart-start.QuadPart)*1000/frequency.QuadPart;
        if (elapsed>=budget) return Completion::Pending;
        remaining=budget-DWORD(elapsed);
    }
}

inline Completion fence_state(UINT64 completed,UINT64 target) {
    // D3D12 reports UINT64_MAX on device removal.
    if (completed==UINT64_MAX) return Completion::Failed;
    return completed>=target?Completion::Ready:Completion::Pending;
}

inline Completion await_fence(ID3D12Fence* fence,HANDLE event,UINT64 target,DWORD budget) {
    const auto check=[&]{return fence_state(fence->GetCompletedValue(),target);};
    const auto state=check();
    if (state!=Completion::Pending || !budget) return state;
    if (FAILED(fence->SetEventOnCompletion(target,event))) return Completion::Failed;
    return wait_completion(event,budget,check);
}

} // namespace em2dx::render_ipc
