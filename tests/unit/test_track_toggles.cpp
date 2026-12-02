#include <bl_core/undo_stack.hpp>
#include <bl_timeline/sequence.hpp>
#include <bl_timeline/timeline.hpp>
#include <ui/panels/clip_edit_controller.hpp>
#include <ui/panels/mixer_controller.hpp>
#include <ui/panels/timeline_edit_controller.hpp>

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

namespace {

using bl::Sequence;
using bl::Timeline;
using bl::UndoStack;
using bl::ui::ClipEditController;
using bl::ui::MixerController;
using bl::ui::TimelineEditController;

TEST(TrackToggles, DefaultsAndRoundTrip) {
    bl::VideoTrack t("V1", bl::TrackKind::Video);
    EXPECT_TRUE(t.compositingEnabled());
    EXPECT_TRUE(t.effectsEnabled());

    t.setCompositingEnabled(false);
    t.setEffectsEnabled(false);
    nlohmann::json j = t;
    EXPECT_FALSE(j.value("compositingEnabled", true));
    EXPECT_FALSE(j.value("effectsEnabled", true));

    bl::VideoTrack restored;
    bl::from_json(j, restored);
    EXPECT_FALSE(restored.compositingEnabled());
    EXPECT_FALSE(restored.effectsEnabled());

    bl::VideoTrack legacy;
    nlohmann::json legacyJson = {{"name", "V1"}};
    bl::from_json(legacyJson, legacy);
    EXPECT_TRUE(legacy.compositingEnabled());
    EXPECT_TRUE(legacy.effectsEnabled());
}

TEST(MixerControllerToggles, UndoRedo) {
    Sequence seq;
    seq.addVideoTrack("V1");
    seq.addAudioTrack("A1");
    Timeline tl(seq);
    UndoStack us;
    MixerController m;
    m.reset(tl, us);

    ASSERT_TRUE(m.setTrackCompositingEnabled(0, false));
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());
    EXPECT_FALSE(m.setTrackCompositingEnabled(0, false));
    us.undo();
    EXPECT_TRUE(tl.sequence().videoTracks[0].compositingEnabled());
    us.redo();
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());

    const int audioFlat = 1;
    ASSERT_TRUE(m.setTrackEffectsEnabled(audioFlat, false));
    EXPECT_FALSE(tl.sequence().audioTracks[0].effectsEnabled());
    us.undo();
    EXPECT_TRUE(tl.sequence().audioTracks[0].effectsEnabled());
    us.redo();
    EXPECT_FALSE(tl.sequence().audioTracks[0].effectsEnabled());

    EXPECT_FALSE(m.setTrackEffectsEnabled(99, true));
    EXPECT_FALSE(m.setTrackCompositingEnabled(-1, true));
}

TEST(TimelineEditControllerToggles, UndoRedoAndLocked) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Timeline tl(seq);
    UndoStack us;
    TimelineEditController e;
    e.reset(tl, us);

    ASSERT_TRUE(e.setTrackCompositingEnabled(0, false));
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());
    EXPECT_FALSE(e.setTrackCompositingEnabled(0, false));
    us.undo();
    EXPECT_TRUE(tl.sequence().videoTracks[0].compositingEnabled());
    us.redo();
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());

    tl.sequence().videoTracks[0].setLocked(true);
    EXPECT_FALSE(e.setTrackEffectsEnabled(0, true));
    EXPECT_EQ(e.lastError(), "Track is locked");
}

TEST(ClipEditControllerToggles, UndoRedo) {
    Sequence seq;
    seq.addVideoTrack("V1");
    Timeline tl(seq);
    UndoStack us;
    ClipEditController c;
    c.reset(tl, us);

    ASSERT_TRUE(c.setTrackCompositingEnabled(0, false));
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());
    us.undo();
    EXPECT_TRUE(tl.sequence().videoTracks[0].compositingEnabled());
    us.redo();
    EXPECT_FALSE(tl.sequence().videoTracks[0].compositingEnabled());

    ASSERT_TRUE(c.setTrackEffectsEnabled(0, false));
    EXPECT_FALSE(tl.sequence().videoTracks[0].effectsEnabled());
    us.undo();
    EXPECT_TRUE(tl.sequence().videoTracks[0].effectsEnabled());
}

} // namespace