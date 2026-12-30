#pragma once
#if defined(EM2DX_ALLY_TEST) || defined(EM2DX_NET_TEST) || defined(EM2DX_TRAVEL_TEST)
#include <windows.h>
namespace em2dx {
// A failed delete can stall in the file system for tens of milliseconds.
// Only request a write when the test runner actually submitted a command.
inline bool takeTestFlag(const wchar_t* name) {
    return GetFileAttributesW(name)!=INVALID_FILE_ATTRIBUTES && DeleteFileW(name)!=FALSE;
}
}
#endif
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_TRAVEL_TEST) && defined(EM2DX_NET_TEST)
#include <windows.h>
namespace em2dx {
inline bool twinTest() {
    static const bool twin=[] {
        wchar_t value[8]{};
        return GetEnvironmentVariableW(L"EM2DX_QA_TWIN",value,8)==1 && value[0]==L'1';
    }();
    return twin;
}
}
#else
namespace em2dx {inline constexpr bool twinTest(){return false;}}
#endif
