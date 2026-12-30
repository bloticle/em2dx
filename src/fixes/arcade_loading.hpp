#pragma once
#include <atomic>
#include <cstdint>

namespace em2dx::arcade {
// Present can run on a different thread. Never read the mutable replay
// state there, and never strand the display if a checkpoint load fails.
inline std::atomic<uint64_t> loadingUntil{};
}

namespace em2dx::guest_loading {
// Distinct from the arcade's return card. One deadline spans local save
// initialization, host travel, and the first confirmed host snapshot.
inline std::atomic<uint64_t> until{};
inline void begin(uint64_t now) { until.store(now+180000); }
inline void end() { until.store(0); }
inline bool filmReady(uint64_t local,uint64_t remote,unsigned shot,unsigned hostShot,
                      unsigned ms,unsigned hostMs,uint64_t age) {
    return local && local==remote && shot==hostShot && age<=250 &&
        (ms>hostMs?ms-hostMs:hostMs-ms)<=150;
}
}
