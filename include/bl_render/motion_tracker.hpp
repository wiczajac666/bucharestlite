#pragma once

#include <cstdint>
#include <vector>

namespace bl {

// A rectangular region of interest selected in a frame, in pixel coordinates.
struct TrackableRegion {
    int x{0};
    int y{0};
    int w{0};
    int h{0};
};

// One tracked sample: the feature's estimated position and a confidence in
// [0, 1] (1 = perfect match).
struct TrackPoint {
    double x{0.0};
    double y{0.0};
    double confidence{0.0};
};

// The trajectory produced by tracking a region across a sequence of frames.
struct MotionTrack {
    std::vector<TrackPoint> points;
    int startFrame{0};
};

// A simple, dependency-free tracker. It extracts a template from the region
// selected in the first frame and locates it in every subsequent frame using
// sum-of-squared-differences (SSD) template matching inside a local search
// window around the previous position.
class MotionTracker {
public:
    MotionTracker() = default;

    // Selects the region to track. Returns false when the region is degenerate
    // (non-positive size). Bounds are validated later, against the frame size.
    bool setRegion(const TrackableRegion& region);

    // Tracks the selected region across `frames`. Each entry is a packed
    // pixel buffer (1, 3 or 4 bytes per pixel); `width`/`height` describe one
    // frame. Returns a track with one point per frame (empty on failure).
    MotionTrack track(const std::vector<std::vector<uint8_t>>& frames,
                     int width, int height) const;

    const TrackableRegion& region() const { return region_; }
    bool hasRegion() const { return hasRegion_; }

private:
    TrackableRegion region_{};
    bool hasRegion_{false};
};

} // namespace bl
