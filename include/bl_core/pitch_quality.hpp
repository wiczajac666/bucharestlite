#pragma once

namespace bl {

// Quality tier for the optional pitch-preserving speed compensation. Lives in
// bl_core so ProjectSettings can persist it without pulling the audio engine
// (bl_audio depends on bl_core, never the other way around).
//
// Fast    - 64-point FFT, lowest latency and CPU cost, audible smearing.
// Quality - 256-point FFT, near-transparent, ~5.3 ms of algorithmic latency.
enum class PitchQuality { Fast, Quality };

} // namespace bl
