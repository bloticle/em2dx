#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace em2dx::render64::bindings {
using DirectX::XMFLOAT4;

// Append after lightBins in b2. Independent bits keep crystals from
// displacing native lights or taking their outgoing transition slots.
struct WorldCrystals {
    struct Gem {
        XMFLOAT4 center; // World XYZ, range.
        XMFLOAT4 energy; // Weighted linear RGB, unweighted core radius.
    };
    static constexpr unsigned active=128, capacity=2*active;
    Gem gems[capacity]{};
    // One uint4 per slab. During a handoff, slots i and i+128
    // share a broad-phase bit. The shader checks each sphere exactly.
    uint32_t bins[4][64][active/32]{};
};
static_assert(sizeof(WorldCrystals)==12288);

class CrystalHistory {
    using Gem=WorldCrystals::Gem;
    static constexpr unsigned limit=WorldCrystals::active, capacity=WorldCrystals::capacity;
    static constexpr double holdMs=260., fadeMs=200.;
    struct Entry {
        Gem gem{};
        double since{}, seen{};
        float phase{};
        bool selected{};
    };
    struct Candidate {
        Gem gem;
        float distance;
        unsigned slot;
        bool visible;
    };
    Entry entries_[capacity]{};
    std::vector<Candidate> candidates_;
    XMFLOAT4 eye_{};
    double now_{}, step_{};
    bool valid_{}, reset_{};

    static float distance2(XMFLOAT4 a,XMFLOAT4 b) {
        float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
        return x*x+y*y+z*z;
    }
    static bool same(XMFLOAT4 a,XMFLOAT4 b) {
        return distance2(a,b)<1.e-6f;
    }
    static bool nearer(const Candidate& a,const Candidate& b) {
        if (a.distance!=b.distance) return a.distance<b.distance;
        // Deterministic ordering even for a shared center or symmetric props.
        const auto& l=a.gem.center;
        const auto& r=b.gem.center;
        if (l.x!=r.x) return l.x<r.x;
        if (l.y!=r.y) return l.y<r.y;
        if (l.z!=r.z) return l.z<r.z;
        if (a.visible!=b.visible) return a.visible;
        if (l.w!=r.w) return l.w>r.w;
        const auto& x=a.gem.energy;
        const auto& y=b.gem.energy;
        if (x.x!=y.x) return x.x>y.x;
        if (x.y!=y.y) return x.y>y.y;
        if (x.z!=y.z) return x.z>y.z;
        return x.w>y.w;
    }
    void emit(WorldCrystals& out,unsigned i,const Entry& entry) const {
        auto& g=out.gems[i];
        g=entry.gem;
        const float p=entry.phase, gain=p*p*(3-2*p);
        g.energy.x*=gain;
        g.energy.y*=gain;
        g.energy.z*=gain;
        const float coord[]={g.center.x-eye_.x,g.center.y-eye_.y,g.center.z-eye_.z,
                             std::sqrt(distance2(g.center,eye_))};
        // Same 2-unit slab and radial shell indices as WorldClusters.
        // Edge bins extend to infinity. Mixed views retain all candidates.
        const uint32_t bit=uint32_t(1)<<(i%32);
        for (unsigned axis=0;axis<4;++axis) {
            const float base=axis==3?0.f:32.f;
            const auto bin=[&](float value) {
                return unsigned(std::clamp(value*.5f+base,0.f,63.f));
            };
            const float radius=g.center.w+.125f;
            const unsigned first=eye_.w?bin(coord[axis]-radius):0;
            const unsigned last=eye_.w?bin(coord[axis]+radius):63;
            for (unsigned b=first;b<=last;++b) out.bins[axis][b][(i%WorldCrystals::active)/32]|=bit;
        }
    }
public:
    void begin(XMFLOAT4 eye,double timeMs,bool live) {
        candidates_.clear();
        if (!std::isfinite(eye.x+eye.y+eye.z)) eye={};
        if (!std::isfinite(timeMs)) { timeMs=0; live=false; }
        reset_=!live || !valid_ || timeMs<now_ || timeMs-now_>500 || distance2(eye_,eye)>400;
        if (reset_) for (auto& e:entries_) e={};
        valid_=live;
        step_=reset_?0:timeMs-now_;
        now_=timeMs;
        eye_=eye;
    }
    void add(XMFLOAT4 center,XMFLOAT4 energy) {
        const float d=distance2(center,eye_);
        if (!std::isfinite(d) || !(center.w>0) || !std::isfinite(center.w) ||
            !(energy.x>=0 && energy.y>=0 && energy.z>=0 && energy.w>=0) ||
            !(energy.x+energy.y+energy.z>0) ||
            !std::isfinite(energy.x+energy.y+energy.z+energy.w)) return;
        unsigned slot=0;
        while (slot<capacity && (!entries_[slot].gem.center.w ||
               !same(center,entries_[slot].gem.center))) ++slot;
        // A challenger must be about ten percent closer to replace a source.
        const bool active=slot<capacity && entries_[slot].selected;
        candidates_.push_back({{center,energy},active?.81f*d:d,slot,true});
    }
    unsigned finish(WorldCrystals& out) {
        out={};
        bool observed[capacity]{}, chosen[capacity]{};
        for (const auto& c:candidates_) if (c.slot<capacity) observed[c.slot]=true;
        // Rank off-camera sources alongside visible ones during the hold.
        // A missing color submission must not turn the whole cave off.
        for (unsigned i=0;i<capacity;++i) {
            const auto& e=entries_[i];
            if (!e.selected || observed[i]) continue;
            const float d=distance2(e.gem.center,eye_);
            if (now_-e.seen<=holdMs)
                candidates_.push_back({e.gem,.81f*d,i,false});
            // Retain proven stationary veins beyond the model's detail range.
            // Live submissions always win over cached distant geometry.
            else if (eye_.w && e.seen-e.since>=300 && d>225)
                candidates_.push_back({e.gem,INFINITY,i,false});
        }
        std::sort(candidates_.begin(),candidates_.end(),nearer);
        unsigned selected=0;
        for (const auto& c:candidates_) {
            if (selected==limit) break;
            unsigned i=c.slot;
            if (i==capacity) {
                // Repeated passes for a new mesh have no history slot yet.
                unsigned vacant=capacity;
                for (unsigned j=0;j<capacity;++j) {
                    const auto& center=entries_[j].gem.center;
                    if (!center.w) { if (vacant==capacity) vacant=j; }
                    else if (same(c.gem.center,center)) { i=j; break; }
                }
                if (i==capacity) i=vacant;
            }
            // Keep outgoing sources in place until their fade completes.
            if (i==capacity || chosen[i]) continue;
            chosen[i]=true;
            ++selected;
            auto& e=entries_[i];
            if (c.visible) {
                if (!e.gem.center.w || (!e.selected && now_-e.seen>holdMs)) e.since=now_;
                e.seen=now_;
            }
            e.gem=c.gem;
        }
        unsigned count=0;
        for (unsigned i=0;i<capacity;++i) {
            auto& e=entries_[i];
            if (!e.gem.center.w) continue;
            if (chosen[i]) {
                e.phase=reset_?1.f:(std::min)(1.f,e.phase+float(step_/fadeMs));
            } else {
                // An incoming light takes a whole step, so its outgoing
                // counterpart must take the same step even on hold expiry.
                // With no replacement, fade only the interval past expiry.
                const double elapsed=selected<limit && e.selected && !observed[i] && now_-e.seen>holdMs
                    ? (std::min)(step_,now_-e.seen-holdMs):step_;
                e.phase-=float(elapsed/fadeMs);
                if (e.phase<=0) { e={}; continue; }
            }
            e.selected=chosen[i];
            if (e.phase>0) emit(out,count++,e);
        }
        return count;
    }
};
}
