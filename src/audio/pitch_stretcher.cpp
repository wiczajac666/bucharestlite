#include <bl_audio/pitch_stretcher.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace bl {

bool PitchStretcher::configure(double speed, PitchQuality quality) {
    if (!std::isfinite(speed) || speed <= 0.0) return false;
    const bool changed = speed != compensator_.speed() ||
                         quality != compensator_.quality();
    compensator_.setSpeed(speed);
    compensator_.setQuality(quality);
    if (changed) {
        pushedFrames_ = 0;
        pulledFrames_ = 0;
    }
    return true;
}

void PitchStretcher::reset() {
    compensator_.reset();
    pushedFrames_ = 0;
    pulledFrames_ = 0;
}

size_t PitchStretcher::inputFramesNeeded(size_t outFrames) const {
    const double speed = compensator_.speed();
    if (speed == 1.0) return outFrames;
    const double totalOut =
        static_cast<double>(pulledFrames_ + outFrames);
    const double totalIn = std::ceil(totalOut * speed);
    const size_t needed =
        static_cast<size_t>(totalIn) + compensator_.latencyFrames();
    return needed > pushedFrames_ ? needed - pushedFrames_ : 0;
}

void PitchStretcher::pushPlanar(const float* const* planes, size_t frames,
                                int channels) {
    compensator_.pushPlanar(planes, frames, channels);
    pushedFrames_ += frames;
}

void PitchStretcher::pushInterleaved(const float* in, size_t frames,
                                     int channels) {
    compensator_.pushInterleaved(in, frames, channels);
    pushedFrames_ += frames;
}

void PitchStretcher::pushSilence(size_t frames, int channels) {
    compensator_.pushSilence(frames, channels);
    pushedFrames_ += frames;
}

size_t PitchStretcher::pullPlanar(float* const* planes, size_t frames,
                                  int channels) {
    if (frames == 0) return 0;
    if (!planes) return frames;

    const size_t got = compensator_.pullPlanar(planes, frames, channels);
    if (got < frames) {
        const int ch = std::max(1, channels);
        for (int c = 0; c < ch; ++c) {
            std::fill(planes[c] + got, planes[c] + frames, 0.0f);
        }
    }
    pulledFrames_ += frames;
    return frames;
}

size_t PitchStretcher::pullInterleaved(float* out, size_t frames,
                                       int channels) {
    if (frames == 0) return 0;
    if (!out) return frames;

    const size_t got = compensator_.pullInterleaved(out, frames, channels);
    if (got < frames) {
        const int ch = std::max(1, channels);
        std::fill(out + got * static_cast<size_t>(ch),
                  out + frames * static_cast<size_t>(ch), 0.0f);
    }
    pulledFrames_ += frames;
    return frames;
}

} // namespace bl
