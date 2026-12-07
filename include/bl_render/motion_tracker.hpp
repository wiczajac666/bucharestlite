#pragma once

#include <bl_core/time.hpp>
#include <bl_timeline/keyframes.hpp>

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

// A decoded sequence of source frames at a fixed size, used by the editor's
// motion-tracking action. Frames are packed BGRA (width * height * 4 bytes).
struct TrackFrameSequence {
    std::vector<std::vector<uint8_t>> frames;
    int width{0};
    int height{0};
};

// Converts a tracker result into clip-relative position keyframes. Values are
// the *correction* that keeps the tracked region where it started: when the
// feature moves right by d, PosX becomes -d, so the compositor translates the
// picture left and the region appears stationary. `fps` sets the sample time
// of entry i to i / fps. An empty track returns an empty set.
KeyframeTrackSet motionTrackToKeyframes(const MotionTrack& track, Rational fps);

} // namespace bl
