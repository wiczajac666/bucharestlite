#pragma once

#include <bl_audio/pitch_compensator.hpp>
#include <bl_core/pitch_quality.hpp>

#include <cstddef>

namespace bl {

// Block adapter around PitchCompensator for the preview feeder and the export
// mixdown. Both paths work in fixed-size blocks and must always hand the mixer
// exactly the number of frames they asked for, so this wrapper:
//
//  * reports how much source audio is still missing for a requested block
//    (`inputFramesNeeded`),
//  * keeps the phase-vocoder state and any unconsumed input between calls
//    (carry-over),
//  * zero-pads a pull when the caller under-fed it, so a short source file
//    never shortens the output block.
//
// Speed 1 is an exact pass-through. Reversed clips bypass the stretcher at the
// call sites (a phase vocoder cannot run a source window backwards without
// buffering the whole clip); see docs/developer-guide.md.
class PitchStretcher {
public:
    PitchStretcher() = default;

    // Applies rate + quality. Changing either resets the stream; calling with
    // the current values is a no-op so the feeder can call it every block.
    bool configure(double speed, PitchQuality quality = PitchQuality::Fast);

    void reset();

    double speed() const { return compensator_.speed(); }
    PitchQuality quality() const { return compensator_.quality(); }
    size_t latencyFrames() const { return compensator_.latencyFrames(); }

    // Additional source frames that must be pushed (after any earlier pushes)
    // before `outFrames` output frames can be produced. Includes the vocoder's
    // algorithmic latency on the first call after a reset.
    size_t inputFramesNeeded(size_t outFrames) const;

    void pushPlanar(const float* const* planes, size_t frames, int channels);
    void pushInterleaved(const float* in, size_t frames, int channels);
    void pushSilence(size_t frames, int channels);

    // Always writes exactly `frames` output frames, padding with silence when
    // the stream does not have enough source buffered yet. Returns `frames`.
    size_t pullPlanar(float* const* planes, size_t frames, int channels);
    size_t pullInterleaved(float* out, size_t frames, int channels);

    size_t available() const { return compensator_.available(); }
    // Logical stream counters: pushes include zero-padding, pulls count the
    // requested block even when it had to be padded. They stay exact even if a
    // source under-runs at EOF, so block-to-block accounting never drifts.
    size_t pushedFrames() const { return pushedFrames_; }
    size_t pulledFrames() const { return pulledFrames_; }

private:
    PitchCompensator compensator_;
    size_t pushedFrames_{0};
    size_t pulledFrames_{0};
};

} // namespace bl
