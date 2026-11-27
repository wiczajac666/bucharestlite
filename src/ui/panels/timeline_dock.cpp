#include "panels/timeline_dock.hpp"

#include "panels/timeline_panel.hpp"

#include <QCloseEvent>
#include <QLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QStackedWidget>
#include <QToolButton>

#include <bl_core/time.hpp>

namespace bl::ui {

// ---------------------------------------------------------------------------
// TimelineTabBar
// ---------------------------------------------------------------------------

TimelineDock::TimelineTabBar::TimelineTabBar(QWidget* parent)
    : QTabBar(parent) {
    setMovable(true);
    setTabsClosable(true);
    setDrawBase(false);
}

int TimelineDock::TimelineTabBar::addSequenceTab(
    const std::string& sequenceId, const QString& displayName) {
    int idx = count();
    insertTab(idx, displayName);
    if (!sequenceId.empty()) {
        setTabIcon(idx, QIcon::fromTheme("folder"));
    }
    if (idx > 0) {
        setTabButton(idx, QTabBar::RightSide, nullptr);
        auto* btn = new QToolButton(this);
        btn->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
        btn->setObjectName(QStringLiteral("closeSeqBtn"));
        setTabButton(idx, QTabBar::RightSide, btn);
    }
    sequenceIds_.push_back(sequenceId);
    return idx;
}

void TimelineDock::TimelineTabBar::removeSequenceTab(
    const std::string& sequenceId) {
    for (int i = sequenceIds_.size() - 1; i >= 0; --i) {
        if (sequenceIds_[i] == sequenceId) {
            removeTab(i);
            sequenceIds_.erase(sequenceIds_.begin() + i);
            return;
        }
    }
}

std::string TimelineDock::TimelineTabBar::sequenceIdForTab(
    int index) const {
    if (index < 0 || index >= static_cast<int>(sequenceIds_.size())) return {};
    return sequenceIds_[static_cast<size_t>(index)];
}

int TimelineDock::TimelineTabBar::tabIndexForSequence(
    const std::string& sequenceId) const {
    for (size_t i = 0; i < sequenceIds_.size(); ++i) {
        if (sequenceIds_[i] == sequenceId) return static_cast<int>(i);
    }
    return -1;
}

void TimelineDock::TimelineTabBar::mouseDoubleClickEvent(QMouseEvent* event) {
    QTabBar::mouseDoubleClickEvent(event);
    int idx = tabAt(event->pos());
    if (idx >= 0) {
        setCurrentIndex(idx);
    }
}

// ---------------------------------------------------------------------------
// TimelineDock
// ---------------------------------------------------------------------------

TimelineDock::TimelineDock(QWidget* parent)
    : QWidget(parent),
      tabBar_(new TimelineTabBar(this)),
      stacked_(new QStackedWidget(this)),
      activePanel_(nullptr) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(tabBar_);
    layout->addWidget(stacked_);

    // Main tab always at index 0.
    tabBar_->addSequenceTab("", tr("Timeline"));
    stacked_->addWidget(new QWidget(stacked_)); // placeholder, replaced later

    connect(tabBar_, &QTabBar::currentChanged, this,
            &TimelineDock::onTabChanged);
    connect(tabBar_, &TimelineTabBar::closeSequenceRequested, this,
            &TimelineDock::onTabCloseRequested);
}

TimelineDock::~TimelineDock() = default;

TimelinePanel* TimelineDock::openSequence(
    const std::string& sequenceId, const QString& displayName) {
    // Return existing panel if already open.
    auto it = panels_.find(sequenceId);
    if (it != panels_.end()) {
        tabBar_->setCurrentIndex(it->second);
        return it->second;
    }

    // Create panel.
    TimelinePanel* panel = new TimelinePanel(controller_, this);
    panel->setTimelineState(editState_);

    int idx = tabBar_->addSequenceTab(sequenceId, displayName);
    stacked_->addWidget(panel);
    panels_[sequenceId] = idx;

    // Wire panel signals through the dock.
    connect(panel, &TimelinePanel::playheadChanged, this,
            &TimelineDock::playheadChanged);
    connect(panel, &TimelinePanel::selectionChanged, this,
            &TimelineDock::selectionChanged);
    connect(panel, &TimelinePanel::timelineChanged, this,
            &TimelineDock::timelineChanged);
    connect(panel, &TimelinePanel::activeTrackChanged, this,
            &TimelineDock::activeTrackChanged);
    connect(panel, &TimelinePanel::laneOrderChanged, this,
            &TimelineDock::laneOrderChanged);
    connect(panel, &TimelinePanel::timelineStateChanged, this,
            &TimelineDock::timelineStateChanged);
    connect(panel, &TimelinePanel::useProxiesChanged, this,
            &TimelineDock::useProxiesChanged);
    connect(panel, &TimelinePanel::zoneChanged, this,
            &TimelineDock::zoneChanged);
    connect(panel, &TimelinePanel::clipProxyOverrideChanged, this,
            &TimelineDock::clipProxyOverrideChanged);
    connect(panel, &TimelinePanel::editTitleRequested, this,
            &TimelineDock::editTitleRequested);

    setActivePanel(panel);
    tabBar_->setCurrentIndex(idx);
    emit tabOpened(sequenceId);
    return panel;
}

void TimelineDock::closeSequence(const std::string& sequenceId) {
    auto it = panels_.find(sequenceId);
    if (it == panels_.end()) return;

    int idx = it->second;
    TimelinePanel* panel = stacked_->widget(idx);
    panels_.erase(it);
    stacked_->removeWidget(panel);
    tabBar_->removeSequenceTab(sequenceId);
    panel->deleteLater();

    // If we closed the active panel, switch to another tab.
    if (activePanel_ == panel) {
        if (!panels_.empty()) {
            // Switch to first remaining tab.
            int newIdx = stacked_->currentIndex();
            if (newIdx >= tabBar_->count()) newIdx = tabBar_->count() - 1;
            tabBar_->setCurrentIndex(newIdx);
        } else {
            // Only the main tab remains, or nothing (shouldn't happen).
            tabBar_->setCurrentIndex(0);
        }
    }
}

bool TimelineDock::hasSequence(const std::string& sequenceId) const {
    return panels_.find(sequenceId) != panels_.end();
}

void TimelineDock::switchToSequence(const std::string& sequenceId) {
    if (sequenceId.empty()) {
        tabBar_->setCurrentIndex(0); // main tab
        return;
    }
    int idx = tabBar_->tabIndexForSequence(sequenceId);
    if (idx >= 0) {
        tabBar_->setCurrentIndex(idx);
    }
}

void TimelineDock::setPlayhead(const bl::Time& t) {
    if (activePanel_) {
        activePanel_->setPlayhead(t);
    }
}

void TimelineDock::setAllEditState(const TimelineState& state) {
    editState_ = state;
    for (auto& [id, panel] : panels_) {
        panel->setTimelineState(state);
    }
}

void TimelineDock::onDocumentChanged() {
    // The main panel's document is updated by MainWindow; sub-sequences get
    // their own snapshots when opened.
}

void TimelineDock::setActivePanel(TimelinePanel* panel) {
    activePanel_ = panel;
}

void TimelineDock::onTabCloseRequested(int index) {
    std::string seqId = tabBar_->sequenceIdForTab(index);
    if (!seqId.empty()) {
        closeSequence(seqId);
    }
}

void TimelineDock::onTabChanged(int index) {
    // Update activePanel_ to the widget at this index.
    if (index >= 0 && index < stacked_->count()) {
        QWidget* w = stacked_->widget(index);
        if (auto* panel = qobject_cast<TimelinePanel*>(w)) {
            activePanel_ = panel;
        }
    }
    emit tabChanged();
}

} // namespace bl::ui
