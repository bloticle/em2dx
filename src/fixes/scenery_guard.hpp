#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace em2dx::scene {
// Vertex buffer IDs are monotonic. Stripes bound storage even across long
// play sessions. Collisions can only cause an extra reference draw.
struct StreamWrites {
    static constexpr unsigned stripes=16384;
    std::atomic<uint64_t> revisions[stripes]{};
    void write(uint32_t id) {
        revisions[id%stripes].fetch_add(1,std::memory_order_relaxed);
    }
    struct Ticket {
        uint32_t ids[5]{};
        uint64_t stamps[5]{};
        unsigned count{};
        void track(const StreamWrites& writes,uint32_t id) {
            if (count>=5 || !id) { count=6; return; }
            ids[count]=id;
            stamps[count++]=writes.revisions[id%stripes].load(std::memory_order_relaxed);
        }
        bool current(const StreamWrites& writes) const {
            if (!count || count>5) return false;
            for (unsigned i=0;i<count;++i)
                if (stamps[i]!=writes.revisions[ids[i]%stripes].load(std::memory_order_relaxed)) return false;
            return true;
        }
    };
};

// Independent of the draw cache, so eviction can't re-enable a bad object.
// A bit collision only sends one more object through the original renderer.
class SceneryGuard {
    std::array<uint64_t, 4096> blocked_{};
    uint32_t generation_{};
    static constexpr uint32_t index(uint32_t id) {
        return (id * 2654435761u) >> 14;
    }
public:
    bool blocked(uint32_t id, uint32_t generation) const {
        const auto bit=index(id);
        return generation==generation_ && (blocked_[bit/64] & (uint64_t{1} << (bit%64)));
    }
    void reject(uint32_t id, uint32_t generation) {
        if (generation!=generation_) {
            blocked_.fill(0);
            generation_=generation;
        }
        const auto bit=index(id);
        blocked_[bit/64] |= uint64_t{1} << (bit%64);
    }
};
}
