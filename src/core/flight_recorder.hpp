#pragma once
#include <cstdint>

namespace em2dx {

struct FrameEvent {
    uint64_t tick;
    uint32_t frame_index;
    char tag[32];
    char detail[96];
    float f0, f1, f2, f3;
};

class FlightRecorder {
public:
    static constexpr uint32_t kCapacity = 256;

    static FlightRecorder& instance();

    void install_exception_handler();
    void record(uint32_t frame_index, const char* tag, const char* detail,
                float f0 = 0.0f, float f1 = 0.0f, float f2 = 0.0f, float f3 = 0.0f);
    void dump_to_file(const wchar_t* path) const;

private:
    FlightRecorder() = default;
    FrameEvent events_[kCapacity]{};
    volatile long write_idx_ = 0;
};

void log_line(const char* fmt, ...);

// Defer this thread's per-line flush until a short frame report is complete.
class FrameReport {
public:
    FrameReport();
    ~FrameReport();
    FrameReport(const FrameReport&) = delete;
    FrameReport& operator=(const FrameReport&) = delete;
};

} // namespace em2dx
