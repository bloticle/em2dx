#include "flight_recorder.hpp"
#include <windows.h>
#include <dbghelp.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace em2dx {

namespace {

SRWLOCK g_log_lock=SRWLOCK_INIT;
FILE* logFile=nullptr;
char logBuf[65536];
ULONGLONG nextLogFlush=0;
bool logExitRegistered=false;
thread_local unsigned reportDepth=0;
void flushLocked() {
    if (logFile && (fflush(logFile) || ferror(logFile))) {
        fclose(logFile);
        logFile=nullptr;
    }
    nextLogFlush=GetTickCount64()+2000;
}
void flushAtExit() {
    AcquireSRWLockExclusive(&g_log_lock);
    flushLocked();
    ReleaseSRWLockExclusive(&g_log_lock);
}
LPTOP_LEVEL_EXCEPTION_FILTER g_prev_filter = nullptr;

void write_minidump(EXCEPTION_POINTERS* ep, const wchar_t* path) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION info{};
    info.ThreadId = GetCurrentThreadId();
    info.ExceptionPointers = ep;
    info.ClientPointers = FALSE;
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                      static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithIndirectlyReferencedMemory),
                      ep ? &info : nullptr, nullptr, nullptr);
    CloseHandle(file);
}

LONG WINAPI unhandled_filter(EXCEPTION_POINTERS* ep) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t dmp[MAX_PATH]{};
    wchar_t log[MAX_PATH]{};
    swprintf_s(dmp, L"em2dx_crash_%04u%02u%02u_%02u%02u%02u.dmp",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    swprintf_s(log, L"em2dx_flight_%04u%02u%02u_%02u%02u%02u.log",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    FlightRecorder::instance().dump_to_file(log);
    write_minidump(ep, dmp);
    return g_prev_filter ? g_prev_filter(ep) : EXCEPTION_CONTINUE_SEARCH;
}

} // namespace

FrameReport::FrameReport() { ++reportDepth; }
FrameReport::~FrameReport() {
    if (--reportDepth) return;
    if (GetTickCount64()<nextLogFlush) return;
    AcquireSRWLockExclusive(&g_log_lock);
    flushLocked();
    ReleaseSRWLockExclusive(&g_log_lock);
}

void log_line(const char* fmt, ...) {
    AcquireSRWLockExclusive(&g_log_lock);
    auto& f=logFile;
    if (!f) {
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        const bool tooBig=GetFileAttributesExA("em2dx.log",GetFileExInfoStandard,&attr) &&
            (attr.nFileSizeHigh || attr.nFileSizeLow>(2u<<20));
        f=fopen("em2dx.log",tooBig?"w":"a");
        if (f) {
            setvbuf(f,logBuf,_IOFBF,sizeof(logBuf));
            if (!logExitRegistered) {
                logExitRegistered=true;
                std::atexit(flushAtExit);
            }
            nextLogFlush=GetTickCount64()+2000;
        }
    }
    if (f) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        fprintf(f, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        if (ferror(f) || (!reportDepth && GetTickCount64()>=nextLogFlush)) flushLocked();
    }
    ReleaseSRWLockExclusive(&g_log_lock);
}

FlightRecorder& FlightRecorder::instance() {
    static FlightRecorder inst;
    return inst;
}

void FlightRecorder::install_exception_handler() {
    g_prev_filter = SetUnhandledExceptionFilter(unhandled_filter);
}

void FlightRecorder::record(uint32_t frame_index, const char* tag, const char* detail,
                            float f0, float f1, float f2, float f3) {
    LONG idx = InterlockedIncrement(&write_idx_) - 1;
    FrameEvent& e = events_[static_cast<uint32_t>(idx) % kCapacity];
    e.tick = GetTickCount64();
    e.frame_index = frame_index;
    strncpy_s(e.tag, tag ? tag : "", _TRUNCATE);
    strncpy_s(e.detail, detail ? detail : "", _TRUNCATE);
    e.f0 = f0;
    e.f1 = f1;
    e.f2 = f2;
    e.f3 = f3;
}

void FlightRecorder::dump_to_file(const wchar_t* path) const {
    FILE* f = _wfopen(path, L"w");
    if (!f) return;
    uint32_t total = static_cast<uint32_t>(write_idx_);
    uint32_t count = total < kCapacity ? total : kCapacity;
    uint32_t start = total < kCapacity ? 0 : (total % kCapacity);
    fprintf(f, "EM2DX Flight Recorder (%u events)\n", count);
    for (uint32_t i = 0; i < count; ++i) {
        const FrameEvent& e = events_[(start + i) % kCapacity];
        fprintf(f, "[%llu f=%u] %s | %s | %.4f %.4f %.4f %.4f\n",
                static_cast<unsigned long long>(e.tick), e.frame_index,
                e.tag, e.detail, e.f0, e.f1, e.f2, e.f3);
    }
    fclose(f);
}

} // namespace em2dx
