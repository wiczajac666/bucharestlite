#include <bl_core/time.hpp>
#include <bl_core/undo_stack.hpp>
#include <bl_timeline/clip.hpp>
#include <bl_timeline/sequence.hpp>

#include <app/project_controller.hpp>
#include <panels/clip_edit_controller.hpp>
#include <panels/timeline_panel.hpp>

#include <QApplication>
#include <QPoint>
#include <QtTest/QTest>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace {

using bl::Clip;
using bl::ClipId;
using bl::Duration;
using bl::Rational;
using bl::SpeedRemap;
using bl::Time;
using bl::ui::ClipItem;
using bl::ui::ProjectController;
using bl::ui::TimelinePanel;

const Rational kRate{1'000'000, 1};
const Rational kFps{24000, 1001};

QApplication* ensureApp() {
    static int argc = 0;
    static char** argv = nullptr;
    static QApplication* app = nullptr;
    if (!qApp) app = new QApplication(argc, argv);
    return app ? app : qobject_cast<QApplication*>(qApp);
}

Time fr(int64_t frame) { return Time::fromFrameAt(frame, kFps, kRate); }
Duration dfr(int64_t frame) { return Duration::fromFrames(frame, kFps); }

int64_t toFrames(const Duration& d) { return d.toFramesAt(kFps); }

Clip makeClip(const ClipId& id, int64_t start, int64_t dur) {
    Clip c;
    c.id = id;
    c.name = id;
    c.timelineStart = fr(start);
    c.timelineDuration = dfr(dur);
    c.source.mediaItemId = id + ".media";
    c.source.sourceIn = fr(0);
    c.source.sourceOut = fr(dur);
    return c;
}

struct Fixture {
    ProjectController controller;
    TimelinePanel panel;

    Fixture() : panel(&controller) {
        ensureApp();
        controller.newProject(QStringLiteral("Speed"));
        panel.resize(8000, 900);
        panel.setZoom(6.0);
        panel.show();
        panel.view()->show();
        QApplication::processEvents();
    }

    ~Fixture() { QApplication::processEvents(); }

    void addVideoClip(const Clip& clip) {
        controller.timeline().sequence().videoTracks[0].addClip(clip);
        panel.rebuildFromModel();
    }

    const bl::Sequence& seq() const { return controller.timeline().sequence(); }

    ClipItem* itemFor(const ClipId& id) const { return panel.clipItemFor(id); }

    const Clip* findClip(const ClipId& id) const {
        for (const auto& t : seq().videoTracks) {
            for (const auto& c : t.clips()) {
                if (c.id == id) return &c;
            }
        }
        for (const auto& t : seq().audioTracks) {
            for (const auto& c : t.clips()) {
                if (c.id == id) return &c;
            }
        }
        return nullptr;
    }
};

// --- Controller: ClipEditController::setSpeed -------------------------------

TEST(SpeedDragController, SetSpeedValidatesAndIsUndoable) {
    ProjectController controller;
    controller.newProject(QStringLiteral("S"));
    bl::UndoStack undo;
    bl::ui::ClipEditController editor(controller.timeline(), undo);

    Clip c = makeClip("a", 0, 24);
    ASSERT_TRUE(controller.timeline().sequence().videoTracks[0].addClip(c));

    EXPECT_FALSE(editor.setSpeed(0, "a", SpeedRemap{0, 1, false}));
    EXPECT_FALSE(editor.setSpeed(0, "a", SpeedRemap{1, 0, false}));
    EXPECT_FALSE(editor.setSpeed(0, "nope", SpeedRemap{2, 1, false}));
    EXPECT_FALSE(editor.setSpeed(0, "a", SpeedRemap{1, 1, false}));

    ASSERT_TRUE(editor.setSpeed(0, "a", SpeedRemap{2, 1, false}));
    const auto& placed =
        controller.timeline().sequence().videoTracks[0].clips().front();
    EXPECT_EQ(placed.speed, (SpeedRemap{2, 1, false}));
    EXPECT_EQ(toFrames(placed.timelineDuration), 12);
    EXPECT_TRUE(undo.canUndo());

    undo.undo();
    const auto& restored =
        controller.timeline().sequence().videoTracks[0].clips().front();
    EXPECT_EQ(restored.speed, (SpeedRemap{1, 1, false}));
    EXPECT_EQ(toFrames(restored.timelineDuration), 24);

    undo.redo();
    const auto& redone =
        controller.timeline().sequence().videoTracks[0].clips().front();
    EXPECT_EQ(redone.speed, (SpeedRemap{2, 1, false}));
    EXPECT_EQ(toFrames(redone.timelineDuration), 12);
}

// --- Panel: speed drag gesture ----------------------------------------------

TEST(SpeedDragPanel, CtrlDragBodyDoublesSpeed) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));

    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const qreal halfW = item->rect().width() / 2.0;
    const QPoint release =
        fx.panel.view()->mapFromScene(QPointF(c.x() - halfW, c.y()));

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    const Clip* clip = fx.findClip("a");
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(toFrames(clip->timelineDuration), 12);
    EXPECT_EQ(clip->speed.rateNum, 2);
    EXPECT_EQ(clip->speed.rateDen, 1);
    EXPECT_FALSE(clip->speed.reversed);
    EXPECT_TRUE(fx.controller.undoStack().canUndo());

    fx.controller.undoStack().undo();
    QApplication::processEvents();
    const Clip* undone = fx.findClip("a");
    ASSERT_NE(undone, nullptr);
    const int64_t durFrames = undone->timelineDuration.toFramesAt(kFps);
    const int speedNum = undone->speed.rateNum;
    const int speedDen = undone->speed.rateDen;
    const bool isRev = undone->speed.reversed;
    EXPECT_EQ(durFrames, 24) << "dur=" << durFrames << " speed=(" << speedNum << "/" << speedDen << " rev=" << isRev << ")";
    EXPECT_TRUE(undone->speed.isIdentity()) << "speed=(" << speedNum << "/" << speedDen << " rev=" << isRev << ")";
}

TEST(SpeedDragPanel, CtrlDragBodyHalvesSpeed) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));
    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const qreal clipW = item->rect().width();
    const QPoint release =
        fx.panel.view()->mapFromScene(QPointF(c.x() + clipW, c.y()));

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    const Clip* clip = fx.findClip("a");
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(toFrames(clip->timelineDuration), 48);
    EXPECT_EQ(clip->speed.rateNum, 1);
    EXPECT_EQ(clip->speed.rateDen, 2);
    EXPECT_FALSE(clip->speed.reversed);
}

TEST(SpeedDragPanel, NoOpDragLeavesModelUntouched) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));
    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const QPoint release = press + QPoint(1, 0);

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    const Clip* clip = fx.findClip("a");
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(toFrames(clip->timelineDuration), 24);
    EXPECT_TRUE(clip->speed.isIdentity());
    EXPECT_FALSE(fx.controller.undoStack().canUndo());
}

TEST(SpeedDragPanel, SpeedIsClampedToRange) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));
    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const qreal clipW = item->rect().width();

    const QPoint releaseFast =
        fx.panel.view()->mapFromScene(QPointF(c.x() - clipW * 3.0, c.y()));
    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), releaseFast);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, releaseFast);
    QApplication::processEvents();

    const Clip* fast = fx.findClip("a");
    ASSERT_NE(fast, nullptr);
    const double fastRatio =
        static_cast<double>(fast->speed.rateNum) / fast->speed.rateDen;
    EXPECT_LE(fastRatio, 10.0 + 1e-9);
    EXPECT_GE(fastRatio, 0.1 - 1e-9);

    fx.controller.undoStack().undo();

    const QPoint releaseSlow =
        fx.panel.view()->mapFromScene(QPointF(c.x() + clipW * 20.0, c.y()));
    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), releaseSlow);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, releaseSlow);
    QApplication::processEvents();

    const Clip* slow = fx.findClip("a");
    ASSERT_NE(slow, nullptr);
    const double slowRatio =
        static_cast<double>(slow->speed.rateNum) / slow->speed.rateDen;
    EXPECT_GE(slowRatio, 0.1 - 1e-9);
    EXPECT_LE(slowRatio, 10.0 + 1e-9);
}

TEST(SpeedDragPanel, CtrlDragClearsBadgeAfterCommit) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));
    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const QPoint release = fx.panel.view()->mapFromScene(
        QPointF(c.x() - item->rect().width() / 2.0, c.y()));

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    EXPECT_FALSE(item->hasSpeedBadge());
}

TEST(SpeedDragPanel, LockedTrackRefusesSpeedDrag) {
    Fixture fx;
    fx.addVideoClip(makeClip("a", 0, 24));
    fx.controller.timeline().sequence().videoTracks[0].setLocked(true);
    fx.panel.rebuildFromModel();

    ClipItem* item = fx.itemFor("a");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const QPoint release = fx.panel.view()->mapFromScene(
        QPointF(c.x() - item->rect().width() / 2.0, c.y()));

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    const Clip* clip = fx.findClip("a");
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(toFrames(clip->timelineDuration), 24);
    EXPECT_TRUE(clip->speed.isIdentity());
    EXPECT_FALSE(fx.controller.undoStack().canUndo());
}

TEST(SpeedDragPanel, LinkedAvPairSpeedsTogether) {
    Fixture fx;
    Clip v = makeClip("v1", 0, 24);
    v.hasAudio = false;
    Clip a = makeClip("a1", 0, 24);
    a.hasVideo = false;
    ASSERT_TRUE(fx.controller.timeline().sequence().videoTracks[0].addClip(v));
    ASSERT_TRUE(fx.controller.timeline().sequence().audioTracks[0].addClip(a));
    ASSERT_TRUE(fx.controller.timeline().sequence().formGroup({"v1", "a1"}));
    fx.panel.rebuildFromModel();

    ClipItem* item = fx.itemFor("v1");
    ASSERT_NE(item, nullptr);
    const QPointF c = item->rect().center();
    const QPoint press = fx.panel.view()->mapFromScene(c);
    const QPoint release = fx.panel.view()->mapFromScene(
        QPointF(c.x() - item->rect().width() / 2.0, c.y()));

    QTest::mousePress(fx.panel.view()->viewport(), Qt::LeftButton,
                      Qt::ControlModifier, press);
    QTest::mouseMove(fx.panel.view()->viewport(), release);
    QTest::mouseRelease(fx.panel.view()->viewport(), Qt::LeftButton,
                        Qt::ControlModifier, release);
    QApplication::processEvents();

    const Clip* vClip = fx.findClip("v1");
    const Clip* aClip = fx.findClip("a1");
    ASSERT_NE(vClip, nullptr);
    ASSERT_NE(aClip, nullptr);
    EXPECT_EQ(vClip->speed, aClip->speed);
    EXPECT_EQ(toFrames(vClip->timelineDuration),
              toFrames(aClip->timelineDuration));
    EXPECT_EQ(toFrames(vClip->timelineDuration), 12);

    EXPECT_TRUE(fx.controller.undoStack().canUndo());
    fx.controller.undoStack().undo();
    ASSERT_NE(fx.findClip("v1"), nullptr);
    ASSERT_NE(fx.findClip("a1"), nullptr);
    EXPECT_TRUE(fx.findClip("v1")->speed.isIdentity());
    EXPECT_TRUE(fx.findClip("a1")->speed.isIdentity());
}

} // namespace
