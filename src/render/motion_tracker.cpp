#include <bl_render/motion_tracker.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace bl {

namespace {

int frameChannels(const std::vector<uint8_t>& frame, int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    const std::size_t pixels = static_cast<std::size_t>(width) * height;
    if (pixels == 0) return 0;
    if (frame.size() == pixels) return 1;
    if (frame.size() == pixels * 3) return 3;
    if (frame.size() == pixels * 4) return 4;
    return 0;
}

inline uint8_t lumaAt(const std::vector<uint8_t>& frame, int width, int channels,
                      int x, int y) {
    if (channels == 1) {
        return frame[static_cast<std::size_t>(y) * width + x];
    }
    const std::size_t idx =
        (static_cast<std::size_t>(y) * width + x) * channels;
    const int sum = frame[idx] + frame[idx + 1] + frame[idx + 2];
    return static_cast<uint8_t>(sum / 3);
}

} // namespace

bool MotionTracker::setRegion(const TrackableRegion& region) {
    if (region.w <= 0 || region.h <= 0) {
        hasRegion_ = false;
        return false;
    }
    region_ = region;
    hasRegion_ = true;
    return true;
}

MotionTrack MotionTracker::track(const std::vector<std::vector<uint8_t>>& frames,
                                int width, int height) const {
    MotionTrack result;
    result.startFrame = 0;
    if (!hasRegion_ || frames.empty() || width <= 0 || height <= 0) {
        return result;
    }

    const TrackableRegion& r = region_;
    if (r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        r.x + r.w > width || r.y + r.h > height) {
        return result;
    }

    const int channels0 = frameChannels(frames.front(), width, height);
    if (channels0 == 0) return result;

    const int tw = r.w;
    const int th = r.h;
    std::vector<uint8_t> templ(static_cast<std::size_t>(tw) * th);
    for (int ty = 0; ty < th; ++ty) {
        for (int tx = 0; tx < tw; ++tx) {
            templ[static_cast<std::size_t>(ty) * tw + tx] =
                lumaAt(frames.front(), width, channels0, r.x + tx, r.y + ty);
        }
    }

    const int radius = std::min(128, std::max(32, std::max(tw, th) * 2));

    // Center of the template in its initial position.
    double prevCx = r.x + (tw - 1) * 0.5;
    double prevCy = r.y + (th - 1) * 0.5;

    result.points.reserve(frames.size());

    for (std::size_t fi = 0; fi < frames.size(); ++fi) {
        const int channels = frameChannels(frames[fi], width, height);
        if (channels == 0) {
            result.points.push_back({prevCx, prevCy, 0.0});
            continue;
        }

        if (fi == 0) {
            result.points.push_back({prevCx, prevCy, 1.0});
            continue;
        }

        // Top-left of the previous patch.
        int prevPx = static_cast<int>(std::round(prevCx - (tw - 1) * 0.5));
        int prevPy = static_cast<int>(std::round(prevCy - (th - 1) * 0.5));

        int bestPx = prevPx;
        int bestPy = prevPy;
        long long bestSsd = std::numeric_limits<long long>::max();
        bool found = false;

        const int minPy = std::max(0, prevPy - radius);
        const int maxPy = std::min(height - th, prevPy + radius);
        const int minPx = std::max(0, prevPx - radius);
        const int maxPx = std::min(width - tw, prevPx + radius);

        for (int py = minPy; py <= maxPy; ++py) {
            for (int px = minPx; px <= maxPx; ++px) {
                long long ssd = 0;
                for (int ty = 0; ty < th; ++ty) {
                    for (int tx = 0; tx < tw; ++tx) {
                        const int diff = static_cast<int>(templ[static_cast<std::size_t>(ty) * tw + tx]) -
                                         static_cast<int>(lumaAt(frames[fi], width, channels, px + tx, py + ty));
                        ssd += static_cast<long long>(diff) * diff;
                    }
                }
                if (ssd < bestSsd) {
                    bestSsd = ssd;
                    bestPx = px;
                    bestPy = py;
                    found = true;
                }
            }
        }

        if (!found) {
            result.points.push_back({prevCx, prevCy, 0.0});
            continue;
        }

        const double mse = static_cast<double>(bestSsd) /
                           static_cast<double>(tw * th);
        double confidence = 1.0 - std::sqrt(mse) / 255.0;
        if (confidence < 0.0) confidence = 0.0;
        if (confidence > 1.0) confidence = 1.0;

        prevCx = bestPx + (tw - 1) * 0.5;
        prevCy = bestPy + (th - 1) * 0.5;
        result.points.push_back({prevCx, prevCy, confidence});
    }

    return result;
}

KeyframeTrackSet motionTrackToKeyframes(const MotionTrack& track, Rational fps) {
    KeyframeTrackSet set;
    if (track.points.empty() || fps.num <= 0 || fps.den <= 0) return set;

    const double fpsValue =
        static_cast<double>(fps.num) / static_cast<double>(fps.den);
    const double baseX = track.points.front().x;
    const double baseY = track.points.front().y;

    KeyframeTrack& posX = set.ensure(KeyChannel::PosX);
    KeyframeTrack& posY = set.ensure(KeyChannel::PosY);
    for (size_t i = 0; i < track.points.size(); ++i) {
        const Time t = Time::fromSeconds(static_cast<double>(i) / fpsValue, fps);
        // Correction: keep the first sample fixed on screen.
        posX.set(t, baseX - track.points[i].x, Interpolation::Linear);
        posY.set(t, baseY - track.points[i].y, Interpolation::Linear);
    }
    return set;
}

} // namespace bl
