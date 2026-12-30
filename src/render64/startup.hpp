#pragma once
#include <windows.h>

namespace em2dx::render64 {

// No command lists have been submitted yet. Only a resource shortage on
// an otherwise usable device merits another attempt with the same inputs.
inline bool transient_startup_error(HRESULT hr) {
    return hr==E_OUTOFMEMORY || hr==HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY) ||
        hr==HRESULT_FROM_WIN32(ERROR_COMMITMENT_LIMIT) ||
        hr==HRESULT_FROM_WIN32(ERROR_NO_SYSTEM_RESOURCES) ||
        hr==HRESULT_FROM_WIN32(ERROR_RETRY);
}

template<class Start,class Release,class Status,class Pause>
bool start_renderer(Start start,Release release,Status status,Pause pause) {
    for (unsigned attempt=0;;++attempt) {
        const HRESULT result=start();
        if (SUCCEEDED(result)) return true;
        release();
        if (attempt || !transient_startup_error(result) || FAILED(status())) return false;
        pause();
        if (FAILED(status())) return false;
    }
}

} // namespace em2dx::render64
