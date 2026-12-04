#pragma once

#include <bl_core/pitch_quality.hpp>

#include <complex>
#include <cstddef>
#include <vector>

namespace bl {

// Streaming phase-vocoder time stretcher used for optional pitch-preserving
// speed changes. Feed source frames with push*(), then pull output frames with
// pull*(). The engine keeps its analysis and overlap-add state across calls, so
// a clip is stretched as one continuous stream rather than block by block.
//
// Time mapping: output duration = input duration / speed. The analysis and
// synthesis hops are chosen so the shorter of the two stays at FFT/4, which
// keeps at least 50% window overlap for the whole supported playback range
// (0.1x .. 10x). Both hops may be fractional; the phase advance uses the
// actual integer hop between frames so the average ratio stays exact.
//
// The algorithm needs one full FFT window of source audio before it can emit
// the first output sample, so the pipeline latency is `latencyFrames()` = FFT
// size (1.3 ms Fast, 5.3 ms Quality at 48 kHz). Output sample 0 still
// corresponds to source sample 0; the buffering is computational latency, not
// an audible delay in the stream.
class PitchCompensator {
public:
    PitchCompensator();
    ~PitchCompensator() = default;

    // Validates and applies a playback rate. Returns false for non-finite or
    // non-positive values. Changing the speed resets the stream.
    bool setSpeed(double speed);
    void setQuality(PitchQuality q);

    double speed() const;
    PitchQuality quality() const;
    void reset();

    // Append source frames. Planar expects one plane per channel; interleaved
    // expects frame-major [f*channels + c] layout. `pushSilence` appends zeros
    // without a temporary buffer (used to flush the tail of a clip).
    void pushPlanar(const float* const* planes, size_t frames, int channels);
    void pushInterleaved(const float* in, size_t frames, int channels);
    void pushSilence(size_t frames, int channels);

    // Pull up to `frames` output frames. Returns the number written; a short
    // result means the caller has not pushed enough source yet.
    size_t pullPlanar(float* const* planes, size_t frames, int channels);
    size_t pullInterleaved(float* out, size_t frames, int channels);

    size_t available() const;

    // Source frames that must have been pushed since reset() to guarantee
    // `outFrames` more output frames, including the algorithmic latency.
    size_t inputFramesForOutput(size_t outFrames) const;

    size_t latencyFrames() const;
    size_t pushedFrames() const { return pushedFrames_; }
    size_t pulledFrames() const { return pulledFrames_; }

    // Legacy 1:1 block API: feeds `frames` and writes exactly `frames`,
    // zero-padding any shortfall. Speed == 1 is an exact pass-through. Prefer
    // the push/pull API for speed changes; this exists for callers that just
    // want a block-shaped pitch shifter.
    void process(const float* in, size_t frames, int channels, float* out);

private:
    struct ChannelState {
        std::vector<float> in;   // source FIFO; front is the next analysis start
        std::vector<float> out;  // overlap-add accumulator from outBase_
        std::vector<float> norm; // sum of squared synthesis windows
        std::vector<double> prevPhase;
        std::vector<double> synPhase;
        bool havePrev{false};
    };

    void configure();
    void configureHops();
    void ensureChannels(int channels);
    void processAvailable();
    void processFrame(size_t analysisStart, size_t synthStart, size_t local);
    void fft(std::vector<std::complex<double>>& a, bool inverse);

    PitchQuality quality_{PitchQuality::Fast};
    int fftSize_{64};
    double speed_{1.0};
    double haNominal_{16.0};
    double hsNominal_{16.0};

    std::vector<double> window_;
    std::vector<ChannelState> channels_;
    int currentChannels_{0};

    size_t inBase_{0};
    size_t outBase_{0};
    size_t outReady_{0};
    size_t outRead_{0};
    double nextAnalysis_{0.0};
    double nextSynth_{0.0};
    int prevAnalysisStart_{0};
    int prevSynthStart_{0};
    bool havePrevFrame_{false};
    size_t pushedFrames_{0};
    size_t pulledFrames_{0};

    // Reused per-frame scratch (never allocated in the processing loop).
    std::vector<std::complex<double>> fftScratch_;
    std::vector<double> magScratch_;
    std::vector<double> phaseScratch_;
};

} // namespace bl
