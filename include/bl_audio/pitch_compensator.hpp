#pragma once

#include <cstddef>
#include <complex>
#include <vector>

namespace bl {

enum class PitchQuality { Fast, Quality };

class PitchCompensator {
public:
    PitchCompensator();
    ~PitchCompensator() = default;

    bool setSpeed(double speed);
    void process(const float* in, size_t frames, int channels, float* out);
    void reset();

    double speed() const;
    PitchQuality quality() const;
    void setQuality(PitchQuality q);

private:
    struct ChannelState {
        std::vector<float> in;
        std::vector<float> out;
        std::vector<float> norm;
        std::vector<double> prevPhase;
        std::vector<double> synPhase;
        bool havePrev{false};
    };

    void configureFFT();
    void fft(std::vector<std::complex<double>>& a, bool inverse);

    PitchQuality quality_{PitchQuality::Fast};
    int fftSize_{64};
    int hopA_{16};
    double speed_{1.0};
    int hopS_{16};

    std::vector<double> window_;
    std::vector<ChannelState> channels_;
    size_t frameCounter_{0};
    size_t outBase_{0};
    size_t consumedGlobal_{0};
    int currentChannels_{0};
};

} // namespace bl
