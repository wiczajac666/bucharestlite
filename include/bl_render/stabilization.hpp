#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace bl {

// Per-frame transform produced by the stabilization analyzer. `tx`/`ty` are
// pixel translations, `rotation` is in radians and `scale` is a uniform scale
// factor. The analyzer emits the *inverse* (correction) transform that should be
// applied to a frame to compensate for estimated camera motion.
struct StabilizationTransform {
    double tx{0.0};
    double ty{0.0};
    double rotation{0.0};
    double scale{1.0};
};

// One entry per analyzed frame, in presentation order.
struct StabilizationCurve {
    std::vector<StabilizationTransform> perFrame;
};

// Estimates per-frame camera motion from a sequence of raw BGRA frames using
// block matching between consecutive frames, accumulates the motion, smooths
// it with a moving average and emits the inverse (stabilizing) transforms.
class StabilizationAnalyzer {
public:
    StabilizationAnalyzer();
    StabilizationCurve analyze(const std::vector<std::vector<uint8_t>>& frames,
                              int w, int h);
};

// Applies a (translation-only) stabilization transform to a single frame in
// place. `frame` is expected to hold `w * h * 4` bytes (BGRA); other pixel
// strides are handled when the buffer size is an exact multiple of `w * h`.
class StabilizationApplier {
public:
    static void apply(std::vector<uint8_t>& frame, int w, int h,
                      const StabilizationTransform& t);
};

} // namespace bl