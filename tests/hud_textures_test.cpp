// CPU harness driven by tools/check_hud_textures.py. No window or device.
#include "../src/ui/hud_textures.hpp"
#include <cstdio>
#include <fcntl.h>
#include <io.h>

int main() {
    using namespace em2dx::hud;
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
    constexpr int pitch=256+16,dstPitch=4*target+32;
    uint8_t pad[16*pitch]{};
    for (unsigned y=0;y<16;++y)
        if (std::fread(pad+y*pitch,1,256,stdin)!=256) return 1;
    const auto id=identify(pad,pitch);
    if (identify(pad,255)!=Icon::Unknown || identify(nullptr,pitch)!=Icon::Unknown) return 2;
    if (std::putchar(int(id))==EOF) return 3;
    if (id==Icon::Unknown) return 0;
    pad[15*pitch+255]^=1;
    if (identify(pad,pitch)!=Icon::Unknown) return 4;
    pad[15*pitch+255]^=1;
    Tile tile;
    tile.decode(pad,pitch);
    if (std::fwrite(tile.pixels,1,sizeof(tile.pixels),stdout)!=sizeof(tile.pixels)) return 5;
    static uint8_t dst[target*dstPitch];
    std::memset(dst,0xf7,sizeof(dst));
    tile.reconstruct(dst,dstPitch);
    for (int y=0;y<target;++y) {
        if (std::fwrite(dst+y*dstPitch,1,4*target,stdout)!=4*target) return 6;
        for (int col=4*target;col<dstPitch;++col)
            if (dst[y*dstPitch+col]!=0xf7) return 7;
    }
    return 0;
}
