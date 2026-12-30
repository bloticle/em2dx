#pragma once
#include <cstdint>

namespace em2dx {

enum class SimClockMode : uint8_t {
    VariableNativeRate, // Offline default: sim runs at actual display FPS
    SharedSyncTick,     // Online co-op: agreed fixed tick (60/120 Hz) across peers
};

struct FrameTimingConfig {
    SimClockMode mode = SimClockMode::VariableNativeRate;
    float fps_limit = 0.0f;            // 0 = Unlocked
    float online_sync_hz = 60.0f;      // Agreed rate when mode == SharedSyncTick
    float havok_max_substep = 1.0f / 60.0f;
    float max_frame_dt = 0.1f;         // Clamp stall spikes
};

// Observe cumulative values after each binding. A registered mouse
// contributes nothing while idle. Preserve simultaneous mouse motion
// on its own axis when the game applies a nonlinear response curve.
struct CursorAxis {
    float last{};
    bool mouse{},pad{};
    void observe(unsigned device,float value) {
        if (value!=last) {
            if (device&0x0c000000u) mouse=true;
            else pad=true;
        }
        last=value;
    }
    bool rate() const {return pad && !mouse;}
};

// Applied after dead zones and response curves. Mouse motion already
// represents displacement. Limit the catch-up after a focus change.
inline float cursor_step(float change,float dt,bool stick) {
    return stick && dt>0 ? change*(30.f*(dt<.05f?dt:.05f)) : change;
}

// Convert a retail 30fps per-frame damping factor (e.g. 0.85f) to true dt-independent damping.
float damp_factor_30hz(float factor_at_30hz, float dt);

// Convert a per-update fractional velocity loss to a time-based loss.
float velocity_loss_30hz(float loss,float dt);

struct KnockStep {
    float retained;
    float gravityTime;
};
// Fractional update of v'=(1-loss)*v+g/30 for a constant acceleration.
KnockStep knock_step_30hz(float loss,float dt);

// GroundCalculateMovement integrates speed in the support frame. Preserve
// the original speed-time area without quantizing steering or world time.
struct GroundRamp {
    double left{};
    float speed{},last{};
    bool valid{},accelerating{};
    bool adjust(float dt,float current,float target,float& accel,float& brake);
};

struct KnockRise {
    double left{},supportedTime{};
    float velocity{},returned{},expectedY{},drag{},up{},down{};
    // Knockback update phases 1 (release) and 2 (ballistic flight).
    bool flight(unsigned phase,unsigned next,unsigned support,float dt,float rising,
                float falling,float initial,float y,float& output);
    bool apply(float dt,float loss,float rising,float falling,float initial,float y,float& output);
};

// The proxy integrates its returned velocity as a rectangle. Preserve
// the end velocity separately while returning the interval average.
struct KnockTravel {
    float residual[2]{},last[2]{},position[2]{},previousLoss{};
    unsigned support{};
    bool apply(float dt,float loss,unsigned contact,const float* initial,
        const float* platform,const float* pos,float* out);
};

// The authored multiplier array is sampled at 30 Hz. Each character owns
// its own cursor. The game still updates air control and collisions every dt.
struct JumpCurve {
    double elapsed{};
    unsigned samples{};
    float rise{}, velocity{}, originShift{}, applied{};
    void enter(float offset,float incoming,float prior,float entry,float g);
    bool valid{true};
    unsigned index(float dt) const;
    float advance(unsigned slot,float dt,float target,float gravity,float original);
    float release(float dt,float gravity,float actualRise,float original) const;
};

// The tossed AI companion uses a fixed impulse and one coasting frame.
// Recover the original 30 Hz height when the controller enters free flight.
constexpr float kTossHeight=6.f;
float toss_release(float height,float gravity,float firstStep,float dt,float velocity);

// The velocity applied for a whole interval belongs at its midpoint.
// Account for changing distances between two successive midpoints.
inline float ascent_step(float original,float g,float previous,float dt) {
    return original + .5f*g*(dt-previous);
}

// Choose one step from the offline world accumulator. Returning a step
// larger than the available time leaves the residue for the next frame.
float next_world_step(float remaining, float nominal);

// Compute Havok substep count for a given frame dt (substeps only when dt exceeds spike threshold).
uint32_t compute_havok_substeps(float dt, float max_substep_dt);

} // namespace em2dx
