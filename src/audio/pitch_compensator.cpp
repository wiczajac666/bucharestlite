#include <bl_audio/pitch_compensator.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

double principalArg(double x) {
    const double twoPi = 2.0 * kPi;
    x = std::fmod(x, twoPi);
    if (x > kPi) x -= twoPi;
    if (x < -kPi) x += twoPi;
    return x;
}

int clampHop(double value) {
    return std::max(1, static_cast<int>(std::lround(value)));
}

} // namespace

namespace bl {

PitchCompensator::PitchCompensator() {
    configure();
    reset();
}

bool PitchCompensator::setSpeed(double speed) {
    if (!std::isfinite(speed) || speed <= 0.0) return false;
    if (speed != speed_) {
        speed_ = speed;
        configureHops();
        reset();
    }
    return true;
}

void PitchCompensator::setQuality(PitchQuality q) {
    if (q != quality_) {
        quality_ = q;
        configure();
        reset();
    }
}

PitchQuality PitchCompensator::quality() const { return quality_; }
double PitchCompensator::speed() const { return speed_; }

void PitchCompensator::configure() {
    fftSize_ = (quality_ == PitchQuality::Quality) ? 256 : 64;
    configureHops();

    window_.assign(static_cast<size_t>(fftSize_), 0.0);
    for (int n = 0; n < fftSize_; ++n) {
        window_[static_cast<size_t>(n)] =
            0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(n) /
                                  static_cast<double>(fftSize_)));
    }

    fftScratch_.assign(static_cast<size_t>(fftSize_),
                       std::complex<double>(0.0, 0.0));
    magScratch_.assign(static_cast<size_t>(fftSize_), 0.0);
    phaseScratch_.assign(static_cast<size_t>(fftSize_), 0.0);
}

void PitchCompensator::configureHops() {
    // Keep the shorter hop at FFT/4 so the overlap-add never develops gaps.
    // For speed < 1 the synthesis hop is the anchor (output is slowed down);
    // for speed > 1 the analysis hop is the anchor (input is skipped faster).
    const double quarter = static_cast<double>(fftSize_) / 4.0;
    if (speed_ >= 1.0) {
        haNominal_ = quarter;
        hsNominal_ = std::max(1.0, quarter / speed_);
    } else {
        hsNominal_ = quarter;
        haNominal_ = std::max(1.0, quarter * speed_);
    }
}

void PitchCompensator::reset() {
    channels_.clear();
    currentChannels_ = 0;
    inBase_ = 0;
    outBase_ = 0;
    outReady_ = 0;
    outRead_ = 0;
    nextAnalysis_ = 0.0;
    nextSynth_ = 0.0;
    prevAnalysisStart_ = 0;
    prevSynthStart_ = 0;
    havePrevFrame_ = false;
    pushedFrames_ = 0;
    pulledFrames_ = 0;
}

void PitchCompensator::ensureChannels(int channels) {
    if (channels <= 0) channels = 1;
    if (currentChannels_ == channels) return;
    reset();
    currentChannels_ = channels;
    channels_.assign(static_cast<size_t>(channels), ChannelState{});
    for (auto& state : channels_) {
        state.prevPhase.assign(static_cast<size_t>(fftSize_), 0.0);
        state.synPhase.assign(static_cast<size_t>(fftSize_), 0.0);
    }
}

void PitchCompensator::fft(std::vector<std::complex<double>>& a, bool inverse) {
    const int n = static_cast<int>(a.size());
    if (n <= 1) return;

    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[static_cast<size_t>(i)],
                             a[static_cast<size_t>(j)]);
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double ang =
            (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                const std::complex<double> u = a[static_cast<size_t>(i + j)];
                const std::complex<double> v =
                    a[static_cast<size_t>(i + j + len / 2)] * w;
                a[static_cast<size_t>(i + j)] = u + v;
                a[static_cast<size_t>(i + j + len / 2)] = u - v;
                w *= wlen;
            }
        }
    }

    if (inverse) {
        for (auto& x : a) x /= static_cast<double>(n);
    }
}

void PitchCompensator::pushPlanar(const float* const* planes, size_t frames,
                                  int channels) {
    if (frames == 0) return;
    ensureChannels(channels);
    if (!planes) return;

    for (auto& state : channels_) {
        state.in.reserve(state.in.size() + frames);
    }
    for (size_t f = 0; f < frames; ++f) {
        for (int c = 0; c < currentChannels_; ++c) {
            channels_[static_cast<size_t>(c)].in.push_back(planes[c][f]);
        }
    }
    pushedFrames_ += frames;

    if (speed_ != 1.0) processAvailable();
}

void PitchCompensator::pushInterleaved(const float* in, size_t frames,
                                       int channels) {
    if (frames == 0) return;
    ensureChannels(channels);
    if (!in) return;

    for (auto& state : channels_) {
        state.in.reserve(state.in.size() + frames);
    }
    for (size_t f = 0; f < frames; ++f) {
        for (int c = 0; c < currentChannels_; ++c) {
            channels_[static_cast<size_t>(c)].in.push_back(
                in[f * static_cast<size_t>(currentChannels_) +
                   static_cast<size_t>(c)]);
        }
    }
    pushedFrames_ += frames;

    if (speed_ != 1.0) processAvailable();
}

void PitchCompensator::pushSilence(size_t frames, int channels) {
    if (frames == 0) return;
    ensureChannels(channels);

    for (auto& state : channels_) {
        state.in.insert(state.in.end(), frames, 0.0f);
    }
    pushedFrames_ += frames;

    if (speed_ != 1.0) processAvailable();
}

void PitchCompensator::processAvailable() {
    while (!channels_.empty()) {
        const size_t analysisStart =
            static_cast<size_t>(std::llround(nextAnalysis_));
        if (analysisStart < inBase_) {
            // The fractional analysis position rounded behind the FIFO front;
            // this can only happen after an extreme hop change. Drop the stale
            // anchor rather than reading out of bounds.
            nextAnalysis_ = static_cast<double>(inBase_);
            continue;
        }
        const size_t local = analysisStart - inBase_;
        if (local + static_cast<size_t>(fftSize_) >
            channels_[0].in.size()) {
            break;
        }

        const size_t synthStart =
            static_cast<size_t>(std::llround(nextSynth_));
        processFrame(analysisStart, synthStart, local);

        havePrevFrame_ = true;
        prevAnalysisStart_ = static_cast<int>(analysisStart);
        prevSynthStart_ = static_cast<int>(synthStart);

        nextAnalysis_ += haNominal_;
        nextSynth_ += hsNominal_;

        const size_t nextAnalysisStart =
            static_cast<size_t>(std::llround(nextAnalysis_));
        const size_t nextSynthStart =
            static_cast<size_t>(std::llround(nextSynth_));
        if (nextSynthStart > 0) {
            outReady_ = std::max(outReady_, nextSynthStart - 1);
        }

        if (nextAnalysisStart > inBase_) {
            const size_t drop = nextAnalysisStart - inBase_;
            for (auto& state : channels_) {
                if (drop >= state.in.size()) {
                    state.in.clear();
                } else {
                    state.in.erase(
                        state.in.begin(),
                        state.in.begin() + static_cast<std::ptrdiff_t>(drop));
                }
            }
            inBase_ = nextAnalysisStart;
        }
    }
}

void PitchCompensator::processFrame(size_t analysisStart, size_t synthStart,
                                    size_t local) {
    const int ha = havePrevFrame_
                       ? static_cast<int>(analysisStart) - prevAnalysisStart_
                       : clampHop(haNominal_);
    const int hs = havePrevFrame_
                       ? static_cast<int>(synthStart) - prevSynthStart_
                       : clampHop(hsNominal_);
    const int safeHa = ha > 0 ? ha : clampHop(haNominal_);
    const int safeHs = hs > 0 ? hs : clampHop(hsNominal_);

    for (int c = 0; c < currentChannels_; ++c) {
        ChannelState& state = channels_[static_cast<size_t>(c)];

        for (int n = 0; n < fftSize_; ++n) {
            fftScratch_[static_cast<size_t>(n)] = std::complex<double>(
                static_cast<double>(state.in[local + static_cast<size_t>(n)]) *
                    window_[static_cast<size_t>(n)],
                0.0);
        }
        fft(fftScratch_, false);

        for (int k = 0; k < fftSize_; ++k) {
            const std::complex<double>& bin = fftScratch_[static_cast<size_t>(k)];
            magScratch_[static_cast<size_t>(k)] = std::abs(bin);
            phaseScratch_[static_cast<size_t>(k)] = std::arg(bin);
        }

        if (!state.havePrev) {
            state.synPhase = phaseScratch_;
        } else {
            // Advance only the non-negative frequencies and mirror the rest.
            // The input is real, so this keeps the modified spectrum Hermitian
            // and the inverse transform real (the same thing rfft/irfft does).
            const int half = fftSize_ / 2;
            for (int k = 0; k <= half; ++k) {
                const double omega = 2.0 * kPi * static_cast<double>(k) /
                                     static_cast<double>(fftSize_);
                double delta = phaseScratch_[static_cast<size_t>(k)] -
                               state.prevPhase[static_cast<size_t>(k)] -
                               omega * static_cast<double>(safeHa);
                delta = principalArg(delta);
                const double inst =
                    omega + delta / static_cast<double>(safeHa);
                state.synPhase[static_cast<size_t>(k)] +=
                    inst * static_cast<double>(safeHs);
            }
            for (int k = 1; k < half; ++k) {
                state.synPhase[static_cast<size_t>(fftSize_ - k)] =
                    -state.synPhase[static_cast<size_t>(k)];
            }
        }
        state.prevPhase = phaseScratch_;
        state.havePrev = true;

        for (int k = 0; k < fftSize_; ++k) {
            fftScratch_[static_cast<size_t>(k)] =
                std::polar(magScratch_[static_cast<size_t>(k)],
                           state.synPhase[static_cast<size_t>(k)]);
        }
        fft(fftScratch_, true);

        if (synthStart < outBase_) {
            // Output already consumed; this frame is stale. Should not happen
            // because outRead never runs ahead of outReady.
            continue;
        }
        const size_t outLocal = synthStart - outBase_;
        const size_t required = outLocal + static_cast<size_t>(fftSize_);
        if (state.out.size() < required) {
            state.out.resize(required, 0.0f);
            state.norm.resize(required, 0.0f);
        }

        for (int n = 0; n < fftSize_; ++n) {
            const double w = window_[static_cast<size_t>(n)];
            state.out[outLocal + static_cast<size_t>(n)] +=
                static_cast<float>(
                    fftScratch_[static_cast<size_t>(n)].real() * w);
            state.norm[outLocal + static_cast<size_t>(n)] +=
                static_cast<float>(w * w);
        }
    }
}

size_t PitchCompensator::available() const {
    if (currentChannels_ <= 0) return 0;
    if (speed_ == 1.0) return channels_[0].in.size();
    return outReady_ > outRead_ ? outReady_ - outRead_ : 0;
}

size_t PitchCompensator::pullPlanar(float* const* planes, size_t frames,
                                    int channels) {
    if (frames == 0) return 0;
    ensureChannels(channels);
    if (!planes) return 0;

    if (speed_ == 1.0) {
        const size_t count =
            std::min(frames, channels_[0].in.size());
        for (size_t f = 0; f < count; ++f) {
            for (int c = 0; c < currentChannels_; ++c) {
                planes[c][f] =
                    channels_[static_cast<size_t>(c)].in[f];
            }
        }
        for (auto& state : channels_) {
            state.in.erase(state.in.begin(),
                           state.in.begin() +
                               static_cast<std::ptrdiff_t>(count));
        }
        pulledFrames_ += count;
        return count;
    }

    const size_t count = std::min(frames, available());
    for (size_t f = 0; f < count; ++f) {
        const size_t global = outRead_ + f;
        const size_t local = global - outBase_;
        for (int c = 0; c < currentChannels_; ++c) {
            const ChannelState& state = channels_[static_cast<size_t>(c)];
            const float value = state.out[local];
            const float norm = state.norm[local];
            planes[c][f] = (norm > 1e-8f) ? (value / norm) : 0.0f;
        }
    }
    outRead_ += count;
    pulledFrames_ += count;

    const size_t drop = outRead_ - outBase_;
    if (drop > 0) {
        for (auto& state : channels_) {
            if (drop >= state.out.size()) {
                state.out.clear();
                state.norm.clear();
            } else {
                state.out.erase(
                    state.out.begin(),
                    state.out.begin() + static_cast<std::ptrdiff_t>(drop));
                state.norm.erase(
                    state.norm.begin(),
                    state.norm.begin() + static_cast<std::ptrdiff_t>(drop));
            }
        }
        outBase_ = outRead_;
    }
    return count;
}

size_t PitchCompensator::pullInterleaved(float* out, size_t frames,
                                         int channels) {
    if (frames == 0) return 0;
    ensureChannels(channels);
    if (!out) return 0;

    if (speed_ == 1.0) {
        const size_t count =
            std::min(frames, channels_[0].in.size());
        for (size_t f = 0; f < count; ++f) {
            for (int c = 0; c < currentChannels_; ++c) {
                out[f * static_cast<size_t>(currentChannels_) +
                    static_cast<size_t>(c)] =
                    channels_[static_cast<size_t>(c)].in[f];
            }
        }
        for (auto& state : channels_) {
            state.in.erase(state.in.begin(),
                           state.in.begin() +
                               static_cast<std::ptrdiff_t>(count));
        }
        pulledFrames_ += count;
        return count;
    }

    const size_t count = std::min(frames, available());
    for (size_t f = 0; f < count; ++f) {
        const size_t global = outRead_ + f;
        const size_t local = global - outBase_;
        for (int c = 0; c < currentChannels_; ++c) {
            const ChannelState& state = channels_[static_cast<size_t>(c)];
            const float value = state.out[local];
            const float norm = state.norm[local];
            out[f * static_cast<size_t>(currentChannels_) +
                static_cast<size_t>(c)] =
                (norm > 1e-8f) ? (value / norm) : 0.0f;
        }
    }
    outRead_ += count;
    pulledFrames_ += count;

    const size_t drop = outRead_ - outBase_;
    if (drop > 0) {
        for (auto& state : channels_) {
            if (drop >= state.out.size()) {
                state.out.clear();
                state.norm.clear();
            } else {
                state.out.erase(
                    state.out.begin(),
                    state.out.begin() + static_cast<std::ptrdiff_t>(drop));
                state.norm.erase(
                    state.norm.begin(),
                    state.norm.begin() + static_cast<std::ptrdiff_t>(drop));
            }
        }
        outBase_ = outRead_;
    }
    return count;
}

size_t PitchCompensator::inputFramesForOutput(size_t outFrames) const {
    if (speed_ == 1.0) return outFrames;
    const double totalOut =
        static_cast<double>(pulledFrames_ + outFrames);
    const double totalIn = std::ceil(totalOut * speed_);
    return static_cast<size_t>(totalIn) + latencyFrames();
}

size_t PitchCompensator::latencyFrames() const {
    return speed_ == 1.0 ? 0 : static_cast<size_t>(fftSize_);
}

void PitchCompensator::process(const float* in, size_t frames, int channels,
                               float* out) {
    if (channels <= 0) channels = 1;
    if (frames == 0) return;

    if (speed_ == 1.0) {
        const size_t total = frames * static_cast<size_t>(channels);
        for (size_t i = 0; i < total; ++i) out[i] = in[i];
        return;
    }

    pushInterleaved(in, frames, channels);
    const size_t got = pullInterleaved(out, frames, channels);
    if (got < frames) {
        const size_t begin = got * static_cast<size_t>(channels);
        const size_t end = frames * static_cast<size_t>(channels);
        for (size_t i = begin; i < end; ++i) out[i] = 0.0f;
    }
}

} // namespace bl
