#include "../src/fixes/scenery_guard.hpp"

int main() {
    em2dx::scene::SceneryGuard guard;
    constexpr unsigned wall=0x1995d990, floor=wall+16;
    if (guard.blocked(wall,1)) return 1;
    guard.reject(wall,1);
    if (!guard.blocked(wall,1) || guard.blocked(floor,1)) return 2;
    for (unsigned i=0;i<8192;++i) guard.reject(i*16,1);
    if (!guard.blocked(wall,1) || guard.blocked(wall,2)) return 3;
    guard.reject(floor,2);
    if (!guard.blocked(floor,2) || guard.blocked(wall,2)) return 4;
    using Writes=em2dx::scene::StreamWrites;
    static Writes writes;
    Writes::Ticket a,b;
    if (a.current(writes)) return 5;
    a.track(writes,11);
    a.track(writes,23);
    b.track(writes,12);
    writes.write(23);
    if (a.current(writes) || !b.current(writes)) return 6;
    writes.write(12+Writes::stripes);
    if (b.current(writes)) return 7;
    Writes::Ticket overflow;
    for (unsigned i=1;i<=6;++i) overflow.track(writes,i);
    if (overflow.current(writes)) return 8;
}
