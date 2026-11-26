#include <bl_timeline/nested_sequence.hpp>
#include <bl_timeline/timeline.hpp>
#include <gtest/gtest.h>

namespace bl {
namespace {

Rational fps24() { return Rational{24000, 1001}; }

TEST(TrackAddClipTest, SortedByStartTime) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(10, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(0, fps24());
    c2.timelineDuration = Duration::fromFrames(8, fps24());

    ASSERT_TRUE(track.addClip(c2));
    ASSERT_TRUE(track.addClip(c1));
    EXPECT_EQ(track.clips().size(), 2u);
    EXPECT_EQ(track.clips()[0].id, "c2");
    EXPECT_EQ(track.clips()[1].id, "c1");
}

TEST(TrackAddClipTest, RejectOverlapping) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(10, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(5, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());

    ASSERT_TRUE(track.addClip(c1));
    EXPECT_FALSE(track.addClip(c2));
    EXPECT_EQ(track.clips().size(), 1u);
}

TEST(TrackAddClipTest, AdjacentClipsAllowed) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(5, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());

    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));
    EXPECT_EQ(track.clips().size(), 2u);
}

TEST(TrackFindClipTest, FoundAndNotFound) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "abc";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c));

    auto idx = track.findClipById("abc");
    ASSERT_TRUE(idx.has_value());
    EXPECT_EQ(track.clips()[*idx].id, "abc");
    EXPECT_FALSE(track.findClipById("nonexistent").has_value());
}

TEST(TrackRemoveClipTest, RemoveExisting) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c));
    EXPECT_TRUE(track.removeClip("c1"));
    EXPECT_TRUE(track.clips().empty());
}

TEST(TrackRemoveClipTest, RemoveNonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.removeClip("nope"));
}

TEST(TrackMoveClipTest, MoveToFreeSpace) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time newStart = Time::fromFrame(20, fps24());
    EXPECT_TRUE(track.moveClip("c1", newStart));
    EXPECT_EQ(track.clips()[0].timelineStart, newStart);
}

TEST(TrackMoveClipTest, MoveFailsIfOverlap) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(10, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(20, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time target = Time::fromFrame(8, fps24());
    EXPECT_FALSE(track.moveClip("c2", target));
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(20, fps24()));
}

TEST(TrackMoveClipTest, MoveNonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.moveClip("nope", Time::fromFrame(0, fps24())));
}

TEST(TrackSplitClipTest, SplitMidClip) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.source.sourceIn = Time::fromFrame(0, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time splitPoint = Time::fromFrame(4, fps24());
    auto right = track.splitClip("c1", splitPoint);
    ASSERT_TRUE(right.has_value());
    EXPECT_EQ(track.clips().size(), 2u);
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(4, fps24()));
    EXPECT_EQ(right->timelineStart, splitPoint);
    EXPECT_EQ(right->timelineDuration,
              Duration::fromFrames(6, fps24()));
    EXPECT_EQ(right->source.sourceIn, Time::fromFrame(4, fps24()));
}

TEST(TrackSplitClipTest, SplitAtStartFails) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(5, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.source.sourceIn = Time::fromFrame(0, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time beforeStart = Time::fromFrame(3, fps24());
    EXPECT_FALSE(track.splitClip("c1", beforeStart).has_value());
}

TEST(TrackSplitClipTest, SplitAtEndFails) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(5, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.source.sourceIn = Time::fromFrame(0, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time atEnd = Time::fromFrame(15, fps24());
    EXPECT_FALSE(track.splitClip("c1", atEnd).has_value());
}

TEST(TrackSplitClipTest, SplitNonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(
        track.splitClip("nope", Time::fromFrame(0, fps24())).has_value());
}

TEST(TrackPropertiesTest, MuteSoloLockHeight) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.muted());
    EXPECT_FALSE(track.soloed());
    EXPECT_FALSE(track.locked());
    EXPECT_EQ(track.height(), 60);
    EXPECT_DOUBLE_EQ(track.gain(), 1.0);
    EXPECT_DOUBLE_EQ(track.pan(), 0.0);

    track.setMuted(true);
    track.setSoloed(true);
    track.setLocked(true);
    track.setHeight(80);
    track.setGain(0.5);
    track.setPan(-0.75);

    EXPECT_TRUE(track.muted());
    EXPECT_TRUE(track.soloed());
    EXPECT_TRUE(track.locked());
    EXPECT_EQ(track.height(), 80);
    EXPECT_DOUBLE_EQ(track.gain(), 0.5);
    EXPECT_DOUBLE_EQ(track.pan(), -0.75);
}

TEST(ClipEffectiveDurationTest, Identity) {
    Clip c;
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.speed = SpeedRemap{1, 1, false};
    EXPECT_EQ(c.effectiveDuration(), c.timelineDuration);
}

TEST(ClipEffectiveDurationTest, ConsumesDoubleSourceMaterial) {
    Clip c;
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.speed = SpeedRemap{2, 1, false};
    auto eff = c.effectiveDuration();
    EXPECT_EQ(eff.ticks, c.timelineDuration.ticks * 2);
}

TEST(ClipEffectiveDurationTest, ConsumesHalfSourceMaterial) {
    Clip c;
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.speed = SpeedRemap{1, 2, false};
    auto eff = c.effectiveDuration();
    EXPECT_EQ(eff.ticks, c.timelineDuration.ticks / 2);
}

TEST(SpeedRemapTest, IsIdentityTrue) {
    EXPECT_TRUE(SpeedRemap{}.isIdentity());
}

TEST(SpeedRemapTest, IsIdentitySpeedChanged) {
    SpeedRemap sr{2, 1, false};
    EXPECT_FALSE(sr.isIdentity());
}

TEST(SpeedRemapTest, IsIdentityReversed) {
    SpeedRemap sr{1, 1, true};
    EXPECT_FALSE(sr.isIdentity());
}

TEST(ClipSourceTimeAtTest, ForwardIdentity) {
    Clip c;
    c.source.sourceIn = Time::fromFrame(10, fps24());
    c.source.sourceOut = Time::fromFrame(50, fps24());
    c.speed = SpeedRemap{1, 1, false};
    EXPECT_EQ(c.sourceTimeAt(Duration::fromFrames(5, fps24())),
              Time::fromFrame(15, fps24()));
}

TEST(ClipSourceTimeAtTest, ForwardSpeedScalesOffset) {
    Clip c;
    c.source.sourceIn = Time::fromFrame(10, fps24());
    c.source.sourceOut = Time::fromFrame(90, fps24());
    c.speed = SpeedRemap{2, 1, false};
    // 5 frames of timeline at 2x consumes 10 source frames.
    EXPECT_EQ(c.sourceTimeAt(Duration::fromFrames(5, fps24())),
              Time::fromFrame(20, fps24()));
}

TEST(ClipSourceTimeAtTest, ReversedIdentityStartsAtSourceOut) {
    Clip c;
    c.source.sourceIn = Time::fromFrame(10, fps24());
    c.source.sourceOut = Time::fromFrame(50, fps24());
    c.speed = SpeedRemap{1, 1, true};
    EXPECT_EQ(c.sourceTimeAt(Duration::fromFrames(0, fps24())),
              Time::fromFrame(50, fps24()));
    EXPECT_EQ(c.sourceTimeAt(Duration::fromFrames(10, fps24())),
              Time::fromFrame(40, fps24()));
}

TEST(ClipSourceTimeAtTest, ReversedClampsAtSourceHead) {
    Clip c;
    c.source.sourceIn = Time::fromFrame(10, fps24());
    c.source.sourceOut = Time::fromFrame(50, fps24());
    c.speed = SpeedRemap{2, 1, true};
    // 25 timeline frames at 2x reverse would travel 50 source frames past the
    // head; the mapping clamps at sourceIn.
    EXPECT_EQ(c.sourceTimeAt(Duration::fromFrames(25, fps24())),
              Time::fromFrame(10, fps24()));
}

TEST(TimelineSnapshotTest, Immutability) {
    Sequence seq;
    seq.name = "Test Seq";
    seq.addVideoTrack("V1");
    Timeline tl(std::move(seq));

    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());

    auto snap = tl.snapshot();
    EXPECT_TRUE(snap.sequence().videoTracks[0].clips().empty());

    EXPECT_TRUE(tl.addClipToVideoTrack(0, c));
    EXPECT_FALSE(tl.sequence().videoTracks[0].clips().empty());
    EXPECT_TRUE(snap.sequence().videoTracks[0].clips().empty());
}

TEST(TimelineTest, AddAndRemoveClip) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");

    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());

    EXPECT_TRUE(tl.addClipToVideoTrack(0, c));
    EXPECT_FALSE(tl.sequence().videoTracks[0].clips().empty());
    EXPECT_TRUE(tl.removeClipFromVideoTrack(0, "c1"));
    EXPECT_TRUE(tl.sequence().videoTracks[0].clips().empty());
}

TEST(TimelineTest, AddClipInvalidTrackIndex) {
    Timeline tl;
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    EXPECT_FALSE(tl.addClipToVideoTrack(0, c));
    EXPECT_FALSE(tl.addClipToAudioTrack(0, c));
}

TEST(TimelineTest, RemoveClipInvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.removeClipFromVideoTrack(0, "c1"));
    EXPECT_FALSE(tl.removeClipFromAudioTrack(0, "c1"));
}

TEST(TimelineTest, MoveClipInvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.moveClipInVideoTrack(
        0, "c1", Time::fromFrame(0, fps24())));
}

TEST(TimelineTest, SplitClipInvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.splitClipInVideoTrack(
                     0, "c1", Time::fromFrame(0, fps24()))
                     .has_value());
}

TEST(TimelineTest, AudioTrackOperations) {
    Timeline tl;
    tl.sequence().addAudioTrack("A1");

    Clip c;
    c.id = "a1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());

    EXPECT_TRUE(tl.addClipToAudioTrack(0, c));
    EXPECT_FALSE(tl.sequence().audioTracks[0].clips().empty());
    EXPECT_TRUE(tl.removeClipFromAudioTrack(0, "a1"));
}

TEST(TimelineTest, SplitClipInVideoTrack) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");

    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.source.sourceIn = Time::fromFrame(0, fps24());

    ASSERT_TRUE(tl.addClipToVideoTrack(0, c));
    auto right = tl.splitClipInVideoTrack(
        0, "c1", Time::fromFrame(4, fps24()));
    ASSERT_TRUE(right.has_value());
    EXPECT_EQ(tl.sequence().videoTracks[0].clips().size(), 2u);
}

TEST(TimelineTest, MoveClipInVideoTrack) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");

    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());

    ASSERT_TRUE(tl.addClipToVideoTrack(0, c));
    Time target = Time::fromFrame(20, fps24());
    EXPECT_TRUE(tl.moveClipInVideoTrack(0, "c1", target));
    EXPECT_EQ(tl.sequence().videoTracks[0].clips()[0].timelineStart, target);
}

TEST(SequenceTest, AddTracksAndMarkers) {
    Sequence seq;
    seq.name = "Seq1";
    seq.settings.width = 3840;
    seq.settings.height = 2160;
    seq.settings.fps = Rational{30000, 1001};

    auto& vt = seq.addVideoTrack("V1");
    EXPECT_EQ(vt.name(), "V1");
    EXPECT_EQ(seq.videoTracks.size(), 1u);

    auto& at = seq.addAudioTrack("A1");
    EXPECT_EQ(at.name(), "A1");
    EXPECT_EQ(seq.audioTracks.size(), 1u);

    seq.addMarker(Marker(Time::fromFrame(100, fps24()), "Ch1"));
    EXPECT_EQ(seq.markers.size(), 1u);
    EXPECT_EQ(seq.markers[0].label, "Ch1");
}

TEST(MarkerTest, DefaultAndParameterized) {
    Marker m;
    EXPECT_TRUE(m.label.empty());
    EXPECT_EQ(m.color, 0u);
    EXPECT_TRUE(m.comment.empty());

    Marker m2(Time::fromFrame(50, fps24()), "Act1", 0xFF0000);
    EXPECT_EQ(m2.position, Time::fromFrame(50, fps24()));
    EXPECT_EQ(m2.label, "Act1");
    EXPECT_EQ(m2.color, 0xFF0000);

    // The comment argument is appended after color, so existing positional
    // callers keep their meaning.
    Marker m3(Time::fromFrame(50, fps24()), "Act1", 0xFF0000, "the hook");
    EXPECT_EQ(m3.comment, "the hook");
}

TEST(MarkerTest, CommentAffectsEquality) {
    Marker a(Time::fromFrame(10, fps24()), "cue", 1, "note");
    Marker b = a;
    EXPECT_TRUE(a == b);
    b.comment = "different";
    // Undo snapshots compare whole Sequences; a comment-only edit must count.
    EXPECT_FALSE(a == b);
}

TEST(MarkerJson, CommentRoundTripAndLegacyDefault) {
    Marker m(Time::fromFrame(10, fps24()), "cue", 4, "a long note");
    nlohmann::json j = m;
    Marker copy = j.get<Marker>();
    EXPECT_EQ(copy.position, m.position);
    EXPECT_EQ(copy.label, "cue");
    EXPECT_EQ(copy.color, 4u);
    EXPECT_EQ(copy.comment, "a long note");

    // Projects saved before Phase 3 item 4 have no "comment" key.
    j.erase("comment");
    Marker legacy = j.get<Marker>();
    EXPECT_TRUE(legacy.comment.empty());
    EXPECT_TRUE(legacy == Marker(Time::fromFrame(10, fps24()), "cue", 4));
}

TEST(JsonRoundTrip, Clip) {
    Clip c;
    c.id = "clip-001";
    c.name = "Intro";
    c.colorLabel = 3;
    c.source.mediaItemId = "media-42";
    c.source.sourceIn = Time::fromFrame(100, fps24());
    c.source.sourceOut = Time::fromFrame(200, fps24());
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(50, fps24());
    c.speed = SpeedRemap{2, 1, false};
    c.effects.push_back({"blur.gaussian", true, {{"radius", 5.0}}});
    c.audio.gain = 0.8;
    c.audio.pan = -0.3;

    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();

    EXPECT_EQ(c.id, c2.id);
    EXPECT_EQ(c.name, c2.name);
    EXPECT_EQ(c.colorLabel, c2.colorLabel);
    EXPECT_EQ(c.source.mediaItemId, c2.source.mediaItemId);
    EXPECT_EQ(c.source.sourceIn, c2.source.sourceIn);
    EXPECT_EQ(c.source.sourceOut, c2.source.sourceOut);
    EXPECT_EQ(c.timelineStart, c2.timelineStart);
    EXPECT_EQ(c.timelineDuration, c2.timelineDuration);
    EXPECT_EQ(c.speed, c2.speed);
    EXPECT_EQ(c.effects.size(), 1u);
    EXPECT_EQ(c.effects[0].effectId, "blur.gaussian");
    EXPECT_EQ(c.effects[0].params["radius"], 5.0);
    EXPECT_DOUBLE_EQ(c.audio.gain, c2.audio.gain);
    EXPECT_DOUBLE_EQ(c.audio.pan, c2.audio.pan);
}

TEST(JsonRoundTrip, Sequence) {
    Sequence seq;
    seq.name = "Main";
    seq.settings.width = 1920;
    seq.settings.height = 1080;
    seq.settings.fps = Rational{24000, 1001};
    seq.settings.sampleRate = 48000;
    seq.settings.channelLayout = 2;

    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");

    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    seq.videoTracks[0].addClip(c);

    seq.addMarker(Marker(Time::fromFrame(0, fps24()), "Start", 0x00FF00));

    nlohmann::json j = seq;
    Sequence seq2 = j.get<Sequence>();

    EXPECT_EQ(seq2.name, "Main");
    EXPECT_EQ(seq2.settings.width, 1920);
    EXPECT_EQ(seq2.settings.height, 1080);
    EXPECT_EQ(seq2.videoTracks.size(), 1u);
    EXPECT_EQ(seq2.audioTracks.size(), 1u);
    EXPECT_EQ(seq2.videoTracks[0].clips().size(), 1u);
    EXPECT_EQ(seq2.markers.size(), 1u);
    EXPECT_EQ(seq2.markers[0].label, "Start");
}

TEST(JsonRoundTrip, Timeline) {
    Sequence seq;
    seq.name = "Seq";
    seq.settings.fps = Rational{30000, 1001};

    Timeline tl(std::move(seq));
    tl.sequence().addVideoTrack("V1");

    nlohmann::json j = tl;
    Timeline tl2 = j.get<Timeline>();

    EXPECT_EQ(tl2.sequence().name, "Seq");
    Rational expectedFps{30000, 1001};
    EXPECT_TRUE(tl2.sequence().settings.fps == expectedFps);
    EXPECT_EQ(tl2.sequence().videoTracks.size(), 1u);
}

TEST(TrimLeftTest, ShrinkFromRight) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    c.source.sourceIn = Time::fromFrame(0, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time newStart = Time::fromFrame(3, fps24());
    EXPECT_TRUE(track.trimClipLeft("c1", newStart));
    EXPECT_EQ(track.clips()[0].timelineStart, newStart);
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(7, fps24()));
}

TEST(TrimLeftTest, GrowIntoGap) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time newStart = Time::fromFrame(7, fps24());
    EXPECT_TRUE(track.trimClipLeft("c2", newStart));
    EXPECT_EQ(track.clips()[1].timelineStart, newStart);
    EXPECT_EQ(track.clips()[1].timelineDuration,
              Duration::fromFrames(8, fps24()));
}

TEST(TrimLeftTest, RejectCrossPrev) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time target = Time::fromFrame(3, fps24());
    EXPECT_FALSE(track.trimClipLeft("c2", target));
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(10, fps24()));
}

TEST(TrimLeftTest, RejectVanish) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(5, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time target = Time::fromFrame(15, fps24());
    EXPECT_FALSE(track.trimClipLeft("c1", target));
}

TEST(TrimLeftTest, RejectNonexistent) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.trimClipLeft("nope", Time::fromFrame(0, fps24())));
}

TEST(TrimRightTest, ShrinkFromRight) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(10, fps24());
    ASSERT_TRUE(track.addClip(c));

    Time newEnd = Time::fromFrame(7, fps24());
    EXPECT_TRUE(track.trimClipRight("c1", newEnd));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(7, fps24()));
}

TEST(TrimRightTest, GrowIntoGap) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time newEnd = Time::fromFrame(9, fps24());
    EXPECT_TRUE(track.trimClipRight("c1", newEnd));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(9, fps24()));
}

TEST(TrimRightTest, RejectCrossNext) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time target = Time::fromFrame(12, fps24());
    EXPECT_FALSE(track.trimClipRight("c1", target));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(5, fps24()));
}

TEST(TrimRightTest, RejectNonexistent) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.trimClipRight("nope", Time::fromFrame(10, fps24())));
}

TEST(RippleDeleteTest, ClosesGap) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c3;
    c3.id = "c3";
    c3.timelineStart = Time::fromFrame(20, fps24());
    c3.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));
    ASSERT_TRUE(track.addClip(c3));

    EXPECT_TRUE(track.rippleDelete("c2"));
    EXPECT_EQ(track.clips().size(), 2u);
    EXPECT_EQ(track.clips()[0].id, "c1");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.clips()[1].id, "c3");
    Time expectedC3 = Time::fromFrame(15, fps24());
    EXPECT_EQ(track.clips()[1].timelineStart, expectedC3);
}

TEST(RippleDeleteTest, LastClip) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c));

    EXPECT_TRUE(track.rippleDelete("c1"));
    EXPECT_TRUE(track.clips().empty());
}

TEST(RippleDeleteTest, NonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.rippleDelete("nope"));
}

TEST(RippleTrimRightTest, ShiftsLater) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c3;
    c3.id = "c3";
    c3.timelineStart = Time::fromFrame(20, fps24());
    c3.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));
    ASSERT_TRUE(track.addClip(c3));

    Time newEnd = Time::fromFrame(14, fps24());
    EXPECT_TRUE(track.rippleTrimRight("c2", newEnd));
    EXPECT_EQ(track.clips()[1].timelineDuration,
              Duration::fromFrames(4, fps24()));
    Time expectedC3 = Time::fromFrame(19, fps24());
    EXPECT_EQ(track.clips()[2].timelineStart, expectedC3);
}

TEST(RippleTrimLeftTest, ShiftsEarlier) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c3;
    c3.id = "c3";
    c3.timelineStart = Time::fromFrame(20, fps24());
    c3.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));
    ASSERT_TRUE(track.addClip(c3));

    Time newStart = Time::fromFrame(12, fps24());
    EXPECT_TRUE(track.rippleTrimLeft("c2", newStart));
    EXPECT_EQ(track.clips()[1].timelineStart, newStart);
    EXPECT_EQ(track.clips()[1].timelineDuration,
              Duration::fromFrames(3, fps24()));
    Time expectedC1 = Time::fromFrame(2, fps24());
    EXPECT_EQ(track.clips()[0].timelineStart, expectedC1);
}

TEST(RippleTrimLeftTest, GrowShiftsEarlierBack) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(5, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(10, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    Time newStart = Time::fromFrame(7, fps24());
    EXPECT_TRUE(track.rippleTrimLeft("c2", newStart));
    EXPECT_EQ(track.clips()[1].timelineStart, newStart);
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(-3, fps24()));
}

TEST(RippleTrimRightTest, NonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.rippleTrimRight("nope", Time::fromFrame(10, fps24())));
}

TEST(RippleTrimLeftTest, NonexistentFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.rippleTrimLeft("nope", Time::fromFrame(0, fps24())));
}

TEST(SpeedTrimTest, TrimLeftSlowMo) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(20, fps24());
    c.source.sourceIn = Time::fromFrame(100, fps24());
    c.source.sourceOut = Time::fromFrame(300, fps24());
    c.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(c));

    Time newStart = Time::fromFrame(5, fps24());
    EXPECT_TRUE(track.trimClipLeft("c1", newStart));
    Time expected = Time::fromFrame(110, fps24());
    EXPECT_EQ(track.clips()[0].source.sourceIn, expected);
}

TEST(SpeedTrimTest, TrimRightSlowMo) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(20, fps24());
    c.source.sourceIn = Time::fromFrame(100, fps24());
    c.source.sourceOut = Time::fromFrame(300, fps24());
    c.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(c));

    Time newEnd = Time::fromFrame(15, fps24());
    EXPECT_TRUE(track.trimClipRight("c1", newEnd));
    Time expected = Time::fromFrame(290, fps24());
    EXPECT_EQ(track.clips()[0].source.sourceOut, expected);
}

TEST(SpeedSplitTest, SourceInSpeedAware) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c;
    c.id = "c1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(20, fps24());
    c.source.sourceIn = Time::fromFrame(100, fps24());
    c.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(c));

    Time splitPoint = Time::fromFrame(8, fps24());
    auto right = track.splitClip("c1", splitPoint);
    ASSERT_TRUE(right.has_value());
    Time expected = Time::fromFrame(116, fps24());
    EXPECT_EQ(right->source.sourceIn, expected);
}

TEST(SpeedRippleTest, RippleDeleteSlowMo) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c1;
    c1.id = "c1";
    c1.timelineStart = Time::fromFrame(0, fps24());
    c1.timelineDuration = Duration::fromFrames(10, fps24());
    Clip c2;
    c2.id = "c2";
    c2.timelineStart = Time::fromFrame(20, fps24());
    c2.timelineDuration = Duration::fromFrames(5, fps24());
    c2.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(c1));
    ASSERT_TRUE(track.addClip(c2));

    EXPECT_TRUE(track.rippleDelete("c1"));
    Time expectedC2 = Time::fromFrame(10, fps24());
    EXPECT_EQ(track.clips()[0].timelineStart, expectedC2);
}

TEST(TimelineEditWrappers, InvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.trimClipLeftInVideoTrack(0, "c1", Time::fromFrame(0, fps24())));
    EXPECT_FALSE(tl.trimClipRightInVideoTrack(0, "c1", Time::fromFrame(10, fps24())));
    EXPECT_FALSE(tl.rippleDeleteFromVideoTrack(0, "c1"));
    EXPECT_FALSE(tl.rippleTrimLeftInVideoTrack(0, "c1", Time::fromFrame(0, fps24())));
    EXPECT_FALSE(tl.rippleTrimRightInVideoTrack(0, "c1", Time::fromFrame(10, fps24())));
    EXPECT_FALSE(tl.trimClipLeftInAudioTrack(0, "c1", Time::fromFrame(0, fps24())));
    EXPECT_FALSE(tl.trimClipRightInAudioTrack(0, "c1", Time::fromFrame(10, fps24())));
    EXPECT_FALSE(tl.rippleDeleteFromAudioTrack(0, "c1"));
    EXPECT_FALSE(tl.rippleTrimLeftInAudioTrack(0, "c1", Time::fromFrame(0, fps24())));
    EXPECT_FALSE(tl.rippleTrimRightInAudioTrack(0, "c1", Time::fromFrame(10, fps24())));
}

TEST(TimelineEditWrappers, RippleDeleteAudioTrack) {
    Timeline tl;
    tl.sequence().addAudioTrack("A1");
    Clip c;
    c.id = "a1";
    c.timelineStart = Time::fromFrame(0, fps24());
    c.timelineDuration = Duration::fromFrames(5, fps24());
    ASSERT_TRUE(tl.addClipToAudioTrack(0, c));
    EXPECT_TRUE(tl.rippleDeleteFromAudioTrack(0, "a1"));
    EXPECT_TRUE(tl.sequence().audioTracks[0].clips().empty());
}

Clip makeClip(std::string id, int64_t startFrames, int64_t durFrames) {
    Clip c;
    c.id = std::move(id);
    c.timelineStart = Time::fromFrame(startFrames, fps24());
    c.timelineDuration = Duration::fromFrames(durFrames, fps24());
    return c;
}

bool sortedByStart(const Track<Clip>& track) {
    for (size_t i = 1; i < track.clips().size(); ++i) {
        if (track.clips()[i - 1].timelineStart > track.clips()[i].timelineStart)
            return false;
    }
    return true;
}

TEST(InsertClipTest, EmptyTrackPlacesAtPoint) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c = makeClip("c1", 100, 4);
    auto placed = track.insertClip(c, Time::fromFrame(8, fps24()));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].id, "c1");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(8, fps24()));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(4, fps24()));
}

TEST(InsertClipTest, RipplesLaterClips) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 10, 5)));
    ASSERT_TRUE(track.addClip(makeClip("b", 20, 5)));

    Clip n = makeClip("n", 0, 4);
    auto placed = track.insertClip(n, Time::fromFrame(0, fps24()));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].id, "n");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.clips()[1].id, "a");
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(14, fps24()));
    EXPECT_EQ(track.clips()[2].id, "b");
    EXPECT_EQ(track.clips()[2].timelineStart, Time::fromFrame(24, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(InsertClipTest, SplitsStraddlingClip) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.name = "A";
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(200, fps24());
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 999, 4);
    auto placed = track.insertClip(n, Time::fromFrame(6, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].id, "a");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(6, fps24()));
    EXPECT_EQ(track.clips()[1].id, "n");
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(6, fps24()));
    const Clip& frag = track.clips()[2];
    EXPECT_NE(frag.id, "a");
    EXPECT_EQ(frag.name, "A (R)");
    EXPECT_EQ(frag.timelineStart, Time::fromFrame(10, fps24()));
    EXPECT_EQ(frag.timelineDuration, Duration::fromFrames(4, fps24()));
    EXPECT_EQ(frag.source.sourceIn, Time::fromFrame(106, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(InsertClipTest, SplitFragmentSpeedAware) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.name = "A";
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 0, 2);
    auto placed = track.insertClip(n, Time::fromFrame(8, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(8, fps24()));
    const Clip& frag = track.clips()[2];
    EXPECT_EQ(frag.timelineStart, Time::fromFrame(10, fps24()));
    EXPECT_EQ(frag.timelineDuration, Duration::fromFrames(12, fps24()));
    EXPECT_EQ(frag.source.sourceIn, Time::fromFrame(116, fps24()));
}

TEST(InsertClipTest, AtClipBoundaryDoesNotSplit) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));
    ASSERT_TRUE(track.addClip(makeClip("b", 10, 10)));

    Clip n = makeClip("n", 0, 3);
    auto placed = track.insertClip(n, Time::fromFrame(10, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].id, "a");
    EXPECT_EQ(track.clips()[1].id, "n");
    EXPECT_EQ(track.clips()[2].id, "b");
    EXPECT_EQ(track.clips()[2].timelineStart, Time::fromFrame(13, fps24()));
    for (const auto& c : track.clips()) {
        EXPECT_EQ(c.name.find("(R)"), std::string::npos);
    }
}

TEST(InsertClipTest, RejectsNonPositiveDuration) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip c = makeClip("c1", 0, 0);
    EXPECT_FALSE(track.insertClip(c, Time::fromFrame(0, fps24())));
    EXPECT_TRUE(track.clips().empty());
}

TEST(OverwriteClipTest, ErasesFullyCoveredClip) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));

    Clip n = makeClip("n", 0, 12);
    auto placed = track.overwriteClip(n, Time::fromFrame(0, fps24()));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].id, "n");
}

TEST(OverwriteClipTest, KeepsLeftRemnantWhenCoveringTail) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(200, fps24());
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 0, 10);
    auto placed = track.overwriteClip(n, Time::fromFrame(5, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 2u);
    EXPECT_EQ(track.clips()[0].id, "a");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(5, fps24()));
    EXPECT_EQ(track.clips()[0].source.sourceOut,
              Time::fromFrame(195, fps24()));
    EXPECT_EQ(track.clips()[1].id, "n");
}

TEST(OverwriteClipTest, KeepsRightRemnantWhenCoveringHead) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 10, 10);
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(200, fps24());
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 0, 10);
    auto placed = track.overwriteClip(n, Time::fromFrame(5, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 2u);
    EXPECT_EQ(track.clips()[0].id, "n");
    const Clip& remnant = track.clips()[1];
    EXPECT_EQ(remnant.id, "a");
    EXPECT_EQ(remnant.timelineStart, Time::fromFrame(15, fps24()));
    EXPECT_EQ(remnant.timelineDuration, Duration::fromFrames(5, fps24()));
    EXPECT_EQ(remnant.source.sourceIn, Time::fromFrame(105, fps24()));
    EXPECT_EQ(remnant.source.sourceOut, Time::fromFrame(200, fps24()));
}

TEST(OverwriteClipTest, SplitsStraddledClipKeepsBothRemnants) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.name = "A";
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(200, fps24());
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 0, 4);
    auto placed = track.overwriteClip(n, Time::fromFrame(3, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    const Clip& left = track.clips()[0];
    EXPECT_EQ(left.id, "a");
    EXPECT_EQ(left.timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(left.timelineDuration, Duration::fromFrames(3, fps24()));
    EXPECT_EQ(left.source.sourceOut, Time::fromFrame(193, fps24()));
    EXPECT_EQ(track.clips()[1].id, "n");
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(3, fps24()));
    const Clip& right = track.clips()[2];
    EXPECT_NE(right.id, "a");
    EXPECT_EQ(right.name, "A (R)");
    EXPECT_EQ(right.timelineStart, Time::fromFrame(7, fps24()));
    EXPECT_EQ(right.timelineDuration, Duration::fromFrames(3, fps24()));
    EXPECT_EQ(right.source.sourceIn, Time::fromFrame(107, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(OverwriteClipTest, CoversAcrossTwoClipsLeavesEnds) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.source.sourceIn = Time::fromFrame(10, fps24());
    a.source.sourceOut = Time::fromFrame(20, fps24());
    Clip b = makeClip("b", 10, 10);
    b.source.sourceIn = Time::fromFrame(20, fps24());
    b.source.sourceOut = Time::fromFrame(30, fps24());
    ASSERT_TRUE(track.addClip(a));
    ASSERT_TRUE(track.addClip(b));

    Clip n = makeClip("n", 0, 8);
    auto placed = track.overwriteClip(n, Time::fromFrame(4, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].id, "a");
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(4, fps24()));
    EXPECT_EQ(track.clips()[0].source.sourceOut,
              Time::fromFrame(14, fps24()));
    EXPECT_EQ(track.clips()[1].id, "n");
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(4, fps24()));
    const Clip& bRemnant = track.clips()[2];
    EXPECT_EQ(bRemnant.id, "b");
    EXPECT_EQ(bRemnant.timelineStart, Time::fromFrame(12, fps24()));
    EXPECT_EQ(bRemnant.source.sourceIn, Time::fromFrame(22, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(OverwriteClipTest, SpeedAwareRemnantTrims) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(300, fps24());
    a.speed = SpeedRemap{2, 1, false};
    ASSERT_TRUE(track.addClip(a));

    Clip n = makeClip("n", 0, 10);
    auto placed = track.overwriteClip(n, Time::fromFrame(5, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(5, fps24()));
    EXPECT_EQ(track.clips()[0].source.sourceOut,
              Time::fromFrame(270, fps24()));
    const Clip& remnant = track.clips()[2];
    EXPECT_EQ(remnant.timelineStart, Time::fromFrame(15, fps24()));
    EXPECT_EQ(remnant.timelineDuration, Duration::fromFrames(5, fps24()));
    EXPECT_EQ(remnant.source.sourceIn, Time::fromFrame(130, fps24()));
}

TEST(OverwriteClipTest, ReplacesExistingIdAndKeepsSort) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("p", 0, 5)));
    ASSERT_TRUE(track.addClip(makeClip("q", 10, 5)));
    ASSERT_TRUE(track.addClip(makeClip("x", 50, 5)));

    Clip x2 = makeClip("x", 999, 2);
    auto placed = track.overwriteClip(x2, Time::fromFrame(7, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[1].id, "x");
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(7, fps24()));
    auto found = track.findClipById("x");
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(*found, 1u);
    EXPECT_TRUE(sortedByStart(track));
}

TEST(OverwriteClipTest, LeavesOutsideClipsUntouched) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 5);
    Clip b = makeClip("b", 20, 5);
    ASSERT_TRUE(track.addClip(a));
    ASSERT_TRUE(track.addClip(b));

    Clip n = makeClip("n", 0, 4);
    auto placed = track.overwriteClip(n, Time::fromFrame(6, fps24()));
    ASSERT_TRUE(placed.has_value());

    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[0].id, "a");
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(5, fps24()));
    EXPECT_EQ(track.clips()[2].id, "b");
    EXPECT_EQ(track.clips()[2].timelineStart, Time::fromFrame(20, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(OverwriteClipTest, RejectsNonPositiveDuration) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 5)));
    Clip c = makeClip("c1", 0, 0);
    EXPECT_FALSE(track.overwriteClip(c, Time::fromFrame(2, fps24()))
                     .has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].id, "a");
}

TEST(AppendClipTest, EmptyTrackAtZero) {
    Track<Clip> track("V1", TrackKind::Video);
    auto placed = track.appendClip(makeClip("c1", 40, 4));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
}

TEST(AppendClipTest, AppendsAfterTailBeyondGap) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));
    ASSERT_TRUE(track.addClip(makeClip("b", 30, 5)));

    auto placed = track.appendClip(makeClip("c", 0, 4));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 3u);
    EXPECT_EQ(track.clips()[2].id, "c");
    EXPECT_EQ(track.clips()[2].timelineStart, Time::fromFrame(35, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(AppendClipTest, RejectsNonPositiveDuration) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.appendClip(makeClip("c1", 0, 0)).has_value());
    EXPECT_TRUE(track.clips().empty());
}

TEST(ThreePointTest, IdentitySpeed) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(110, fps24());
    auto clip = makeThreePointClip(src, SpeedRemap{}, "hello");
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->name, "hello");
    EXPECT_EQ(clip->source, src);
    EXPECT_TRUE(clip->speed.isIdentity());
    EXPECT_EQ(clip->timelineDuration, Duration::fromFrames(10, fps24()));
}

TEST(ThreePointTest, DoubleSpeedHalvesDuration) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(110, fps24());
    auto clip = makeThreePointClip(src, SpeedRemap{2, 1, false});
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->timelineDuration, Duration::fromFrames(5, fps24()));
}

TEST(ThreePointTest, HalfSpeedDoublesDuration) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(110, fps24());
    auto clip = makeThreePointClip(src, SpeedRemap{1, 2, false});
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->timelineDuration, Duration::fromFrames(20, fps24()));
}

TEST(ThreePointTest, RejectsEmptyRange) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(100, fps24());
    EXPECT_FALSE(makeThreePointClip(src, SpeedRemap{}).has_value());
}

TEST(ThreePointTest, RejectsReversedRange) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(110, fps24());
    src.sourceOut = Time::fromFrame(100, fps24());
    EXPECT_FALSE(makeThreePointClip(src, SpeedRemap{}).has_value());
}

TEST(ThreePointTest, ClipFeedsOverwriteEdit) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(110, fps24());
    auto clip = makeThreePointClip(src, SpeedRemap{2, 1, false}, "fast");
    ASSERT_TRUE(clip.has_value());

    Track<Clip> track("V1", TrackKind::Video);
    auto placed = track.overwriteClip(*clip, Time::fromFrame(3, fps24()));
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].name, "fast");
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(3, fps24()));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(5, fps24()));
}

TEST(ThreePointTest, JsonRoundTrip) {
    SourceRef src;
    src.mediaItemId = "m1";
    src.sourceIn = Time::fromFrame(100, fps24());
    src.sourceOut = Time::fromFrame(110, fps24());
    auto clip = makeThreePointClip(src, SpeedRemap{2, 1, false}, "rt");
    ASSERT_TRUE(clip.has_value());

    nlohmann::json j = *clip;
    Clip parsed = j.get<Clip>();
    EXPECT_EQ(*clip, parsed);
}

TEST(TimelineThreePointWrappers, InvalidTrackIndex) {
    Timeline tl;
    Clip c = makeClip("c1", 0, 4);
    EXPECT_FALSE(tl.insertClipInVideoTrack(0, c, Time::fromFrame(0, fps24()))
                      .has_value());
    EXPECT_FALSE(tl.overwriteClipInVideoTrack(0, c, Time::fromFrame(0, fps24()))
                      .has_value());
    EXPECT_FALSE(tl.appendClipToVideoTrack(0, c).has_value());
    EXPECT_FALSE(tl.insertClipInAudioTrack(0, c, Time::fromFrame(0, fps24()))
                      .has_value());
    EXPECT_FALSE(tl.overwriteClipInAudioTrack(0, c, Time::fromFrame(0, fps24()))
                      .has_value());
    EXPECT_FALSE(tl.appendClipToAudioTrack(0, c).has_value());
}

TEST(TimelineThreePointWrappers, InsertAppendOverwriteHappyPath) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");

    ASSERT_TRUE(
        tl.insertClipInVideoTrack(0, makeClip("v1", 0, 4),
                                  Time::fromFrame(0, fps24())).has_value());
    ASSERT_TRUE(tl.appendClipToVideoTrack(0, makeClip("v2", 0, 3)).has_value());
    ASSERT_TRUE(
        tl.overwriteClipInVideoTrack(0, makeClip("v3", 0, 2),
                                     Time::fromFrame(2, fps24())).has_value());
    ASSERT_EQ(tl.sequence().videoTracks[0].clips().size(), 3u);
    EXPECT_EQ(tl.sequence().videoTracks[0].clips()[0].timelineStart,
              Time::fromFrame(0, fps24()));
    EXPECT_EQ(tl.sequence().videoTracks[0].clips()[1].id, "v3");
    EXPECT_EQ(tl.sequence().videoTracks[0].clips()[2].timelineStart,
              Time::fromFrame(4, fps24()));

    ASSERT_TRUE(
        tl.insertClipInAudioTrack(0, makeClip("a1", 0, 5),
                                  Time::fromFrame(0, fps24())).has_value());
    ASSERT_TRUE(tl.appendClipToAudioTrack(0, makeClip("a2", 0, 5)).has_value());
    ASSERT_TRUE(
        tl.overwriteClipInAudioTrack(0, makeClip("a3", 0, 2),
                                     Time::fromFrame(6, fps24())).has_value());
    ASSERT_EQ(tl.sequence().audioTracks[0].clips().size(), 4u);
    EXPECT_EQ(tl.sequence().audioTracks[0].clips()[1].id, "a2");
    EXPECT_EQ(tl.sequence().audioTracks[0].clips()[1].timelineStart,
              Time::fromFrame(5, fps24()));
    EXPECT_EQ(tl.sequence().audioTracks[0].clips()[2].id, "a3");
    EXPECT_EQ(tl.sequence().audioTracks[0].clips()[2].timelineStart,
              Time::fromFrame(6, fps24()));
    const Clip& a2Left = tl.sequence().audioTracks[0].clips()[1];
    EXPECT_EQ(a2Left.timelineDuration, Duration::fromFrames(1, fps24()));
    const Clip& a2Right = tl.sequence().audioTracks[0].clips()[3];
    EXPECT_NE(a2Right.id, "a2");
    EXPECT_EQ(a2Right.timelineStart, Time::fromFrame(8, fps24()));
    EXPECT_EQ(a2Right.timelineDuration, Duration::fromFrames(2, fps24()));
}

TEST(SetClipSpeedTest, DoubleHalvesSpanRipplesLater) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 20)));
    ASSERT_TRUE(track.addClip(makeClip("b", 20, 10)));

    auto placed = track.setClipSpeed("a", SpeedRemap{2, 1, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(10, fps24()));
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(10, fps24()));
    EXPECT_EQ(track.clips()[1].timelineDuration,
              Duration::fromFrames(10, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(SetClipSpeedTest, HalfDoublesSpanRipplesLater) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 20)));
    ASSERT_TRUE(track.addClip(makeClip("b", 20, 5)));

    auto placed = track.setClipSpeed("a", SpeedRemap{1, 2, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(40, fps24()));
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(40, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(SetClipSpeedTest, SourceRangeUntouched) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.source.sourceIn = Time::fromFrame(100, fps24());
    a.source.sourceOut = Time::fromFrame(200, fps24());
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.setClipSpeed("a", SpeedRemap{4, 1, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[0].source.sourceIn,
              Time::fromFrame(100, fps24()));
    EXPECT_EQ(track.clips()[0].source.sourceOut,
              Time::fromFrame(200, fps24()));
}

TEST(SetClipSpeedTest, ArbitraryRatioRetime) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 30);
    a.speed = SpeedRemap{3, 1, false};
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.setClipSpeed("a", SpeedRemap{1, 2, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(placed->speed, (SpeedRemap{1, 2, false}));
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(180, fps24()));
}

TEST(SetClipSpeedTest, NonexistentIdFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(
        track.setClipSpeed("nope", SpeedRemap{2, 1, false}).has_value());
}

TEST(SetClipSpeedTest, RejectsInvalidRates) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));

    EXPECT_FALSE(track.setClipSpeed("a", SpeedRemap{0, 1, false}).has_value());
    EXPECT_FALSE(track.setClipSpeed("a", SpeedRemap{1, 0, false}).has_value());
    EXPECT_FALSE(
        track.setClipSpeed("a", SpeedRemap{-2, 1, false}).has_value());
    EXPECT_FALSE(
        track.setClipSpeed("a", SpeedRemap{2, -1, false}).has_value());

    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(10, fps24()));
    EXPECT_TRUE(track.clips()[0].speed.isIdentity());
}

TEST(SetClipSpeedTest, IdentityNoOpKeepsNeighbors) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));
    ASSERT_TRUE(track.addClip(makeClip("b", 10, 5)));

    auto placed = track.setClipSpeed("a", SpeedRemap{1, 1, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[0].timelineStart, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(10, fps24()));
}

TEST(SetClipSpeedTest, LastClipGrowsFreely) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));

    auto placed = track.setClipSpeed("a", SpeedRemap{1, 2, false});
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(track.clips().size(), 1u);
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(20, fps24()));
}

TEST(SetClipSpeedTest, PullLeftIntoGapStaysSorted) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));
    ASSERT_TRUE(track.addClip(makeClip("b", 30, 5)));

    auto placed = track.setClipSpeed("a", SpeedRemap{2, 1, false});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[1].timelineStart, Time::fromFrame(25, fps24()));
    EXPECT_TRUE(sortedByStart(track));
}

TEST(SetClipSpeedTest, ReverseFlagStoredWithoutRetime) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 10)));

    auto placed = track.setClipSpeed("a", SpeedRemap{1, 1, true});
    ASSERT_TRUE(placed.has_value());
    EXPECT_EQ(track.clips()[0].timelineDuration,
              Duration::fromFrames(10, fps24()));
    EXPECT_TRUE(track.clips()[0].speed.reversed);
    EXPECT_FALSE(track.clips()[0].speed.isIdentity());
}

TEST(SetClipSpeedThenTrimCombo, TrimUsesNewSpeed) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.source.sourceIn = Time::fromFrame(100, fps24());
    ASSERT_TRUE(track.addClip(a));

    ASSERT_TRUE(track.setClipSpeed("a", SpeedRemap{2, 1, false}).has_value());
    EXPECT_TRUE(track.trimClipLeft("a", Time::fromFrame(5, fps24())));
    EXPECT_EQ(track.clips()[0].source.sourceIn,
              Time::fromFrame(110, fps24()));
}

TEST(TimelineSpeedWrappers, InvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(
        tl.setClipSpeedInVideoTrack(0, "c1", SpeedRemap{2, 1, false})
            .has_value());
    EXPECT_FALSE(
        tl.setClipSpeedInAudioTrack(0, "c1", SpeedRemap{2, 1, false})
            .has_value());
}

TEST(TimelineSpeedWrappers, HappyPathVideoAndAudio) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");
    ASSERT_TRUE(tl.addClipToVideoTrack(0, makeClip("v1", 0, 10)));
    ASSERT_TRUE(tl.addClipToAudioTrack(0, makeClip("a1", 0, 10)));

    auto v = tl.setClipSpeedInVideoTrack(0, "v1", SpeedRemap{2, 1, false});
    ASSERT_TRUE(v.has_value());
    EXPECT_EQ(v->timelineDuration, Duration::fromFrames(5, fps24()));

    auto a = tl.setClipSpeedInAudioTrack(0, "a1", SpeedRemap{1, 2, false});
    ASSERT_TRUE(a.has_value());
    EXPECT_EQ(a->timelineDuration, Duration::fromFrames(20, fps24()));
}

namespace {

const KeyframeTrack* channelOf(const Clip& c, KeyChannel ch) {
    return c.keyframes ? c.keyframes->track(ch) : nullptr;
}

} // namespace

TEST(KeyframeEvaluateTest, EmptyTrackReturnsZero) {
    KeyframeTrack track;
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(5, fps24())), 0.0);
}

TEST(KeyframeEvaluateTest, SingleSampleAlwaysReturnsValue) {
    KeyframeTrack track;
    track.set(Time::fromFrame(5, fps24()), 42.0, Interpolation::Linear);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(0, fps24())), 42.0);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(100, fps24())), 42.0);
}

TEST(KeyframeEvaluateTest, BoundaryClampsToEndpoints) {
    KeyframeTrack track;
    track.set(Time::fromFrame(0, fps24()), 10.0, Interpolation::Linear);
    track.set(Time::fromFrame(10, fps24()), 90.0, Interpolation::Linear);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(0, fps24())), 10.0);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(10, fps24())), 90.0);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(20, fps24())), 90.0);
}

TEST(KeyframeEvaluateTest, LinearMidpoint) {
    KeyframeTrack track;
    track.set(Time::fromFrame(0, fps24()), 10.0, Interpolation::Linear);
    track.set(Time::fromFrame(10, fps24()), 30.0, Interpolation::Linear);
    EXPECT_DOUBLE_EQ(
        track.evaluate(Time::fromFrame(5, fps24())), 20.0);
}

TEST(KeyframeEvaluateTest, BezierSmoothstepAtQuarter) {
    KeyframeTrack track;
    track.set(Time::fromFrame(0, fps24()), 0.0, Interpolation::Bezier);
    track.set(Time::fromFrame(10, fps24()), 100.0, Interpolation::Bezier);
    EXPECT_NEAR(track.evaluate(Time::fromFrame(2, fps24())), 10.4, 1e-9);
    EXPECT_NEAR(track.evaluate(Time::fromFrame(5, fps24())), 50.0, 1e-9);
}

TEST(KeyframeEvaluateTest, SegmentUsesLeftKeyInterp) {
    KeyframeTrack track;
    track.set(Time::fromFrame(0, fps24()), 10.0, Interpolation::Hold);
    track.set(Time::fromFrame(10, fps24()), 50.0, Interpolation::Linear);
    track.set(Time::fromFrame(20, fps24()), 90.0, Interpolation::Linear);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(4, fps24())), 10.0);
    EXPECT_DOUBLE_EQ(track.evaluate(Time::fromFrame(15, fps24())), 70.0);
}

TEST(KeyframeTrackTest, SetReplacesSameTick) {
    KeyframeTrack track;
    track.set(Time::fromFrame(5, fps24()), 1.0, Interpolation::Linear);
    track.set(Time::fromFrame(5, fps24()), 2.0, Interpolation::Hold);
    ASSERT_EQ(track.size(), 1u);
    EXPECT_DOUBLE_EQ(track.samples()[0].value, 2.0);
    EXPECT_EQ(track.samples()[0].interpolation, Interpolation::Hold);
}

TEST(KeyframeTrackTest, SortedInsertOrder) {
    KeyframeTrack track;
    track.set(Time::fromFrame(20, fps24()), 3.0, Interpolation::Linear);
    track.set(Time::fromFrame(0, fps24()), 1.0, Interpolation::Linear);
    track.set(Time::fromFrame(10, fps24()), 2.0, Interpolation::Linear);
    ASSERT_EQ(track.size(), 3u);
    EXPECT_EQ(track.samples()[0].t, Time::fromFrame(0, fps24()));
    EXPECT_EQ(track.samples()[1].t, Time::fromFrame(10, fps24()));
    EXPECT_EQ(track.samples()[2].t, Time::fromFrame(20, fps24()));
}

TEST(KeyframeTrackTest, RemoveExistingAndMissing) {
    KeyframeTrack track;
    track.set(Time::fromFrame(5, fps24()), 1.0, Interpolation::Linear);
    EXPECT_TRUE(track.remove(Time::fromFrame(5, fps24())));
    EXPECT_TRUE(track.empty());
    EXPECT_FALSE(track.remove(Time::fromFrame(5, fps24())));
}

TEST(KeyframeTrackSetTest, ChannelIsolation) {
    KeyframeTrackSet set;
    set.ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(0, fps24()), 0.5, Interpolation::Linear);
    EXPECT_NE(set.track(KeyChannel::Opacity), nullptr);
    EXPECT_EQ(set.track(KeyChannel::Volume), nullptr);
    EXPECT_FALSE(set.empty());
}

TEST(KeyframeTrackSetTest, PrefixAndSuffixRebaseSlices) {
    KeyframeTrackSet set;
    set.ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(2, fps24()), 1.0, Interpolation::Linear);
    set.ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(5, fps24()), 2.0, Interpolation::Linear);
    set.ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(8, fps24()), 3.0, Interpolation::Linear);

    KeyframeTrackSet head =
        keyframeSetPrefix(set, Duration::fromFrames(5, fps24()));
    ASSERT_TRUE(head.opacity.has_value());
    ASSERT_EQ(head.opacity->size(), 1u);
    EXPECT_EQ(head.opacity->samples()[0].t, Time::fromFrame(2, fps24()));

    KeyframeTrackSet tail = keyframeSetSuffixRebased(
        set, Duration::fromFrames(5, fps24()));
    ASSERT_TRUE(tail.opacity.has_value());
    ASSERT_EQ(tail.opacity->size(), 2u);
    EXPECT_EQ(tail.opacity->samples()[0].t, Time::fromFrame(0, fps24()));
    EXPECT_DOUBLE_EQ(tail.opacity->samples()[0].value, 2.0);
    EXPECT_EQ(tail.opacity->samples()[1].t, Time::fromFrame(3, fps24()));
    EXPECT_DOUBLE_EQ(tail.opacity->samples()[1].value, 3.0);
}

TEST(ClipKeyframesTest, EqualityAndJsonRoundTrip) {
    Clip c = makeClip("c1", 0, 20);
    c.keyframes = KeyframeTrackSet{};
    c.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(5, fps24()), 0.25, Interpolation::Bezier);
    c.keyframes->ensure(KeyChannel::Volume)
        .set(Time::fromFrame(10, fps24()), 0.9, Interpolation::Hold);

    Clip copy = c;
    EXPECT_EQ(c, copy);

    nlohmann::json j = c;
    Clip parsed = j.get<Clip>();
    EXPECT_EQ(c, parsed);

    Clip plain = makeClip("plain", 0, 5);
    nlohmann::json pj = plain;
    Clip pparsed = pj.get<Clip>();
    EXPECT_FALSE(pparsed.keyframes.has_value());
}

TEST(SplitKeyframeTest, DistributesAcrossHalves) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.keyframes = KeyframeTrackSet{};
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(5, fps24()), 0.2, Interpolation::Linear);
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(15, fps24()), 0.8, Interpolation::Bezier);
    ASSERT_TRUE(track.addClip(a));

    auto right = track.splitClip("a", Time::fromFrame(10, fps24()));
    ASSERT_TRUE(right.has_value());

    const KeyframeTrack* leftKeys = channelOf(track.clips()[0],
                                              KeyChannel::Opacity);
    ASSERT_NE(leftKeys, nullptr);
    ASSERT_EQ(leftKeys->size(), 1u);
    EXPECT_DOUBLE_EQ(leftKeys->samples()[0].value, 0.2);

    const KeyframeTrack* rightKeys = channelOf(track.clips()[1],
                                               KeyChannel::Opacity);
    ASSERT_NE(rightKeys, nullptr);
    ASSERT_EQ(rightKeys->size(), 1u);
    EXPECT_EQ(rightKeys->samples()[0].t, Time::fromFrame(5, fps24()));
    EXPECT_DOUBLE_EQ(rightKeys->samples()[0].value, 0.8);
    EXPECT_EQ(rightKeys->samples()[0].interpolation, Interpolation::Bezier);
}

TEST(InsertClipKeyframeTest, FragmentGetsLateKeysRebased) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.name = "A";
    a.keyframes = KeyframeTrackSet{};
    a.keyframes->ensure(KeyChannel::PosX)
        .set(Time::fromFrame(3, fps24()), 1.0, Interpolation::Linear);
    a.keyframes->ensure(KeyChannel::PosX)
        .set(Time::fromFrame(8, fps24()), 2.0, Interpolation::Linear);
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.insertClip(makeClip("n", 999, 4),
                                   Time::fromFrame(6, fps24()));
    ASSERT_TRUE(placed.has_value());

    const KeyframeTrack* leftKeys = channelOf(track.clips()[0],
                                              KeyChannel::PosX);
    ASSERT_NE(leftKeys, nullptr);
    ASSERT_EQ(leftKeys->size(), 1u);
    EXPECT_EQ(leftKeys->samples()[0].t, Time::fromFrame(3, fps24()));

    const KeyframeTrack* fragKeys = channelOf(track.clips()[2],
                                              KeyChannel::PosX);
    ASSERT_NE(fragKeys, nullptr);
    ASSERT_EQ(fragKeys->size(), 1u);
    EXPECT_EQ(fragKeys->samples()[0].t, Time::fromFrame(2, fps24()));
    EXPECT_DOUBLE_EQ(fragKeys->samples()[0].value, 2.0);
}

TEST(OverwriteKeyframeTest, StraddleKeepsOuterDropsMiddle) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.keyframes = KeyframeTrackSet{};
    for (int64_t f : {2, 5, 8}) {
        a.keyframes->ensure(KeyChannel::Opacity)
            .set(Time::fromFrame(f, fps24()),
                 static_cast<double>(f) / 10.0, Interpolation::Linear);
    }
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.overwriteClip(makeClip("n", 0, 4),
                                      Time::fromFrame(3, fps24()));
    ASSERT_TRUE(placed.has_value());

    const KeyframeTrack* leftKeys = channelOf(track.clips()[0],
                                              KeyChannel::Opacity);
    ASSERT_NE(leftKeys, nullptr);
    ASSERT_EQ(leftKeys->size(), 1u);
    EXPECT_EQ(leftKeys->samples()[0].t, Time::fromFrame(2, fps24()));

    const KeyframeTrack* rightKeys = channelOf(track.clips()[2],
                                               KeyChannel::Opacity);
    ASSERT_NE(rightKeys, nullptr);
    ASSERT_EQ(rightKeys->size(), 1u);
    EXPECT_EQ(rightKeys->samples()[0].t, Time::fromFrame(1, fps24()));
    EXPECT_DOUBLE_EQ(rightKeys->samples()[0].value, 0.8);
}

TEST(OverwriteKeyframeTest, LeftRemnantTrimsLateKeys) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 10);
    a.keyframes = KeyframeTrackSet{};
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(2, fps24()), 0.2, Interpolation::Linear);
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(8, fps24()), 0.8, Interpolation::Linear);
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.overwriteClip(makeClip("n", 0, 10),
                                      Time::fromFrame(5, fps24()));
    ASSERT_TRUE(placed.has_value());

    const KeyframeTrack* keys = channelOf(track.clips()[0],
                                          KeyChannel::Opacity);
    ASSERT_NE(keys, nullptr);
    ASSERT_EQ(keys->size(), 1u);
    EXPECT_EQ(keys->samples()[0].t, Time::fromFrame(2, fps24()));
}

TEST(OverwriteKeyframeTest, RightRemnantRebasesEarlyDrop) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 10, 10);
    a.keyframes = KeyframeTrackSet{};
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(2, fps24()), 0.2, Interpolation::Linear);
    a.keyframes->ensure(KeyChannel::Opacity)
        .set(Time::fromFrame(6, fps24()), 0.6, Interpolation::Linear);
    ASSERT_TRUE(track.addClip(a));

    auto placed = track.overwriteClip(makeClip("n", 0, 10),
                                      Time::fromFrame(5, fps24()));
    ASSERT_TRUE(placed.has_value());

    const KeyframeTrack* keys = channelOf(track.clips()[1],
                                          KeyChannel::Opacity);
    ASSERT_NE(keys, nullptr);
    ASSERT_EQ(keys->size(), 1u);
    EXPECT_EQ(keys->samples()[0].t, Time::fromFrame(1, fps24()));
    EXPECT_DOUBLE_EQ(keys->samples()[0].value, 0.6);
}

TEST(SetSpeedKeyframeTest, RetimeLeavesKeysAtRelativeTimes) {
    Track<Clip> track("V1", TrackKind::Video);
    Clip a = makeClip("a", 0, 20);
    a.keyframes = KeyframeTrackSet{};
    a.keyframes->ensure(KeyChannel::Scale)
        .set(Time::fromFrame(5, fps24()), 1.5, Interpolation::Linear);
    ASSERT_TRUE(track.addClip(a));

    ASSERT_TRUE(track.setClipSpeed("a", SpeedRemap{2, 1, false}).has_value());
    const KeyframeTrack* keys = channelOf(track.clips()[0], KeyChannel::Scale);
    ASSERT_NE(keys, nullptr);
    ASSERT_EQ(keys->size(), 1u);
    EXPECT_EQ(keys->samples()[0].t, Time::fromFrame(5, fps24()));
}

TEST(TrackKeyframeOpsTest, NonexistentClipFails) {
    Track<Clip> track("V1", TrackKind::Video);
    EXPECT_FALSE(track.setClipKeyframe("nope", KeyChannel::Opacity,
                                       Time::fromFrame(0, fps24()), 1.0,
                                       Interpolation::Linear));
    EXPECT_FALSE(track.removeClipKeyframe("nope", KeyChannel::Opacity,
                                          Time::fromFrame(0, fps24())));
    EXPECT_FALSE(track.evaluateClipChannel("nope", KeyChannel::Opacity,
                                           Time::fromFrame(0, fps24()))
                      .has_value());
}

TEST(TrackKeyframeOpsTest, SetEvaluateRemoveCycle) {
    Track<Clip> track("V1", TrackKind::Video);
    ASSERT_TRUE(track.addClip(makeClip("a", 0, 20)));

    EXPECT_TRUE(track.setClipKeyframe("a", KeyChannel::Opacity,
                                      Time::fromFrame(0, fps24()), 0.0,
                                      Interpolation::Linear));
    EXPECT_TRUE(track.setClipKeyframe("a", KeyChannel::Opacity,
                                      Time::fromFrame(10, fps24()), 1.0,
                                      Interpolation::Linear));

    auto mid = track.evaluateClipChannel("a", KeyChannel::Opacity,
                                         Time::fromFrame(5, fps24()));
    ASSERT_TRUE(mid.has_value());
    EXPECT_NEAR(*mid, 0.5, 1e-9);

    auto absent = track.evaluateClipChannel("a", KeyChannel::Volume,
                                            Time::fromFrame(5, fps24()));
    EXPECT_FALSE(absent.has_value());

    EXPECT_TRUE(track.removeClipKeyframe("a", KeyChannel::Opacity,
                                         Time::fromFrame(10, fps24())));
    EXPECT_FALSE(track.removeClipKeyframe("a", KeyChannel::Opacity,
                                          Time::fromFrame(10, fps24())));
}

TEST(TimelineKeyframeWrappers, InvalidTrackIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.setClipKeyframeInVideoTrack(
        0, "c1", KeyChannel::Opacity, Time::fromFrame(0, fps24()), 1.0,
        Interpolation::Linear));
    EXPECT_FALSE(tl.setClipKeyframeInAudioTrack(
        0, "c1", KeyChannel::Volume, Time::fromFrame(0, fps24()), 1.0,
        Interpolation::Linear));
    EXPECT_FALSE(tl.removeClipKeyframeInVideoTrack(
        0, "c1", KeyChannel::Opacity, Time::fromFrame(0, fps24())));
    EXPECT_FALSE(tl.removeClipKeyframeInAudioTrack(
        0, "c1", KeyChannel::Volume, Time::fromFrame(0, fps24())));
}

TEST(TimelineKeyframeWrappers, HappyPathVideoAndAudio) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");
    ASSERT_TRUE(tl.addClipToVideoTrack(0, makeClip("v1", 0, 10)));
    ASSERT_TRUE(tl.addClipToAudioTrack(0, makeClip("a1", 0, 10)));

    EXPECT_TRUE(tl.setClipKeyframeInVideoTrack(
        0, "v1", KeyChannel::Opacity, Time::fromFrame(0, fps24()), 0.0,
        Interpolation::Linear));
    EXPECT_TRUE(tl.setClipKeyframeInVideoTrack(
        0, "v1", KeyChannel::Opacity, Time::fromFrame(10, fps24()), 1.0,
        Interpolation::Linear));
    auto v = tl.sequence().videoTracks[0].evaluateClipChannel(
        "v1", KeyChannel::Opacity, Time::fromFrame(5, fps24()));
    ASSERT_TRUE(v.has_value());
    EXPECT_NEAR(*v, 0.5, 1e-9);

    EXPECT_TRUE(tl.setClipKeyframeInAudioTrack(
        0, "a1", KeyChannel::Volume, Time::fromFrame(0, fps24()), 1.0,
        Interpolation::Hold));
    EXPECT_TRUE(tl.removeClipKeyframeInAudioTrack(
        0, "a1", KeyChannel::Volume, Time::fromFrame(0, fps24())));
    EXPECT_TRUE(
        tl.sequence().audioTracks[0].clips()[0].keyframes->volume->empty());
}

TEST(TransitionAdd, ValidAdjacentEdge) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));

    TransitionSpec spec;
    spec.kind = TransitionKind::Crossfade;
    spec.duration = Duration::fromFrames(12, fps24());
    EXPECT_TRUE(t.addTransition("A", spec));

    auto got = t.transitionAfter("A");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->kind, TransitionKind::Crossfade);
    EXPECT_EQ(got->duration, spec.duration);
    EXPECT_EQ(got->alignment, TransitionAlignment::Center);
}

TEST(TransitionAdd, RejectsNonexistentClip) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(6, fps24());
    EXPECT_FALSE(t.addTransition("MISSING", s));
}

TEST(TransitionAdd, RejectsNoNextClip) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(6, fps24());
    EXPECT_FALSE(t.addTransition("A", s));
}

TEST(TransitionAdd, RejectsNonAdjacent) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 150, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(6, fps24());
    EXPECT_FALSE(t.addTransition("A", s));
}

TEST(TransitionAdd, RejectsZeroDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration{0, fps24()};
    EXPECT_FALSE(t.addTransition("A", s));
}

TEST(TransitionAdd, RejectsExceedsMinNeighborDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 20)));
    ASSERT_TRUE(t.addClip(makeClip("B", 20, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(21, fps24());
    EXPECT_FALSE(t.addTransition("A", s));
}

TEST(TransitionAdd, AcceptsExactlyMinNeighborDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 20)));
    ASSERT_TRUE(t.addClip(makeClip("B", 20, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(20, fps24());
    EXPECT_TRUE(t.addTransition("A", s));
}

TEST(TransitionAdd, ReplacesExistingTransition) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));

    TransitionSpec s1; s1.kind = TransitionKind::Wipe;
    s1.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s1));

    TransitionSpec s2; s2.kind = TransitionKind::Dissolve;
    s2.duration = Duration::fromFrames(16, fps24());
    ASSERT_TRUE(t.addTransition("A", s2));

    auto got = t.transitionAfter("A");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->kind, TransitionKind::Dissolve);
    EXPECT_EQ(got->duration, s2.duration);
}

TEST(TransitionRemove, DropsExisting) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    EXPECT_TRUE(t.removeTransition("A"));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionRemove, RejectsMissing) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    EXPECT_FALSE(t.removeTransition("MISSING"));
}

TEST(TransitionRemove, RejectsAlreadyNone) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    EXPECT_FALSE(t.removeTransition("A"));
}

TEST(TransitionQuery, TransitionBetweenValidPair) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    auto got = t.transitionBetween("A", "B");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->kind, TransitionKind::Crossfade);
}

TEST(TransitionQuery, TransitionBetweenWrongSecond) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    ASSERT_TRUE(t.addClip(makeClip("C", 200, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    EXPECT_FALSE(t.transitionBetween("A", "C").has_value());
}

TEST(TransitionPrune, OnTrimRightPastNeighbor) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 50)));
    ASSERT_TRUE(t.addClip(makeClip("B", 50, 50)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    ASSERT_TRUE(t.trimClipRight("A", Time::fromFrame(40, fps24())));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, OnSpeedRetimeShrinkOverflowsDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(95, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    ASSERT_TRUE(t.setClipSpeed("A", SpeedRemap{2, 1}));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, OnTrimLeftGapBreaksAdjacency) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    ASSERT_TRUE(t.trimClipLeft("B", Time::fromFrame(120, fps24())));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, OnSplitOverflowsDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 20)));
    ASSERT_TRUE(t.addClip(makeClip("B", 20, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(12, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    ASSERT_TRUE(t.splitClip("A", Time::fromFrame(10, fps24())));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, OnOverwriteShrinksLeftRemnant) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 50)));
    TransitionSpec s; s.duration = Duration::fromFrames(40, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    Clip ov = makeClip("X", 0, 30);
    ov.id = "X";
    ASSERT_TRUE(t.overwriteClip(ov, Time::fromFrame(80, fps24())));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, OnOverwriteStraddleOverflowsDuration) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 50)));
    TransitionSpec s; s.duration = Duration::fromFrames(45, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    Clip ov = makeClip("X", 0, 30);
    ov.id = "X";
    ASSERT_TRUE(t.overwriteClip(ov, Time::fromFrame(80, fps24())));
    EXPECT_FALSE(t.transitionAfter("A").has_value());
}

TEST(TransitionPrune, ValidTransitionSurvivesTrim) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    ASSERT_TRUE(t.addClip(makeClip("B", 100, 100)));
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    ASSERT_TRUE(t.addTransition("A", s));
    ASSERT_TRUE(t.trimClipLeft("A", Time::fromFrame(10, fps24())));
    ASSERT_TRUE(t.trimClipRight("B", Time::fromFrame(190, fps24())));
    auto got = t.transitionAfter("A");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->kind, TransitionKind::Crossfade);
}

TEST(TransitionJson, RoundTrip) {
    TransitionSpec spec;
    spec.kind = TransitionKind::Wipe;
    spec.duration = Duration::fromFrames(12, fps24());
    spec.alignment = TransitionAlignment::Right;
    spec.params = {{"softness", 0.5}};

    Clip c = makeClip("C", 0, 100);
    c.transitionOut = spec;

    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    ASSERT_TRUE(c2.transitionOut.has_value());
    EXPECT_EQ(c2.transitionOut->kind, TransitionKind::Wipe);
    EXPECT_EQ(c2.transitionOut->duration, spec.duration);
    EXPECT_EQ(c2.transitionOut->alignment, TransitionAlignment::Right);
    EXPECT_DOUBLE_EQ(c2.transitionOut->params["softness"].get<double>(), 0.5);
}

TEST(TransitionJson, NoFieldBackwardCompat) {
    Clip c = makeClip("C", 0, 100);
    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    EXPECT_FALSE(c2.transitionOut.has_value());
}

TEST(TransitionClipEquality, TransitionAffectsComparison) {
    Clip a = makeClip("C", 0, 100);
    Clip b = makeClip("C", 0, 100);
    EXPECT_TRUE(a == b);
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    a.transitionOut = s;
    EXPECT_FALSE(a == b);
}

TEST(TransitionWrappers, SequenceHappyPath) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");
    seq.videoTracks[0].addClip(makeClip("v1", 0, 100));
    seq.videoTracks[0].addClip(makeClip("v2", 100, 100));
    seq.audioTracks[0].addClip(makeClip("a1", 0, 100));
    seq.audioTracks[0].addClip(makeClip("a2", 100, 100));

    TransitionSpec sv; sv.kind = TransitionKind::Crossfade;
    sv.duration = Duration::fromFrames(8, fps24());
    EXPECT_TRUE(seq.addTransitionInVideoTrack(0, "v1", sv));
    EXPECT_TRUE(seq.addTransitionInAudioTrack(0, "a1", sv));
    EXPECT_TRUE(seq.removeTransitionInVideoTrack(0, "v1"));
    EXPECT_TRUE(seq.removeTransitionInAudioTrack(0, "a1"));
}

TEST(TransitionWrappers, SequenceInvalidIndex) {
    Sequence seq;
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    EXPECT_FALSE(seq.addTransitionInVideoTrack(99, "X", s));
    EXPECT_FALSE(seq.addTransitionInAudioTrack(99, "X", s));
    EXPECT_FALSE(seq.removeTransitionInVideoTrack(99, "X"));
    EXPECT_FALSE(seq.removeTransitionInAudioTrack(99, "X"));
}

TEST(TransitionWrappers, TimelineHappyPath) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");
    ASSERT_TRUE(tl.addClipToVideoTrack(0, makeClip("v1", 0, 100)));
    ASSERT_TRUE(tl.addClipToVideoTrack(0, makeClip("v2", 100, 100)));
    ASSERT_TRUE(tl.addClipToAudioTrack(0, makeClip("a1", 0, 100)));
    ASSERT_TRUE(tl.addClipToAudioTrack(0, makeClip("a2", 100, 100)));

    TransitionSpec sv; sv.kind = TransitionKind::Dissolve;
    sv.duration = Duration::fromFrames(8, fps24());
    EXPECT_TRUE(tl.addTransitionInVideoTrack(0, "v1", sv));
    EXPECT_TRUE(tl.addTransitionInAudioTrack(0, "a1", sv));
    EXPECT_TRUE(tl.removeTransitionInVideoTrack(0, "v1"));
    EXPECT_TRUE(tl.removeTransitionInAudioTrack(0, "a1"));
}

TEST(TransitionWrappers, TimelineInvalidIndex) {
    Timeline tl;
    TransitionSpec s; s.duration = Duration::fromFrames(8, fps24());
    EXPECT_FALSE(tl.addTransitionInVideoTrack(99, "X", s));
    EXPECT_FALSE(tl.addTransitionInAudioTrack(99, "X", s));
    EXPECT_FALSE(tl.removeTransitionInVideoTrack(99, "X"));
    EXPECT_FALSE(tl.removeTransitionInAudioTrack(99, "X"));
}

TEST(SubtitleStyleJson, RoundTrip) {
    SubtitleStyle s;
    s.font = "Arial";
    s.fontSize = 32;
    s.color = "#FF0000";
    s.position = SubtitleStyle::Position::Top;

    nlohmann::json j = s;
    SubtitleStyle s2 = j.get<SubtitleStyle>();
    EXPECT_EQ(s2.font, "Arial");
    EXPECT_EQ(s2.fontSize, 32);
    EXPECT_EQ(s2.color, "#FF0000");
    EXPECT_EQ(s2.position, SubtitleStyle::Position::Top);
}

TEST(SubtitleStyleJson, Defaults) {
    SubtitleStyle s;
    nlohmann::json j = s;
    SubtitleStyle s2 = j.get<SubtitleStyle>();
    EXPECT_EQ(s2.font, "sans-serif");
    EXPECT_EQ(s2.fontSize, 24);
    EXPECT_EQ(s2.color, "#FFFFFF");
    EXPECT_EQ(s2.position, SubtitleStyle::Position::Bottom);
}

TEST(SubtitleStyleJson, AllPositions) {
    for (auto pos : {SubtitleStyle::Position::Bottom,
                     SubtitleStyle::Position::Top,
                     SubtitleStyle::Position::Center}) {
        SubtitleStyle s;
        s.position = pos;
        nlohmann::json j = s;
        SubtitleStyle s2 = j.get<SubtitleStyle>();
        EXPECT_EQ(s2.position, pos);
    }
}

TEST(SubtitleClipEquality, TextAndStyleAffectComparison) {
    Clip a = makeClip("C", 0, 100);
    Clip b = makeClip("C", 0, 100);
    EXPECT_TRUE(a == b);

    a.subtitleText = std::string("Hello");
    EXPECT_FALSE(a == b);

    b.subtitleText = std::string("Hello");
    EXPECT_TRUE(a == b);

    SubtitleStyle style;
    style.font = "Arial";
    a.subtitleStyle = style;
    EXPECT_FALSE(a == b);

    b.subtitleStyle = style;
    EXPECT_TRUE(a == b);
}

TEST(SubtitleClipJson, TextAndStylePresent) {
    Clip c = makeClip("C", 0, 100);
    c.subtitleText = std::string("Hello World");
    SubtitleStyle style;
    style.font = "Courier";
    style.fontSize = 20;
    style.color = "#00FF00";
    style.position = SubtitleStyle::Position::Center;
    c.subtitleStyle = style;

    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    ASSERT_TRUE(c2.subtitleText.has_value());
    EXPECT_EQ(*c2.subtitleText, "Hello World");
    ASSERT_TRUE(c2.subtitleStyle.has_value());
    EXPECT_EQ(c2.subtitleStyle->font, "Courier");
    EXPECT_EQ(c2.subtitleStyle->fontSize, 20);
    EXPECT_EQ(c2.subtitleStyle->color, "#00FF00");
    EXPECT_EQ(c2.subtitleStyle->position, SubtitleStyle::Position::Center);
}

TEST(SubtitleClipJson, TextOnlyNoStyle) {
    Clip c = makeClip("C", 0, 100);
    c.subtitleText = std::string("Text only");

    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    ASSERT_TRUE(c2.subtitleText.has_value());
    EXPECT_EQ(*c2.subtitleText, "Text only");
    EXPECT_FALSE(c2.subtitleStyle.has_value());
}

TEST(SubtitleClipJson, AbsentFieldsBackwardCompat) {
    Clip c = makeClip("C", 0, 100);
    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    EXPECT_FALSE(c2.subtitleText.has_value());
    EXPECT_FALSE(c2.subtitleStyle.has_value());
}

TEST(ClipMarkerModel, EqualityAndFindByOffset) {
    Clip c = makeClip("C", 0, 100);
    const Duration at = Duration::fromFrames(12, fps24());
    EXPECT_FALSE(c.findMarkerAt(at).has_value());

    c.markers.push_back(ClipMarker(at, "hook", "check the hook", 3));
    const auto idx = c.findMarkerAt(at);
    ASSERT_TRUE(idx.has_value());
    EXPECT_EQ(*idx, 0u);
    EXPECT_EQ(c.markers[0].label, "hook");
    EXPECT_EQ(c.markers[0].comment, "check the hook");
    EXPECT_EQ(c.markers[0].color, 3u);

    // Equality must notice comment changes: undo snapshots compare whole
    // Clips, and a comment-only edit still needs to be undoable.
    Clip same = c;
    EXPECT_TRUE(same == c);
    same.markers[0].comment = "different";
    EXPECT_FALSE(same == c);
}

TEST(ClipMarkerJson, RoundTripAndLegacyClipDefaults) {
    Clip c = makeClip("C", 0, 100);
    c.markers.push_back(ClipMarker(Duration::fromFrames(12, fps24()), "hook",
                                   "check the hook", 5));
    c.markers.push_back(ClipMarker(Duration::fromFrames(36, fps24()), "outro"));

    nlohmann::json j = c;
    ASSERT_TRUE(j.contains("markers"));
    ASSERT_EQ(j["markers"].size(), 2u);
    Clip c2 = j.get<Clip>();
    ASSERT_EQ(c2.markers.size(), 2u);
    EXPECT_EQ(c2.markers[0].offset, Duration::fromFrames(12, fps24()));
    EXPECT_EQ(c2.markers[0].label, "hook");
    EXPECT_EQ(c2.markers[0].comment, "check the hook");
    EXPECT_EQ(c2.markers[0].color, 5u);
    EXPECT_EQ(c2.markers[1].comment, "");

    // Old clips have no "markers" key at all.
    j.erase("markers");
    Clip legacy = j.get<Clip>();
    EXPECT_TRUE(legacy.markers.empty());
    EXPECT_TRUE(legacy == makeClip("C", 0, 100));
}

TEST(ClipMarkerJson, LegacyMarkerWithoutCommentOrColor) {
    ClipMarker m(Duration::fromFrames(7, fps24()), "cue");
    nlohmann::json j = m;
    j.erase("comment");
    j.erase("color");
    ClipMarker legacy = j.get<ClipMarker>();
    EXPECT_EQ(legacy.offset, Duration::fromFrames(7, fps24()));
    EXPECT_EQ(legacy.label, "cue");
    EXPECT_TRUE(legacy.comment.empty());
    EXPECT_EQ(legacy.color, 0u);
}

TEST(SubtitleTrackOps, SetAndGetText) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("C1", 0, 100)));
    EXPECT_TRUE(t.setSubtitleText("C1", "Hello"));
    auto text = t.getSubtitleText("C1");
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(*text, "Hello");
}

TEST(SubtitleTrackOps, SetAndGetStyle) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("C1", 0, 100)));
    SubtitleStyle style;
    style.font = "Verdana";
    style.fontSize = 28;
    EXPECT_TRUE(t.setSubtitleStyle("C1", style));
    auto got = t.getSubtitleStyle("C1");
    ASSERT_TRUE(got.has_value());
    EXPECT_EQ(got->font, "Verdana");
    EXPECT_EQ(got->fontSize, 28);
}

TEST(SubtitleTrackOps, InvalidClipId) {
    VideoTrack t;
    EXPECT_FALSE(t.setSubtitleText("MISSING", "text"));
    EXPECT_FALSE(t.setSubtitleStyle("MISSING", SubtitleStyle{}));
    EXPECT_FALSE(t.getSubtitleText("MISSING").has_value());
    EXPECT_FALSE(t.getSubtitleStyle("MISSING").has_value());
}

TEST(SubtitleTrackOps, GetBeforeSetReturnsNullopt) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("C1", 0, 100)));
    EXPECT_FALSE(t.getSubtitleText("C1").has_value());
    EXPECT_FALSE(t.getSubtitleStyle("C1").has_value());
}

TEST(SubtitleSplit, TextPreservedOnBothHalves) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("C1", 0, 100)));
    t.setSubtitleText("C1", "Shared text");
    SubtitleStyle style;
    style.font = "Mono";
    t.setSubtitleStyle("C1", style);
    t.splitClip("C1", Time::fromFrame(40, fps24()));

    const auto& clips = t.clips();
    ASSERT_EQ(clips.size(), 2u);
    auto t0 = t.getSubtitleText(clips[0].id);
    auto t1 = t.getSubtitleText(clips[1].id);
    ASSERT_TRUE(t0.has_value());
    ASSERT_TRUE(t1.has_value());
    EXPECT_EQ(*t0, "Shared text");
    EXPECT_EQ(*t1, "Shared text");
    auto s0 = t.getSubtitleStyle(clips[0].id);
    auto s1 = t.getSubtitleStyle(clips[1].id);
    ASSERT_TRUE(s0.has_value());
    ASSERT_TRUE(s1.has_value());
    EXPECT_EQ(s0->font, "Mono");
    EXPECT_EQ(s1->font, "Mono");
}

TEST(SubtitleOverwrite, TextOnPlacedClip) {
    VideoTrack t;
    ASSERT_TRUE(t.addClip(makeClip("A", 0, 100)));
    Clip ov = makeClip("B", 0, 50);
    ov.id = "B";
    ov.subtitleText = std::string("Overwritten");
    ASSERT_TRUE(t.overwriteClip(ov, Time::fromFrame(30, fps24())));

    auto text = t.getSubtitleText("B");
    ASSERT_TRUE(text.has_value());
    EXPECT_EQ(*text, "Overwritten");
}

TEST(SubtitleWrappers, SequenceHappyPath) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");
    seq.videoTracks[0].addClip(makeClip("v1", 0, 100));
    seq.audioTracks[0].addClip(makeClip("a1", 0, 100));

    EXPECT_TRUE(seq.setSubtitleTextInVideoTrack(0, "v1", "Video sub"));
    EXPECT_TRUE(seq.setSubtitleTextInAudioTrack(0, "a1", "Audio sub"));
    SubtitleStyle style;
    style.font = "Bold";
    EXPECT_TRUE(seq.setSubtitleStyleInVideoTrack(0, "v1", style));
    EXPECT_TRUE(seq.setSubtitleStyleInAudioTrack(0, "a1", style));

    EXPECT_EQ(*seq.videoTracks[0].getSubtitleText("v1"), "Video sub");
    EXPECT_EQ(*seq.audioTracks[0].getSubtitleText("a1"), "Audio sub");
}

TEST(SubtitleWrappers, SequenceInvalidIndex) {
    Sequence seq;
    EXPECT_FALSE(seq.setSubtitleTextInVideoTrack(99, "X", "text"));
    EXPECT_FALSE(seq.setSubtitleTextInAudioTrack(99, "X", "text"));
    EXPECT_FALSE(seq.setSubtitleStyleInVideoTrack(99, "X", SubtitleStyle{}));
    EXPECT_FALSE(seq.setSubtitleStyleInAudioTrack(99, "X", SubtitleStyle{}));
}

TEST(SubtitleWrappers, TimelineHappyPath) {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");
    ASSERT_TRUE(tl.addClipToVideoTrack(0, makeClip("v1", 0, 100)));
    ASSERT_TRUE(tl.addClipToAudioTrack(0, makeClip("a1", 0, 100)));

    EXPECT_TRUE(tl.setSubtitleTextInVideoTrack(0, "v1", "Video sub"));
    EXPECT_TRUE(tl.setSubtitleTextInAudioTrack(0, "a1", "Audio sub"));
    SubtitleStyle style;
    style.fontSize = 36;
    EXPECT_TRUE(tl.setSubtitleStyleInVideoTrack(0, "v1", style));
    EXPECT_TRUE(tl.setSubtitleStyleInAudioTrack(0, "a1", style));

    EXPECT_EQ(*tl.sequence().videoTracks[0].getSubtitleText("v1"), "Video sub");
    EXPECT_EQ(*tl.sequence().audioTracks[0].getSubtitleText("a1"), "Audio sub");
}

TEST(SubtitleWrappers, TimelineInvalidIndex) {
    Timeline tl;
    EXPECT_FALSE(tl.setSubtitleTextInVideoTrack(99, "X", "text"));
    EXPECT_FALSE(tl.setSubtitleTextInAudioTrack(99, "X", "text"));
    EXPECT_FALSE(tl.setSubtitleStyleInVideoTrack(99, "X", SubtitleStyle{}));
    EXPECT_FALSE(tl.setSubtitleStyleInAudioTrack(99, "X", SubtitleStyle{}));
}

namespace {

Clip makeClip(const std::string& id, int startFrame, int durFrames) {
    Clip c;
    c.id = id;
    c.name = "Clip " + id;
    c.timelineStart = Time::fromFrame(startFrame, fps24());
    c.timelineDuration = Duration::fromFrames(durFrames, fps24());
    c.source.mediaItemId = "m1";
    c.source.sourceIn = Time::fromFrame(0, fps24());
    c.source.sourceOut = Time::fromFrame(durFrames, fps24());
    return c;
}

Timeline clipFixturesTimeline() {
    Timeline tl;
    tl.sequence().addVideoTrack("V1");
    tl.sequence().addAudioTrack("A1");
    tl.addClipToVideoTrack(0, makeClip("v1", 0, 10));
    tl.addClipToAudioTrack(0, makeClip("a1", 0, 10));
    return tl;
}

const Clip& clipOn(const Timeline& tl, int flat) {
    if (flat == 0) return tl.sequence().videoTracks[0].clips()[0];
    return tl.sequence().audioTracks[0].clips()[0];
}

} // namespace

TEST(ClipInspectorMutators, NameAndColorLabel) {
    Timeline tl = clipFixturesTimeline();
    EXPECT_TRUE(tl.setClipNameInVideoTrack(0, "v1", "Renamed"));
    EXPECT_TRUE(tl.setClipColorLabelInVideoTrack(0, "v1", 3u));
    EXPECT_EQ(clipOn(tl, 0).name, "Renamed");
    EXPECT_EQ(clipOn(tl, 0).colorLabel, 3u);

    EXPECT_TRUE(tl.setClipNameInAudioTrack(0, "a1", "Audio Renamed"));
    EXPECT_TRUE(tl.setClipColorLabelInAudioTrack(0, "a1", 7u));
    EXPECT_EQ(clipOn(tl, 1).name, "Audio Renamed");
    EXPECT_EQ(clipOn(tl, 1).colorLabel, 7u);

    EXPECT_FALSE(tl.setClipNameInVideoTrack(0, "nope", "X"));
    EXPECT_FALSE(tl.setClipNameInVideoTrack(99, "v1", "X"));
}

TEST(ClipInspectorMutators, SourceRange) {
    Timeline tl = clipFixturesTimeline();
    const Time in = Time::fromFrame(2, fps24());
    const Time out = Time::fromFrame(7, fps24());
    EXPECT_TRUE(tl.setClipSourceRangeInVideoTrack(0, "v1", in, out));
    EXPECT_EQ(clipOn(tl, 0).source.sourceIn, in);
    EXPECT_EQ(clipOn(tl, 0).source.sourceOut, out);

    EXPECT_TRUE(tl.setClipSourceRangeInAudioTrack(0, "a1", in, out));
    EXPECT_EQ(clipOn(tl, 1).source.sourceIn, in);
    EXPECT_EQ(clipOn(tl, 1).source.sourceOut, out);

    // sourceIn after sourceOut is rejected.
    EXPECT_FALSE(tl.setClipSourceRangeInVideoTrack(0, "v1", out, in));
}

TEST(ClipInspectorMutators, GainAndPan) {
    Timeline tl = clipFixturesTimeline();
    EXPECT_TRUE(tl.setClipGainInVideoTrack(0, "v1", 0.5));
    EXPECT_TRUE(tl.setClipPanInVideoTrack(0, "v1", -0.25));
    EXPECT_DOUBLE_EQ(clipOn(tl, 0).audio.gain, 0.5);
    EXPECT_DOUBLE_EQ(clipOn(tl, 0).audio.pan, -0.25);

    EXPECT_TRUE(tl.setClipGainInAudioTrack(0, "a1", 2.0));
    EXPECT_TRUE(tl.setClipPanInAudioTrack(0, "a1", 1.0));
    EXPECT_DOUBLE_EQ(clipOn(tl, 1).audio.gain, 2.0);
    EXPECT_DOUBLE_EQ(clipOn(tl, 1).audio.pan, 1.0);

    EXPECT_FALSE(tl.setClipGainInVideoTrack(0, "nope", 1.0));
}

TEST(ClipInspectorMutators, EffectStackAddRemove) {
    Timeline tl = clipFixturesTimeline();
    EffectInstance e1;
    e1.effectId = "blur.box";
    e1.params["radius"] = 2;
    EffectInstance e2;
    e2.effectId = "greyscale";

    EXPECT_TRUE(tl.addClipEffectInVideoTrack(0, "v1", e1));
    EXPECT_TRUE(tl.addClipEffectInVideoTrack(0, "v1", e2));
    const auto& effs = clipOn(tl, 0).effects;
    ASSERT_EQ(effs.size(), 2u);
    EXPECT_EQ(effs[0].effectId, "blur.box");
    EXPECT_EQ(effs[1].effectId, "greyscale");

    EXPECT_TRUE(tl.addClipEffectInAudioTrack(0, "a1", e1));
    EXPECT_EQ(clipOn(tl, 1).effects.size(), 1u);

    EXPECT_TRUE(tl.removeClipEffectInVideoTrack(0, "v1", 0));
    ASSERT_EQ(clipOn(tl, 0).effects.size(), 1u);
    EXPECT_EQ(clipOn(tl, 0).effects[0].effectId, "greyscale");

    EXPECT_FALSE(tl.removeClipEffectInVideoTrack(0, "v1", 5));
    EXPECT_FALSE(tl.removeClipEffectInAudioTrack(0, "a1", 5));
}

TEST(ClipInspectorMutators, EffectReorder) {
    Timeline tl = clipFixturesTimeline();
    EffectInstance e1;
    e1.effectId = "blur.box";
    EffectInstance e2;
    e2.effectId = "greyscale";
    EffectInstance e3;
    e3.effectId = "transform_2d";
    tl.addClipEffectInVideoTrack(0, "v1", e1);
    tl.addClipEffectInVideoTrack(0, "v1", e2);
    tl.addClipEffectInVideoTrack(0, "v1", e3);

    EXPECT_TRUE(tl.reorderClipEffectInVideoTrack(0, "v1", 0, 2));
    const auto& effs = clipOn(tl, 0).effects;
    ASSERT_EQ(effs.size(), 3u);
    EXPECT_EQ(effs[0].effectId, "greyscale");
    EXPECT_EQ(effs[1].effectId, "transform_2d");
    EXPECT_EQ(effs[2].effectId, "blur.box");

    EXPECT_FALSE(tl.reorderClipEffectInVideoTrack(0, "v1", 0, 0));
    EXPECT_FALSE(tl.reorderClipEffectInVideoTrack(0, "v1", 3, 0));
}

TEST(ClipInspectorMutators, EffectEnableAndParams) {
    Timeline tl = clipFixturesTimeline();
    EffectInstance e;
    e.effectId = "blur.box";
    e.params["radius"] = 1;
    tl.addClipEffectInVideoTrack(0, "v1", e);

    EXPECT_TRUE(tl.setEffectEnabledInVideoTrack(0, "v1", 0, false));
    EXPECT_FALSE(clipOn(tl, 0).effects[0].enabled);

    nlohmann::json params;
    params["radius"] = 5;
    EXPECT_TRUE(tl.setEffectParamsInVideoTrack(0, "v1", 0, params));
    EXPECT_EQ(clipOn(tl, 0).effects[0].params["radius"].get<int>(), 5);

    // Non-object params are rejected.
    EXPECT_FALSE(tl.setEffectParamsInVideoTrack(0, "v1", 0, nlohmann::json{1}));
    EXPECT_FALSE(tl.setEffectParamsInVideoTrack(0, "nope", 0, params));
    EXPECT_FALSE(tl.setEffectParamsInVideoTrack(0, "v1", 9, params));

    // Bad index fails for enable too.
    EXPECT_FALSE(tl.setEffectEnabledInVideoTrack(0, "v1", 9, false));
    EXPECT_FALSE(tl.setEffectEnabledInAudioTrack(0, "a1", 0, true));
}

// ---------------------------------------------------------------------------
// P1: Kdenlive-parity model additions — stream/state flags, hidden tracks,
// clip groups, marker mutators, track structure operations.
// ---------------------------------------------------------------------------

TEST(ClipStreamFlagsTest, LegacyJsonLoadsWithBothStreamsEnabled) {
    Clip c = makeClip("legacy", 0, 10);
    nlohmann::json j = c;
    j.erase("hasVideo");
    j.erase("hasAudio");
    j.erase("enabled");

    Clip legacy = j.get<Clip>();
    EXPECT_TRUE(legacy.hasVideo);
    EXPECT_TRUE(legacy.hasAudio);
    EXPECT_TRUE(legacy.enabled);
}

TEST(ClipStreamFlagsTest, JsonRoundTripAndEquality) {
    Clip a = makeClip("x", 0, 10);
    Clip b = a;
    EXPECT_TRUE(a == b);

    b.enabled = false;
    EXPECT_FALSE(a == b);
    b = a;
    b.hasVideo = false;
    EXPECT_FALSE(a == b);
    b = a;
    b.hasAudio = false;
    EXPECT_FALSE(a == b);

    a.hasVideo = false;
    a.hasAudio = false;
    a.enabled = false;
    const nlohmann::json j = a;
    const Clip a2 = j.get<Clip>();
    EXPECT_TRUE(a == a2);
    EXPECT_FALSE(a2.hasVideo);
    EXPECT_FALSE(a2.hasAudio);
    EXPECT_FALSE(a2.enabled);
}

TEST(TrackHiddenTest, JsonDefaultAndRoundTrip) {
    VideoTrack t("V1");
    const nlohmann::json j = t;
    ASSERT_TRUE(j.contains("hidden"));
    EXPECT_FALSE(j.at("hidden").get<bool>());
    EXPECT_FALSE(j.get<VideoTrack>().hidden());

    t.setHidden(true);
    EXPECT_TRUE(t.hidden());
    const nlohmann::json j2 = t;
    EXPECT_TRUE(j2.get<VideoTrack>().hidden());
}

TEST(SequenceGroupsTest, JsonRoundTripAndLegacyDefault) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.videoTracks[0].addClip(makeClip("a", 0, 10));
    seq.videoTracks[0].addClip(makeClip("b", 20, 10));
    ASSERT_TRUE(seq.formGroup({"a", "b"}));

    const nlohmann::json j = seq;
    ASSERT_TRUE(j.contains("groups"));
    const Sequence seq2 = j.get<Sequence>();
    ASSERT_EQ(seq2.groups.size(), 1u);
    EXPECT_EQ(seq2.groups[0].size(), 2u);

    // Legacy project JSON without a groups key loads with no groups.
    nlohmann::json legacy = j;
    legacy.erase("groups");
    EXPECT_TRUE(legacy.get<Sequence>().groups.empty());
}

TEST(SequenceGroupsTest, FormMergeUngroupAndMembers) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");
    seq.videoTracks[0].addClip(makeClip("a", 0, 10));
    seq.videoTracks[0].addClip(makeClip("b", 20, 10));
    seq.audioTracks[0].addClip(makeClip("aud", 0, 10));

    ASSERT_TRUE(seq.formGroup({"a", "b"}));
    ASSERT_EQ(seq.groupMembers("a").size(), 1u);
    EXPECT_EQ(seq.groupMembers("a")[0], "b");
    EXPECT_TRUE(seq.groupMembers("ungrouped").empty());
    EXPECT_TRUE(seq.groupMembers("missing").empty());

    // A group that overlaps an existing one absorbs it.
    ASSERT_TRUE(seq.formGroup({"b", "aud"}));
    ASSERT_EQ(seq.groups.size(), 1u);
    EXPECT_EQ(seq.groupMembers("a").size(), 2u);
    EXPECT_EQ(seq.groupMembers("aud").size(), 2u);

    // Re-forming the already-grouped set changes nothing.
    EXPECT_FALSE(seq.formGroup({"a", "b", "aud"}));

    ASSERT_TRUE(seq.ungroup("b"));
    EXPECT_TRUE(seq.groups.empty());
    EXPECT_FALSE(seq.ungroup("b"));
}

TEST(SequenceGroupsTest, ValidationAndLiveMemberFiltering) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.videoTracks[0].addClip(makeClip("a", 0, 10));
    seq.videoTracks[0].addClip(makeClip("b", 20, 10));

    // Missing member, single member, and duplicate-only sets all refuse and
    // leave groups untouched.
    EXPECT_FALSE(seq.formGroup({"a", "missing"}));
    EXPECT_FALSE(seq.formGroup({"a"}));
    EXPECT_FALSE(seq.formGroup({"a", "a"}));
    EXPECT_TRUE(seq.groups.empty());

    ASSERT_TRUE(seq.formGroup({"a", "b"}));
    // Deleted members are filtered from reads rather than rewritten...
    seq.videoTracks[0].removeClip("b");
    EXPECT_TRUE(seq.groupMembers("a").empty());

    // ...and pruned for good by pruneGroups().
    seq.videoTracks[0].addClip(makeClip("b", 20, 10));
    ASSERT_EQ(seq.groupMembers("a").size(), 1u);
    seq.videoTracks[0].removeClip("b");
    seq.pruneGroups();
    EXPECT_TRUE(seq.groups.empty());
}

TEST(SequenceMarkerMutatorsTest, FindEditRemoveByPosition) {
    Sequence seq;
    const Time p0 = Time::fromFrame(0, fps24());
    const Time p1 = Time::fromFrame(24, fps24());
    seq.addMarker(Marker(p0, "one", 1));

    const auto idx = seq.findMarkerAt(p0);
    ASSERT_TRUE(idx.has_value());
    EXPECT_EQ(*idx, 0u);
    EXPECT_FALSE(seq.findMarkerAt(p1).has_value());

    EXPECT_TRUE(seq.setMarkerAt(*idx, Marker(p0, "renamed", 2)));
    EXPECT_EQ(seq.markers[0].label, "renamed");
    EXPECT_EQ(seq.markers[0].color, 2u);
    EXPECT_FALSE(seq.setMarkerAt(9, Marker(p0, "x", 0)));

    seq.addMarker(Marker(p1, "two", 3));
    EXPECT_TRUE(seq.removeMarkerAt(0));
    ASSERT_EQ(seq.markers.size(), 1u);
    EXPECT_EQ(seq.markers[0].label, "two");
    EXPECT_FALSE(seq.removeMarkerAt(9));
}

TEST(SequenceTrackOpsTest, InsertAtPosition) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addVideoTrack("V2");
    seq.addAudioTrack("A1");

    ASSERT_TRUE(seq.insertVideoTrack(0, "V0"));
    ASSERT_EQ(seq.videoTracks.size(), 3u);
    EXPECT_EQ(seq.videoTracks[0].name(), "V0");
    ASSERT_TRUE(seq.insertVideoTrack(3, "V3")); // index == size appends
    EXPECT_EQ(seq.videoTracks.size(), 4u);
    EXPECT_EQ(seq.videoTracks[3].name(), "V3");
    EXPECT_FALSE(seq.insertVideoTrack(9, "nope"));

    ASSERT_TRUE(seq.insertAudioTrack(1, "A0"));
    ASSERT_EQ(seq.audioTracks.size(), 2u);
    EXPECT_EQ(seq.audioTracks[1].name(), "A0");
    EXPECT_FALSE(seq.insertAudioTrack(5, "nope"));

    // Inserted tracks carry the right kind.
    EXPECT_TRUE(seq.videoTracks[0].kind() == TrackKind::Video);
    EXPECT_TRUE(seq.audioTracks[1].kind() == TrackKind::Audio);
}

TEST(SequenceTrackOpsTest, RemoveRefusesLastVideoAndPrunesGroups) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addVideoTrack("V2");
    seq.addAudioTrack("A1");
    seq.videoTracks[0].addClip(makeClip("a", 0, 10));
    seq.videoTracks[1].addClip(makeClip("v2", 0, 10));
    seq.audioTracks[0].addClip(makeClip("aud", 0, 10));
    ASSERT_TRUE(seq.formGroup({"a", "v2", "aud"}));

    EXPECT_FALSE(seq.removeVideoTrack(9));

    // Removing the audio track prunes its member but keeps the rest.
    ASSERT_TRUE(seq.removeAudioTrack(0));
    EXPECT_EQ(seq.audioTracks.size(), 0u);
    ASSERT_EQ(seq.groups.size(), 1u);
    EXPECT_EQ(seq.groups[0].size(), 2u);

    // Removing V2 (with its clip) prunes the group down to one member — a
    // singleton is not representable, so the group disappears.
    ASSERT_TRUE(seq.removeVideoTrack(1));
    EXPECT_EQ(seq.videoTracks.size(), 1u);
    EXPECT_TRUE(seq.groups.empty());

    // The last video track always survives.
    EXPECT_FALSE(seq.removeVideoTrack(0));
    EXPECT_EQ(seq.videoTracks.size(), 1u);
}

TEST(SequenceTrackOpsTest, MoveWithinKind) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addVideoTrack("V2");
    seq.addVideoTrack("V3");
    seq.addAudioTrack("A1");
    seq.addAudioTrack("A2");

    ASSERT_TRUE(seq.moveVideoTrack(0, 2));
    EXPECT_EQ(seq.videoTracks[0].name(), "V2");
    EXPECT_EQ(seq.videoTracks[1].name(), "V3");
    EXPECT_EQ(seq.videoTracks[2].name(), "V1");

    ASSERT_TRUE(seq.moveAudioTrack(1, 0));
    EXPECT_EQ(seq.audioTracks[0].name(), "A2");
    EXPECT_EQ(seq.audioTracks[1].name(), "A1");

    EXPECT_FALSE(seq.moveVideoTrack(1, 1)); // no-op
    EXPECT_FALSE(seq.moveVideoTrack(0, 9)); // out of range
    EXPECT_FALSE(seq.moveAudioTrack(7, 0));
}

} // namespace
namespace {

TEST(NestedSequenceJson, ClipNestedIdRoundTrips) {
    Clip c;
    c.id = "nested-clip";
    c.nestedSequenceId = "subseq-1";
    nlohmann::json j = c;
    Clip c2 = j.get<Clip>();
    ASSERT_TRUE(c2.nestedSequenceId.has_value());
    EXPECT_EQ(*c2.nestedSequenceId, "subseq-1");

    nlohmann::json j2 = j;
    j2.erase("nestedSequenceId");
    Clip c3 = j2.get<Clip>();
    EXPECT_FALSE(c3.nestedSequenceId.has_value());
}

TEST(NestedSequenceStore, RoundTripThroughExtensions) {
    nlohmann::json ext = nlohmann::json::object();
    Sequence seq;
    seq.name = "Sub";
    seq.settings.width = 320;
    seq.settings.height = 240;
    NestedSequence ns;
    ns.id = "sub-1";
    ns.sequence = seq;

    storeNestedSequences(ext, {ns});
    ASSERT_TRUE(ext.contains("sequences"));
    EXPECT_EQ(ext["sequences"].size(), 1u);

    auto loaded = loadNestedSequences(ext);
    ASSERT_EQ(loaded.size(), 1u);
    EXPECT_EQ(loaded[0].id, "sub-1");
    EXPECT_EQ(loaded[0].sequence.name, "Sub");
    EXPECT_EQ(loaded[0].sequence.settings.width, 320);

    storeNestedSequences(ext, {});
    EXPECT_FALSE(ext.contains("sequences"));
}

} // namespace

namespace {
using namespace bl;
TEST(V2Tmp, NestFlatten) {
    Sequence seq;
    seq.settings.fps = fps24();
    seq.addVideoTrack("V1");
    Clip a; a.id="a"; a.timelineStart=Time::fromFrame(0, fps24()); a.timelineDuration=Duration::fromFrames(5, fps24()); a.hasVideo=true;
    Clip b; b.id="b"; b.timelineStart=Time::fromFrame(5, fps24()); b.timelineDuration=Duration::fromFrames(5, fps24()); b.hasVideo=true;
    seq.videoTracks[0].addClip(a);
    seq.videoTracks[0].addClip(b);
    auto ns = nestSelectedClips(seq, {"a","b"}, "sub1", "Sub", "nested1");
    ASSERT_TRUE(ns.has_value());
    ASSERT_EQ(seq.videoTracks[0].clips().size(), 1u);
    EXPECT_TRUE(seq.videoTracks[0].clips()[0].nestedSequenceId.has_value());
    EXPECT_EQ(*seq.videoTracks[0].clips()[0].nestedSequenceId, "sub1");
    // flatten
    std::vector<NestedSequence> reg{ *ns };
    Sequence flat = flattenNestedSequences(seq, reg, 4);
    ASSERT_EQ(flat.videoTracks[0].clips().size(), 2u);
    EXPECT_EQ(flat.videoTracks[0].clips()[0].id, "a");
    EXPECT_EQ(flat.videoTracks[0].clips()[1].id, "b");
}
} // namespace
} // namespace bl
