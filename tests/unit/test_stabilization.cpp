#include <bl_render/stabilization.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

std::vector<uint8_t> makeFrame(int w, int h, int shiftX) {
    std::vector<uint8_t> f(static_cast<size_t>(w) * h * 4, 0);
    // A bright vertical bar whose position varies per frame (simulates shake).
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int sx = x - shiftX;
            if (sx >= 0 && sx < 8) {
                size_t i = (static_cast<size_t>(y) * w + x) * 4;
                f[i + 0] = 200;
                f[i + 1] = 200;
                f[i + 2] = 200;
                f[i + 3] = 255;
            } else {
                size_t i = (static_cast<size_t>(y) * w + x) * 4;
                f[i + 3] = 255;
            }
        }
    }
    return f;
}

} // namespace

TEST(StabilizationTest, AnalyzeReturnsCurveOfCorrectLength) {
    const int w = 64, h = 64;
    std::vector<std::vector<uint8_t>> frames;
    for (int i = 0; i < 12; ++i) {
        frames.push_back(makeFrame(w, h, (i % 5) - 2));
    }
    bl::StabilizationAnalyzer analyzer;
    bl::StabilizationCurve curve = analyzer.analyze(frames, w, h);
    EXPECT_EQ(curve.perFrame.size(), frames.size());
}

TEST(StabilizationTest, EmptyInputYieldsEmptyCurve) {
    bl::StabilizationAnalyzer analyzer;
    auto curve = analyzer.analyze({}, 64, 64);
    EXPECT_TRUE(curve.perFrame.empty());
}

TEST(StabilizationTest, ApplierTranslatesFrame) {
    const int w = 8, h = 8;
    std::vector<uint8_t> frame(static_cast<size_t>(w) * h * 4, 0);
    // single white pixel at (1,1)
    frame[(1 * w + 1) * 4 + 0] = 255;
    frame[(1 * w + 1) * 4 + 1] = 255;
    frame[(1 * w + 1) * 4 + 2] = 255;
    frame[(1 * w + 1) * 4 + 3] = 255;

    bl::StabilizationTransform t;
    t.tx = 2;
    t.ty = 1;
    bl::StabilizationApplier::apply(frame, w, h, t);

    // pixel should move to (3,2)
    size_t idx = (2 * w + 3) * 4;
    EXPECT_EQ(frame[idx + 0], 255);
    EXPECT_EQ(frame[idx + 1], 255);
    EXPECT_EQ(frame[idx + 2], 255);
}

TEST(StabilizationTest, IdentityTransformLeavesFrameUnchanged) {
    const int w = 4, h = 4;
    std::vector<uint8_t> frame(static_cast<size_t>(w) * h * 4, 0);
    for (size_t i = 0; i < frame.size(); i += 4) {
        frame[i] = 10; frame[i+1] = 20; frame[i+2] = 30; frame[i+3] = 255;
    }
    auto original = frame;
    bl::StabilizationTransform t; // identity
    bl::StabilizationApplier::apply(frame, w, h, t);
    EXPECT_EQ(frame, original);
}