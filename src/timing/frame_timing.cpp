#include "frame_timing.hpp"
#include <algorithm>
#include <cmath>

namespace em2dx {

float damp_factor_30hz(float factor_at_30hz, float dt) {
    if (factor_at_30hz <= 0.0f) return 0.0f;
    if (factor_at_30hz >= 1.0f) return 1.0f;
    if (dt <= 0.0f) return 1.0f;
    return std::pow(factor_at_30hz, dt * 30.0f);
}

float velocity_loss_30hz(float loss,float dt) {
    if (!(loss>=0 && loss<=1) || !std::isfinite(dt) || dt==1.f/30.f) return loss;
    if (dt<=0 || loss==0) return 0;
    if (loss==1) return 1;
    return -std::expm1(std::log1p(-loss)*(30.f*dt));
}

KnockStep knock_step_30hz(float loss,float dt) {
    constexpr float tick=1.f/30.f;
    if (!(loss>=0 && loss<=1) || !std::isfinite(dt) || dt<0 || dt==tick)
        return {1-loss,dt};
    if (!dt || !loss) return {1,dt};
    // Sum the same geometric series for acceleration as for the initial
    // impulse. expm1 avoids subtracting two nearly equal retention factors.
    const float removed=velocity_loss_30hz(loss,dt);
    return {1-removed,(removed/loss)*tick};
}

bool GroundRamp::adjust(float dt,float current,float target,float& accel,float& brake) {
    constexpr double tick=1./30.;
    const auto prev=*this;
    *this={};
    if (!(dt>=.001f && dt<=.05f && current>=0 && target>=0 && accel>0 && brake>0 &&
          std::isfinite(current) && std::isfinite(target) &&
          std::isfinite(accel) && std::isfinite(brake))) return false;
    const bool faster=target>current;
    float& rate=faster?accel:brake;
    const float difference=std::abs(target-current);
    // Let contacts and filters replace the previous result. Remember the
    // expected native output so sustained obstruction never adds a boost.
    valid=true;
    accelerating=faster;
    last=current+std::copysign(std::min(difference,rate*dt),target-current);
    if (difference<.0001f || (prev.valid && std::abs(prev.last-current)>.001f))
        return false;
    // A release or a new drive request must respond immediately, even
    // when it arrives before the previous speed interval has finished.
    const bool carry=prev.left>1.e-9 && prev.accelerating==faster;
    if (!carry && dt>=1.f/30.f) return false;
    left=carry?prev.left:0;
    speed=carry?prev.speed:current;
    const auto limit=[&](float v) {
        return faster?std::min(target,std::max(current,v)):std::max(target,std::min(current,v));
    };
    speed=limit(speed);
    double distance=0;
    for (double remaining=dt;remaining>1.e-9;) {
        if (left<=1.e-9) {
            speed=limit(speed+(faster?rate:-rate)*(1.f/30.f));
            left=tick;
        }
        const double slice=std::min(remaining,left);
        distance+=speed*slice;
        remaining-=slice;
        left-=slice;
    }
    const float result=limit(float(distance/dt));
    if (std::abs(result-current)>rate*(1.f/30.f)+.001f && dt<1.f/30.f) {
        left=0;
        return false;
    }
    last=result;
    rate=std::abs(result-current)/dt;
    return true;
}

// A6CDA6 releases the impulse without advancing gravity. Preserve that
// first rectangle when the next call arrives before 1/30 s has elapsed.
// Ground contact, sliding and the early-exit branch belong to the game.
bool KnockRise::flight(unsigned phase,unsigned next,unsigned support,float dt,float rising,
                       float falling,float initial,float y,float& output) {
    // Steam A6CDE3 and A6CE0C only treat support 2 as grounded.
    // Sliding on the edge of a thinner pool (1) still integrates gravity.
    if (support<2 && phase==2 && next==2)
        return apply(dt,0,rising,falling,initial,y,output);
    // A supported launch waits in phase 1 until the first airborne
    // sample. Snap that sample forward to the original controller grid.
    // Never alter the impulse or advance the game's own release timer.
    const double held=std::abs(returned-initial)<.0005f &&
        std::abs(initial-output)<.0005f && std::abs(expectedY-y)<.025f ? supportedTime : 0;
    *this={};
    if (phase!=1 || !(dt>=.001f && dt<=.05f && std::isfinite(y) &&
                      std::isfinite(output))) return false;
    if (support==2 && next==1) {
        supportedTime=held+dt;
    } else if (support<2 && next==2) {
        const double delay=(std::ceil(held*30.-1.e-6)+1.)/30.-held-dt;
        if (delay<1.e-7) return false;
        left=delay;
        up=rising;
        down=falling;
    } else return false;
    velocity=returned=output;
    expectedY=y+output*dt;
    return false;
}

// Steam A6D023 chooses one of two gravity values by the sign of Y.
// Integrate exactly the same 30 Hz rectangles, splitting a render step
// across boundaries so the apex cannot switch gravity early.
bool KnockRise::apply(float dt,float loss,float rising,float falling,float initial,float y,float& output) {
    constexpr double tick=1./30.;
    const auto prev=*this;
    *this={};
    if (!(dt>=.001f && dt<=.05f && loss>=0 && loss<1 &&
          std::isfinite(y) && std::isfinite(rising) && std::isfinite(falling))) return false;
    const auto step=knock_step_30hz(loss,dt);
    float native=initial*step.retained;
    native+=(native>0?rising:falling)*step.gravityTime;
    if (!(std::abs(output-native)<.0001f)) return false; // collision or another filter
    const bool carry=prev.up==rising && prev.down==falling && prev.drag==loss &&
        std::abs(prev.returned-initial)<.0005f && std::abs(prev.expectedY-y)<.025f &&
        prev.left>0;
    if (!carry && dt>=1.f/30.f) return false;
    up=rising;down=falling;drag=loss;
    velocity=carry?prev.velocity:initial;
    left=carry?prev.left:0;
    double distance=0;
    for (double t=dt;t>0;) {
        if (left<=0) {
            velocity*=1-loss;
            // A6CF5F keeps the product on the x87 stack until the add.
            // Rounding it first can change the sign at the apex and
            // select the wrong gravity for an entire reference tick.
            const float acceleration=velocity>0?up:down;
            if (loss==0) velocity=float(velocity+double(acceleration)*(1.f/30.f));
            else velocity+=acceleration*(1.f/30.f);
            left=tick;
        }
        const double slice=std::min(left,t);
        distance+=slice*velocity;
        t-=slice;
        left-=slice;
    }
    if (std::abs(left-tick)<1e-8) {
        // Float frame times can exceed an exact boundary by nanoseconds.
        // Keep the next authored velocity for the following slice.
        left=tick;
    }
    returned=output=float(distance/dt);
    expectedY=y+output*dt;
    return true;
}

bool KnockTravel::apply(float dt,float loss,unsigned contact,const float* initial,
    const float* platform,const float* pos,float* out) {
    const auto prev=*this;
    *this={};
    if (!(dt>=.001f && dt<=.05f && loss>0 && loss<1) || contact>2) return false;
    const auto step=knock_step_30hz(loss,dt);
    bool continuous=prev.previousLoss==loss && prev.support==contact;
    for (unsigned j=0;j<2;++j) {
        const auto axis=j*2;
        const float base=contact?platform[axis]:0;
        const float expected=initial[axis]*step.retained+base;
        // A different output means the context applied another filter.
        if (!(std::abs(out[axis]-expected)<.0001f && std::isfinite(pos[axis]))) return false;
        continuous &= std::abs(initial[axis]+base-prev.last[j])<.0005f &&
                      std::abs(pos[axis]-prev.position[j])<.025f;
    }
    if (dt==1.f/30.f && !continuous) return false;
    // Integral of an exponential, normalized to the retail right endpoint
    // sum. Over one retail tick the telescoping sum is exactly 1-loss.
    const float average=(1-loss)*(step.gravityTime/dt);
    for (unsigned j=0;j<2;++j) {
        const auto axis=j*2;
        const float v=initial[axis]+(continuous?prev.residual[j]:0);
        residual[j]=v*(step.retained-average);
        last[j]=out[axis]=v*average+(contact?platform[axis]:0);
        position[j]=pos[axis]+out[axis]*dt;
    }
    previousLoss=loss;
    support=contact;
    return true;
}

void JumpCurve::enter(float offset,float incoming,float prior,float entry,float g) {
    // Position is saved two intervals before the first multiplier lookup.
    // The second interval coasts at the velocity of the first. Check the
    // measured displacement before projecting back to the authored curve.
    constexpr float T=1.f/30.f;
    rise=offset;
    if (!(prior>=.001f && prior<=.04f && entry>=.001f && entry<=.04f &&
          g>0 && std::abs(incoming)>.01f &&
          std::abs(offset-incoming*(prior+entry))<.005f)) return;
    // Velocity is sampled at the previous interval midpoint. Compare that
    // midpoint and the coasting distance at the same physical endpoint.
    float reference=incoming+g*(1.5f*T-entry-.5f*prior);
    rise=2*T*reference;
    originShift=offset+g*(T*T-.5f*entry*(prior+entry))-rise;
}

unsigned JumpCurve::index(float dt) const {
    // Nearest update to the authored boundary, allowing for timer noise.
    return std::min(samples,static_cast<unsigned>((elapsed+.5*dt)*30.+.0001));
}

float JumpCurve::advance(unsigned slot,float dt,float target,float g,float original) {
    applied=velocity;
    if (slot==samples && target>rise && g>0) {
        float previous=velocity;
        velocity=std::sqrt(2*g*(target-rise));
        // The multiplier can switch partway through an interval. Preserve
        // the integral of the authored velocities through that boundary.
        // Bound recovery after a stall to one velocity change.
        float fraction=std::clamp(float((elapsed-slot/30.)/dt),-.5f,1.f);
        applied=velocity+(velocity-previous)*fraction;
        rise+=velocity/30.f;
        ++samples;
    }
    if (samples!=slot+1 || !(velocity>0)) valid=false;
    elapsed+=dt;
    return valid ? applied : original;
}

float JumpCurve::release(float dt,float g,float actualRise,float original) const {
    // On leaving Jumping the engine integrates the last velocity once
    // before applying downward acceleration. Preserve the discrete retail
    // apex, solving the same sum at the current step. Leave impacts alone.
    actualRise-=originShift;
    if (!valid || !samples || !(g>0 && dt>0 && velocity>0) ||
        std::abs(original-applied)>.01f || std::abs(actualRise-rise)>.18f)
        return original;
    float count=std::ceil(velocity*30.f/g);
    float remaining=rise-actualRise+count*(velocity-g*(count-1)/60.f)/30.f;
    if (!(remaining>0)) return original;
    float n=std::ceil(std::sqrt(.25f+2*remaining/(g*dt*dt))-.5f);
    return n>=1 ? remaining/(dt*n)+g*dt*(n-1)*.5f : original;
}

float toss_release(float height,float gravity,float firstStep,float dt,float velocity) {
    constexpr float tick=1.f/30.f;
    // Steam Toss::ProcessAnimEvent starts a six-unit, zero-input jump.
    // Reject normal jumps, glides, knockback, impacts and stalls.
    if (!(height==kTossHeight && gravity>0 && firstStep>=.001f && firstStep<=.04f &&
          dt>=.001f && dt<=.04f && velocity>0 &&
          std::abs(velocity-std::sqrt(2*height*gravity))<.001f) ||
        (firstStep>=tick && dt>=tick)) return velocity;
    // The original controller advances once at launch velocity, again on
    // release, then subtracts gravity before each following displacement.
    const float count=std::ceil(velocity/(gravity*tick));
    const float remaining=(tick-firstStep)*velocity +
        count*tick*(velocity-.5f*gravity*tick*(count-1));
    const float n=std::ceil(std::sqrt(.25f+2*remaining/(gravity*dt*dt))-.5f);
    return n>=1 ? remaining/(n*dt)+.5f*gravity*dt*(n-1) : velocity;
}

float next_world_step(float remaining,float nominal) {
    if (!(nominal>0.f) || !std::isfinite(nominal)) nominal=1.f/30.f;
    if (!(remaining>=.001f) || !std::isfinite(remaining)) return nominal;
    // Preserve normal retail cadence and divide spikes evenly. Never ask
    // Havok to consume a very short tail after a long substep.
    if (remaining<=nominal*1.2f) return remaining;
    return remaining/std::ceil(remaining/nominal);
}

uint32_t compute_havok_substeps(float dt, float max_substep_dt) {
    if (dt <= 0.0f || max_substep_dt <= 0.0f) return 1;
    uint32_t steps = static_cast<uint32_t>(std::ceil(dt / max_substep_dt));
    return std::clamp(steps, 1u, 8u);
}

} // namespace em2dx
