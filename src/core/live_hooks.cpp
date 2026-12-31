#include "../core/twin_test.hpp"
#include "live_hooks.hpp"
#include "chf_archive.hpp"
#include <malloc.h>
#include "simulation_landmarks.hpp"
#include "../timing/frame_timing.hpp"
#include "../timing/knockback_x86.hpp"
#include "../timing/ground_x86.hpp"
#include "../timing/skin_palette.hpp"
#include "flight_recorder.hpp"
#include "hook.hpp"
#include "ngp_state.hpp"
#include "pattern_scan.hpp"
#include "save_sidecar.hpp"
#include "settings.hpp"
#include "verified_addrs.hpp"
#include "../fixes/gremlin_names.hpp"
#include "../fixes/blotling_hits.hpp"
#include "tuning.hpp"
#if defined(_M_IX86)
#include "../fixes/coop_armor.hpp"
#endif
#include "../fixes/igc_guard.hpp"
#include "../fixes/ngp_tv_hook.hpp"
#include "../costumes/costume_registry.hpp"
#include <windows.h>
#include <cstring>
#include <cmath>
#include <atomic>
#include <cstdio>

namespace em2dx {

namespace {

LiveHookStatus g_status{};

// The update jobs can run on different workers. Keep only completed events
// and filter by QPC interval at first DIP, including after frames with no DIP.
// Hold the lock only for publication and snapshots, never across game calls.
enum class Landmark { Character, WorldStart, WorldStep, Cursor };
struct SimEvent { long long begin,end; Landmark kind; };
constexpr unsigned eventCapacity=512;
std::atomic<bool> measureSimulation{false};
SRWLOCK simLock=SRWLOCK_INIT;
SimEvent simEvents[eventCapacity]{};
unsigned simCount=0;
long long simOverwritten=0;
const volatile uint32_t* acceptedClock=nullptr;

#if defined(_M_IX86)
// NiApplication::MeasureTime reads the performance counter at CE723F.
// The limiter's false return bypasses both stores at CE734E and CE7353.
// Read the stored pair without hooking the poll loop or changing game time.
const volatile uint32_t* verified_frame_clock(HMODULE mod) {
    auto at=[&](uintptr_t va){return reinterpret_cast<uint8_t*>(mod)+(va-addrs::kImageBase);};
    const auto iat=at(0x11d6038),low=at(0x1432008),high=at(0x143200c);
    const auto store=at(0xce734e);
    if (memcmp(at(0xce71fb),"\x8b\x3d",2) || memcmp(at(0xce71fd),&iat,4) ||
        memcmp(at(0xce723a),"\x8d\x44\x24\x18\x50\xff\xd7",7) ||
        memcmp(at(0xce7308),"\x3b\xe8\x73\x26",4) ||
        store[0]!=0xa3 || memcmp(store+1,&high,4) ||
        memcmp(store+5,"\x89\x15",2) || memcmp(store+7,&low,4) ||
        memcmp(store+11,"\xb0\x01\x5b\x83\xc4\x18\xc2\x04\x00",9)) return nullptr;
    return reinterpret_cast<const volatile uint32_t*>(low);
}
#endif

long long simulation_tick() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

void publish_landmark(Landmark kind,long long begin=0) {
    const auto end=simulation_tick();
    AcquireSRWLockExclusive(&simLock);
    if (measureSimulation.load(std::memory_order_relaxed)) {
        auto& event=simEvents[simCount%eventCapacity];
        if (simCount>=eventCapacity && event.end>simOverwritten)
            simOverwritten=event.end;
        event={begin?begin:end,end,kind};
        ++simCount;
    }
    ReleaseSRWLockExclusive(&simLock);
}

#if defined(_M_IX86)
// MeshSkinningKernel vtable 012BB190[1]. NiSPKernel::Execute(NiSPWorkload&),
// ret 4. B32EB1 reads workload+0x0c as the vertex loop bound (B3368A).
InlineHook g_meshSkin;
using MeshExecute=void(__thiscall*)(void*,const void*);
void __fastcall observe_mesh_skin(void* self,void*,const void* work) {
    struct Stats {
        uint64_t calls,vertices,samples,timedVertices,ticks;
        uint32_t seed;
    };
    static thread_local Stats s{};
    uint32_t count;
    memcpy(&count,static_cast<const uint8_t*>(work)+12,sizeof(count));
    ++s.calls;
    s.vertices+=count;
    // Randomize the sample phase so repeated mesh submission order can't
    // systematically pick the same submesh. Keep all counters worker-local.
    s.seed=1664525u*s.seed+1013904223u;
    const auto execute=g_meshSkin.original<MeshExecute>();
    if (s.calls>1 && (s.seed>>28)!=0) {
        execute(self,work);
        return;
    }
    LARGE_INTEGER start,end;
    QueryPerformanceCounter(&start);
    execute(self,work);
    QueryPerformanceCounter(&end);
    s.ticks+=end.QuadPart-start.QuadPart;
    s.timedVertices+=count;
    ++s.samples;
    if (s.samples==1 || s.samples==32 || !(s.samples%512)) {
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        const double ns=s.ticks*(1.e9/freq.QuadPart);
        log_line("NI_MESH_SKIN: thread=%u calls=%llu vertices=%llu samples=%llu timed_vertices=%llu timed_us=%.2f ns_vertex=%.2f",
                 GetCurrentThreadId(),s.calls,s.vertices,s.samples,s.timedVertices,
                 ns/1000.,s.timedVertices?ns/s.timedVertices:0.);
    }
}

// WM_ACTIVATE can arrive before the game state exists. The derived
// handler calls the base window handler, then dereferences the singleton
// on WA_INACTIVE (EC6747 -> 97C560). Keep the base focus bookkeeping.
InlineHook g_activation;
using ActivationFn=void(__thiscall*)(void*,bool);
ActivationFn g_baseActivation{};
void* volatile* g_activationState{};
void __fastcall on_activation(void* self,void*,bool active) {
    // In two-game QA only, both simulations must keep ticking.
    if (!active && em2dx::twinTest()) return;
    if (!active && !*g_activationState) {
        g_baseActivation(self,false);
        log_line("BOOT_FOCUS: early deactivate handled before game state");
        return;
    }
    g_activation.original<ActivationFn>()(self,active);
}

// hkpCharacterContext::update. Observe every state, including the
// transition tick where change() suppresses the next state's update().
InlineHook g_motionObserver;
using ContextUpdate=void(__thiscall*)(unsigned*,float*,float*);
struct KnockSample {
    unsigned calls{};
    float loss{},retained{},gravityTime{},initial[3]{};
};
struct KnockWatch {
    const float* input;
    KnockSample sample;
    unsigned phase{},next{};
    float rawY{};
    float gravity[2]{};
};
thread_local KnockWatch* currentKnock=nullptr;
struct MotionSample {
    unsigned frame,owner,before,after,support;
    float dt,x,y,z,incoming,outgoing;
    float vx,vz,outX,outZ;
    KnockSample knock;
    float normal[3],surface[3],excess,axisLR,axisUD,gain;
    unsigned wantJump,filtered,player,ai;
    float gravity[3];
    unsigned phase,next,corrected,rampAdjusted;
    float rawY;
};
MotionSample motion[32768];
SRWLOCK motionLock=SRWLOCK_INIT;
std::atomic<bool> tracingMotion{false};
unsigned motionCount=0,motionFrame=0;
bool groundActorLayout=false;
struct MotionRoles { uintptr_t mickey,oswald; bool ai; };
MotionRoles motionRoles{};
std::atomic<uintptr_t> aiCompanion{};
// The first multiplier lookup follows two travel intervals. Save their
// actual durations independently for each context, even outside captures.
struct Launch { float x,y,z; ULONGLONG stamp; };
Launch launches[8]{};
unsigned launchSlot{};
bool observeLaunch{};
struct TravelHistory {
    unsigned* context;
    float previous,entry;
    unsigned state;
    KnockTravel knock;
    KnockRise rise,flight;
    GroundRamp ramp;
    uintptr_t groundedAI{};
    unsigned jumpTicks{};
    float tossHeight{},tossGravity{};
};
thread_local TravelHistory travel[32]{};
thread_local unsigned nextTravel=0;
void __fastcall observe_motion(unsigned* self,void*,float* input,float* output) {
    unsigned before=self[4];
    const bool tracing=tracingMotion.load(std::memory_order_relaxed);
    TravelHistory* h=nullptr;
    for (auto& item:travel) if (item.context==self) { h=&item; break; }
    if (!h) {
        h=&travel[nextTravel++%32];
        *h={self};
    }
    if (before!=1 || h->jumpTicks>=3 ||
        h->groundedAI!=aiCompanion.load(std::memory_order_relaxed)) {
        h->groundedAI=0;
        h->jumpTicks=0;
    }
    if (before==1 && h->groundedAI) ++h->jumpTicks;
    h->tossHeight=0;
    ground_x86::SpeedWatch speed{input,h->ramp};
    auto* previousSpeed=ground_x86::current;
    ground_x86::current=before==0?&speed:nullptr;
    KnockWatch watch{input,{}};
    auto* parent=currentKnock;
    currentKnock=&watch;
    const auto entry=measureSimulation.load(std::memory_order_relaxed)?simulation_tick():0;
    g_motionObserver.original<ContextUpdate>()(self,input,output);
    if (entry) publish_landmark(Landmark::Character,entry);
    currentKnock=parent;
    ground_x86::current=previousSpeed;
    if (h->context!=self) *h={self};
    // Resolve the role only from known ground data. The toss starts on
    // the next tick and goes through setup, impulse and release. The
    // jump input at +c0 has a different layout and cannot identify actors.
    if (!before && !self[4] && groundActorLayout) {
        const unsigned char* data;
        memcpy(&data,input+0xc0/4,sizeof(data));
        uintptr_t actor=0;
        if (data) memcpy(&actor,data+0x34,sizeof(actor));
        if (actor && actor==aiCompanion.load(std::memory_order_relaxed))
            h->groundedAI=actor;
    }
    if (before==1 && self[4]==2 && h->groundedAI && h->tossHeight &&
        h->jumpTicks==3 && std::abs(output[1]-input[0xa4/4])<.001f) {
        output[1]=toss_release(h->tossHeight,h->tossGravity,h->entry,input[0x88/4],output[1]);
#ifdef EM2DX_ALLY_TEST
        log_line("TOSS_RELEASE: h=%.3f vy=%.3f corrected=%.3f",h->tossHeight,input[0xa4/4],output[1]);
#endif
    }
    h->ramp=speed.seen && !self[4]?speed.ramp:GroundRamp{};
    h->previous=h->entry;
    h->entry=input[0x88/4];
    // Havok state 1 is jump entry, including a second jump while rising.
    // Record positions only. Jump user data does not use the ground layout.
    if (before==1 && h->state!=1) {
        AcquireSRWLockExclusive(&motionLock);
        launches[launchSlot++%8]={input[0x90/4],input[0x94/4],input[0x98/4],GetTickCount64()};
        ReleaseSRWLockExclusive(&motionLock);
    }
    if (h->state!=before) {h->knock={};h->rise={};h->flight={};}
    h->state=self[4];
    const auto& k=watch.sample;
    if (k.calls==1 && before==self[4]) {
        unsigned support;
        memcpy(&support,input+0x40/4,sizeof(support));
        h->knock.apply(h->entry,k.loss,support,k.initial,input+0x60/4,input+0x90/4,output);
        if (support<2 && k.gravityTime>0)
            h->rise.apply(h->entry,k.loss,watch.gravity[0],watch.gravity[1],k.initial[1],input[0x94/4],output[1]);
        else h->rise={};
    } else {h->knock={};h->rise={};}
    bool corrected=false;
    if ((watch.next==1 || watch.next==2) && before==self[4] && std::abs(watch.rawY-output[1])<.01f && !k.calls) {
        unsigned support;
        memcpy(&support,input+0x40/4,sizeof(support));
        corrected=h->flight.flight(watch.phase,watch.next,support,h->entry,watch.gravity[0],
            watch.gravity[1],input[0xa4/4],input[0x94/4],output[1]);
    } else h->flight={};
    // High-FPS stair & small-curb climb assist: at dt < 1/30s, Havok's capsule
    // advances a shorter horizontal distance per step against stair risers and
    // small curbs. Give a bounded dt-scaled upward step assist when actively
    // pushing into a climbable step/curb while grounded.
    if (before==0 && self[4]==0 && h->entry>=.001f && h->entry<(1.f/30.f - .001f)) {
        unsigned support;
        memcpy(&support,input+0x40/4,sizeof(support));
        const float stick2=input[0]*input[0]+input[1]*input[1];
        if (support>=1 && stick2>.12f) {
            const float ny=input[0x54/4];
            const float inHoriz=input[0xa0/4]*input[0xa0/4]+input[0xa8/4]*input[0xa8/4];
            const float outHoriz=output[0]*output[0]+output[2]*output[2];
            const float ratio=1.f-30.f*h->entry; // 0 at 30fps, 0.75 at 120fps, 0.875 at 240fps
            if (ny>.35f && ny<.97f && output[1]>.02f) {
                output[1]+=std::min(1.8f,ratio*(1.f-ny)*4.5f);
            } else if (support==2 && ny>=.70f && outHoriz>1.5f && inHoriz<outHoriz*.30f && output[1]>=-.15f && output[1]<.8f) {
                output[1]+=0.95f*ratio;
            }
        }
    }
    if (!tracing || !tracingMotion.load(std::memory_order_relaxed)) return;
    AcquireSRWLockExclusive(&motionLock);
    if (tracingMotion && motionCount<32768) {
        auto& sample=motion[motionCount++];
        sample={motionFrame,reinterpret_cast<unsigned>(self),before,self[4],
            reinterpret_cast<unsigned*>(input)[0x40/4],input[0x88/4],input[0x90/4],
            input[0x94/4],input[0x98/4],input[0xa4/4],output[1],
            input[0xa0/4],input[0xa8/4],output[0],output[2],watch.sample};
        sample.rampAdjusted=speed.adjusted;
        sample.phase=watch.phase;
        sample.next=watch.next;
        sample.corrected=corrected;
        sample.rawY=watch.rawY;
        // Unsupported hkpSurfaceInfo may have undefined vectors. The ground
        // update reads distance excess at A6C899 and the normal at A6C8AF.
        if (sample.support==1 || sample.support==2) {
            memcpy(sample.normal,input+0x50/4,sizeof(sample.normal));
            memcpy(sample.surface,input+0x60/4,sizeof(sample.surface));
            sample.excess=input[0x70/4];
        }
        // Only GroundCalculateMovement establishes the user data layout.
        // Only emit verified ground identities in the diagnostic samples.
        if (!sample.before && !sample.after && groundActorLayout) {
            memcpy(sample.gravity,input+0xb0/4,sizeof(sample.gravity));
            const unsigned char* data;
            memcpy(&data,input+0xc0/4,sizeof(data));
            if (data && motionRoles.mickey && motionRoles.oswald) {
                uintptr_t actor;
                memcpy(&actor,data+0x34,sizeof(actor));
                if (actor==motionRoles.mickey) sample.player=1;
                if (actor==motionRoles.oswald) {
                    sample.player=2;
                    sample.ai=motionRoles.ai;
                }
            }
        }
        sample.axisLR=input[0];
        sample.axisUD=input[1];
        sample.wantJump=reinterpret_cast<const unsigned char*>(input)[8]!=0;
        sample.filtered=reinterpret_cast<const unsigned char*>(self)[0x34]!=0;
        if (sample.filtered) memcpy(&sample.gain,self+0x40/4,sizeof(float));
    }
    ReleaseSRWLockExclusive(&motionLock);
}

// JumpingCharacterState::update and setVelocityToJump, Steam x86.
InlineHook g_jumpUpdate, g_jumpVelocity;
using JumpUpdate=void(__thiscall*)(unsigned*,void*,float*,float*);
using JumpVelocity=bool(__thiscall*)(unsigned*,float*,float*,float);
static thread_local float jumpMultiplier;
InlineHook g_knockFlight;
// Observe the internal phase separately from the Havok state (10).
// Apply the correction only after the context has run its velocity filter.
void __fastcall knock_update(unsigned* state,void*,void* context,float* input,float* output) {
    const unsigned phase=state[0x18/4];
    g_knockFlight.original<JumpUpdate>()(state,context,input,output);
    auto* w=currentKnock;
    if (!w || w->input!=input) return;
    w->phase=phase;
    w->next=state[0x18/4];
    w->rawY=output[1];
    if ((phase==1 || phase==2) && w->next==2) {
        const float* data;
        memcpy(&data,input+0xc0/4,sizeof(data));
        if (data) memcpy(w->gravity,data,sizeof(w->gravity));
        else w->next=0;
    }
}

InlineHook g_airUpdate;
struct Ascent {
    void* context;
    float dt,gravity,vy,y;
};
static thread_local Ascent ascents[16]{};

void __fastcall air_update(unsigned* state,void*,void* context,float* input,float* output) {
    float vy=input[0xa4/4], y=input[0x94/4], dt=input[0x88/4];
    g_airUpdate.original<JumpUpdate>()(state,context,input,output);
    for (auto& a:ascents) if (a.context==context) {
        // Retire on any contact, external impulse, gravity switch or apex.
        if (!(dt>=.001f && dt<=.04f && output[1]>0 && input[5]>.9999f &&
              std::abs(y-a.y)<.005f && std::abs(vy-a.vy)<.001f &&
              std::abs(output[1]-(vy-a.gravity*dt))<.001f)) {
            a={};
            break;
        }
        float corrected=ascent_step(output[1],a.gravity,a.dt,dt);
        if (corrected>0) output[1]=corrected;
        a={context,dt,a.gravity,output[1],y+dt*output[1]};
        break;
    }
}

bool __fastcall jump_velocity(unsigned* state,void*,float* input,float* output,float multiplier) {
    jumpMultiplier=multiplier;
    return g_jumpVelocity.original<JumpVelocity>()(state,input,output,multiplier);
}

void __fastcall jump_update(unsigned* state,void*,void* context,float* input,float* output) {
    unsigned index=state[0x50/4],mode=state[0x1c/4];
    float vy=input[0xa4/4], y=input[0x94/4], dt=input[0x88/4];
    auto params=*reinterpret_cast<float**>(input+0xc0/4);
    float gravity=params[0], height=reinterpret_cast<float*>(state)[0x30/4];
    int held=reinterpret_cast<unsigned char*>(params)[0x14];
    if (mode==0 && !held && vy>0 && input[5]>.9999f && height==kTossHeight) {
        for (auto& h:travel) if (h.context==context && h.groundedAI) {
            h.tossHeight=height;
            h.tossGravity=-gravity;
            break;
        }
    }
    // Only mode 2 indexes a timed multiplier array. A new state entry
    // resets the native counter to zero. Keep independent cursors for AI.
    struct Track { unsigned* owner; JumpCurve curve; unsigned expected; float nextY; };
    static thread_local Track tracks[16]{};
    static thread_local unsigned next=0;
    Track* track=nullptr;
    for (auto& t:tracks) if (t.owner==state) { track=&t; break; }
    if (!index) for (auto& a:ascents) if (a.context==context) a={};
    if (!index && mode==2) {
        if (!track) track=&tracks[next++%16];
        *track={state,{},0,y};
    }
    auto floats=reinterpret_cast<float*>(state);
    if (track && (mode!=2 || index!=track->expected || !(dt>=.001f && dt<=.04f) ||
        !(gravity<0 && input[5]>.9999f) || std::abs(input[0x64/4])>.001f ||
        floats[16]!=0 || floats[17]!=0 || floats[18]!=0 ||
        std::abs(y-track->nextY)>.015f)) {
        track->owner=nullptr;
        track=nullptr;
    }
    if (track) {
        if (!index) {
            float prior=0,entry=0;
            for (const auto& h:travel) if (h.context==context && h.state==1) {
                prior=h.previous;
                entry=h.entry;
                break;
            }
            track->curve.enter(y-floats[9],vy,prior,entry,vy<0 ? -params[1] : -gravity);
        }
        index=track->curve.index(dt);
        if (!held && track->curve.samples) index=track->curve.samples;
        state[0x50/4]=index;
    }
#ifdef EM2DX_ALLY_TEST
    if(!state[0x50/4]) log_line("TOSS_QA: ctx=%p mode=%u height=%f held=%u gravity=%f track=%d",context,mode,height,held,gravity,int(track!=nullptr));
#endif
    jumpMultiplier=0;
    g_jumpUpdate.original<JumpUpdate>()(state,context,input,output);
    if (track) {
        if (jumpMultiplier>0 && output[1]>0) {
            output[1]=track->curve.advance(index,dt,height*jumpMultiplier,-gravity,output[1]);
            track->expected=state[0x50/4];
            track->nextY=y+dt*output[1];
        } else {
            if (!jumpMultiplier && track->curve.valid && output[1]>0 &&
                std::abs(output[1]-track->curve.applied)<.01f) {
                output[1]=track->curve.release(dt,-gravity,y-floats[9],output[1]);
                ascents[track-tracks]={context,dt,-gravity,output[1],y+dt*output[1]};
            }
            track->owner=nullptr;
        }
    }

}

// PC physics task. EDI owns world +04, nominal +54, pending +58,
// integrated +5c. Preserve integration, collision and velocity reconstruction.
InlineHook g_initialStep, g_remainingStep;
void* g_initialResume=nullptr;
void* g_remainingResume=nullptr;
float __stdcall choose_world_step(float* state,int initial) {
    // 009A52DB selects the first candidate. 009A536F runs once after
    // each integrate/collide/advance sequence, before body reconstruction.
    if (measureSimulation.load(std::memory_order_relaxed))
        publish_landmark(initial?Landmark::WorldStart:Landmark::WorldStep);
    static unsigned frames=0, pendingFrames=0, zeroFrames=0, legacySkips=0;
    static double expected=0, actual=0;
    static float previous=0;
    static float* last=nullptr;
    float& advanced=state[0x5c/4];
    float& available=state[0x58/4];
    float nominal=state[0x54/4];
    if (initial) {
        if (state==last && previous>=.001f) {
            expected+=previous;
            actual+=advanced;
            if (advanced==0) ++zeroFrames;
            if (previous<.8f*nominal) ++legacySkips;
            if (++frames==240) {
                log_line("NI_PHYSICS: nominal=%.6f frames=%u short=%u skipped=%u requested=%.6f advanced=%.6f substeps=%u",
                    nominal,frames,legacySkips,zeroFrames,expected,actual,pendingFrames);
                frames=pendingFrames=zeroFrames=legacySkips=0;
                expected=actual=0;
            }
        }
        advanced=0.f;
        previous=available;
        last=state;
    } else ++pendingFrames;
    return em2dx::next_world_step(available,nominal);
}
// First selector enters with an empty x87 stack. The loop selector
// enters with the post-integration residue in ST(0). Both resume with a
// single candidate in ST(0), consumed by the original fstp [esp+18].
__declspec(naked) void initial_step() {
    __asm {
        pushad
        push 1
        push edi
        call choose_world_step
        popad
        jmp dword ptr [g_initialResume]
    }
}
__declspec(naked) void remaining_step() {
    __asm {
        fstp dword ptr [edi+58h]
        pushad
        push 0
        push edi
        call choose_world_step
        popad
        jmp dword ptr [g_remainingResume]
    }
}
InlineHook g_groundSpeed,g_groundRise, g_knockDrag, g_knockGravity, g_bodyDrag, g_groundBias;
void* g_bodyResume=nullptr;

void report_knock(float loss,float dt,KnockStep step,bool supported,const float* input,const float* velocity) {
    if (currentKnock && currentKnock->input==input) {
        auto& k=currentKnock->sample;
        ++k.calls;
        k.loss=loss;
        k.retained=step.retained;
        k.gravityTime=supported?0:step.gravityTime;
        memcpy(k.initial,velocity,sizeof(k.initial));
        if (!supported) {
            const float* data;
            memcpy(&data,input+0xc0/4,sizeof(data));
            if (data) memcpy(currentKnock->gravity,data,sizeof(currentKnock->gravity));
            else k.gravityTime=0;
        }
    }
    static unsigned count=0;
    if (++count<=8 || !(count%180))
        log_line("NI_KNOCK: dt=%.6f loss=%.5f retention=%.6f gravity_dt=%.6f supported=%d",
            dt,loss,step.retained,supported?0.f:step.gravityTime,supported);
}
float __stdcall body_velocity(float velocity,float correction,float loss,float dt) {
    static unsigned count=0;
    // Leave the original correction in [esp+1c] for the retail completion
    // threshold. Only the actual velocity change scales with game time.
    float amount=loss>0 ? correction*(velocity_loss_30hz(loss,dt)/loss) : correction;
    if (++count<=8 || !(count%360)) log_line("NI_PROP: dt=%.6f loss=%.5f correction=%.5f adjusted=%.5f",dt,loss,correction,amount);
    return velocity-amount;
}
__declspec(naked) void body_drag() {
    __asm {
        // Positive correction, current vertical velocity.
        fstp st(0)
        fstp st(0)
        pushad
        lea eax,[esp+20h]
        push dword ptr [edi+5ch]
        push dword ptr [edx]
        push dword ptr [eax+1ch]
        push dword ptr [eax+24h]
        call body_velocity
        popad
        mov ecx,esi
        fstp dword ptr [esp+24h]
        jmp dword ptr [g_bodyResume]
    }
}
InlineHook g_cursor,g_binding;
void* g_bindingResume=nullptr;
thread_local CursorAxis cursorX,cursorY;
void __stdcall cursor_binding(unsigned index,const unsigned* binding,const float* frame) {
    if (!index) {cursorX={};cursorY={};}
    cursorX.observe(binding[1],frame[5]);
    cursorY.observe(binding[1],frame[4]);
}
// Right after AddAxis. ESI still points at the binding, EDI is the
// zero-based binding index. Replay the compare before the loop branch.
__declspec(naked) void observe_binding() {
    __asm {
        pushad
        lea eax,[esp+20h]
        push eax
        push esi
        push edi
        call cursor_binding
        popad
        mov esi,[esp+24h]
        inc edi
        cmp edi,ebp
        jmp dword ptr [g_bindingResume]
    }
}
void* g_cursorResume=nullptr;
const unsigned* g_cursorNames=nullptr;
void __stdcall cursor_rate(const unsigned* action,float* frame) {
    if (action[0]!=g_cursorNames[0] && action[0]!=g_cursorNames[1]) return;
    const unsigned count=action[0x198/4];
    if (!count || count>10) return;
    if (measureSimulation.load(std::memory_order_relaxed)) publish_landmark(Landmark::Cursor);
    const float dt=frame[10];
    const bool active=reinterpret_cast<const unsigned char*>(frame)[0x24]!=0;
    const bool px=active && cursorX.rate(),py=active && cursorY.rate();
    static unsigned samples=0;
    float x=frame[4],y=frame[3];
    frame[4]=cursor_step(x,dt,px);
    frame[3]=cursor_step(y,dt,py);
    if ((x || y) && (++samples<=8 || !(samples%300)))
        log_line("NI_CURSOR: bindings=%u pad=%d,%d dt=%.6f step=%.5f,%.5f adjusted=%.5f,%.5f",
                 count,px,py,dt,x,y,frame[4],frame[3]);
}
__declspec(naked) void cursor_apply() {
    __asm {
        pushad
        lea eax,[esp+20h]
        push eax
        push esi
        call cursor_rate
        popad
        mov edx,[esp+30h]
        fld dword ptr [esp+0ch]
        jmp dword ptr [g_cursorResume]
    }
}
void install_world_steps(HMODULE mod) {
    auto at=[&](uintptr_t va){return reinterpret_cast<uint8_t*>(mod)+(va-addrs::kImageBase);};
    auto matches=[&](uintptr_t va,const char* bytes,size_t n){return memcmp(at(va),bytes,n)==0;};
    g_cursorResume=at(0xa1b028);
    g_bindingResume=at(0xa1aeb2);
    g_cursorNames=reinterpret_cast<const unsigned*>(at(0x1424374));
    bool cursor=matches(0xa1b020,"\x8B\x54\x24\x30\xD9\x44\x24\x0C",8) &&
        matches(0xaed9a0,"\x8B\x81\x98\x01\x00\x00",6) &&
        matches(0xa1c276,"\x3B\x05",2) && memcmp(at(0xa1c278),&g_cursorNames,4)==0 &&
        matches(0xa1aeab,"\x8B\x74\x24\x24\x47\x3B\xFD\x72\xAC",9) &&
        g_binding.install(at(0xa1aeab),observe_binding,7) &&
        g_cursor.install(at(0xa1b020),cursor_apply,8);
    if (!cursor) g_binding.uninstall();
    log_line("NI_CURSOR: accumulator=%d",cursor);
    const char resume[]="\xD9\x5C\x24\x18\xD9\x47\x58\xD9\x44\x24\x18";
    if (!matches(0x9a52db,"\xD9\xEE\xD9\x57\x5C\xD9\x47\x58\xD9\x47\x54",11) ||
        !matches(0x9a536f,"\xD9\x57\x58\xD9\x47\x54\xDC\x0D",8) ||
        !matches(0x9a531e,resume,11) || !matches(0x9a53ac,resume,11) ||
        !matches(0x9a533f,"\xE8\x2C\x4B\xE5\xFF\x8B\x4F\x04\xE8\x54\x4B\xE5\xFF",13)) {
        log_line("NI_PHYSICS: unrecognized integration loop"); return;
    }
    bool jump=matches(0xb11680,"\x55\x8B\xEC\x83\xE4\xF0\x83\xEC\x54",9) &&
        matches(0xb11420,"\x55\x8B\xEC\x83\xE4\xF0\x83\xEC\x24",9) &&
        matches(0xb117e2,"\x8B\x43\x50\x3B\x44\x24\x18",7) &&
        matches(0xb1181d,"\xE8\xFE\xFB\xFF\xFF",5) &&
        matches(0xa6d800,"\x51\x8B\x44\x24\x08\x53\x8B\x5C\x24\x10\xD9\x83\x88\x00\x00\x00",16) &&
        g_airUpdate.install(at(0xa6d800),air_update,5) &&
        g_jumpVelocity.install(at(0xb11420),jump_velocity,6) &&
        g_jumpUpdate.install(at(0xb11680),jump_update,6);
    if (!jump) { g_jumpVelocity.uninstall(); g_airUpdate.uninstall(); }
    log_line("NI_JUMP: controller=%d",jump);
    g_initialResume=at(0x9a531e);
    g_remainingResume=at(0x9a53ac);
    bool ok=g_remainingStep.install(at(0x9a536f),remaining_step,6) &&
            g_initialStep.install(at(0x9a52db),initial_step,5);
    if (!ok) g_remainingStep.uninstall();
    log_line("NI_PHYSICS: variable world steps=%d",ok);
    ground_x86::speedResume=at(0xa6b69f);
    const bool speed=matches(0xa6b699,"\xd9\x44\x24\x34\xd9\xc0\xd9\x44\x24\x18\xd9\xc0\xde\xea",14) &&
        matches(0xa6b6bd,"\xd9\x86\x88\x00\x00\x00\xf6\xc4\x05\x7a\x2d\xd8\x4c\x24\x1c",15) &&
        matches(0xa6b6f5,"\xd8\x4c\x24\x14",4) &&
        g_groundSpeed.install(at(0xa6b699),ground_x86::accelerate,6);
    log_line("NI_GROUND: speed ramp=%d",speed);
    ground_x86::riseResume=at(0xa6c655);
    bool rise=matches(0xa6c648,"\xde\xc9\xd9\x5c\x24\x24\xd9\x44\x24\x24\xd8\x43\x70\xd9\x5b\x70",16) &&
        g_groundRise.install(at(0xa6c64e),ground_x86::rise,7);
    log_line("NI_GROUND: upward correction=%d",rise);
    ground_x86::resume=at(0xa6c8e8);
    bool ground=matches(0xa6c899,"\xD9\x47\x70\xDC\x1D",5) &&
        matches(0xa6c8de,"\xD9\x44\x24\x1C\xD8\x8F\x88\x00\x00\x00\xD9\x5C\x24\x1C\xD9\x47\x50",17) &&
        g_groundBias.install(at(0xa6c8e2),ground_x86::settle,6);
    log_line("NI_GROUND: supported normal bias=%d",ground);
    knockback_x86::dragResume=at(0xa6cfc1);
    knockback_x86::gravityResume=at(0xa6d017);
    knockback_x86::observe=report_knock;
    g_bodyResume=at(0x9a545d);
    bool knock=matches(0xa6d02f,"\xd9\x02\xd9\x5c\x24\x24",6) &&
        matches(0xa6d067,"\xd9\x42\x04\xeb\xc5",5) &&
        matches(0xa6cfba,"\xD9\x47\x30\xD9\xE8\xDE\xE1\xD9\x5C\x24\x1C",11) &&
        matches(0xa6d00d,"\x83\x7E\x40\x00\xD9\x86\x88\x00\x00\x00\x8B\x96\xC0\x00\x00\x00\xD9\x5C\x24\x18\x75\x49",22) &&
        g_knockDrag.install(at(0xa6cfba),knockback_x86::drag,7) &&
        g_knockGravity.install(at(0xa6d011),knockback_x86::gravity,6);
    if (!knock) g_knockDrag.uninstall();
    const bool flight=knock &&
        matches(0xa6cd60,"\x55\x8b\xec\x83\xe4\xf0\x83\xec\x24\x53\x56\x8b\x75\x0c\x57\x8b\xf9\x8b\x47\x18",20) &&
        matches(0xa6ce00,"\x89\x5f\x18\x5f\x5e\x5b",6) &&
        matches(0xa6cf22,"\xd9\x86\x88\x00\x00\x00\x8b\xb6\xc0\x00\x00\x00\xd9\x5c\x24\x18",16) &&
        matches(0xa6cf32,"\xd9\xee\xd8\x5b\x04\xdf\xe0\xf6\xc4\x05\x7a\x04\xd9\x06\xeb\x03\xd9\x46\x04",19) &&
        g_knockFlight.install(at(0xa6cd60),knock_update,6);
    log_line("NI_DRAG: flight=%d",flight);
    bool prop=ok && matches(0x9a5435,"\xD9\x44\x24\x24\xD9\xC0\xD8\x63\x14\xD8\x0A",11) &&
        matches(0x9a5453,"\xDD\xD9\x8B\xCE\xDE\xE9\xD9\x5C\x24\x24",10) &&
        g_bodyDrag.install(at(0x9a5455),body_drag,8);
    log_line("NI_DRAG: knockback=%d dynamic=%d",knock,prop);
}
#endif
InlineHook g_hook_save_init;
InlineHook g_hook_chf_load;
#if defined(_M_IX86)
InlineHook g_chfNext,g_chfSample,g_chfQueue;
using ChfDecode=void(__thiscall*)(void*,uint32_t*,void*,uint32_t);
using ChfQueue=void(__thiscall*)(void*,uint32_t*);
ChfDecode g_chfDecode{};
chf::Archive g_archive;
std::atomic<bool> g_cached{};

void __fastcall chf_queue(void* self,void*,uint32_t* stream) {
    // Never enqueue a read into a slot which may be reused on rewind.
    // The decoder consumes its own private copy at the normal poll point.
    if (!g_cached.load(std::memory_order_acquire))
        g_chfQueue.original<ChfQueue>()(self,stream);
}
bool read_chf_clip(void* self,uint32_t* stream,uint32_t count) {
    const uint32_t next=stream[4],chunk=stream[2];
    if (next>=2 || !chunk || chunk>=count) return false;
    auto slot=stream+0x13c/4+next;
    if (*slot) return true;
    const auto keys=*reinterpret_cast<const int32_t**>(static_cast<char*>(self)+0x58);
    if (!keys) return false;
    const auto e=g_archive.find(keys[chunk-1]);
    if (!e.size) return false;
    auto scratch=_aligned_malloc(e.size,16);
    if (!scratch) return false;
    std::memcpy(scratch,g_archive.bytes+e.offset,e.size);
    // B6D440 transfers an owned clip reference into the empty slot.
    g_chfDecode(self,slot,scratch,e.size);
    _aligned_free(scratch);
#if defined(EM2DX_TRAVEL_TEST)
    static std::atomic<unsigned> hits{};
    const auto n=hits.fetch_add(1)+1;
    if (n<=3 || !(n%256) || !*slot)
        log_line("CHF: cached clips=%u size=%u decoded=%d",n,e.size,!!*slot);
#endif
    return *slot!=0;
}
using ChfSample = void(__thiscall*)(void*,void**,float*,float,uint32_t*);
void __fastcall chf_sample(void* self,void*,void** clip,float* offset,float time,uint32_t* stream) {
    // Multiple animation jobs sample the same stream. Selection can
    // consume an asynchronous read, release its buffer and swap slots.
    // Protect that whole operation, including the rewind path. The
    // actual bone interpolation remains outside the critical section.
    static SRWLOCK locks[256]{};
    const auto key=reinterpret_cast<uintptr_t>(stream);
    const auto index=((key>>4)^(key>>12))&255;
    auto lock=&locks[index];
#if defined(EM2DX_TRAVEL_TEST)
    static std::atomic<uintptr_t> owner[256]{};
    static std::atomic<unsigned> conflicts{};
    if (!TryAcquireSRWLockExclusive(lock)) {
        const bool same=owner[index].load()==key;
        AcquireSRWLockExclusive(lock);
        if (same && conflicts.fetch_add(1)<4) log_line("CHF: concurrent samples on same stream");
    }
    owner[index].store(key);
#else
    AcquireSRWLockExclusive(lock);
#endif
    g_chfSample.original<ChfSample>()(self,clip,offset,time,stream);
#if defined(EM2DX_TRAVEL_TEST)
    owner[index].store(0);
#endif
    ReleaseSRWLockExclusive(lock);
}
using ChfNext = bool(__thiscall*)(void*,const uint32_t*);
bool __fastcall chf_next_ready(void* self,void*,uint32_t* stream) {
    // B6D290 releases the current clip before swapping the two slots.
    // B6D4A0 also returns true at the end marker (next chunk == 0)
    // without populating a slot. A sample just beyond the last key
    // then rotates into null and B6DC16 reads its duration. Use the
    // native last-pose wait (B6DC63) until rewind or a valid successor.
    const auto count=*reinterpret_cast<const uint32_t*>(static_cast<const char*>(self)+0x38);
    if (count>1 && g_cached.load(std::memory_order_acquire) && !stream[8] && stream[10]==UINT32_MAX)
        return read_chf_clip(self,stream,count);
    if (!g_chfNext.original<ChfNext>()(self,stream)) return false;
    if (count<=1) return true;
    const auto next=stream[0x10/4];
    if (next<2 && stream[0x13c/4+next]) return true;
    static std::atomic<unsigned> reports{};
    if (reports.load(std::memory_order_relaxed)<6 && reports.fetch_add(1)<6)
        log_line("CHF: holding last pose chunk=%u/%u next=%u slot=%u state=%u",
                 stream[1],count,stream[2],next,stream[6]);
    return false;
}
#endif
InlineHook g_hook_save_endgame;
InlineHook g_hook_set_max_fps;
#if defined(_M_IX86)
InlineHook g_stimulus;
InlineHook g_movie_surface;

// Steam A23ABA opens a movie, then A23AC1 builds its surface regardless of
// the open result. A231BC reads height through the first word of the object.
// Fail like the native renderer check at A231A1 before changing Bink allocators.
bool __fastcall prepareMovieSurface(uint8_t* movie,void*) {
    if(!movie || !coop::players::field<void*>(movie,0)) {
        log_line("MOVIE: skipped surface setup for unopened stream");
        return false;
    }
    using Original=bool(__thiscall*)(uint8_t*);
    return g_movie_surface.original<Original>()(movie);
}
bool installMovieGuard() {
    const auto& g=coop::players::game();
    return g.base && g.match(0xa23130,"\x53\x56\x57\x8b\xf9\x8b\x0d") &&
        g.get<uintptr_t>(0xa23137)==g.at(0x13f8598) &&
        g.match(0xa2319d,"\x85\xc0\x75\x06\x5f\x5e\x32\xc0\x5b\xc3") &&
        g.match(0xa231ba,"\x8b\x07\x8b\x48\x04\x8b\x10") &&
        g_movie_surface.install(reinterpret_cast<void*>(g.at(0xa23130)),reinterpret_cast<void*>(&prepareMovieSurface),5);
}

// The engine's StimulusEvent_Instigator is the recipient. 970830 copies
// that handle to +8 and the weapon or actor handle to +C. A08D90 resolves
// +8 and sends each (type, amount, source) to its vulnerability component.
namespace hits {
using namespace coop::players;
unsigned team(const Game& g,Object actor) {
    auto map=field<Object>(actor,0x4c), list=field<Object>(actor,0x20);
    if (!map || !list) return 0;
    auto key=g.get<uint8_t>(0x1415ad8);
    if (key==255) return 0;
    auto index=map[key];
    if (index==255) return 0;
    auto component=field<Object>(list,index*4);
    if (!component) return 0;
    auto self=component-0x14;
    using GetTeam=unsigned(__thiscall*)(Object);
    return field<GetTeam>(field<Object>(self,0),8)(self);
}
Object owner(const coop::armor::Engine& engine,Object actor,uintptr_t slot,const char* expected) {
    auto key=engine.g.get<Object>(slot);
    if (!key || !field<const char*>(key,4) || strcmp(field<const char*>(key,4),expected)) return nullptr;
    Object result=nullptr;
    using Read=bool(__thiscall*)(Object,Object,Object*,unsigned);
    if (!field<Read>(field<Object>(actor,0),0x9c)(actor,key+4,&result,0) || !result || result==actor)
        return nullptr;
    uint32_t id=0;
    using ToId=void(__thiscall*)(Object,uint32_t*,Object);
    reinterpret_cast<ToId>(engine.g.at(0x95c9d0))(engine.entities,&id,result);
    return id && engine.resolve(id)==result ? result : nullptr;
}
bool route(Object event) {
    const auto& g=game();
    auto& contact=*reinterpret_cast<blotling::Contact*>(event);
    coop::armor::Engine engine{g,nullptr,g.get<Object>(0x1415928),
                              g.get<Object>(0x1415dc4),nullptr};
    const auto scale=tuning::allyScale();
    return contact.route(g.at(0x128650c),engine,[&](Object actor){ return team(g,actor); },
        [&](Object actor,unsigned kind){
            return kind ? owner(engine,actor,0x1417834,"Source Entity")
                        : owner(engine,actor,0x1417854,"Parent Entity");
        },g.get<const float*>(0x1426e68),[&](unsigned type,float amount) {
            using Add=void(__thiscall*)(Object,unsigned,float);
            reinterpret_cast<Add>(g.at(0xa08f20))(event,type,amount);
        },scale.power,scale.slow);
}
void __fastcall effective(Object event,void*,Object center,unsigned direct) {
#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
    auto& before=*reinterpret_cast<const blotling::Contact*>(event);
    if (before.count && before.types && before.amounts)
        log_line("ALLY_CONTACT: source=%u target=%u first=%u amount=%.3f",before.source,before.target,before.types[0],before.amounts[0]);
#endif
    const bool converted=tuning::usePaint() && route(event);
    using Original=void(__thiscall*)(Object,Object,unsigned);
    g_stimulus.original<Original>()(event,center,direct);
    static std::atomic<unsigned> logged{};
    if (!converted || logged.fetch_add(1)>=16) return;
    // The vulnerability pass may reject paint even if conversion succeeded.
    const auto& hit=*reinterpret_cast<const blotling::Contact*>(event);
    float base=0,applied=0;
    for (unsigned i=0;i<hit.count;++i) if (hit.types[i]==blotling::paint) {
        base+=hit.amounts[i];
        if (hit.effective && i<hit.effectiveCount) applied+=hit.effective[i];
    }
    log_line("BLOTLING: converted to paint source=%u target=%u base=%.3f effective=%.3f evaluated=%u/%u",
             hit.source,hit.target,base,applied,hit.effectiveCount,hit.count);
}
bool install() {
    const auto& g=game();
    return coop::armor::verified(g) &&
        g.match(0xa08d90,"\x83\xec\x08\x53\x55\x56\x8b\xf1\x83\x7e\x08\x00") &&
        g.match(0xa08e87,"\x8b\x46\x5c\x8b\x4e\x50\xd9\x04\xb8") &&
        g.match(0xa08f20,"\x56\x57\x8b\xf9\x8b\x4f\x54") &&
        g.match(0xa08f4a,"\x83\x7c\x24\x0c\x01\x75\x31") &&
        g.match(0xa08f5c,"\xc7\x44\x24\x14\x0b\x00\x00\x00") &&
        g.get<uintptr_t>(0xae2161)==g.at(0x1426e68) &&
        g.get<uintptr_t>(0xae4922)==g.at(0x1426e68) &&
        g.get<uintptr_t>(0x970859)==g.at(0x128650c) &&
        g.get<uintptr_t>(0x988046)==g.at(0x1415ad8) &&
        g.match(0x98805f,"\x8d\x48\xec\x85\xc9\x74\x0a\x8b\x01\x8b\x50\x08\xff\xd2") &&
        g.get<uintptr_t>(0x9cb13d)==g.at(0x1417854) &&
        g.get<uintptr_t>(0x9cac81)==g.at(0x1417834) &&
        g.match(0x100e351,"\x8b\x90\x9c\x00\x00\x00\x8d\x4c\x24\x18") &&
        g.match(0x95c9d0,"\x8b\x44\x24\x08\x85\xc0\x75\x0d") &&
        g_stimulus.install(reinterpret_cast<void*>(g.at(0xa08d90)),reinterpret_cast<void*>(effective),6);
}
} // namespace hits
#endif
InlineHook g_hook_dialog_speaker;
InlineHook g_hook_bone_guard;
InlineHook g_hook_costume_unlock;
InlineHook g_hook_costume_pack;
std::atomic<uint32_t> g_bone_sanitize_hits{0};
std::atomic<bool> g_paletteMismatch{false};

uint8_t* resolve_rva(uintptr_t static_va, const char* check_sig) {
    HMODULE mod = GetModuleHandleW(nullptr);
    if (!mod || static_va < addrs::kImageBase) return nullptr;
    uint8_t* addr = reinterpret_cast<uint8_t*>(mod) + (static_va - addrs::kImageBase);
    if (check_sig && !find_pattern(addr, 24, check_sig)) {
        log_line("live_hooks: byte mismatch at %p (static VA 0x%08X)", addr, static_cast<unsigned>(static_va));
        return nullptr;
    }
    return addr;
}

// __thiscall SaveGameManager::SaveGame_InitialModule::Serialize(Archive&, SaveFlags)
using SaveInitSerialize_t = void(__fastcall*)(void* self, void* edx_unused, void* archive, uint32_t flags);

void __fastcall detour_save_init_serialize(void* self, void* edx_unused, void* archive, uint32_t flags) {
    auto orig = g_hook_save_init.original<SaveInitSerialize_t>();
    if (orig) orig(self, edx_unused, archive, flags);

    if (self) {
        auto* slot_hdr = *reinterpret_cast<InitialSaveSlotHeader**>(static_cast<uint8_t*>(self) + 4);
        if (slot_hdr) {
            // Slot previews also serialize here. Never promote another
            // campaign's count to the active playthrough.
            FlightRecorder::instance().record(
                0, "SAVE_INIT_SER", "SaveGame_InitialModule::Serialize",
                static_cast<float>(slot_hdr->num_playthroughs),
                slot_hdr->start_new_game ? 1.0f : 0.0f,
                static_cast<float>(flags), 0.0f);
        }
    }
}

// __thiscall (passes ecx = this, prologue = 83 EC 14 (3) + 56 (1) + 57 (1) + 33 F6 (2) = 7 bytes)
#if defined(_M_IX86)
bool load_chf_cache() {
    if (!g_chfQueue.is_installed()) return false;
    const auto count=*reinterpret_cast<const uint32_t*>(resolve_rva(addrs::kChfCount,nullptr));
    const auto index=*reinterpret_cast<const void**>(resolve_rva(addrs::kChfTable,nullptr));
    if (count!=2191 || !index) return false;
    wchar_t path[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr,path,MAX_PATH)>=MAX_PATH) return false;
    auto slash=wcsrchr(path,L'\\');
    if (!slash || wcscpy_s(slash+1,MAX_PATH-(slash+1-path),L"animations.chf")) return false;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    constexpr DWORD length=27918464;
    LARGE_INTEGER size{};
    auto p=GetFileSizeEx(file,&size) && size.QuadPart==length ?
        static_cast<uint8_t*>(VirtualAlloc(nullptr,length,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)) : nullptr;
    DWORD read{},old{};
    const bool ok=p && ReadFile(file,p,length,&read,nullptr) && read==length &&
        VirtualProtect(p,length,PAGE_READONLY,&old) && g_archive.open(p,length,index,count);
    CloseHandle(file);
    if (p && !ok) VirtualFree(p,0,MEM_RELEASE);
    return ok;
}
#endif
using ChfLoad_t = uint32_t(__fastcall*)(void* self, void* edx_unused);

uint32_t __fastcall detour_chf_load(void* self, void* edx_unused) {
    FlightRecorder::instance().record(0, "CHF_LOAD_BEGIN", "animations.chf");
    auto orig = g_hook_chf_load.original<ChfLoad_t>();
    uint32_t ret = orig ? orig(self, edx_unused) : 0;
    FlightRecorder::instance().record(0, "CHF_LOAD_END", "done", static_cast<float>(ret));
    log_line("CHF loader finished (ret=0x%08X)", ret);
#if defined(_M_IX86)
    static const bool cached=load_chf_cache();
    g_cached.store(cached,std::memory_order_release);
    log_line("CHF: verified clip cache=%d",cached);
#endif
    return ret;
}

using SaveEndGame_t = int(__cdecl*)(void* lua_state);

int __cdecl detour_save_endgame(void* lua_state) {
    auto orig = g_hook_save_endgame.original<SaveEndGame_t>();
    int ret = orig ? orig(lua_state) : 0;
    // The call requests a checkpoint. It can be deferred or rejected.
    // Leave the playthrough counter and local achievement to confirmation.
    ++statue::saveRequests;
    FlightRecorder::instance().record(0, "ENDGAME_REQUEST", "SaveEndGame", 0.f);
    return ret;
}

// __thiscall NiApplication::SetMaxFrameRate(float fMax) -> ret 4
using SetMaxFrameRate_t = void(__fastcall*)(void* self, void* edx_unused, float max_fps);

void __fastcall detour_set_max_fps(void* self, void* edx_unused, float requested_fps) {
    const unsigned cap=frameLimit();
    float target = cap ? static_cast<float>(cap) : 1000.0f;
    log_line("SetMaxFrameRate intercepted: game requested %.1f -> overriding to %.1f", requested_fps, target);
    auto orig = g_hook_set_max_fps.original<SetMaxFrameRate_t>();
    if (orig) orig(self, edx_unused, target);
}

// 00997CFC pushes conversation, output and then the dialog record.
struct DialogPrefix {
    uint32_t type;
    const char* text; // 997775 -> 484480, dialogText (Scaleform string)
    const char* speaker;
};
static_assert(offsetof(DialogPrefix,speaker)==8);
using CreateDialogScriptObject_t = void(__cdecl*)(DialogPrefix*, void*, uint32_t);

// Read the active sequence exactly as Steam IsSequencePlaying does.
// A conversation can share a voice ID with a different Gremlin in town.
const char* active_sequence() {
#if defined(_M_IX86)
    using namespace coop::players;
    const auto& g=game();
    static const bool valid=g.base && g.get<uintptr_t>(0xa4ebad)==g.at(0x1425604) &&
        g.match(0xa4ebb1,"\x8b\x4e\x54\x83\xc6\x54\xe8\x34\x8d\x0b\x00") &&
        g.match(0xb078f0,"\x8a\x41\x24\xc3") &&
        g.match(0xa4ebcf,"\x8b\x0e\xe8\xda\x8e\x0b\x00\x8b\xc8\xe8\x63\x85\x0b\x00\x8b\x10") &&
        g.match(0xb07ab0,"\x83\x79\x04\x00\x7e\x05\x8b\x01\x8b\x00\xc3\x8b\x41\x14\xc3") &&
        g.match(0xb07140,"\x8b\xc1\xc3");
    auto mgr=valid?g.get<Object>(0x1425604):nullptr;
    auto seq=mgr?field<Object>(mgr,0x54):nullptr;
    if (seq && field<uint8_t>(seq,0x24)) {
        auto stack=field<Object>(seq,0);
        auto current=field<int>(seq,4)>0 ? (stack?field<Object>(stack,0):nullptr):field<Object>(seq,0x14);
        if (current) return field<const char*>(current,0);
    }
#endif
    return nullptr;
}

void __cdecl detour_create_dialog_script_object(DialogPrefix* input, void* output, uint32_t conversation) {
    const char* saved_speaker = nullptr;
    const char** speaker_slot = nullptr;
    bool swapped = false;

    if (input && originalNames()) {
        speaker_slot = &input->speaker;
        const char* cur = *speaker_slot;
        if (cur) {
            const char* resolved = resolve_dialog_speaker(cur, input->text, active_sequence());
            if (resolved && resolved != cur) {
                saved_speaker = cur;
                *speaker_slot = resolved;
                swapped = true;
                log_line("GREMLIN_DIALOG: '%s' -> '%s'", cur, resolved);
            } else if (strcmp(cur, "Blue Gremlin") == 0 || strcmp(cur, "Green Gremlin") == 0 ||
                       strcmp(cur, "Purple Gremlin") == 0 || strcmp(cur, "Yellow Gremlin") == 0) {
                log_line("GREMLIN_DIALOG: stripped speaker='%s' (unmatched or ambiguous dialogue)", cur);
            }
        }
    }

    auto orig = g_hook_dialog_speaker.original<CreateDialogScriptObject_t>();
    if (orig) orig(input, output, conversation);
    if (swapped && speaker_slot) {
        *speaker_slot = saved_speaker;
    }
    static unsigned seen=0;
    if (++seen<=12) log_line("NI_DIALOG: returned type=%u conversation=%u", input?input->type:0, conversation&255);
}

// 0042C050 loads the second argument as a table of world pointers.
// 0042C0B6 advances the third argument by sizeof(NiTransform).
using CalcBoneMatricesInner_t = void(__cdecl*)(const palette::Transform*, const palette::Transform* const*,
    const palette::Transform*, float*, uint32_t, uint32_t);

void guard_bone_matrices(float* out_3x4, uint32_t bone_count);

// Default cinematic guard. Always run the original kernel, even when a
// diagnostic marker was present but the extended signature failed.
void __cdecl detour_calc_bone_matrices_inner(const palette::Transform* inv_root,
                                             const palette::Transform* const* bone_worlds,
                                             const palette::Transform* skin_to_bone, float* out_3x4,
                                             uint32_t bone_count, uint32_t unused) {
    auto orig = g_hook_bone_guard.original<CalcBoneMatricesInner_t>();
    if (!orig) return;
    orig(inv_root,bone_worlds,skin_to_bone,out_3x4,bone_count,unused);
    guard_bone_matrices(out_3x4,bone_count);
}

void __cdecl experimental_bone_palette(const palette::Transform* inv_root,
                                             const palette::Transform* const* bone_worlds,
                                             const palette::Transform* skin_to_bone, float* out_3x4,
                                             uint32_t bone_count, uint32_t unused) {
    auto orig = g_hook_bone_guard.original<CalcBoneMatricesInner_t>();
    if (!orig) return;
    auto native=[&]{ orig(inv_root,bone_worlds,skin_to_bone,out_3x4,bone_count,unused); };
    const auto mode=palette::precision();
    static thread_local bool entered=false;
    if (!entered) {
        entered=true;
        log_line("NI_PALETTE: entered thread=%u bones=%u precision=%u",
                 GetCurrentThreadId(),bone_count,mode==palette::Precision::Native?0u:
                 mode==palette::Precision::Double?53u:24u);
    }
    if (mode!=palette::Precision::Native && !unused && bone_count<=256 &&
        !g_paletteMismatch.load(std::memory_order_relaxed) &&
        palette::separate(inv_root,bone_worlds,skin_to_bone,out_3x4,bone_count)) {
        static thread_local palette::Audit single,wide;
        auto& audit=mode==palette::Precision::Double?wide:single;
        if (audit.sample()) {
            auto clock=[] { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; };
            if (palette::compare(audit,mode,inv_root,bone_worlds,skin_to_bone,out_3x4,bone_count,native,clock)) {
                if (audit.mismatch) g_paletteMismatch.store(true,std::memory_order_relaxed);
                if (audit.report()) {
                    LARGE_INTEGER freq;
                    QueryPerformanceFrequency(&freq);
                    const double ns=1.e9/(double(freq.QuadPart)*audit.matrices);
                    log_line("NI_PALETTE: thread=%u precision=%u samples=%u bones=%u mismatch=%d native_ns_bone=%.2f simd_ns_bone=%.2f",
                             GetCurrentThreadId(),mode==palette::Precision::Double?53:24,audit.samples,
                             audit.matrices,audit.mismatch,audit.nativeTicks*ns,audit.fastTicks*ns);
                }
                if (!audit.mismatch) return;
            }
        } else {
            if (palette::calculate(mode,inv_root,bone_worlds,skin_to_bone,out_3x4,bone_count)) return;
            native();
        }
    } else native();
    guard_bone_matrices(out_3x4,bone_count);
}

void guard_bone_matrices(float* out_3x4, uint32_t bone_count) {
    if (!out_3x4 || bone_count == 0 || bone_count > 1024) return;

    static const Mat4 kIdentity{{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    }};
    for (uint32_t i = 0; i < bone_count; ++i) {
        float* m12 = out_3x4 + static_cast<size_t>(i) * 12u;
        if (palette::finiteMatrix(m12)) continue;
        Mat4 tmp{};
        memcpy(tmp.m, m12, 12u * sizeof(float));
        tmp.m[15] = 1.0f;
        if (sanitize_bone_matrix(tmp, kIdentity, g_bone_sanitize_hits.load(), "bone_kernel", i)) {
            memcpy(m12, tmp.m, 12u * sizeof(float));
            const auto hits=++g_bone_sanitize_hits;
            if (hits <= 8 || (hits % 64) == 0) {
                log_line("IGC_GUARD: sanitized NaN/Inf bone matrix #%u (bone=%u/%u)",
                         hits, i, bone_count);
            }
        }
    }
}

// __thiscall CostumeManager::IsCostumePieceUnlocked(const char* name, int pieceIdx) -> ret 8
using IsCostumePieceUnlocked_t = bool(__fastcall*)(void* self, void* edx_unused, const char* name, int piece_idx);

bool __fastcall detour_is_costume_piece_unlocked(void* self, void* edx_unused, const char* name, int piece_idx) {
    if (name && name[0] != '\0') {
        const CostumeEntry* entry = CostumeRegistry::instance().find(name);
        if (entry && !entry->is_vanilla) {
            return entry->unlocked;
        }
    }
    auto orig = g_hook_costume_unlock.original<IsCostumePieceUnlocked_t>();
    return orig ? orig(self, edx_unused, name, piece_idx) : false;
}

// __thiscall CostumeManager::GetCostumePackName(NiFixedString& out, const char* costumeName) -> ret 8
using GetCostumePackName_t = void*(__fastcall*)(void* self, void* edx_unused, void* out_str, const char* costume_name);

void* __fastcall detour_get_costume_pack_name(void* self, void* edx_unused, void* out_str, const char* costume_name) {
    if (costume_name && costume_name[0] != '\0') {
        const CostumeEntry* entry = CostumeRegistry::instance().find(costume_name);
        if (entry && !entry->is_vanilla) {
            log_line("COSTUME_PACK: custom '%s' -> '%s'", costume_name, entry->pak_or_path.c_str());
        }
    }
    auto orig = g_hook_costume_pack.original<GetCostumePackName_t>();
    return orig ? orig(self, edx_unused, out_str, costume_name) : out_str;
}

} // namespace

#if defined(EM2DX_ALLY_TEST) && defined(EM2DX_NET_TEST) && defined(EM2DX_TRAVEL_TEST)
#include "../../tests/ally_trial.hpp"
#endif

void enable_simulation_landmarks(bool enabled) {
    AcquireSRWLockExclusive(&simLock);
    simCount=0;
    simOverwritten=0;
    measureSimulation.store(enabled,std::memory_order_relaxed);
    ReleaseSRWLockExclusive(&simLock);
}

SimulationLandmarks take_simulation_landmarks(long long previousPresent,long long firstDip,
                                             double msPerTick) {
    if (!measureSimulation.load(std::memory_order_relaxed)) return {};
    SimulationLandmarks result;
    long long first=0,last=0,start=0,end=0,cursor=0;
    AcquireSRWLockExclusive(&simLock);
    // If a no-draw gap wrapped the ring, old events are irrelevant. Suppress
    // the entire sample if any event in this frame could have been lost.
    if (previousPresent>simOverwritten && firstDip>=previousPresent && msPerTick>0) {
        if (acceptedClock) {
            const auto hi=acceptedClock[1],lo=acceptedClock[0];
            const auto tick=static_cast<long long>((uint64_t(hi)<<32)|lo);
            if (hi==acceptedClock[1] && tick>=previousPresent && tick<=firstDip)
                result.frameAccepted=float((tick-previousPresent)*msPerTick);
        }
        const unsigned count=simCount<eventCapacity?simCount:eventCapacity;
        for (unsigned i=0;i<count;++i) {
            const auto& e=simEvents[i];
            if (e.begin<previousPresent || e.end>firstDip || e.end<e.begin) continue;
            switch (e.kind) {
            case Landmark::Character:
                if (!first || e.begin<first) first=e.begin;
                if (e.end>last) last=e.end;
                ++result.characters;
                break;
            case Landmark::WorldStart:
                if (!start || e.begin<start) start=e.begin;
                break;
            case Landmark::WorldStep:
                if (e.end>end) end=e.end;
                ++result.steps;
                break;
            case Landmark::Cursor:
                if (!cursor || e.begin<cursor) cursor=e.begin;
                break;
            }
        }
    }
    simCount=0;
    simOverwritten=0;
    ReleaseSRWLockExclusive(&simLock);
    auto ms=[&](long long t){return t?float((t-previousPresent)*msPerTick):-1.f;};
    result.firstCharacter=ms(first);
    result.lastCharacter=ms(last);
    result.worldStart=ms(start);
    result.worldEnd=ms(end);
    result.firstCursor=ms(cursor);
    return result;
}

// One-process control for measurements. Leave the game's frame limiter,
// physics and input routines intact, including throughout level load.
static bool nativeTiming=false;
bool native_timing_probe() { return nativeTiming; }

uint32_t ink_launch(const float* position) {
#if defined(_M_IX86)
    if (!observeLaunch) return 0;
    // A host tick or the stock Mickey draw can consume a launch. Return
    // the same serial to both cameras even if presentation was skipped.
    static uint32_t serial=0;
    const auto now=GetTickCount64();
    AcquireSRWLockExclusive(&motionLock);
    for (auto& p:launches) {
        if (!p.stamp || now-p.stamp>100) continue;
        const float x=p.x-position[0],y=p.y-position[1],z=p.z-position[2];
        if (x*x+y*y+z*z<.45f*.45f) {
            ++serial;
            p.stamp=0;
#ifdef EM2DX_NET_TEST
            log_line("INK: native launch %u offset=%.3f %.3f %.3f",serial,x,y,z);
#endif
        }
    }
    const auto result=0x4a530000u|(serial&0xffffu);
    ReleaseSRWLockExclusive(&motionLock);
    return result;
#else
    return 0;
#endif
}

bool motion_roles_needed() {
#if defined(_M_IX86)
    return groundActorLayout;
#else
    return false;
#endif
}

void set_motion_players(uintptr_t mickey,uintptr_t oswald,bool ai) {
#if defined(_M_IX86)
    aiCompanion.store(ai?oswald:0,std::memory_order_relaxed);
    if (!tracingMotion.load(std::memory_order_relaxed)) return;
    AcquireSRWLockExclusive(&motionLock);
    if (tracingMotion) motionRoles={mickey,oswald,ai};
    ReleaseSRWLockExclusive(&motionLock);
#endif
}

void motion_trace_frame(unsigned frame,bool finished) {
#if defined(_M_IX86)
    AcquireSRWLockExclusive(&motionLock);
    motionFrame=frame;
    motionRoles={};
    if (!frame) motionCount=0;
    tracingMotion=!finished;
    ReleaseSRWLockExclusive(&motionLock);
    if (!finished || !motionCount) return;
    if (auto out=fopen("em2dx-motion.tmp","w")) {
        fprintf(out,"frame,owner,before,after,support,dt,x,y,z,vy,out,native,vx,vz,outX,outZ,knockCalls,loss,retained,gravityTime,dragX,dragY,dragZ,"
                    "nx,ny,nz,surfaceX,surfaceY,surfaceZ,excess,axisLR,axisUD,wantJump,filtered,gain,player,ai,gx,gy,gz,knockPhase,knockNext,flightCorrected,knockRawY,rampAdjusted\n");
        for (unsigned i=0;i<motionCount;++i) {
            const auto& s=motion[i];
            fprintf(out,"%u,%08X,%u,%u,%u,%.9f,%.7f,%.7f,%.7f,%.7f,%.7f,%d,%.7f,%.7f,%.7f,%.7f,%u,%.9g,%.9g,%.9g,%.7f,%.7f,%.7f,"
                        "%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%.8g,%u,%u,%.8g,%u,%u,%.8g,%.8g,%.8g,%u,%u,%u,%.9g,%u\n",
                s.frame,s.owner,s.before,s.after,s.support,s.dt,s.x,s.y,s.z,s.incoming,s.outgoing,nativeTiming,
                s.vx,s.vz,s.outX,s.outZ,s.knock.calls,s.knock.loss,s.knock.retained,s.knock.gravityTime,
                s.knock.initial[0],s.knock.initial[1],s.knock.initial[2],
                s.normal[0],s.normal[1],s.normal[2],s.surface[0],s.surface[1],s.surface[2],s.excess,
                s.axisLR,s.axisUD,s.wantJump,s.filtered,s.gain,s.player,s.ai,s.gravity[0],s.gravity[1],s.gravity[2],
                s.phase,s.next,s.corrected,s.rawY,s.rampAdjusted);
        }
        if (!fclose(out)) MoveFileExW(L"em2dx-motion.tmp",L"em2dx-controller.csv",MOVEFILE_REPLACE_EXISTING);
    }
#endif
}

const LiveHookStatus& install_live_hooks() {
    g_status = LiveHookStatus{};
    HMODULE mod = GetModuleHandleW(nullptr);
    log_line("live_hooks: main module base=%p (delta=+0x%08X)",
             mod, static_cast<unsigned>(reinterpret_cast<uintptr_t>(mod) - addrs::kImageBase));

#if defined(_M_IX86)
    auto entry=reinterpret_cast<uint8_t*>(mod)+(0xec6730-addrs::kImageBase);
    auto activation=find_pattern(entry,37,"53 8B 5C 24 08 56 57 53 8B F9 E8 91 2D E2 FF 84 DB 0F 85 AF 00 00 00 8B 35 ?? ?? ?? ?? 55 8B CE E8 0B 5E AB FF");
    auto baseHandler=find_pattern(reinterpret_cast<uint8_t*>(mod)+(0xce94d0-addrs::kImageBase),11,"8A 44 24 04 83 EC 28 56 57 8B F9");
    if (activation && baseHandler) {
        memcpy(&g_activationState,activation+25,sizeof(g_activationState));
        g_baseActivation=reinterpret_cast<ActivationFn>(baseHandler);
        if (reinterpret_cast<uintptr_t>(g_activationState)==reinterpret_cast<uintptr_t>(mod)+0x1415aac-addrs::kImageBase)
            g_activation.install(activation,reinterpret_cast<void*>(&on_activation),5);
    }
    nativeTiming=DeleteFileW(L"em2dx_native_timing.flag")!=FALSE;
    acceptedClock=verified_frame_clock(mod);
    log_line("NI_TIMING: native control=%d",nativeTiming);
    auto observer=entry+(0xe80670-0xec6730);
    auto imageBase=reinterpret_cast<const uint8_t*>(mod);
    groundActorLayout=
        !memcmp(imageBase+(0xa6aef4-addrs::kImageBase),"\x8b\x9e\xc0\x00\x00\x00",6) &&
        !memcmp(imageBase+(0xa6b64a-addrs::kImageBase),"\x8b\x43\x34\xd9\x5c\x24\x18\x85\xc0\x74\x28\x8b\x48\x4c",14);
    bool observed=memcmp(observer,"\x55\x8B\xEC\x83\xE4\xF0\x83\xEC\x24\x53\x8B\x5D\x08\x8B\x83\xA0\x00\x00\x00",19)==0 &&
        memcmp(observer+0x8d,"\x57\xFF\xD0\x80\x7F\x34\x00",7)==0 &&
        g_motionObserver.install(observer,observe_motion,6);
    observeLaunch=observed;
    log_line("NI_TIMING: context observer=%d",observed);
    if (DeleteFileW(L"em2dx_mesh_skin.flag")) {
        const auto image=reinterpret_cast<uint8_t*>(mod);
        auto skin=image+(0xb32ea0-addrs::kImageBase);
        const bool skinObserved=
            !memcmp(skin,"\x81\xec\xbc\x00\x00\x00\x53\x55\x56\x57\x8b\x8c\x24\xd0\x00\x00\x00\x8b\x41\x0c\x89\x44\x24\x58",24) &&
            !memcmp(skin+0x7f4,"\x5f\x5e\x5d\x5b\x81\xc4\xbc\x00\x00\x00\xc2\x04\x00",13) &&
            !memcmp(image+(0x12bb194-addrs::kImageBase),&skin,sizeof(skin)) &&
            g_meshSkin.install(skin,reinterpret_cast<void*>(&observe_mesh_skin),6);
        log_line("NI_MESH_SKIN: observer=%d",skinObserved);
    }
    if (!nativeTiming) install_world_steps(mod);
#endif
    if (uint8_t* addr = resolve_rva(addrs::kSaveGameInitialSerialize, "56 8B F1 8B 46 04 85 C0 74 40")) {
        g_status.save_initial_serialize =
            g_hook_save_init.install(addr, reinterpret_cast<void*>(&detour_save_init_serialize), 6);
    }

    if (uint8_t* addr = resolve_rva(addrs::kAnimationsChfLoad, "83 EC 14 56 57 33 F6 56 68 ?? ?? ?? ??")) {
        g_status.chf_loader =
            g_hook_chf_load.install(addr, reinterpret_cast<void*>(&detour_chf_load), 7);
    }

#if defined(_M_IX86)
    if (auto addr=resolve_rva(addrs::kChfSample,"D9 EE 53 D9 44 24 10 55 DD E1 56 8B 74 24 1C")) {
        const bool active=g_chfSample.install(addr,reinterpret_cast<void*>(&chf_sample),7);
        log_line("CHF: stream serialization=%d",active);
    }
    if (auto addr=resolve_rva(addrs::kChfNextReady,"56 57 8B F9 83 7F 38 01 0F 84 E0 00 00 00")) {
        const bool active=g_chfNext.install(addr,reinterpret_cast<void*>(&chf_next_ready),8);
        log_line("CHF: clip transition guard=%d",active);
        if (active && g_chfSample.is_installed() && g_status.chf_loader) {
            g_chfDecode=reinterpret_cast<ChfDecode>(resolve_rva(addrs::kChfDecode,
                "8B 4C 24 08 56 85 C9 74 31 8B 44 24 10 85 C0 74 29"));
            // Leave the single-clip branch intact; relocate push edi and mov edi,[esp+8].
            auto queue=resolve_rva(addrs::kChfQueue,"83 79 38 01 74 5F 57 8B 7C 24 08 8B 47 08 85 C0");
            if (g_chfDecode && queue) g_chfQueue.install(queue+6,reinterpret_cast<void*>(&chf_queue),5);
        }
    }
#endif
    if (uint8_t* addr = resolve_rva(addrs::kIScriptSaveEndGame, "83 EC 60 8B 44 24 64 56 57 8D 4C 24 10")) {
        g_status.save_endgame =
            g_hook_save_endgame.install(addr, reinterpret_cast<void*>(&detour_save_endgame), 7);
    }

    if (auto addr=resolve_rva(addrs::kNiAppSetMaxFrameRate, addrs::kSigNiAppSetMaxFrameRate); addr && !nativeTiming) {
        g_status.set_max_fps =
            g_hook_set_max_fps.install(addr, reinterpret_cast<void*>(&detour_set_max_fps), 6);
        log_line("live_hooks: SetMaxFrameRate hook=%d (addr=%p)", g_status.set_max_fps ? 1 : 0, addr);
    }

#if defined(_M_IX86)
    log_line("live_hooks: friendly Blotling paint=%d",hits::install());
    log_line("live_hooks: movie surface guard=%d",installMovieGuard());
#endif
    if (uint8_t* addr = resolve_rva(addrs::kCreateDialogScriptObject, addrs::kSigCreateDialogScriptObject)) {
        g_status.dialog_speaker =
            g_hook_dialog_speaker.install(addr, reinterpret_cast<void*>(&detour_create_dialog_script_object), 6);
        log_line("live_hooks: CreateDialogScriptObject hook=%d (addr=%p)", g_status.dialog_speaker ? 1 : 0, addr);
    }

    const bool paletteRequested=DeleteFileW(L"em2dx_skin_palette.flag")!=FALSE;
    if (uint8_t* addr = resolve_rva(addrs::kNiCalcBoneMatricesInner, addrs::kSigNiCalcBoneMatricesInner)) {
        const bool useExperimental=paletteRequested && !nativeTiming &&
            !memcmp(addr+0x40,"\x8b\x94\x24\x20\x01\x00\x00\xb9\x0d\x00\x00\x00",12) &&
            !memcmp(addr+0x86,"\xe8\x95\x88\xfe\xff\x8b\xc8\xe8\x8e\x88\xfe\xff",12) &&
            !memcmp(addr+0x9d,"\xe8\x6e\x89\xfe\xff\x43\x83\xc6\x30\x83\xc5\x34",12);
        auto guard=useExperimental ? &experimental_bone_palette : &detour_calc_bone_matrices_inner;
        g_status.igc_bone_guard=g_hook_bone_guard.install(addr,reinterpret_cast<void*>(guard),6);
        if (paletteRequested)
            log_line("NI_PALETTE: active=%d native_control=%d",useExperimental && g_status.igc_bone_guard,nativeTiming);
        log_line("live_hooks: NiCalculateBoneMatricesKernel_Inner hook=%d (addr=%p)",
                 g_status.igc_bone_guard ? 1 : 0, addr);
    }

    if (uint8_t* addr = resolve_rva(addrs::kCostumeIsPieceUnlocked, addrs::kSigCostumeIsPieceUnlocked)) {
        g_status.costume_unlock =
            g_hook_costume_unlock.install(addr, reinterpret_cast<void*>(&detour_is_costume_piece_unlocked), 6);
        log_line("live_hooks: IsCostumePieceUnlocked hook=%d (addr=%p)",
                 g_status.costume_unlock ? 1 : 0, addr);
    }

    if (uint8_t* addr = resolve_rva(addrs::kCostumeGetPackName, addrs::kSigCostumeGetPackName)) {
        g_status.costume_pack_name =
            g_hook_costume_pack.install(addr, reinterpret_cast<void*>(&detour_get_costume_pack_name), 6);
        log_line("live_hooks: GetCostumePackName hook=%d (addr=%p)",
                 g_status.costume_pack_name ? 1 : 0, addr);
    }

    // Expand hardcoded costumeSet0 (365 KB) & costumeSet1 (410 KB) streaming heaps to 4 MB each.
    auto patch_push_imm32 = [](uintptr_t static_va, uint32_t expected, uint32_t replacement, const char* label) -> bool {
        uint8_t* p = resolve_rva(static_va, nullptr);
        if (!p || p[0] != 0x68) return false;
        uint32_t cur = 0;
        memcpy(&cur, p + 1, 4);
        if (cur != expected) {
            log_line("live_hooks: %s imm mismatch at %p (got 0x%X, exp 0x%X)", label, p, cur, expected);
            return false;
        }
        DWORD old_prot = 0;
        if (!VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old_prot)) return false;
        memcpy(p + 1, &replacement, 4);
        VirtualProtect(p + 1, 4, old_prot, &old_prot);
        FlushInstructionCache(GetCurrentProcess(), p + 1, 4);
        log_line("live_hooks: expanded %s heap 0x%X -> 0x%X (addr=%p)", label, expected, replacement, p);
        return true;
    };
    patch_push_imm32(addrs::kCostumeSet0PushImm, 0x0005B2C0u, addrs::kExpandedCostumeHeapBytes, "costumeSet0");
    patch_push_imm32(addrs::kCostumeSet1PushImm, 0x000668C0u, addrs::kExpandedCostumeHeapBytes, "costumeSet1");

    log_line("live_hooks: save_init=%d chf_load=%d save_endgame=%d fps=%d dialog=%d bone_guard=%d costume=%d pack=%d",
             g_status.save_initial_serialize ? 1 : 0,
             g_status.chf_loader ? 1 : 0,
             g_status.save_endgame ? 1 : 0,
             g_status.set_max_fps ? 1 : 0,
             g_status.dialog_speaker ? 1 : 0,
             g_status.igc_bone_guard ? 1 : 0,
             g_status.costume_unlock ? 1 : 0,
             g_status.costume_pack_name ? 1 : 0);
    return g_status;
}

void uninstall_live_hooks() {
#if defined(_M_IX86)
    g_activation.uninstall();
    g_meshSkin.uninstall();
    g_cursor.uninstall();
    g_binding.uninstall();
    g_motionObserver.uninstall();
    g_airUpdate.uninstall();
    g_jumpUpdate.uninstall();
    g_jumpVelocity.uninstall();
    g_bodyDrag.uninstall();
    g_movie_surface.uninstall();
    g_stimulus.uninstall();
    g_groundSpeed.uninstall();
    g_groundRise.uninstall();
    g_groundBias.uninstall();
    g_knockFlight.uninstall();
    g_knockGravity.uninstall();
    g_knockDrag.uninstall();
    g_initialStep.uninstall();
    g_remainingStep.uninstall();
#endif
    g_hook_save_init.uninstall();
#if defined(_M_IX86)
    g_chfQueue.uninstall();
    g_chfSample.uninstall();
    g_chfNext.uninstall();
#endif
    g_hook_chf_load.uninstall();
    g_hook_save_endgame.uninstall();
    g_hook_set_max_fps.uninstall();
    g_hook_dialog_speaker.uninstall();
    g_hook_bone_guard.uninstall();
    g_hook_costume_unlock.uninstall();
    g_hook_costume_pack.uninstall();
    g_status = LiveHookStatus{};
}

} // namespace em2dx
