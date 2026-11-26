#include <bl_timeline/nested_sequence.hpp>
#include <bl_timeline/sequence.hpp>
#include <bl_timeline/track.hpp>
#include <bl_timeline/clip.hpp>

#include <gtest/gtest.h>

#include <string>

namespace bl {
namespace {

Rational fps24() { return Rational{24000, 1001}; }

TEST(NestedSequence, NestCreatesSubAndNestedClip) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(5, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    seq.videoTracks[0].addClip(c1);
    seq.videoTracks[0].addClip(c2);

    auto ns = nestSelectedClips(seq, {"c1", "c2"}, "sub1", "Sub", "nested1");
    ASSERT_TRUE(ns.has_value());
    EXPECT_EQ(ns->id, "sub1");
    // sub-sequence has the two clips shifted to start at 0
    EXPECT_EQ(ns->sequence.videoTracks[0].clips().size(), 2u);
    EXPECT_EQ(ns->sequence.videoTracks[0].clips()[0].id, "c1");
    EXPECT_EQ(ns->sequence.videoTracks[0].clips()[0].timelineStart,
              Time::fromFrame(0, fps24()));
    // original seq has nested clip instead
    ASSERT_EQ(seq.videoTracks[0].clips().size(), 1u);
    EXPECT_TRUE(seq.videoTracks[0].clips()[0].nestedSequenceId.has_value());
    EXPECT_EQ(*seq.videoTracks[0].clips()[0].nestedSequenceId, "sub1");
}

TEST(NestedSequence, FlattenInlinesNestedClip) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Clip c1;
    c1.id = "a";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(3, fps24());
    // nested clip spanning 0..10
    Clip nc;
    nc.id = "nested1";
    nc.timelineStart = Time::fromFrame(0, fps24());
    nc.timelineDuration = Duration::fromFrames(10, fps24());
    nc.nestedSequenceId = "sub1";
    seq.videoTracks[0].addClip(nc);

    NestedSequence ns;
    ns.id = "sub1";
    ns.sequence.addVideoTrack("V1");
    Clip sc;
    sc.id = "inner";
    sc.timelineStart = Time::fromFrame(0, fps24());
    sc.timelineDuration = Duration::fromFrames(4, fps24());
    ns.sequence.videoTracks[0].addClip(sc);

    std::vector<NestedSequence> reg = {ns};
    Sequence flat = flattenNestedSequences(seq, reg, 4);
    // nested clip replaced by inner clip
    ASSERT_EQ(flat.videoTracks[0].clips().size(), 1u);
    EXPECT_EQ(flat.videoTracks[0].clips()[0].id, "inner");
    EXPECT_FALSE(flat.videoTracks[0].clips()[0].nestedSequenceId.has_value());
}

TEST(NestedSequence, UnnestClipWorks) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Clip nc;
    nc.id = "nested1";
    nc.timelineStart = Time::fromFrame(0, fps24());
    nc.timelineDuration = Duration::fromFrames(10, fps24());
    nc.nestedSequenceId = "sub1";
    seq.videoTracks[0].addClip(nc);

    NestedSequence ns;
    ns.id = "sub1";
    ns.sequence.addVideoTrack("V1");
    Clip sc;
    sc.id = "inner";
    sc.timelineStart = Time::fromFrame(2, fps24());
    sc.timelineDuration = Duration::fromFrames(4, fps24());
    ns.sequence.videoTracks[0].addClip(sc);

    std::vector<NestedSequence> reg = {ns};
    bool ok = unnestClip(seq, "nested1", reg, 4);
    EXPECT_TRUE(ok);
    ASSERT_EQ(seq.videoTracks[0].clips().size(), 1u);
    EXPECT_EQ(seq.videoTracks[0].clips()[0].id, "inner");
}

TEST(NestedSequence, DepthLimitSkipsNested) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Clip nc;
    nc.id = "nested1";
    nc.timelineStart = Time::fromFrame(0, fps24());
    nc.timelineDuration = Duration::fromFrames(10, fps24());
    nc.nestedSequenceId = "sub1";
    seq.videoTracks[0].addClip(nc);

    NestedSequence ns;
    ns.id = "sub1";
    ns.sequence.addVideoTrack("V1");
    Clip sc;
    sc.id = "inner";
    sc.timelineStart = Time::fromFrame(0, fps24());
    sc.timelineDuration = Duration::fromFrames(4, fps24());
    ns.sequence.videoTracks[0].addClip(sc);

    std::vector<NestedSequence> reg = {ns};
    Sequence flat = flattenNestedSequences(seq, reg, 0);
    // depth 0 -> nested not inlined, clip removed (renders nothing)
    EXPECT_TRUE(flat.videoTracks[0].clips().empty());
}

} // namespace
} // namespace bl
