#pragma once
#include "surface_bindings.hpp"
#include <algorithm>
#include <cmath>

namespace em2dx::render64 {
struct BounceHistory {
    struct Entry {
        bindings::WorldEmitter light{};
        double seen=0;
        // Actual brightness and its phase on the smoothstep curve.
        float weight=0,phase=0;
    };
    struct Slot {
        Entry current{},previous{};
    } slots[7]{};
    DirectX::XMFLOAT4 eye{},key{},keyEnergy{},fill{};
    double tick=0,sceneTick=0;
    static constexpr float holdMs=40,fadeMs=145,lifetimeMs=holdMs+fadeMs;
    static bool lamp(const bindings::WorldEmitter& e) {
        return e.vector.w==5 && e.falloff.w==.1f && !e.packed_node();
    }
    static bool transient(const bindings::WorldEmitter& e) {
        return e.vector.w!=0 && e.cone.w>=0 && !lamp(e);
    }
    float transition_ms() const {
        // Outgoing weights share a single budget. Use the shorter deadline
        // for the whole group when an effect and room sources retire together.
        for (const auto& slot:slots) if (transient(slot.previous.light)) return lifetimeMs;
        return 205.f;
    }
};

// Keep emitter positions separate. Moving a single virtual light between
// distant sources would sweep an unwanted highlight across the scene.
inline void stabilize_bounce(bindings::WorldLighting& scene,BounceHistory& history,double now) {
    using namespace DirectX;
    using Entry=BounceHistory::Entry;
    const auto eye=XMLoadFloat4(&scene.eye);
    const bool reset=!history.tick || now-history.tick>500 ||
        XMVectorGetX(XMVector3LengthSq(eye-XMLoadFloat4(&history.eye)))>400;
    const float dt=reset?0.f:std::clamp(float(now-history.tick),0.f,50.f);
    if (reset) for (auto& slot:history.slots) slot={};
    history.tick=now;
    history.eye=scene.eye;
    bool used[8]{},matched[7]{};
    const auto lamp=BounceHistory::lamp;
    const auto transient=BounceHistory::transient;
    // Point and spot effects can vanish before an incoming ramp finishes.
    // Bound the lifetime even after the source moves into an outgoing slot.
    constexpr float holdMs=BounceHistory::holdMs,fadeMs=BounceHistory::fadeMs;
    constexpr float lifetimeMs=BounceHistory::lifetimeMs;
    auto expiry=[&](const Entry& e) {
        return std::clamp(float((lifetimeMs-(now-e.seen))/fadeMs),0.f,1.f);
    };
    auto match=[&](const Entry& old) {
        const auto& light=old.light;
        if (!light.vector.w) return 0u;
        const bool baked=light.cone.w<0;
        float limit=(baked || lamp(light))?.0001f:1.f;
        unsigned best=0;
        for (unsigned i=1;i<8;++i) {
            const auto& e=scene.sources[i];
            if (used[i]) continue;
            // A native light may cross another, move farther than the
            // proximity threshold, or change rank between submissions.
            if (light.has_node() || e.has_node()) {
                if (light.same_node(e)) return i;
                continue;
            }
            if (e.vector.w!=light.vector.w || (e.cone.w<0)!=baked ||
                lamp(e)!=lamp(light)) continue;
            float d2=XMVectorGetX(XMVector3LengthSq(XMLoadFloat4(&e.vector)-XMLoadFloat4(&light.vector)));
            if (d2<limit) { best=i; limit=d2; }
        }
        return best;
    };
    auto curve=[](float t) { return t*t*(3-2*t); };
    // A returning tail can be partway through a redistribution involving
    // several lights. Recover its phase only when it becomes visible again.
    auto resume=[&](Entry& e) {
        float lo=0,hi=1;
        for (unsigned k=0;k<22;++k) {
            float t=(lo+hi)*.5f;
            if (curve(t)<e.weight) lo=t; else hi=t;
        }
        e.phase=(lo+hi)*.5f;
    };
    const float response=1-expf(-dt/100.f);
    auto refresh=[&](unsigned j,unsigned i) {
        auto& old=history.slots[j].current;
        const auto prior=XMLoadFloat4(&old.light.energy);
        old.light=scene.sources[i];
        XMStoreFloat4(&old.light.energy,XMVectorLerp(prior,XMLoadFloat4(&old.light.energy),response));
        // Cone cutoff is geometry, not energy. Never blend it with a
        // native point/spot row that has no packed cone.
        old.light.energy.w=scene.sources[i].energy.w;
        old.seen=now;
        matched[j]=used[i]=true;
    };
    auto vacancy=[&]() {
        unsigned best=7;
        for (unsigned j=0;j<7;++j) {
            if (matched[j]) continue;
            const auto& e=history.slots[j].current;
            if (!e.light.vector.w) return j;
            if (best==7 || e.seen<history.slots[best].current.seen) best=j;
        }
        return best;
    };
    for (unsigned j=0;j<7;++j)
        if (unsigned i=match(history.slots[j].current)) refresh(j,i);
    // A and B can both be wanted again after A -> B. In that case
    // restore A where C dropped out, preserving all three intensities.
    for (auto& slot:history.slots) {
        unsigned i=match(slot.previous);
        if (!i) continue;
        unsigned j=vacancy();
        if (j==7) break;
        auto& e=history.slots[j].current;
        std::swap(e,slot.previous);
        resume(e);
        refresh(j,i);
    }
    for (unsigned i=1;i<8;++i) {
        const auto& e=scene.sources[i];
        if (!e.vector.w || used[i]) continue;
        unsigned j=vacancy();
        if (j==7) break;
        auto& slot=history.slots[j];
        if (slot.current.light.vector.w && slot.current.weight>0) {
            Entry* tail=&slot.previous;
            if (tail->light.vector.w) {
                tail=nullptr;
                for (auto& other:history.slots)
                    if (!other.previous.light.vector.w) { tail=&other.previous; break; }
                if (!tail) break; // Finish a handoff before accepting a third full set.
            }
            *tail=slot.current;
        }
        slot.current={e,now,reset?1.f:0.f,reset?1.f:0.f};
        matched[j]=used[i]=true;
    }
    // Share outgoing power across all incoming ramps. A fixed one-to-one
    // pairing incorrectly dims a still-visible light when the pairing changes.
    const float step=dt/history.transition_ms();
    float tails=0,gain=0,remaining=0;
    for (unsigned j=0;j<7;++j) {
        auto& slot=history.slots[j];
        tails+=slot.previous.weight;
        auto& old=slot.current;
        if (!old.light.vector.w) continue;
        const float before=old.weight;
        if (matched[j] || (!transient(old.light) && slot.previous.light.vector.w && old.phase<1)) {
            old.phase=(std::min)(1.f,old.phase+step);
        } else {
            const bool fixed=lamp(old.light), baked=old.light.cone.w<0;
            // LOD switches can hide the fixture while the wall it lights
            // is still visible. Distance to the viewer must not shorten
            // the grace period. A new source can still claim the slot.
            // A missing distant static lamp is often an LOD with no bulb
            // material. Retain it until approached, displaced or cut.
            if (fixed && XMVectorGetX(XMVector3LengthSq(eye-XMLoadFloat4(&old.light.vector)))>225.f)
                old.seen=now;
            const float hold=fixed?1800.f:baked?260.f:holdMs;
            const float elapsed=std::clamp(float(now-old.seen)-hold,0.f,dt);
            old.phase-=elapsed/(fixed || baked?340.f:fadeMs);
            if (transient(old.light)) old.phase=(std::min)(old.phase,expiry(old));
            if (old.phase<=0) {
                old={};
                // Keep the displaced room sample at its existing weight.
                // Losing its partner must not switch the room off.
                if (slot.previous.light.vector.w) remaining+=1;
                continue;
            }
        }
        old.weight=curve(old.phase);
        gain+=(std::max)(0.f,old.weight-before);
        remaining+=1-old.weight;
    }
    float scale=tails>0?(std::min)(remaining,(std::max)(0.f,tails-gain))/tails:0;
    unsigned out=1;
    auto emit=[&](const Entry& entry) {
        if (!entry.light.vector.w || entry.weight<=0) return;
        scene.sources[out]=entry.light;
        scene.intensity[out++].value=entry.weight;
    };
    for (auto& slot:history.slots) {
        auto& tail=slot.previous;
        tail.weight*=scale;
        if (tail.light.vector.w && transient(tail.light))
            tail.weight=(std::min)(tail.weight,curve(expiry(tail)));
        if (tail.weight<1e-7f) tail={};
        if (!slot.current.light.vector.w && tail.light.vector.w) {
            slot.current=tail;
            resume(slot.current);
            tail={};
        }
        emit(slot.current);
        emit(tail);
    }
    while (out<15) scene.sources[out++]={};
}
}
