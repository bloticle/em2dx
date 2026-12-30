#pragma once
#include "save_recovery.hpp"
#include <atomic>
#include <memory>
#include <utility>

namespace em2dx::net::backup {
// One writer owns the complete sample, including any previous pending bytes.
// The callback never touches the controller, game memory or logging system.
class BackgroundPoll {
    struct Work {
        Copies copies;
        Copies::Status status{Copies::Error};
        std::atomic<bool> done{};
    };
    using Ticket=std::shared_ptr<Work>;
    Ticket job;
    static void CALLBACK run(PTP_CALLBACK_INSTANCE,void* ptr) noexcept {
        std::unique_ptr<Ticket> ticket(static_cast<Ticket*>(ptr));
        auto& work=**ticket;
        try {work.status=work.copies.poll();}
        catch (...) {work.copies.identity=work.copies.stableSource=0;}
        work.done.store(true,std::memory_order_release);
        work.done.notify_one();
    }
public:
    bool pending() const noexcept {return bool(job);}
    bool start(Copies& copies) noexcept {
        if (job) return false;
        HMODULE module{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&run),&module)) return false;
        try {
            auto work=std::make_shared<Work>();
            auto ticket=new Ticket(work);
            work->copies=std::move(copies);
            TP_CALLBACK_ENVIRON env;
            InitializeThreadpoolEnvironment(&env);
            SetThreadpoolCallbackLibrary(&env,module);
            const bool queued=TrySubmitThreadpoolCallback(run,ticket,&env)!=FALSE;
            DestroyThreadpoolEnvironment(&env);
            if (!queued) {
                copies=std::move(work->copies);
                delete ticket;
                return false;
            }
            job=std::move(work);
            return true;
        } catch (...) {return false;}
    }
    bool collect(Copies& copies,Copies::Status& status,bool wait=false) noexcept {
        if (!job) return false;
        if (wait) job->done.wait(false,std::memory_order_acquire);
        if (!job->done.load(std::memory_order_acquire)) return false;
        copies=std::move(job->copies);
        status=job->status;
        job.reset();
        return true;
    }
};
}
