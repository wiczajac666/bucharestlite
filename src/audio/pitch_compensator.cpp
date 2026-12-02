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

} // namespace

namespace bl {

PitchCompensator::PitchCompensator() {
    configureFFT();
    reset();
}

bool PitchCompensator::setSpeed(double speed) {
    if (!std::isfinite(speed) || speed <= 0.0) return false;
    if (speed != speed_) {
        speed_ = speed;
        hopS_ = std::max(1, static_cast<int>(std::lround(static_cast<double>(hopA_) / speed)));
        reset();
    }
    return true;
}

void PitchCompensator::setQuality(PitchQuality q) {
    if (q != quality_) {
        quality_ = q;
        configureFFT();
        reset();
    }
}

PitchQuality PitchCompensator::quality() const { return quality_; }
double PitchCompensator::speed() const { return speed_; }

void PitchCompensator::configureFFT() {
    fftSize_ = (quality_ == PitchQuality::Quality) ? 256 : 64;
    hopA_ = fftSize_ / 4;
    if (hopA_ < 1) hopA_ = 1;
    hopS_ = std::max(1, static_cast<int>(std::lround(static_cast<double>(hopA_) / speed_)));
    window_.assign(fftSize_, 0.0);
    for (int n = 0; n < fftSize_; ++n) {
        window_[n] = 0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(n) /
                                            static_cast<double>(fftSize_)));
    }
}

void PitchCompensator::reset() {
    channels_.clear();
    currentChannels_ = 0;
    frameCounter_ = 0;
    outBase_ = 0;
    consumedGlobal_ = 0;
}

void PitchCompensator::fft(std::vector<std::complex<double>>& a, bool inverse) {
    const int n = static_cast<int>(a.size());
    if (n <= 1) return;
    // bit reversal
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                const std::complex<double> u = a[i + j];
                const std::complex<double> v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse) {
        for (auto& x : a) x /= static_cast<double>(n);
    }
}

void PitchCompensator::process(const float* in, size_t frames, int channels,
                               float* out) {
    if (channels <= 0) channels = 1;
    if (speed_ == 1.0) {
        // Identity pass-through.
        const size_t total = frames * static_cast<size_t>(channels);
        for (size_t i = 0; i < total; ++i) out[i] = in[i];
        return;
    }
    if (currentChannels_ != channels) {
        reset();
        currentChannels_ = channels;
        channels_.assign(channels, ChannelState{});
        for (auto& c : channels_) {
            c.prevPhase.assign(fftSize_, 0.0);
            c.synPhase.assign(fftSize_, 0.0);
        }
    }

    // Append input.
    for (size_t f = 0; f < frames; ++f) {
        for (int c = 0; c < channels; ++c) {
            channels_[c].in.push_back(in[f * channels + c]);
        }
    }

    // Process as many full frames as possible.
    while (!channels_.empty() && channels_[0].in.size() >= static_cast<size_t>(fftSize_)) {
        const size_t globalStart = frameCounter_ * static_cast<size_t>(hopS_);
        const size_t localStart = (globalStart >= outBase_) ? (globalStart - outBase_) : 0;

        // Ensure buffers.
        for (int c = 0; c < channels; ++c) {
            auto& st = channels_[c];
            if (st.out.size() < localStart + fftSize_) st.out.resize(localStart + fftSize_, 0.0f);
            if (st.norm.size() < localStart + fftSize_) st.norm.resize(localStart + fftSize_, 0.0f);
        }

        for (int c = 0; c < channels; ++c) {
            auto& st = channels_[c];
            std::vector<std::complex<double>> X(fftSize_);
            for (int n = 0; n < fftSize_; ++n) {
                X[n] = std::complex<double>(st.in[n] * window_[n], 0.0);
            }
            fft(X, false);

            std::vector<double> mag(fftSize_), phase(fftSize_);
            for (int k = 0; k < fftSize_; ++k) {
                mag[k] = std::abs(X[k]);
                phase[k] = std::arg(X[k]);
            }

            if (!st.havePrev) {
                st.synPhase = phase;
            } else {
                for (int k = 0; k < fftSize_; ++k) {
                    const double omega = 2.0 * kPi * static_cast<double>(k) /
                                         static_cast<double>(fftSize_);
                    double delta = phase[k] - st.prevPhase[k] - omega * static_cast<double>(hopA_);
                    delta = principalArg(delta);
                    const double inst = omega + delta / static_cast<double>(hopA_);
                    st.synPhase[k] += inst * static_cast<double>(hopS_);
                }
            }
            st.prevPhase = phase;
            st.havePrev = true;

            std::vector<std::complex<double>> Y(fftSize_);
            for (int k = 0; k < fftSize_; ++k) {
                Y[k] = std::polar(mag[k], st.synPhase[k]);
            }
            fft(Y, true);

            for (int n = 0; n < fftSize_; ++n) {
                st.out[localStart + n] += static_cast<float>(Y[n].real() * window_[n]);
                st.norm[localStart + n] += static_cast<float>(window_[n] * window_[n]);
            }
        }

        ++frameCounter_;
        for (int c = 0; c < channels; ++c) {
            auto& st = channels_[c];
            st.in.erase(st.in.begin(), st.in.begin() + hopA_);
        }
    }

    // Return requested frames.
    for (size_t f = 0; f < frames; ++f) {
        const size_t g = consumedGlobal_ + f;
        for (int c = 0; c < channels; ++c) {
            auto& st = channels_[c];
            float v = 0.0f;
            float nrm = 0.0f;
            if (g >= outBase_) {
                const size_t local = g - outBase_;
                if (local < st.out.size()) {
                    v = st.out[local];
                    nrm = st.norm[local];
                }
            }
            const float val = (nrm > 1e-8f) ? (v / nrm) : v;
            out[f * channels + c] = val;
        }
    }

    consumedGlobal_ += frames;

    // Compact consumed output.
    if (consumedGlobal_ > outBase_) {
        const size_t drop = consumedGlobal_ - outBase_;
        for (int c = 0; c < channels; ++c) {
            auto& st = channels_[c];
            if (drop <= st.out.size()) {
                st.out.erase(st.out.begin(), st.out.begin() + static_cast<std::ptrdiff_t>(drop));
                st.norm.erase(st.norm.begin(), st.norm.begin() + static_cast<std::ptrdiff_t>(drop));
            }
        }
        outBase_ = consumedGlobal_;
    }
}

} // namespace bl
