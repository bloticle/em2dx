#pragma once
#include "shm_transport.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace em2dx::render64 {
// Per-view history for bulbs that disappear with their high-detail model.
// Only stationary sources qualify. A submitted mesh with its material off
// is a real state change, as is a new location or a camera cut.
struct FixtureHistory {
    using Source=render_ipc::FluidSource;
    struct Entry {
        Source light{};
        uint32_t object{},first{};
        double since{},last{};
        float anchor[3]{},end[3]{};
        bool stable() const {return last-since>=300.;}
        void observe(double now,const Source& source) {
            // Compare with the initial position. Tiny per-frame motion can
            // otherwise turn a moving prop into a permanent light.
            if (!object || (!stable() && now-last>=160.) ||
                distance2(anchor,source.a)>.0001f || distance2(end,source.b)>.0001f) {
                since=now;
                std::copy_n(source.a,3,anchor);
                std::copy_n(source.b,3,end);
            }
            light=source;
            last=now;
        }
    } entries[96]{};
    double tick{};
    float eye[3]{};

    static float distance2(const float* a,const float* b) {
        float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
        return x*x+y*y+z*z;
    }
    void begin(double now,const float* camera) {
        if (now<tick || now-tick>500 || distance2(eye,camera)>400)
            for (auto& e:entries) e={};
        tick=now;
        for (int i=0;i<3;++i) eye[i]=camera[i];
    }
    void record(const render_ipc::SceneDrawCmd& draw,const Source& light) {
        if (!draw.object_id || light.brush!=0) return;
        auto* slot=entries;
        for (auto& e:entries) {
            if (e.object==draw.object_id && e.first==draw.start_index) {
                e.observe(tick,light);
                return;
            }
            if (!e.object || e.last<slot->last) slot=&e;
        }
        if (!slot->object || slot->last!=tick) {
            *slot={};
            slot->observe(tick,light);
            slot->object=draw.object_id;
            slot->first=draw.start_index;
        }
    }
    void append(std::span<const render_ipc::SceneDrawCmd> draws, std::span<Source> out,unsigned& count,unsigned first) {
        // Index just the missing fixtures. A sector switch can drop dozens
        // together, so inspect each submitted draw only once for off states.
        auto bucket=[](uint32_t object,uint32_t first) {
            return ((object+first*31u)*2654435769u)>>25;
        };
        uint8_t heads[128]{},links[96];
        bool missing=false;
        for (unsigned i=0;i<96;++i) {
            auto& e=entries[i];
            if (!e.object || e.last==tick) continue;
            if (!e.stable() && tick-e.last>=160.) { e={}; continue; }
            auto& head=heads[bucket(e.object,e.first)];
            links[i]=head;
            head=uint8_t(i+1);
            missing=true;
        }
        if (!missing) return;
        for (const auto& d:draws) {
            if (d.blend || !(d.color_mask&7) || !d.object_id) continue;
            for (unsigned k=heads[bucket(d.object_id,d.start_index)];k;k=links[k-1]) {
                auto& e=entries[k-1];
                if (d.object_id==e.object && d.start_index==e.first) e={};
            }
        }
        for (auto& e:entries) {
            if (!e.object || e.last==tick) continue;
            // A single sighting is never enough. Keep the observation for
            // the next LOD sample without emitting a trail in the meantime.
            if (e.last-e.since<32.) continue;
            const float d2=distance2(e.light.a,eye);
            if (d2<144 && tick-e.last>600) { e={}; continue; }
            if (count>=out.size()) continue;
            bool duplicate=false;
            for (unsigned i=first;i<count;++i)
                if (distance2(out[i].a,e.light.a)<.04f) {duplicate=true;break;}
            if (duplicate) { e={}; continue; }
            auto light=e.light;
            if (!e.stable()) {
                // Bridge a short visibility gap while establishing stability.
                // Even distant provisional lights must expire promptly.
                light.gain*=std::clamp(float((160.-(tick-e.last))/80.),0.f,1.f);
            } else if (d2<225 && tick-e.last>300) {
                float ramp=std::clamp(float((tick-e.last-300)/300),0.f,1.f);
                light.gain*=1-ramp*std::clamp((225-d2)/81.f,0.f,1.f);
            }
            if (light.gain>0) out[count++]=light;
        }
    }
};
}
