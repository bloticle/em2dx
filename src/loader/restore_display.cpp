#include "../ui/display_options.hpp"
#include <cstdio>

int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || (wcscmp(argv[1],L"--check") && wcscmp(argv[1],L"--restore"))) {
        puts("Use Restore-Display.ps1 in the update folder.");
        return 1;
    }
    using D=em2dx::ui::DisplayOptions;
    D display;
    display.detect();
    display.open(argv[2]);
    if(!display.hasPrevious) {
        puts("No matching previous display settings. Check the launcher settings and monitors.");
        return 2;
    }
    display.pending=display.previous;
    const auto& v=display.pending;
    auto size=v[D::mode]==2 ? display.selected().desktop : display.size();
    constexpr const char* modes[]={"Windowed","Fullscreen","Borderless"};
    printf("Previous display %u, %s, %ux%u, AA %u, dynamic shadows %u, ground shadows %u\n",
           v[D::adapter]+1,modes[v[D::mode]],size.w,size.h,v[D::aa],v[D::dynamic],v[D::ground]);
    if(!wcscmp(argv[1],L"--check")) return 0;
    // The receipt only matches the outgoing launcher values. Restoring
    // invalidates it without needing a second write to the mod config.
    if(!display.commit([] {return true;})) {
        puts("Restore failed. Check for a changed display, locked settings or a recovery backup.");
        return 3;
    }
    puts("Restored the previous display settings.");
    return 0;
}
