#include "panels/timeline_dock.hpp"
#include "panels/timeline_panel.hpp"
#include "app/project_controller.hpp"
#include "panels/timeline_tab_bar.hpp"

#include <QCloseEvent>
#include <QLayout>
#include <QMessageBox>

#include <atomic>
#include <bl_core/time.hpp>

namespace bl::ui {

TimelineDock::TimelineDock(ProjectController* controller, QWidget* parent)
    : QWidget(parent),
      tabBar_(new TimelineTabBar(this)),
      stacked_(new QStackedWidget(this)),
      activePanel_(nullptr),
      controller_(controller) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(tabBar_);
    layout->addWidget(stacked_);

    tabBar_->addSequenceTab("", tr("Timeline"));
    TimelinePanel* mainPanel = new TimelinePanel(controller_, this);
    mainPanel->setTimelineState(editState_);
    stacked_->addWidget(mainPanel);
    activePanel_ = mainPanel;

    connect(mainPanel, &TimelinePanel::playheadChanged, this,
            &TimelineDock::playheadChanged);
    connect(mainPanel, &TimelinePanel::selectionChanged, this,
            &TimelineDock::selectionChanged);
    connect(mainPanel, &TimelinePanel::timelineChanged, this,
            &TimelineDock::timelineChanged);
    connect(mainPanel, &TimelinePanel::activeTrackChanged, this,
            &TimelineDock::activeTrackChanged);
    connect(mainPanel, &TimelinePanel::laneOrderChanged, this,
            [this](timeline_geometry::LaneOrder order) {
                emit laneOrderChanged(order);
            });
    connect(mainPanel, &TimelinePanel::timelineStateChanged, this,
            &TimelineDock::timelineStateChanged);
    connect(mainPanel, &TimelinePanel::useProxiesChanged, this,
            &TimelineDock::useProxiesChanged);
    connect(mainPanel, &TimelinePanel::zoneChanged, this,
            &TimelineDock::zoneChanged);
    connect(mainPanel, &TimelinePanel::clipProxyOverrideChanged, this,
            &TimelineDock::clipProxyOverrideChanged);
    connect(mainPanel, &TimelinePanel::editTitleRequested, this,
            &TimelineDock::editTitleRequested);

    connect(tabBar_, &TimelineTabBar::closeSequenceRequested, this,
            [this](const std::string& sequenceId) {
                closeSequence(sequenceId);
            });
    connect(tabBar_, &QTabBar::currentChanged, this,
            &TimelineDock::onTabChanged);
    connect(tabBar_, &TimelineTabBar::tabDoubleClicked, this,
            [this](int index) {
                std::string seqId = tabBar_->sequenceIdForTab(index);
                if (!seqId.empty()) emit tabOpened(seqId);
            });
    connect(tabBar_, &TimelineTabBar::tabContextMenu, this,
            [this](const std::string& seqId) {
                openNestedSequence(seqId);
            });
}

TimelineDock::~TimelineDock() = default;

TimelinePanel* TimelineDock::openSequence(
    const std::string& sequenceId, const QString& displayName) {
    auto it = panels_.find(sequenceId);
    if (it != panels_.end()) {
        tabBar_->setCurrentIndex(tabBar_->tabIndexForSequence(sequenceId));
        return it->second;
    }

    TimelinePanel* panel = new TimelinePanel(controller_, this);
    panel->setTimelineState(editState_);

    int idx = tabBar_->addSequenceTab(sequenceId, displayName);
    stacked_->addWidget(panel);
    panels_[sequenceId] = panel;

    connect(panel, &TimelinePanel::playheadChanged, this,
            &TimelineDock::playheadChanged);
    connect(panel, &TimelinePanel::selectionChanged, this,
            &TimelineDock::selectionChanged);
    connect(panel, &TimelinePanel::timelineChanged, this,
            &TimelineDock::timelineChanged);
    connect(panel, &TimelinePanel::activeTrackChanged, this,
            &TimelineDock::activeTrackChanged);
    connect(panel, &TimelinePanel::laneOrderChanged, this,
            [this](timeline_geometry::LaneOrder order) {
                emit laneOrderChanged(order);
            });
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

    TimelinePanel* panel = it->second;
    panels_.erase(it);
    stacked_->removeWidget(panel);
    tabBar_->removeSequenceTab(sequenceId);
    panel->deleteLater();

    if (activePanel_ == panel) {
        if (!panels_.empty()) {
            int newIdx = stacked_->currentIndex();
            if (newIdx >= tabBar_->count()) newIdx = tabBar_->count() - 1;
            tabBar_->setCurrentIndex(newIdx);
        } else {
            tabBar_->setCurrentIndex(0);
        }
    }
}

bool TimelineDock::hasSequence(const std::string& sequenceId) const {
    return panels_.find(sequenceId) != panels_.end();
}

void TimelineDock::switchToSequence(const std::string& sequenceId) {
    if (sequenceId.empty()) {
        tabBar_->setCurrentIndex(0);
        return;
    }
    int idx = tabBar_->tabIndexForSequence(sequenceId);
    if (idx >= 0) tabBar_->setCurrentIndex(idx);
}

void TimelineDock::setPlayhead(const bl::Time& t) {
    if (activePanel_) activePanel_->setPlayhead(t);
}

void TimelineDock::setAllEditState(const TimelineState& state) {
    editState_ = state;
    for (auto& [id, panel] : panels_) {
        panel->setTimelineState(state);
    }
}

void TimelineDock::onDocumentChanged() {
    if (activePanel_) activePanel_->rebuildFromModel();
}

const bl::Sequence& TimelineDock::sequence() const {
    return activePanel_->sequence();
}

void TimelineDock::rebuildFromModel() {
    activePanel_->rebuildFromModel();
}

void TimelineDock::setWaveformResolver(bl::SourceMeterResolver resolver) {
    if (activePanel_) activePanel_->setWaveformResolver(std::move(resolver));
}

void TimelineDock::refreshWaveforms() {
    if (activePanel_) activePanel_->refreshWaveforms();
}

void TimelineDock::setThumbnailResolver(
    std::function<std::shared_ptr<const bl::ClipThumbnailStrip>(
        const bl::ClipThumbnailSpec&)> resolver) {
    if (activePanel_) activePanel_->setThumbnailResolver(std::move(resolver));
}

void TimelineDock::refreshThumbnails() {
    if (activePanel_) activePanel_->refreshThumbnails();
}

bool TimelineDock::hasZone() const { return activePanel_->hasZone(); }
bl::Time TimelineDock::zoneIn() const { return activePanel_->zoneIn(); }
bl::Time TimelineDock::zoneOut() const { return activePanel_->zoneOut(); }

void TimelineDock::setZoneIn(const bl::Time& t) { activePanel_->setZoneIn(t); }
void TimelineDock::setZoneOut(const bl::Time& t) { activePanel_->setZoneOut(t); }
void TimelineDock::clearZone() { activePanel_->clearZone(); }
bool TimelineDock::liftZone() { return activePanel_->liftZone(); }
bool TimelineDock::extractZone() { return activePanel_->extractZone(); }
bool TimelineDock::removeSpaceAtPlayhead() { return activePanel_->removeSpaceAtPlayhead(); }
bool TimelineDock::removeAllSpacesAfterPlayhead() { return activePanel_->removeAllSpacesAfterPlayhead(); }
bool TimelineDock::removeAllSpacesInSequenceAfterPlayhead() { return activePanel_->removeAllSpacesInSequenceAfterPlayhead(); }
bool TimelineDock::rippleTrimToPlayhead(bool leftEdge) { return activePanel_->rippleTrimToPlayhead(leftEdge); }

const TimelineState& TimelineDock::timelineState() const {
    return activePanel_->timelineState();
}

void TimelineDock::setTimelineState(const TimelineState& state) {
    activePanel_->setTimelineState(state);
}

bool TimelineDock::insertFromSource(const std::string& mediaId, bl::Time sourceIn,
                                     bl::Time sourceOut) {
    return activePanel_->insertFromSource(mediaId, sourceIn, sourceOut);
}

bool TimelineDock::overwriteFromSource(const std::string& mediaId, bl::Time sourceIn,
                                        bl::Time sourceOut) {
    return activePanel_->overwriteFromSource(mediaId, sourceIn, sourceOut);
}

bool TimelineDock::insertFromSourceAtZone(const std::string& mediaId, bl::Time sourceIn,
                                           bl::Time sourceOut) {
    return activePanel_->insertFromSourceAtZone(mediaId, sourceIn, sourceOut);
}

bool TimelineDock::overwriteFromSourceAtZone(const std::string& mediaId,
                                              bl::Time sourceIn, bl::Time sourceOut) {
    return activePanel_->overwriteFromSourceAtZone(mediaId, sourceIn, sourceOut);
}

int TimelineDock::importSubtitleCues(const std::vector<bl::SubtitleCue>& cues) {
    return activePanel_->importSubtitleCues(cues);
}

bool TimelineDock::selectedClipRange(bl::Time& in, bl::Time& out) const {
    return activePanel_->selectedClipRange(in, out);
}

QSet<bl::ClipId> TimelineDock::selection() const {
    return activePanel_->selection();
}

void TimelineDock::setSelection(const QSet<bl::ClipId>& ids) {
    activePanel_->setSelection(ids);
}

int TimelineDock::copySelection() { return activePanel_->copySelection(); }
int TimelineDock::cutSelection() { return activePanel_->cutSelection(); }
int TimelineDock::pasteAtPlayhead() { return activePanel_->pasteAtPlayhead(); }
int TimelineDock::pasteAt(const bl::Time& at) { return activePanel_->pasteAt(at); }

bool TimelineDock::addMarkerAt(const bl::Time& at, const QString& label) {
    return activePanel_->addMarkerAt(at, label);
}

bool TimelineDock::gotoNextMarker() { return activePanel_->gotoNextMarker(); }
bool TimelineDock::gotoPreviousMarker() { return activePanel_->gotoPreviousMarker(); }

void TimelineDock::fitZoomToViewport() { activePanel_->fitZoomToViewport(); }

void TimelineDock::addMediaToTimeline(const std::string& mediaId,
                                       std::optional<bl::Duration> durationOverride) {
    activePanel_->addMediaToTimeline(mediaId, durationOverride);
}

void TimelineDock::showSelection(const QSet<bl::ClipId>& ids) {
    activePanel_->setSelection(ids);
}

void TimelineDock::setPlaybackActive(bool active) {
    activePanel_->setPlaybackActive(active);
}

void TimelineDock::setEditMode(TimelineState::EditMode mode) {
    activePanel_->setEditMode(mode);
}

TimelineState::EditMode TimelineDock::editMode() const {
    return activePanel_->timelineState().editMode;
}

bl::Time TimelineDock::playhead() const {
    return activePanel_->playhead();
}

std::string TimelineDock::mediaItemIdForClip(const bl::ClipId& id) const {
    return activePanel_->mediaItemIdForClip(id);
}

void TimelineDock::setUseProxies(bool use) { activePanel_->setUseProxies(use); }

void TimelineDock::setClipProxyOverride(const bl::ClipId& id,
                                         std::optional<bool> useProxy) {
    activePanel_->setClipProxyOverride(id, useProxy);
}

nlohmann::json TimelineDock::clipProxyOverridesToJson() const {
    return activePanel_->clipProxyOverridesToJson();
}

void TimelineDock::restoreClipProxyOverridesFromJson(const nlohmann::json& j) {
    activePanel_->restoreClipProxyOverridesFromJson(j);
}

int TimelineDock::activeTrack() const { return activePanel_->activeTrack(); }
void TimelineDock::setActiveTrack(int flat) { activePanel_->setActiveTrack(flat); }
void TimelineDock::collapseAllTracks() { activePanel_->collapseAllTracks(); }
void TimelineDock::expandAllTracks() { activePanel_->expandAllTracks(); }
void TimelineDock::resetActiveTrackHeight() { activePanel_->resetActiveTrackHeight(); }
int TimelineDock::expandSelectionToFillGaps() {
    return activePanel_->expandSelectionToFillGaps();
}
int TimelineDock::setSelectionDuration(const bl::Duration& dur) {
    return activePanel_->setSelectionDuration(dur);
}

timeline_geometry::LaneOrder TimelineDock::laneOrder() const {
    return activePanel_->laneOrder();
}

void TimelineDock::setLaneOrder(timeline_geometry::LaneOrder order) {
    activePanel_->setLaneOrder(order);
}

// --- Nested sequence authoring -------------------------------------------

std::string TimelineDock::nestSelectedClips(const QString& name) {
    if (!activePanel_ || !controller_) return {};
    const auto& seq = activePanel_->sequence();
    QSet<bl::ClipId> sel = activePanel_->selection();
    std::vector<bl::ClipId> ids(sel.begin(), sel.end());
    if (ids.empty()) return {};
    static std::atomic<uint64_t> nsSeq{0};
    auto nsId = std::to_string(nsSeq.fetch_add(1));
    auto ns = bl::nestSelectedClips(const_cast<bl::Sequence&>(seq), ids, nsId,
                                     name.toStdString());
    if (!ns) return {};
    auto& ext = controller_->project().extensions;
    auto existing = bl::loadNestedSequences(ext);
    auto it = std::find_if(existing.begin(), existing.end(),
                             [&](const auto& e) { return e.id == nsId; });
    if (it != existing.end()) existing.erase(it);
    existing.push_back(*ns);
    bl::storeNestedSequences(ext, existing);
    return nsId;
}

bool TimelineDock::unnestClip(const bl::ClipId& id) {
    if (!activePanel_ || !controller_) return false;
    auto& seq = const_cast<bl::Sequence&>(activePanel_->sequence());
    auto ext = bl::loadNestedSequences(controller_->project().extensions);
    bool ok = bl::unnestClip(seq, id, ext);
    return ok;
}

void TimelineDock::openNestedSequence(const std::string& sequenceId) {
    if (sequenceId.empty() || hasSequence(sequenceId)) return;
    auto ext = bl::loadNestedSequences(controller_->project().extensions);
    const bl::NestedSequence* ns = nullptr;
    for (const auto& s : ext) {
        if (s.id == sequenceId) { ns = &s; break; }
    }
    if (!ns) return;
    TimelinePanel* panel = new TimelinePanel(controller_, this);
    int idx = tabBar_->addSequenceTab(sequenceId,
        QString::fromStdString(ns->sequence.name.empty() ? "Sub-sequence" : ns->sequence.name));
    stacked_->addWidget(panel);
    panels_[sequenceId] = panel;

    controller_->timeline() = bl::Timeline(ns->sequence);
    panel->rebuildFromModel();

    connect(panel, &TimelinePanel::playheadChanged, this,
            &TimelineDock::playheadChanged);
    connect(panel, &TimelinePanel::selectionChanged, this,
            &TimelineDock::selectionChanged);
    connect(panel, &TimelinePanel::timelineChanged, this,
            &TimelineDock::timelineChanged);
    connect(panel, &TimelinePanel::activeTrackChanged, this,
            &TimelineDock::activeTrackChanged);
    connect(panel, &TimelinePanel::laneOrderChanged, this,
            [this](timeline_geometry::LaneOrder order) {
                emit laneOrderChanged(order);
            });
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

    tabBar_->setCurrentIndex(idx);
    setActivePanel(panel);
    emit tabOpened(sequenceId);
}

std::vector<NestedSequence> TimelineDock::nestedSequences() const {
    if (!controller_) return {};
    return bl::loadNestedSequences(controller_->project().extensions);
}

void TimelineDock::setMainTimeline(const bl::Timeline& timeline) {
    if (controller_ && stacked_->count() > 0 && stacked_->widget(0)->metaObject()->className() == QLatin1String("QWidget")) {
        QWidget* placeholder = stacked_->widget(0);
        TimelinePanel* panel = new TimelinePanel(controller_, this);
        panel->setTimelineState(editState_);
        controller_->timeline() = timeline;
        panel->rebuildFromModel();
        stacked_->removeWidget(placeholder);
        stacked_->addWidget(panel);
        delete placeholder;
        setActivePanel(panel);
        tabBar_->setCurrentIndex(0);
    }
}

void TimelineDock::setActivePanel(TimelinePanel* panel) {
    activePanel_ = panel;
}

void TimelineDock::onTabCloseRequested(const std::string& sequenceId) {
    closeSequence(sequenceId);
}

void TimelineDock::onTabChanged(int index) {
    if (index >= 0 && index < stacked_->count()) {
        QWidget* w = stacked_->widget(index);
        if (auto* panel = qobject_cast<TimelinePanel*>(w)) {
            activePanel_ = panel;
        }
    }
    emit tabChanged();
}

} // namespace bl::ui
