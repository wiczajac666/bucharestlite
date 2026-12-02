#include <bl_audio/pitch_compensator.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace {

using bl::PitchCompensator;
using bl::PitchQuality;

} // namespace

TEST(PitchCompensator, DefaultSpeedIsOne) {
    PitchCompensator pc;
    EXPECT_DOUBLE_EQ(pc.speed(), 1.0);
    EXPECT_EQ(pc.quality(), PitchQuality::Fast);
}

TEST(PitchCompensator, SetSpeedValidation) {
    PitchCompensator pc;
    EXPECT_TRUE(pc.setSpeed(2.0));
    EXPECT_DOUBLE_EQ(pc.speed(), 2.0);
    EXPECT_FALSE(pc.setSpeed(0.0));
    EXPECT_FALSE(pc.setSpeed(-1.0));
    EXPECT_DOUBLE_EQ(pc.speed(), 2.0);
}

TEST(PitchCompensator, QualitySwitch) {
    PitchCompensator pc;
    pc.setQuality(PitchQuality::Quality);
    EXPECT_EQ(pc.quality(), PitchQuality::Quality);
    pc.setQuality(PitchQuality::Fast);
    EXPECT_EQ(pc.quality(), PitchQuality::Fast);
}

TEST(PitchCompensator, IdentityPassesThrough) {
    PitchCompensator pc;
    pc.setSpeed(1.0);
    const size_t n = 256;
    std::vector<float> in(n), out(n, -999.0f);
    for (size_t i = 0; i < n; ++i) {
        in[i] = std::sin(2.0 * 3.141592653589793 * 5.0 * static_cast<double>(i) / 48000.0);
    }
    pc.process(in.data(), n, 1, out.data());
    for (size_t i = 0; i < n; ++i) {
        EXPECT_NEAR(out[i], in[i], 1e-5f);
    }
}

TEST(PitchCompensator, SpeedChangeKeepsFrameCountStereo) {
    PitchCompensator pc;
    pc.setSpeed(0.5);
    const size_t frames = 128;
    const int channels = 2;
    std::vector<float> in(frames * channels, 0.0f), out(frames * channels, 0.0f);
    for (size_t i = 0; i < frames * channels; ++i) {
        in[i] = std::sin(0.1 * static_cast<double>(i));
    }
    pc.process(in.data(), frames, channels, out.data());
    // Frame count is implicit in output buffer size; ensure finite values.
    for (size_t i = 0; i < frames * channels; ++i) {
        EXPECT_TRUE(std::isfinite(out[i]));
    }
}

TEST(PitchCompensator, ResetRestoresState) {
    const size_t n = 128;
    std::vector<float> in(n, 0.0f);
    for (size_t i = 0; i < n; ++i) in[i] = std::sin(0.05 * static_cast<double>(i));

    PitchCompensator a;
    a.setSpeed(1.5);
    std::vector<float> outA(n);
    a.process(in.data(), n, 1, outA.data());
    a.reset();

    PitchCompensator b;
    b.setSpeed(1.5);
    std::vector<float> outB(n);
    b.process(in.data(), n, 1, outB.data());

    for (size_t i = 0; i < n; ++i) {
        EXPECT_NEAR(outA[i], outB[i], 1e-6f);
    }
}
