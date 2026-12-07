#include <bl_render/motion_tracker.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

using bl::MotionTracker;
using bl::TrackableRegion;

std::vector<uint8_t> frameWithSquare(int w, int h, int sx, int sy, int sw, int sh) {
    std::vector<uint8_t> f(static_cast<size_t>(w) * h, 0);
    for (int y = sy; y < sy + sh && y < h; ++y) {
        for (int x = sx; x < sx + sw && x < w; ++x) {
            f[static_cast<size_t>(y) * w + x] = 255;
        }
    }
    return f;
}

} // namespace

TEST(MotionTracker, TracksMovingSquare) {
    const int w = 64, h = 64;
    const int sw = 8, sh = 8;
    std::vector<std::vector<uint8_t>> frames;
    const int n = 8;
    for (int i = 0; i < n; ++i) {
        frames.push_back(frameWithSquare(w, h, 10 + i * 3, 20, sw, sh));
    }

    MotionTracker tracker;
    ASSERT_TRUE(tracker.setRegion({10, 20, sw, sh}));

    auto track = tracker.track(frames, w, h);
    ASSERT_EQ(track.points.size(), static_cast<size_t>(n));
    EXPECT_EQ(track.startFrame, 0);

    // x should increase roughly by 3 per frame.
    for (int i = 1; i < n; ++i) {
        EXPECT_GT(track.points[i].x, track.points[i - 1].x);
        EXPECT_NEAR(track.points[i].x - track.points[i - 1].x, 3.0, 1.5);
    }
    // y stays.
    for (int i = 0; i < n; ++i) {
        EXPECT_NEAR(track.points[i].y, 24.0, 2.0); // center of 20..28
    }
    for (const auto& p : track.points) {
        EXPECT_GE(p.confidence, 0.5);
    }
}

TEST(MotionTracker, RejectsBadRegion) {
    MotionTracker tracker;
    EXPECT_FALSE(tracker.setRegion({0, 0, 0, 5}));
    EXPECT_FALSE(tracker.setRegion({0, 0, 5, -1}));
}

TEST(MotionTracker, EmptyFramesReturnsEmpty) {
    MotionTracker tracker;
    ASSERT_TRUE(tracker.setRegion({0, 0, 4, 4}));
    std::vector<std::vector<uint8_t>> frames;
    auto track = tracker.track(frames, 16, 16);
    EXPECT_TRUE(track.points.empty());
}

TEST(MotionTrackKeyframes, CorrectionKeepsFirstSampleFixed) {
    bl::MotionTrack track;
    track.points = {{10.0, 20.0, 1.0}, {13.0, 22.0, 1.0}, {7.0, 18.0, 1.0}};

    const bl::KeyframeTrackSet keys =
        bl::motionTrackToKeyframes(track, bl::Rational{24, 1});
    const bl::KeyframeTrack* x = keys.track(bl::KeyChannel::PosX);
    const bl::KeyframeTrack* y = keys.track(bl::KeyChannel::PosY);
    ASSERT_NE(x, nullptr);
    ASSERT_NE(y, nullptr);
    ASSERT_EQ(x->size(), 3u);
    ASSERT_EQ(y->size(), 3u);

    // First sample is the anchor: no correction.
    EXPECT_DOUBLE_EQ(x->samples()[0].value, 0.0);
    EXPECT_DOUBLE_EQ(y->samples()[0].value, 0.0);
    // Feature moved +3 in x: correction is -3 so it returns to the anchor.
    EXPECT_DOUBLE_EQ(x->samples()[1].value, -3.0);
    EXPECT_DOUBLE_EQ(y->samples()[1].value, -2.0);
    EXPECT_DOUBLE_EQ(x->samples()[2].value, 3.0);

    // Samples step by 1/fps.
    EXPECT_EQ(x->samples()[0].t, bl::Time::fromFrame(0, bl::Rational{24, 1}));
    EXPECT_EQ(x->samples()[1].t, bl::Time::fromFrame(1, bl::Rational{24, 1}));
    EXPECT_EQ(x->samples()[2].t, bl::Time::fromFrame(2, bl::Rational{24, 1}));
}

TEST(MotionTrackKeyframes, EmptyTrackGivesEmptySet) {
    bl::MotionTrack track;
    const bl::KeyframeTrackSet keys =
        bl::motionTrackToKeyframes(track, bl::Rational{24, 1});
    EXPECT_TRUE(keys.empty());
}

TEST(MotionTracker, BGRAFrames) {
    const int w = 32, h = 32;
    auto makeFrame = [&](int sx) {
        std::vector<uint8_t> f(static_cast<size_t>(w) * h * 4, 0);
        for (int y = 5; y < 13; ++y) {
            for (int x = sx; x < sx + 8; ++x) {
                size_t idx = (static_cast<size_t>(y) * w + x) * 4;
                f[idx + 0] = 255; f[idx + 1] = 255; f[idx + 2] = 255; f[idx + 3] = 255;
            }
        }
        return f;
    };
    std::vector<std::vector<uint8_t>> frames;
    for (int i = 0; i < 5; ++i) frames.push_back(makeFrame(4 + i * 2));
    MotionTracker tracker;
    ASSERT_TRUE(tracker.setRegion({4, 5, 8, 8}));
    auto track = tracker.track(frames, w, h);
    ASSERT_EQ(track.points.size(), 5u);
    for (int i = 1; i < 5; ++i) {
        EXPECT_GT(track.points[i].x, track.points[i - 1].x);
    }
}
