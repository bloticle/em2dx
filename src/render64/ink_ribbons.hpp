#pragma once
#include "render_ipc.hpp"
#include "guardian_ink.hpp"
#include "../core/tuning.hpp"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace em2dx::render64::ink {
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4;
constexpr unsigned strands=16, steps=16;
struct Surface {
    DirectX::XMFLOAT2 uv;
    XMFLOAT3 normal;
    XMFLOAT4 tangent;
};
// Two overlapping launches at three thinner guardians. Match jumpDrops
// in the world shader, two float4 values per live drop.
constexpr unsigned maxDrops=2*23;
struct Strip {
    XMFLOAT4 point[strands][steps+1];
    XMFLOAT4 drops[maxDrops][2]; // world center + radius, velocity + stretch
};

// MK_jump_inkSplash_01.bin attaches to SKEL_head. The Wii NIF keys
// emission between 0.042 and 0.156 s, peaking at 180/s. Its scale node
// is 0.1 and sphere speed 22 +/- variation 4. Keep a short, finite pool
// per camera. No game input hooks or actor pointers on the render side.
struct JumpSplash {
    struct Drop { XMFLOAT3 origin,speed; float age,life,radius; };
    Drop drops[maxDrops]{};
    struct Burst {
        unsigned id,count,remaining;
        float clock,scale;
    };
    Burst bursts[2]{};
    unsigned sequence{},write{},lastSerial{};
    float lastY{},rise{},risingTime{},quiet{};
    bool pending() const {return bursts[0].remaining || bursts[1].remaining;}
    bool locked{};
    XMFLOAT3 lastHead{};
    static float random(unsigned& seed) {
        seed=seed*1664525u+1013904223u;
        return float(seed>>8)*(1.f/16777216.f);
    }
    unsigned update(float dt,float y,XMFLOAT3 head,float level,bool reset,Strip& strip,uint32_t serial=0) {
        if (reset) { *this={};lastSerial=serial;lastY=y;lastHead=head;return 0; }
        const bool native=(serial>>16)==0x4a53 || (serial>>16)==0x4a54;
        auto burst=[&](float elapsed) {
            ++sequence;
            unsigned count=unsigned(15.f+2.5f*level+.5f);
            bursts[sequence%2]={sequence,count,count,elapsed,1.f+.08f*level};
        };
        if (native && (lastSerial>>16)==(serial>>16)) {
            // A skipped draw or lost host snapshot can combine a double
            // jump into one sample. The serial wraps at 16 bits. Recover
            // both windows, spaced by three 60 Hz frames when timing is lost.
            auto launches=uint16_t(serial-lastSerial);
            if (launches==1 || launches==2) burst(0);
            if (launches==2) burst(-.05f);
        }
        lastSerial=serial;
        if (dt>0) {
            // The stock actor root rises about 8 units/s on both jumps.
            // Ignore single stair steps, camera cuts and sustained ascent.
            const float v=(y-lastY)/dt;
            if (!native && v>3.4f && v<20.f) {
                rise+=y-lastY;
                risingTime+=dt;
                quiet=0;
                if (!locked && rise>.12f && risingTime>dt && risingTime>=.025f) {
                    locked=true;
                    burst((std::min)(risingTime-dt,.041f));
                }
            } else {
                rise=risingTime=0;
                quiet+=dt;
                if (v< -1.f || quiet>.09f) locked=false;
            }
            for (auto& d:drops) d.age+=dt;
            // Each launch keeps its EM1 emission window and guardian
            // balance while both sample the same moving head.
            for (auto& source:bursts) {
                if (!source.remaining) continue;
                const auto count=source.count;
                const float clock=source.clock;
                source.clock+=dt;
                while (source.remaining) {
                    const unsigned i=count-source.remaining;
                    const float birth=.042f+.114f*(float(i)+.5f)/count;
                    if (birth>clock+dt) break;
                    float t=std::clamp((birth-clock)/dt,0.f,1.f);
                    auto mix=[&](float a,float b){return a+(b-a)*t;};
                    unsigned seed=source.id*7919u+i*747796405u;
                    float azimuth=2.39996323f*i+source.id*.79f+.4f*random(seed);
                    float speed=2.f+.4f*random(seed);
                    float lift=.15f+.8f*random(seed);
                    // Preserve the original jump at 50. Change only the new
                    // drops, never move a live drop or the actor's launch point.
                    auto factor=[](tuning::Level key){return .5f+.5f*tuning::gain(key);};
                    float spread=speed*std::sqrt(1.f-lift*lift)*factor(tuning::splashSpread);
                    float x=std::cos(azimuth),z=std::sin(azimuth);
                    auto inherit=[&](float d){return .24f*std::clamp(d/dt,-6.f,6.f);};
                    auto& d=drops[write++%maxDrops];
                    d.origin={mix(lastHead.x,head.x)+.075f*x,mix(lastHead.y,head.y)-.085f,
                              mix(lastHead.z,head.z)+.075f*z};
                    d.speed={x*spread+inherit(head.x-lastHead.x),speed*lift*factor(tuning::splashLift)+inherit(y-lastY),
                             z*spread+inherit(head.z-lastHead.z)};
                    d.life=(.23f+.43f*random(seed))*factor(tuning::splashLife);
                    d.age=clock+dt-birth;
                    d.radius=(.009f+.014f*random(seed))*source.scale*factor(tuning::splashSize);
                    --source.remaining;
                }
            }
            lastY=y;lastHead=head;
        }
        unsigned emitted=0;
        for (auto& d:drops) {
            if (d.age>=d.life) continue;
            auto& row=strip.drops[emitted++];
            const float age=d.age,phase=age/d.life;
            const float shrink=1.f-phase*phase;
            row[0]={d.origin.x+age*d.speed.x,d.origin.y+age*(d.speed.y+1.5f*age),
                    d.origin.z+age*d.speed.z,d.radius*shrink};
            row[1]={d.speed.x,d.speed.y+3.f*age,d.speed.z,1.f+1.5f*shrink*shrink};
        }
        return emitted;
    }
};

// Match the stock animated color stream, including seam copies. Use the
// original vertices before upload so we never read write-combined GPU pages.
inline void capture(std::vector<XMFLOAT3>& roots,const void* source,unsigned stride,
                    unsigned count,unsigned indices,std::vector<Surface>& surface) {
    roots.clear();
    surface.clear();
    if (stride!=56 || count!=5169 || indices!=25344) return;
    const auto* bytes=static_cast<const unsigned char*>(source);
    auto lane=[&](unsigned i,unsigned c) {
        float f;
        std::memcpy(&f,bytes+i*stride+c*4,4);
        return f;
    };
    if (!(std::abs(lane(1444,6)-.270305f)<.0001f &&
          std::abs(lane(1585,6)-.237152f)<.0001f &&
          std::abs(lane(3530,6)-.602726f)<.0001f &&
          std::abs(lane(4538,7)-.501522f)<.0001f)) return;
    // Five sites per ear, two per elbow and one per glove. The two
    // selector values map to palette row and row + delta respectively.
    // X,Z from the Wii MK_ear_R1..5 and L1..5 Bone Attach Offset
    // records. Project around the PC rim (20 segments) to account for
    // the different ear radius. L1 and L4 intentionally coincide.
    static const float rim[]={
        std::atan2(.552f,.788f), std::atan2(.344f,1.089f), std::atan2(-.475f,.634f),
        std::atan2(-.407f,.993f),std::atan2(-.041f,1.189f),
        std::atan2(.322f,1.047f),std::atan2(-.003f,1.256f),std::atan2(-.586f,.790f),
        std::atan2(.322f,1.047f),std::atan2(-.402f,1.125f)};
    constexpr unsigned arms[]={3558,3545,4567,4553,3642,4650};
    for (unsigned j=0;j<strands;++j) {
        const float site=j<10?(j<5?1439.f:1581.f)+rim[j]*(10.f/3.14159265f):float(arms[j-10]);
        unsigned i=unsigned(site);
        auto value=[&](unsigned c) { return lane(i,c)+(site-i)*(lane(i+1,c)-lane(i,c)); };
        if (!(std::abs(lane(i,9)-(j<5?1.f:j<10?.498039f:0.f))<.002f)) {
            roots.clear();surface.clear();
            return;
        }
        // EM1's SKEL_hand is at the wrist. Use the dark forearm's
        // material coordinates for ink where it meets the glove cuff.
        {
            auto& siteData=surface.emplace_back();
            siteData.normal={value(3),value(4),value(5)};
            siteData.tangent={value(8),value(10),value(11),lane(i,13)==2?value(12):0.f};
            if (j<14) siteData.uv={value(6),value(7)};
            else {
                unsigned arm=arms[j==14?1:3];
                siteData.uv={lane(arm,6),lane(arm,7)};
            }
        }
        roots.push_back({value(0),value(1),value(2)});
    }
}

struct History {
    using Pose=XMFLOAT3[strands];
    Pose samples[steps+1]{},last{};
    JumpSplash splash{};
    unsigned dropCount{};
    float residual=0,elapsed=0,level=0;
    bool valid=false;
    static XMFLOAT3 lerp(XMFLOAT3 a,XMFLOAT3 b,float t) {
        return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
    }
    bool build(const std::vector<XMFLOAT3>& roots,const render_ipc::SceneDrawCmd& dc,
               float dt,Strip& strip,uint32_t guardians=0,uint32_t serial=0) {
        if (roots.size()!=strands) return valid=false;
        Pose now{};
        bool reset=!valid || !(dt>=0 && dt<.18f);
        if (reset) dt=0;
        for (unsigned j=0;j<strands;++j) {
            XMFLOAT3 p=roots[j];
            if (j<10) {
                auto row=[&](unsigned r) {
                    const float* a=dc.ear_rows[r];
                    return p.x*a[0]+p.y*a[1]+p.z*a[2]+a[3];
                };
                float left=j>=5?1.f:0.f;
                p={row(0)+left*row(3),row(1)+left*row(4),row(2)+left*row(5)};
            }
            auto world=[&](unsigned c) {
                auto m=dc.world+c;
                return p.x*m[0]+p.y*m[4]+p.z*m[8]+m[12];
            };
            now[j]={world(0),world(1),world(2)};
            auto a=now[j],b=last[j];
            if (!(std::abs(a.x)<1e5f && std::abs(a.y)<1e5f && std::abs(a.z)<1e5f)) return valid=false;
            if (std::abs(a.x-b.x)+std::abs(a.y-b.y)+std::abs(a.z-b.z)>1.5f) reset=true;
        }
        // Sample by elapsed seconds. Do not append one node per rendered
        // frame. A cut or teleport discards every link in the old trail.
        // Slew each step over 250 ms. Even a full style switch must move
        // the release threshold slower than strand age, or beads reattach.
        const float target=float(guardian::guardianLevel(guardians));
        level=reset ? target : level+std::clamp(target-level,-4.f*dt,4.f*dt);
        constexpr float tick=1.f/60;
        if (reset) {
            for (auto& pose:samples) std::memcpy(pose,now,sizeof(now));
            elapsed=residual=0;
        } else if (dt>0) {
            elapsed=std::fmod(elapsed+dt,5.f);
            residual+=dt;
            while (residual>=tick) {
                residual-=tick;
                std::memmove(samples+1,samples,steps*sizeof(Pose));
                for (unsigned j=0;j<strands;++j) samples[0][j]=lerp(last[j],now[j],1-residual/dt);
            }
        }
        std::memcpy(last,now,sizeof(now));
        for (unsigned j=0;j<strands;++j) {
            strip.point[j][0]={now[j].x,now[j].y,now[j].z,0};
            for (unsigned k=1;k<=steps;++k) {
                auto a=lerp(samples[k][j],samples[k-1][j],residual/tick);
                strip.point[j][k]={a.x,a.y,a.z,0};
            }
        }
        XMFLOAT3 head{};
        for (unsigned j=0;j<10;++j) {
            head.x+=now[j].x*.1f;head.y+=now[j].y*.1f;head.z+=now[j].z*.1f;
        }
        dropCount=splash.update(dt,dc.world[13],head,level,reset,strip,serial);
        strip.point[0][10].w=level;
        return valid=true;
    }
};
}
