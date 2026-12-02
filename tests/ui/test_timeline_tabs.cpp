#include <bl_core/time.hpp>
#include <bl_timeline/clip.hpp>
#include <bl_timeline/nested_sequence.hpp>

#include <app/main_window.hpp>
#include <app/project_controller.hpp>
#include <panels/timeline_dock.hpp>
#include <panels/timeline_panel.hpp>
#include <panels/timeline_tab_bar.hpp>

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QGraphicsView>
#include <QLineEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest/QTest>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using bl::Clip;
using bl::ClipId;
using bl::Duration;
using bl::NestedSequence;
using bl::Time;

const bl::Rational kRate{1'000'000, 1};
const bl::Rational kFps{24, 1};

QApplication* ensureApp() {
    static QApplication* app = [] {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        static int argc = 1;
        static char argv0[] = "bl_ui_tests";
        static char* argv[] = {argv0, nullptr};
        return new QApplication(argc, argv);
    }();
    return app;
}

struct AppBootstrapper {
    AppBootstrapper() { ensureApp(); }
};
const AppBootstrapper kAppBootstrapper{};

Time frame(int64_t f) { return Time::fromFrameAt(f, kFps, kRate); }
Duration frames(int64_t f) { return Duration::fromFrames(f, kFps); }

NestedSequence makeSequence(const std::string& id, const std::string& name) {
    NestedSequence ns;
    ns.id = id;
    ns.sequence.name = name;
    ns.sequence.addVideoTrack("V1");
    ns.sequence.addAudioTrack("A1");
    return ns;
}

Clip makeNestedClip(const ClipId& id, const std::string& nestedId,
                    int64_t startFrames, int64_t durationFrames) {
    Clip clip;
    clip.id = id;
    clip.name = id;
    clip.timelineStart = frame(startFrames);
    clip.timelineDuration = frames(durationFrames);
    clip.nestedSequenceId = nestedId;
    return clip;
}

struct TempSettings {
    explicit TempSettings(const QTemporaryDir& dir)
        : settings(QDir(dir.path()).filePath(QStringLiteral("state.ini")),
                   QSettings::IniFormat) {}
    QSettings settings;
};

struct DockFixture {
    bl::ui::ProjectController controller;
    bl::ui::TimelineDock dock{&controller};

    DockFixture() {
        ensureApp();
        controller.newProject(QStringLiteral("Tabs"));
        dock.resize(1000, 420);
        dock.show();
        QApplication::processEvents();
    }

    void addNestedSequence(const std::string& id, const std::string& name) {
        ASSERT_TRUE(controller.addNestedSequence(makeSequence(id, name)));
        QApplication::processEvents();
    }

    void addNestedClipToMain(const ClipId& id, const std::string& nestedId,
                             int64_t startFrames = 0,
                             int64_t durationFrames = 48) {
        ASSERT_FALSE(controller.timeline().sequence().videoTracks.empty());
        ASSERT_TRUE(controller.timeline()
                        .sequence()
                        .videoTracks[0]
                        .addClip(makeNestedClip(id, nestedId, startFrames,
                                                durationFrames)));
        dock.rebuildFromModel();
        QApplication::processEvents();
    }

    ~DockFixture() { QApplication::processEvents(); }
};

void flushDeferredDeletes() {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
}

} // namespace

TEST(TimelineTabs, OpeningNestedSequenceCreatesTabAndPanel) {
    DockFixture fx;
    auto* bar = fx.dock.tabBar();
    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar->count(), 1);
    EXPECT_EQ(bar->tabText(0), QStringLiteral("Timeline"));

    fx.addNestedSequence("ns1", "Sub One");
    auto* panel = fx.dock.openSequence("ns1", QStringLiteral("Sub One"));
    ASSERT_NE(panel, nullptr);

    EXPECT_EQ(bar->count(), 2);
    EXPECT_TRUE(fx.dock.hasSequence("ns1"));
    EXPECT_EQ(fx.dock.panelForSequence("ns1"), panel);
    EXPECT_EQ(fx.dock.activePanel(), panel);
    EXPECT_EQ(fx.dock.activeSequenceId(), "ns1");
    EXPECT_EQ(bar->tabText(1), QStringLiteral("Sub One"));

    // The tab edits a bound copy of the sub-sequence, not the project timeline.
    EXPECT_EQ(fx.dock.sequence().name, "Sub One");
    EXPECT_EQ(fx.controller.timeline().sequence().name, "Tabs");
}

TEST(TimelineTabs, SwitchingTabsRoutesActivePanel) {
    DockFixture fx;
    fx.addNestedSequence("ns1", "Sub One");
    fx.addNestedSequence("ns2", "Sub Two");
    auto* first = fx.dock.openSequence("ns1", QString());
    auto* second = fx.dock.openSequence("ns2", QString());
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);

    fx.dock.switchToSequence("ns1");
    EXPECT_EQ(fx.dock.activePanel(), first);
    EXPECT_EQ(fx.dock.sequence().name, "Sub One");

    fx.dock.switchToSequence("ns2");
    EXPECT_EQ(fx.dock.activePanel(), second);
    EXPECT_EQ(fx.dock.sequence().name, "Sub Two");

    fx.dock.switchToSequence("");
    EXPECT_EQ(fx.dock.activePanel(), fx.dock.mainPanel());
    EXPECT_EQ(fx.dock.sequence().name, "Tabs");
}

TEST(TimelineTabs, ClosingSubSequenceTabRemovesPanel) {
    DockFixture fx;
    fx.addNestedSequence("ns1", "Sub One");
    auto* panel = fx.dock.openSequence("ns1", QString());
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(fx.dock.activePanel(), panel);
    // Sub-sequence tabs are closable; the bar routes the request to the dock.
    ASSERT_NE(fx.dock.tabBar()->tabButton(1, QTabBar::RightSide), nullptr);
    QMetaObject::invokeMethod(fx.dock.tabBar(), "tabCloseRequested",
                              Qt::DirectConnection, Q_ARG(int, 1));
    QApplication::processEvents();
    EXPECT_FALSE(fx.dock.hasSequence("ns1"));
    EXPECT_EQ(fx.dock.panelForSequence("ns1"), nullptr);
    EXPECT_EQ(fx.dock.tabBar()->count(), 1);
    EXPECT_EQ(fx.dock.activeSequenceId(), "");
    EXPECT_EQ(fx.dock.activePanel(), fx.dock.mainPanel());

    flushDeferredDeletes();
    EXPECT_EQ(fx.dock.findChildren<bl::ui::TimelinePanel*>().size(), 1);
}

TEST(TimelineTabs, DoubleClickOnNestedClipOpensTab) {
    DockFixture fx;
    fx.addNestedSequence("ns1", "Sub One");
    fx.addNestedClipToMain("nested", "ns1", 0, 48);

    auto* main = fx.dock.mainPanel();
    ASSERT_NE(main, nullptr);
    ASSERT_EQ(main->clipItemCount(), 1);
    auto* view = main->view();
    ASSERT_NE(view, nullptr);
    view->show();
    QApplication::processEvents();

    const QRectF lane = main->laneRect(0);
    const qreal x = (main->xForTime(frame(0)) +
                     main->xForTime(frame(48))) /
                    2.0;
    const QPoint pos =
        view->mapFromScene(QPointF(x, lane.top() + lane.height() / 2.0));
    ASSERT_FALSE(pos.isNull());

    QTest::mouseDClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, pos);
    QApplication::processEvents();

    EXPECT_TRUE(fx.dock.hasSequence("ns1"));
    EXPECT_EQ(fx.dock.tabBar()->count(), 2);
    EXPECT_EQ(fx.dock.activeSequenceId(), "ns1");
}

TEST(TimelineTabs, UnnestRequestRemovesTab) {
    DockFixture fx;
    fx.addNestedSequence("ns1", "Sub One");
    ASSERT_NE(fx.dock.openSequence("ns1", QString()), nullptr);
    ASSERT_EQ(fx.dock.tabBar()->count(), 2);

    // The tab context menu's "Unnest Sequence" action funnels here.
    fx.dock.unnestSequence("ns1");
    EXPECT_FALSE(fx.dock.hasSequence("ns1"));
    EXPECT_EQ(fx.dock.tabBar()->count(), 1);
    EXPECT_EQ(fx.dock.activePanel(), fx.dock.mainPanel());
}

TEST(TimelineTabs, UnnestingClipClosesItsTab) {
    DockFixture fx;
    fx.addNestedSequence("ns1", "Sub One");
    fx.addNestedClipToMain("nested", "ns1", 0, 48);
    ASSERT_NE(fx.dock.openSequence("ns1", QString()), nullptr);
    // Unnesting acts on the sequence that owns the clip (the main timeline).
    fx.dock.switchToSequence("");

    EXPECT_TRUE(fx.dock.unnestClip("nested"));
    QApplication::processEvents();

    EXPECT_FALSE(fx.dock.hasSequence("ns1"));
    EXPECT_EQ(fx.dock.tabBar()->count(), 1);
    // The parent timeline now holds the inlined clips instead of the nested one.
    for (const auto& clip : fx.controller.timeline().sequence().videoTracks[0].clips()) {
        EXPECT_FALSE(clip.nestedSequenceId.has_value());
    }
}

TEST(TimelineTabs, MainTabCannotBeRemoved) {
    DockFixture fx;
    auto* bar = fx.dock.tabBar();
    ASSERT_NE(bar, nullptr);
    ASSERT_EQ(bar->count(), 1);

    // The main tab has no close button (Qt would otherwise add one because the
    // bar is closable for sub-sequence tabs).
    EXPECT_EQ(bar->tabButton(0, QTabBar::RightSide), nullptr);

    fx.dock.closeSequence("");
    fx.dock.unnestSequence("");
    QMetaObject::invokeMethod(bar, "tabCloseRequested", Qt::DirectConnection,
                              Q_ARG(int, 0));
    QApplication::processEvents();

    EXPECT_EQ(bar->count(), 1);
    EXPECT_EQ(fx.dock.activePanel(), fx.dock.mainPanel());
    EXPECT_EQ(fx.dock.activeSequenceId(), "");
}

TEST(TimelineTabs, CycleActionsMoveThroughTabs) {
    ensureApp();
    QTemporaryDir dir;
    TempSettings storage(dir);
    bl::ui::MainWindow window(nullptr, &storage.settings);
    window.setPromptOnCloseEnabled(false);
    window.controller()->newProject(QStringLiteral("Cycle"));

    ASSERT_TRUE(window.controller()->addNestedSequence(
        makeSequence("ns1", "Sub One")));
    ASSERT_TRUE(window.controller()->addNestedSequence(
        makeSequence("ns2", "Sub Two")));
    auto* dock = window.findChild<bl::ui::TimelineDock*>();
    ASSERT_NE(dock, nullptr);
    ASSERT_NE(dock->openSequence("ns1", QString()), nullptr);
    ASSERT_NE(dock->openSequence("ns2", QString()), nullptr);
    dock->switchToSequence("");

    auto* next = window.findChild<QAction*>(
        QStringLiteral("actionNextTimelineTab"));
    auto* previous = window.findChild<QAction*>(
        QStringLiteral("actionPreviousTimelineTab"));
    ASSERT_NE(next, nullptr);
    ASSERT_NE(previous, nullptr);
    EXPECT_EQ(next->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_Tab));
    EXPECT_EQ(previous->shortcut(),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab));

    next->trigger();
    EXPECT_EQ(dock->activeSequenceId(), "ns1");
    next->trigger();
    EXPECT_EQ(dock->activeSequenceId(), "ns2");
    next->trigger(); // wraps to the main tab
    EXPECT_EQ(dock->activeSequenceId(), "");

    previous->trigger(); // wraps backwards to the last sub-sequence
    EXPECT_EQ(dock->activeSequenceId(), "ns2");
    previous->trigger();
    EXPECT_EQ(dock->activeSequenceId(), "ns1");
}

TEST(TimelineTabs, CycleActionsIgnoreFocusedTextEditor) {
    ensureApp();
    QTemporaryDir dir;
    TempSettings storage(dir);
    bl::ui::MainWindow window(nullptr, &storage.settings);
    window.setPromptOnCloseEnabled(false);
    window.controller()->newProject(QStringLiteral("Cycle"));
    ASSERT_TRUE(window.controller()->addNestedSequence(
        makeSequence("ns1", "Sub One")));
    auto* dock = window.findChild<bl::ui::TimelineDock*>();
    ASSERT_NE(dock, nullptr);
    ASSERT_NE(dock->openSequence("ns1", QString()), nullptr);
    dock->switchToSequence("");

    auto* editor = new QLineEdit(&window);
    editor->show();
    window.show();
    window.activateWindow();
    editor->setFocus();
    QApplication::processEvents();
    ASSERT_EQ(QApplication::focusWidget(), editor);

    auto* next = window.findChild<QAction*>(
        QStringLiteral("actionNextTimelineTab"));
    ASSERT_NE(next, nullptr);
    next->trigger();
    EXPECT_EQ(dock->activeSequenceId(), "");

    editor->clearFocus();
    QApplication::processEvents();
    next->trigger();
    EXPECT_EQ(dock->activeSequenceId(), "ns1");
}

TEST(TimelineTabs, BreadcrumbReturnsToParent) {
    DockFixture fx;
    fx.addNestedSequence("parent", "Parent Sequence");
    fx.addNestedSequence("child", "Child Sequence");
    // Parent references child, so the child tab's parent is the parent tab.
    {
        auto store = bl::loadNestedSequences(fx.controller.project().extensions);
        for (auto& ns : store) {
            if (ns.id == "parent") {
                ns.sequence.videoTracks[0].addClip(
                    makeNestedClip("nestedInParent", "child", 0, 24));
            }
        }
        bl::storeNestedSequences(fx.controller.project().extensions, store);
    }

    ASSERT_NE(fx.dock.openSequence("parent", QString()), nullptr);
    ASSERT_NE(fx.dock.openSequence("child", QString()), nullptr);
    fx.dock.switchToSequence("child");
    EXPECT_EQ(fx.dock.parentSequenceId("child"), "parent");

    auto* breadcrumb = fx.dock.findChild<QToolButton*>(
        QStringLiteral("sequenceBreadcrumb"));
    ASSERT_NE(breadcrumb, nullptr);
    EXPECT_TRUE(breadcrumb->isVisible());
    EXPECT_TRUE(breadcrumb->text().contains(QStringLiteral("Parent Sequence")));

    breadcrumb->click();
    EXPECT_EQ(fx.dock.activeSequenceId(), "parent");

    // The parent itself is nested in the main sequence, so the button stays
    // visible and returns to the main tab.
    EXPECT_TRUE(breadcrumb->isVisible());
    breadcrumb->click();
    EXPECT_EQ(fx.dock.activeSequenceId(), "");
    EXPECT_FALSE(breadcrumb->isVisible());
}

TEST(TimelineTabs, OpenTabsPersistAcrossProjectOpen) {
    ensureApp();
    QTemporaryDir projectDir;
    const QString projectPath =
        QDir(projectDir.path()).filePath(QStringLiteral("tabs.blproj"));
    {
        bl::ui::ProjectController seed;
        seed.newProject(QStringLiteral("Persisted"));
        ASSERT_TRUE(seed.addNestedSequence(makeSequence("ns1", "Sub One")));
        ASSERT_TRUE(seed.addNestedSequence(makeSequence("ns2", "Sub Two")));
        ASSERT_TRUE(seed.saveAs(projectPath).ok());
    }

    QTemporaryDir settingsDir;
    TempSettings storage(settingsDir);
    storage.settings.setValue(QStringLiteral("timeline/openSequencesProject"),
                              projectPath);
    storage.settings.setValue(QStringLiteral("timeline/openSequences"),
                              QStringList{QStringLiteral("ns1"),
                                          QStringLiteral("ns2"),
                                          QStringLiteral("stale")});
    storage.settings.setValue(QStringLiteral("timeline/activeSequence"),
                              QStringLiteral("ns2"));

    bl::ui::MainWindow window(nullptr, &storage.settings);
    window.setPromptOnCloseEnabled(false);
    ASSERT_TRUE(window.controller()->open(projectPath).ok());
    QApplication::processEvents();

    auto* dock = window.findChild<bl::ui::TimelineDock*>();
    ASSERT_NE(dock, nullptr);
    auto* bar = dock->tabBar();
    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar->count(), 3); // main + two restored tabs
    EXPECT_TRUE(dock->hasSequence("ns1"));
    EXPECT_TRUE(dock->hasSequence("ns2"));
    EXPECT_FALSE(dock->hasSequence("stale"));
    EXPECT_EQ(dock->activeSequenceId(), "ns2");

    // Closing a tab and persisting keeps the view state in sync.
    dock->closeSequence("ns2");
    window.persistLayout();
    EXPECT_EQ(storage.settings
                  .value(QStringLiteral("timeline/openSequences"))
                  .toStringList(),
              QStringList{QStringLiteral("ns1")});
    // Closing the active tab falls back to the neighbouring tab, which is
    // persisted as the new active sequence.
    EXPECT_EQ(storage.settings
                  .value(QStringLiteral("timeline/activeSequence"))
                  .toString(),
              QStringLiteral("ns1"));
}

TEST(TimelineTabs, PersistedTabsDoNotLeakIntoAnotherProject) {
    ensureApp();
    QTemporaryDir projectDir;
    const QString projectA =
        QDir(projectDir.path()).filePath(QStringLiteral("a.blproj"));
    const QString projectB =
        QDir(projectDir.path()).filePath(QStringLiteral("b.blproj"));
    {
        bl::ui::ProjectController seed;
        seed.newProject(QStringLiteral("A"));
        ASSERT_TRUE(seed.addNestedSequence(makeSequence("0", "A Sub")));
        ASSERT_TRUE(seed.saveAs(projectA).ok());
    }
    {
        bl::ui::ProjectController seed;
        seed.newProject(QStringLiteral("B"));
        ASSERT_TRUE(seed.saveAs(projectB).ok());
    }

    QTemporaryDir settingsDir;
    TempSettings storage(settingsDir);
    // Project-local ids collide across projects, so a tab set saved for A must
    // not be applied to B even when B has a sequence with the same id.
    storage.settings.setValue(QStringLiteral("timeline/openSequencesProject"),
                              projectA);
    storage.settings.setValue(QStringLiteral("timeline/openSequences"),
                              QStringList{QStringLiteral("0")});
    storage.settings.setValue(QStringLiteral("timeline/activeSequence"),
                              QStringLiteral("0"));

    bl::ui::MainWindow window(nullptr, &storage.settings);
    window.setPromptOnCloseEnabled(false);
    ASSERT_TRUE(window.controller()->open(projectB).ok());
    QApplication::processEvents();

    auto* dock = window.findChild<bl::ui::TimelineDock*>();
    ASSERT_NE(dock, nullptr);
    EXPECT_EQ(dock->tabBar()->count(), 1);
    EXPECT_EQ(dock->activeSequenceId(), "");
}

TEST(TimelineTabs, StalePersistedIdsAreIgnored) {
    ensureApp();
    QTemporaryDir projectDir;
    const QString projectPath =
        QDir(projectDir.path()).filePath(QStringLiteral("plain.blproj"));
    {
        bl::ui::ProjectController seed;
        seed.newProject(QStringLiteral("Plain"));
        ASSERT_TRUE(seed.saveAs(projectPath).ok());
    }

    QTemporaryDir settingsDir;
    TempSettings storage(settingsDir);
    storage.settings.setValue(QStringLiteral("timeline/openSequencesProject"),
                              projectPath);
    storage.settings.setValue(QStringLiteral("timeline/openSequences"),
                              QStringList{QStringLiteral("ghost")});
    storage.settings.setValue(QStringLiteral("timeline/activeSequence"),
                              QStringLiteral("ghost"));

    bl::ui::MainWindow window(nullptr, &storage.settings);
    window.setPromptOnCloseEnabled(false);
    ASSERT_TRUE(window.controller()->open(projectPath).ok());
    QApplication::processEvents();

    auto* dock = window.findChild<bl::ui::TimelineDock*>();
    ASSERT_NE(dock, nullptr);
    EXPECT_EQ(dock->tabBar()->count(), 1);
    EXPECT_EQ(dock->activeSequenceId(), "");
    EXPECT_FALSE(dock->hasSequence("ghost"));
}
