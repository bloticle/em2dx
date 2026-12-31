#include "gamebryo_scene.hpp"
#include "native_light.hpp"
#include "../core/hook.hpp"
#include "../core/flight_recorder.hpp"
#include "../core/verified_addrs.hpp"
#include <windows.h>
#include <cmath>
#include <xmmintrin.h>
#include <cstring>
#include <optional>

namespace em2dx::scene {
namespace {
using namespace render_ipc;
using Ptr = const unsigned char*;
template<class T> T read(Ptr p, unsigned offset) {
    T value;
    memcpy(&value, p + offset, sizeof(T));
    return value;
}

InlineHook camera_hook, screen_hook, mesh_hook;
using Camera = void(__thiscall*)(Ptr, Ptr, Ptr, Ptr, Ptr, Ptr, Ptr);
using Single = void(__thiscall*)(Ptr, Ptr);
thread_local bool captureMeshes=true;
thread_local Ptr camera_owner,active_mesh;
thread_local SceneView view;
thread_local float viewMatrix[16],projectionMatrix[16];
// Gamebryo often submits several consecutive shapes with the same
// NiTransform. Match the value, never the pointer. A rewritten mesh,
// a camera submission or a change in FP mode must force the exact path.
struct LastTransform {
    alignas(16) float world[16],clip[16];
    unsigned char input[52];
    unsigned mode;
    bool valid;
};
thread_local LastTransform lastTransform;
// D3DX9 selects its implementation at runtime. Keep both Win32 control
// modes, excluding only the sticky status bits in MXCSR.
unsigned transformMode() {
    unsigned mode=_mm_getcsr()&0xffc0u;
#if defined(_M_IX86)
    unsigned short control;
    __asm fnstcw control
    mode|=unsigned(control)<<16;
#endif
    return mode;
}
thread_local const SceneDrawCmd* active;
thread_local void* device;
thread_local const long long* bridgeTicks;
thread_local SubmissionTimes submissions;
thread_local bool measuring, depthPass;
long long now() {
    LARGE_INTEGER value;
    QueryPerformanceCounter(&value);
    return value.QuadPart;
}

void __fastcall camera(Ptr renderer, void*, Ptr pos, Ptr dir, Ptr up, Ptr right, Ptr frustum, Ptr port) {
    camera_hook.original<Camera>()(renderer, pos, dir, up, right, frustum, port);
    camera_owner = nullptr;
    lastTransform.valid=false;
    if (renderer[0x684] || frustum[24]) return;
    // NiRenderer::SetCameraData expands NiCamera into these six references.
    // Keep the exact D3D projection, including asymmetric frusta.
    view = SceneView{};
    memcpy(view.camera_pos, pos, 12);
    view.camera_pos[3] = 1;
    view.near_z = read<float>(frustum, 16);
    view.far_z = read<float>(frustum, 20);
    float l = read<float>(port,0), r = read<float>(port,4);
    float t = read<float>(port,8), b = read<float>(port,12);
    view.viewport[0] = l; view.viewport[1] = 1-t;
    view.viewport[2] = r-l; view.viewport[3] = t-b;
    for (unsigned i=0; i<4; ++i) for (unsigned j=0; j<4; ++j) {
        float v = 0;
        for (unsigned k=0; k<4; ++k)
            v += read<float>(renderer,0x950+16*i+4*k) * read<float>(renderer,0x990+16*k+4*j);
        if (!std::isfinite(v)) return;
        view.view_proj[4*i+j] = v;
    }
    memcpy(viewMatrix,renderer+0x950,64);
    memcpy(projectionMatrix,renderer+0x990,64);
    view.flags = 1;
    camera_owner = renderer;
}

void __fastcall screen(Ptr renderer, void*, Ptr port) {
    camera_owner = nullptr;
    lastTransform.valid=false;
    screen_hook.original<Single>()(renderer, port);
}

void properties(Ptr state, SceneDrawCmd& cmd,ReplayProbe& probe) {
    if (!state) return;
    auto prop = [state](unsigned index) { return read<Ptr>(state,8+4*index); };
    auto& s = cmd.surface;
    if (Ptr a = prop(0)) {
        s.alpha_flags = read<uint16_t>(a,0x1c);
        s.alpha_ref = a[0x1e];
    }
    if (Ptr m = prop(3)) {
        memcpy(s.ambient,m+0x20,12);
        memcpy(s.diffuse,m+0x2c,12);
        memcpy(s.specular,m+0x38,12);
        memcpy(s.emissive,m+0x44,12);
        s.specular[3] = read<float>(m,0x50);
        s.diffuse[3] = read<float>(m,0x54);
    }
    if (Ptr tex = prop(8)) {
        cmd.texture_flags = read<uint16_t>(tex,0x1c);
        Ptr maps = read<Ptr>(tex,0x24);
        unsigned count = read<uint16_t>(tex,0x2a);
        probe.bindings[0]=uintptr_t(tex);
        probe.complete=maps && count && count<=9;
        for (unsigned i=0; maps && i<count && i<9; ++i) {
            probe.bindings[i+1]=read<uintptr_t>(maps,4*i);
            if (probe.bindings[i+1]) cmd.map_mask |= 1u<<i;
        }
    }
    if (Ptr vc = prop(9)) s.vertex_mode = (vc[0x1c] >> 4) & 3;
}

void lights(Ptr effects, SceneDrawCmd& cmd) {
    if (!effects) return;
    Ptr node=read<Ptr>(effects,12);
    for (unsigned i=0;node && i<32 && cmd.surface.light_count<4;++i,node=read<Ptr>(node,0)) {
        Ptr light=read<Ptr>(node,4);
        capture_light(light,static_cast<uint32_t>(reinterpret_cast<uintptr_t>(light)),cmd);
    }
}

bool snapshot(Ptr renderer, Ptr mesh, std::optional<SceneDrawCmd>& storage,ReplayProbe& probe) {
    __try {
        if (!mesh || renderer!=camera_owner || renderer[0x684]) return false;
        // Only accepted world meshes consume a command. Copy its defaults
        // once instead of clearing each nested array separately on Win32.
        static constexpr SceneDrawCmd defaults{};
        auto& cmd = storage.emplace(defaults);
        cmd.camera = view;
        cmd.object_id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mesh));
        Ptr world = mesh+0x7c;
        auto& last=lastTransform;
        const unsigned mode=transformMode();
        if (last.valid && last.mode==mode && !memcmp(world,last.input,sizeof(last.input))) {
            memcpy(cmd.world,last.world,sizeof(last.world));
            memcpy(cmd.object_clip,last.clip,sizeof(last.clip));
        } else {
            last.valid=false;
            memcpy(last.input,world,sizeof(last.input));
            world=last.input;
            float scale = read<float>(world,48);
            for (unsigned i=0; i<3; ++i) for (unsigned j=0; j<3; ++j)
                cmd.world[4*i+j] = scale * read<float>(world,12*j+4*i);
            memcpy(cmd.world+12,world+36,12);
            cmd.world[15] = 1;
            for (float x : cmd.world) if (!std::isfinite(x)) return false;
            // Match NiD3DShaderConstantMap::SCM_DEF_WORLDVIEWPROJ rounding.
            using Multiply=float* (WINAPI*)(float*,const float*,const float*);
            static auto multiply=reinterpret_cast<Multiply>(GetProcAddress(GetModuleHandleW(L"d3dx9_39.dll"),"D3DXMatrixMultiply"));
            if (multiply) {
                alignas(16) float worldView[16];
                multiply(worldView,cmd.world,viewMatrix);
                multiply(cmd.object_clip,worldView,projectionMatrix);
            }
            memcpy(last.world,cmd.world,sizeof(last.world));
            memcpy(last.clip,cmd.object_clip,sizeof(last.clip));
            last.mode=mode;
            last.valid=true;
        }
        probe.properties=read<uintptr_t>(renderer,0x10);
        probe.lights=read<uintptr_t>(renderer,0x18);
        properties(read<Ptr>(renderer,0x10),cmd,probe);
        lights(read<Ptr>(renderer,0x18),cmd);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        static LONG reported;
        if (!InterlockedExchange(&reported,1)) log_line("NI_SCENE: rejected invalid scene layout");
        return false;
    }
}

void __fastcall mesh_submit(Ptr renderer, void*, Ptr mesh) {
    if(!captureMeshes) return mesh_hook.original<Single>()(renderer,mesh);
    const auto* timer=measuring?nullptr:bridgeTicks;
    // Recursive mesh submissions belong to their outer engine call.
    if (timer) { measuring=true; depthPass=false; }
    const auto begin=timer?now():0;
    auto previous = active;
    auto previous_mesh = active_mesh;
    active_mesh = mesh;
    auto old_device = device;
    std::optional<SceneDrawCmd> cmd;
    ReplayProbe probe{};
    probe.caller=uintptr_t(_ReturnAddress());
    active = snapshot(renderer,mesh,cmd,probe) ? &*cmd : nullptr;
    device = read<void*>(renderer,0x238);
    const auto before=timer?*timer:0;
    const auto ready=timer?now():0;
    static const bool replay=GetFileAttributesW(L"em2dx_serial_scenery.flag")==INVALID_FILE_ATTRIBUTES;
    // Train from real submissions throughout the run, including first entry
    // and camera changes. Nested callbacks must stay on the native path.
    static thread_local bool replaying=false;
    if (replay && !replaying && active && probe.complete) {
        replaying=true;
        if (!probe.begin(*active)) {
            mesh_hook.original<Single>()(renderer,mesh);
            probe.finish(*active);
        }
        replaying=false;
    } else
        mesh_hook.original<Single>()(renderer,mesh);
    if (timer) {
        const auto elapsed=now()-ready;
        const auto indexed=*timer-before;
        submissions.snapshot+=ready-begin;
        submissions.native+=elapsed-indexed;
        submissions.indexed+=indexed;
        ++submissions.meshes;
        if (depthPass) {
            submissions.depthNative+=elapsed-indexed;
            submissions.depthIndexed+=indexed;
            ++submissions.depthMeshes;
        }
        measuring=false;
    }
    active = previous;
    active_mesh = previous_mesh;
    device = old_device;
}
}

void capture_meshes(bool enabled) { captureMeshes=enabled; }
const SubmissionTimes& submission_times() { return submissions; }
void measure_submissions(const long long* indexedTicks) {
    submissions={};
    bridgeTicks=indexedTicks;
}
void mark_depth_pass() {
    if (measuring) depthPass=true;
}

const render_ipc::SceneDrawCmd* current(void* dev) { return dev==device ? active : nullptr; }

// NiAVObject stores NiBound immediately before local and world NiTransforms.
bool current_bound(void* dev,float (&sphere)[4]) {
    if (!current(dev) || !active_mesh) return false;
    __try {
        memcpy(sphere,active_mesh+0x7c-52-16,sizeof(sphere));
        for (float x:sphere) if (!std::isfinite(x)) return false;
        return sphere[3]>.05f && sphere[3]<12.f;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

uintptr_t current_mesh(void* dev) {
    return current(dev) ? reinterpret_cast<uintptr_t>(active_mesh) : 0;
}

bool install() {
    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))-addrs::kImageBase;
    auto table = reinterpret_cast<void**>(base+0x012e2888);
    auto match = [&](unsigned slot, uintptr_t va, const char* bytes, size_t n) {
        return table[slot]==reinterpret_cast<void*>(base+va) && !memcmp(table[slot],bytes,n);
    };
    if (!match(0,0xd40d20,"\xb8",1) ||
        !match(99,0xd3a880,"\x83\xec\x20\x53\x8b\xd9",6) ||
        !match(100,0xd3ae40,"\x83\xec\x30\x56\x8b\xf1",6) ||
        !match(104,0xd3fea0,"\x81\xec\x98\0\0\0\x53\x8b\xd9",9)) return false;
    if (camera_hook.install(table[99],reinterpret_cast<void*>(&camera),6) &&
        screen_hook.install(table[100],reinterpret_cast<void*>(&screen),6) &&
        mesh_hook.install(table[104],reinterpret_cast<void*>(&mesh_submit),6)) return true;
    uninstall();
    return false;
}
void uninstall() {
    mesh_hook.uninstall();
    screen_hook.uninstall();
    camera_hook.uninstall();
}
}
