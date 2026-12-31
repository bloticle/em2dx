#pragma once
#include "actor_pack.hpp"
#include <memory>
#include <new>

namespace em2dx::skin {
// Only the render thread submits or retires jobs. Workers never see a COM
// object or a live stream. A subsequent DISCARD can start immediately.
class ActorBatch {
    struct Stream { const uint8_t* ptr; unsigned off,stride,size; };
    static constexpr unsigned capacity=12, maxBytes=512*1024;
    struct Job {
        PTP_WORK work{};
        std::unique_ptr<uint8_t[]> buffer;
        Stream streams[8]{};
        ActorAttribute layout[5]{};
        float* dst{};
        unsigned count{};
        volatile LONG* revision{};
        bool done{};
        void run() {
            pack_actor(dst,count,56,streams,layout[0],layout[1],layout[2],layout[3],layout[4]);
            done=true;
        }
        static void CALLBACK execute(PTP_CALLBACK_INSTANCE,void* context,PTP_WORK) {
            static_cast<Job*>(context)->run();
        }
    } jobs[capacity];
    unsigned used{};
public:
    unsigned submitted{},inlineJobs{};
    void beforeWrite(const float* dst) {
        for(unsigned i=0;i<used;++i) if(jobs[i].dst==dst) { drain(); break; }
    }
    void drain() {
        for(unsigned i=0;i<used;++i) {
            auto& job=jobs[i];
            // Cancel queued work if the pool is busy. Complete it here
            // before exposing the new revision to the GPU process.
            WaitForThreadpoolWorkCallbacks(job.work,TRUE);
            if(!job.done) { job.run(); ++inlineJobs; }
            InterlockedIncrement(job.revision);
        }
        used=0;
    }
    void close() {
        drain();
        for(auto& job:jobs) {
            if(job.work) CloseThreadpoolWork(job.work);
            job.work=nullptr;
            job.buffer.reset();
        }
    }
    template<class S>
    bool submit(float* dst,unsigned count,const S (&src)[8],volatile LONG* revision,
                ActorAttribute p,ActorAttribute n,ActorAttribute u,ActorAttribute c,ActorAttribute t) {
        if(!revision || count<256 || !pack_actor(dst,count,56,src,p,n,u,c,t,true)) return false;
        if(used==capacity) return false;
        auto& job=jobs[used];
        if(!job.work) job.work=CreateThreadpoolWork(Job::execute,&job,nullptr);
        if(!job.work) return false;
        if(!job.buffer) job.buffer.reset(new(std::nothrow) uint8_t[maxBytes]);
        if(!job.buffer) return false;
        unsigned bytes=0,mask=0,index=0;
        for(auto attr:{p,n,u,c,t}) {
            job.layout[index++]=attr;
            if(mask&(1u<<attr.slot)) continue;
            mask|=1u<<attr.slot;
            const auto& s=src[attr.slot];
            const auto available=s.size-s.off;
            const auto length=uint64_t(count)*s.stride;
            const auto size=length<available?unsigned(length):available;
            if(size>maxBytes-bytes || unsigned(attr.offset)>=s.stride) return false;
            job.streams[attr.slot]={job.buffer.get()+bytes,0,s.stride,size};
            memcpy(job.buffer.get()+bytes,s.ptr+s.off,size);
            bytes+=size;
        }
        if(!pack_actor(dst,count,56,job.streams,p,n,u,c,t,true)) return false;
        job.count=count;
        job.dst=dst;
        job.revision=revision;
        job.done=false;
        ++used;
        ++submitted;
        SubmitThreadpoolWork(job.work);
        return true;
    }
};
}
