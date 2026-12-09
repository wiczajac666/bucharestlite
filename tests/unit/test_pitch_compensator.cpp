#include <bl_audio/pitch_compensator.hpp>
#include <bl_audio/pitch_stretcher.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using bl::PitchCompensator;
using bl::PitchQuality;
using bl::PitchStretcher;

constexpr double kPi = 3.14159265358979323846264338327950288;
constexpr double kRate = 48000.0;

std::vector<float> sineFrames(size_t frames, double freq, double rate = kRate) {
    std::vector<float> out(frames);
    for (size_t i = 0; i < frames; ++i) {
        out[i] = static_cast<float>(
            std::sin(2.0 * kPi * freq * static_cast<double>(i) / rate));
    }
    return out;
}

// Frequency estimate from positive zero crossings over the middle 60% of the
// signal, which skips the vocoder's start-up and drain transients.
double estimateFrequency(const std::vector<float>& x, double rate = kRate) {
    if (x.size() < 8) return 0.0;
    const size_t a = x.size() / 5;
    const size_t b = (x.size() * 4) / 5;
    double first = -1.0;
    double last = -1.0;
    size_t crossings = 0;
    for (size_t i = a + 1; i < b; ++i) {
        if (x[i - 1] <= 0.0f && x[i] > 0.0f) {
            const double denom =
                static_cast<double>(x[i]) - static_cast<double>(x[i - 1]);
            const double pos = denom != 0.0
                                   ? static_cast<double>(i - 1) +
                                         (-static_cast<double>(x[i - 1])) /
                                             denom
                                   : static_cast<double>(i);
            if (first < 0.0) {
                first = pos;
            } else {
                last = pos;
            }
            ++crossings;
        }
    }
    if (crossings < 3 || last <= first) return 0.0;
    return static_cast<double>(crossings - 1) * rate / (last - first);
}

// Push `input` through the stretcher in small blocks and collect every output
// frame it can produce.
std::vector<float> stretchAll(PitchStretcher& stretcher,
                              const std::vector<float>& input,
                              size_t block = 1024) {
    std::vector<float> out;
    for (size_t off = 0; off < input.size(); off += block) {
        const size_t n = std::min(block, input.size() - off);
        const float* plane[1] = {input.data() + off};
        stretcher.pushPlanar(plane, n, 1);
    }
    std::vector<float> scratch(block, 0.0f);
    while (stretcher.available() > 0) {
        const size_t n = std::min(block, stretcher.available());
        stretcher.pullInterleaved(scratch.data(), n, 1);
        out.insert(out.end(), scratch.begin(),
                   scratch.begin() + static_cast<std::ptrdiff_t>(n));
    }
    return out;
}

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
        in[i] = static_cast<float>(std::sin(2.0 * 3.141592653589793 * 5.0 *
                                            static_cast<double>(i) / 48000.0));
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
        in[i] = static_cast<float>(std::sin(0.1 * static_cast<double>(i)));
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
    for (size_t i = 0; i < n; ++i) in[i] = static_cast<float>(std::sin(0.05 * static_cast<double>(i)));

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

// ---------------------------------------------------------------------------
// V2.1.4: pitch preservation, latency and streaming accounting.
// ---------------------------------------------------------------------------

TEST(PitchStretcher, PreservesPitchAtHalfSpeed) {
    for (PitchQuality quality : {PitchQuality::Fast, PitchQuality::Quality}) {
        PitchStretcher stretcher;
        ASSERT_TRUE(stretcher.configure(0.5, quality));
        // 2 s of source -> 4 s of output; the middle 60% is steady state.
        const std::vector<float> in = sineFrames(96000, 440.0);
        const std::vector<float> out = stretchAll(stretcher, in);
        ASSERT_GT(out.size(), 48000u);
        const double freq = estimateFrequency(out);
        EXPECT_NEAR(freq, 440.0, 440.0 * 0.02)
            << "quality=" << static_cast<int>(quality);
    }
}

TEST(PitchStretcher, PreservesPitchAtDoubleSpeed) {
    for (PitchQuality quality : {PitchQuality::Fast, PitchQuality::Quality}) {
        PitchStretcher stretcher;
        ASSERT_TRUE(stretcher.configure(2.0, quality));
        // 2 s of source -> 1 s of output; enough for a 0.6 s steady window.
        const std::vector<float> in = sineFrames(96000, 440.0);
        const std::vector<float> out = stretchAll(stretcher, in);
        ASSERT_GT(out.size(), 24000u);
        const double freq = estimateFrequency(out);
        EXPECT_NEAR(freq, 440.0, 440.0 * 0.02)
            << "quality=" << static_cast<int>(quality);
    }
}

TEST(PitchStretcher, LatencyUnderTenMilliseconds) {
    for (PitchQuality quality : {PitchQuality::Fast, PitchQuality::Quality}) {
        PitchStretcher stretcher;
        ASSERT_TRUE(stretcher.configure(0.5, quality));
        EXPECT_GT(stretcher.latencyFrames(), 0u);
        EXPECT_LT(static_cast<double>(stretcher.latencyFrames()) / kRate,
                  0.010)
            << "quality=" << static_cast<int>(quality);
    }
}

TEST(PitchStretcher, StreamingAccountingIsExactAtHalfSpeed) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(0.5, PitchQuality::Fast));
    std::vector<float> out(1000, -1.0f);
    size_t pulled = 0;
    for (int block = 0; block < 20; ++block) {
        const size_t need = stretcher.inputFramesNeeded(1000);
        stretcher.pushSilence(need, 1);
        EXPECT_EQ(stretcher.pullInterleaved(out.data(), 1000, 1), 1000u);
        pulled += 1000;
    }
    EXPECT_EQ(pulled, 20000u);
    EXPECT_EQ(stretcher.pulledFrames(), 20000u);
    // Silence in, silence out.
    for (float sample : out) EXPECT_FLOAT_EQ(sample, 0.0f);
}

TEST(PitchStretcher, StreamingAccountingIsExactAtDoubleSpeed) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(2.0, PitchQuality::Fast));
    std::vector<float> out(1000, -1.0f);
    size_t pulled = 0;
    for (int block = 0; block < 20; ++block) {
        const size_t need = stretcher.inputFramesNeeded(1000);
        stretcher.pushSilence(need, 1);
        EXPECT_EQ(stretcher.pullInterleaved(out.data(), 1000, 1), 1000u);
        pulled += 1000;
    }
    EXPECT_EQ(pulled, 20000u);
    EXPECT_EQ(stretcher.pulledFrames(), 20000u);
    for (float sample : out) EXPECT_FLOAT_EQ(sample, 0.0f);
}

TEST(PitchStretcher, StreamingAccountingHandlesVariableBlocks) {
    for (double speed : {0.5, 2.0}) {
        PitchStretcher stretcher;
        ASSERT_TRUE(stretcher.configure(speed, PitchQuality::Fast));
        const std::vector<size_t> sizes = {4096, 1, 777, 2400, 4096, 13, 4096};
        size_t total = 0;
        for (size_t n : sizes) {
            const size_t need = stretcher.inputFramesNeeded(n);
            stretcher.pushSilence(need, 1);
            std::vector<float> out(n, -1.0f);
            EXPECT_EQ(stretcher.pullInterleaved(out.data(), n, 1), n)
                << "speed=" << speed << " block=" << n;
            for (float sample : out) EXPECT_FLOAT_EQ(sample, 0.0f);
            total += n;
        }
        EXPECT_EQ(stretcher.pulledFrames(), total);
    }
}

TEST(PitchStretcher, InputCarriesOverBetweenPulls) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(0.5, PitchQuality::Fast));
    const std::vector<float> in = sineFrames(9600, 440.0);
    const float* plane[1] = {in.data()};
    stretcher.pushPlanar(plane, in.size(), 1);

    std::vector<float> first(1000, 0.0f);
    std::vector<float> second(1000, 0.0f);
    stretcher.pullInterleaved(first.data(), first.size(), 1);
    stretcher.pullInterleaved(second.data(), second.size(), 1);

    EXPECT_EQ(stretcher.pulledFrames(), 2000u);
    // Both blocks come from the same continuous stream: neither is all-zero
    // and the stream keeps producing without another push.
    EXPECT_GT(*std::max_element(first.begin(), first.end()), 0.1f);
    EXPECT_GT(*std::max_element(second.begin(), second.end()), 0.1f);
}

TEST(PitchStretcher, ResetClearsStreamAndCounters) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(0.5, PitchQuality::Fast));
    const std::vector<float> in = sineFrames(4096, 440.0);
    const float* plane[1] = {in.data()};
    stretcher.pushPlanar(plane, in.size(), 1);
    std::vector<float> scratch(1000, 0.0f);
    stretcher.pullInterleaved(scratch.data(), scratch.size(), 1);
    EXPECT_GT(stretcher.pulledFrames(), 0u);

    stretcher.reset();
    EXPECT_EQ(stretcher.pushedFrames(), 0u);
    EXPECT_EQ(stretcher.pulledFrames(), 0u);
    EXPECT_EQ(stretcher.available(), 0u);

    // After reset the stream starts over exactly like a fresh instance.
    PitchStretcher fresh;
    ASSERT_TRUE(fresh.configure(0.5, PitchQuality::Fast));
    std::vector<float> a = stretchAll(stretcher, in);
    std::vector<float> b = stretchAll(fresh, in);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) {
        EXPECT_NEAR(a[i], b[i], 1e-6f);
    }
}

TEST(PitchStretcher, SpeedOneIsExactPassThrough) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(1.0, PitchQuality::Fast));
    const std::vector<float> in = sineFrames(256, 1000.0);
    const float* inPlane[1] = {in.data()};
    stretcher.pushPlanar(inPlane, in.size(), 1);
    std::vector<float> out(in.size(), -1.0f);
    float* outPlane[1] = {out.data()};
    EXPECT_EQ(stretcher.pullPlanar(outPlane, out.size(), 1), out.size());
    for (size_t i = 0; i < in.size(); ++i) {
        EXPECT_FLOAT_EQ(out[i], in[i]);
    }
    EXPECT_EQ(stretcher.latencyFrames(), 0u);
}

TEST(PitchStretcher, ChannelsAreIndependent) {
    PitchStretcher stretcher;
    ASSERT_TRUE(stretcher.configure(0.5, PitchQuality::Fast));
    const std::vector<float> left = sineFrames(96000, 440.0);
    const std::vector<float> right = sineFrames(96000, 880.0);
    std::vector<std::vector<float>> out(2);
    for (size_t off = 0; off < left.size(); off += 1024) {
        const size_t n = std::min<size_t>(1024, left.size() - off);
        const float* planes[2] = {left.data() + off, right.data() + off};
        stretcher.pushPlanar(planes, n, 2);
    }
    std::vector<float> l(1024), r(1024);
    while (stretcher.available() > 0) {
        const size_t n = std::min<size_t>(1024, stretcher.available());
        float* planes[2] = {l.data(), r.data()};
        stretcher.pullPlanar(planes, n, 2);
        out[0].insert(out[0].end(), l.begin(),
                      l.begin() + static_cast<std::ptrdiff_t>(n));
        out[1].insert(out[1].end(), r.begin(),
                      r.begin() + static_cast<std::ptrdiff_t>(n));
    }
    ASSERT_GT(out[0].size(), 48000u);
    EXPECT_NEAR(estimateFrequency(out[0]), 440.0, 440.0 * 0.02);
    EXPECT_NEAR(estimateFrequency(out[1]), 880.0, 880.0 * 0.02);
}
