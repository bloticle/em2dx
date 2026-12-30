#include "render64/startup.hpp"
#include <dxgi.h>
#include <cassert>

int main() {
    using em2dx::render64::start_renderer;
    auto check=[](HRESULT first,HRESULT second,int removedAt,int attempts,int pauses,bool success) {
        unsigned live=0;
        int starts=0,releases=0,checks=0,sleeps=0;
        bool ready=start_renderer([&] {
            assert(!live);
            live=1;
            return ++starts==1 ? first : second;
        },[&] {
            assert(live);
            live=0;
            ++releases;
        },[&] {
            return ++checks==removedAt ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
        },[&] {
            assert(!live && starts==1);
            ++sleeps;
        });
        assert(ready==success && starts==attempts && pauses==sleeps);
        assert(live==unsigned(success) && releases==starts-int(success));
    };
    check(S_OK,E_FAIL,0,1,0,true);
    check(E_OUTOFMEMORY,S_OK,0,2,1,true);
    check(HRESULT_FROM_WIN32(ERROR_COMMITMENT_LIMIT),E_OUTOFMEMORY,0,2,1,false);
    check(HRESULT_FROM_WIN32(ERROR_NO_SYSTEM_RESOURCES),E_INVALIDARG,0,2,1,false);
    check(E_OUTOFMEMORY,S_OK,1,1,0,false);
    check(E_OUTOFMEMORY,S_OK,2,1,1,false);
    check(DXGI_ERROR_DEVICE_RESET,S_OK,0,1,0,false);
    check(E_FAIL,S_OK,0,1,0,false);
    check(E_INVALIDARG,S_OK,0,1,0,false);
}
