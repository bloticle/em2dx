#pragma once

namespace em2dx {

// Times are offsets in milliseconds from the previous Present entry.
// -1 means there was no matching event entirely inside this interval.
struct SimulationLandmarks {
    float firstCharacter=-1, lastCharacter=-1; // context entry / return
    float worldStart=-1, worldEnd=-1;         // step selection / last completed substep
    float firstCursor=-1;                     // cursor action with valid bindings
    float frameAccepted=-1;                   // QPC used by the accepted MeasureTime call
    unsigned characters=0, steps=0;           // completed updates, not unique actors
};

void enable_simulation_landmarks(bool enabled);
SimulationLandmarks take_simulation_landmarks(long long previousPresent, long long firstDip,
                                             double msPerTick);

} // namespace em2dx
