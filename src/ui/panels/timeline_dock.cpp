#include "panels/timeline_dock.hpp"
#include "panels/timeline_panel.hpp"
#include "app/project_controller.hpp"
#include "panels/timeline_tab_bar.hpp"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLayout>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QToolButton>

#include <algorithm>
#include <atomic>
#include <bl_core/time.hpp>

namespace bl::ui {

namespace {

// Finds `clipId` anywhere in `sequence` (video or audio tracks).
const bl::Clip* findClipInSequence(const bl::Sequence& sequence,
                                   const bl::ClipId& clipId) {
    for (const auto& track : sequence.videoTracks) {
        const auto index = track.findClipById(clipId);
        if (index) return &track.clips()[*index];
    }
    for (const auto& track : sequence.audioTracks) {
        const auto index = track.findClipById(clipId);
        if (index) return &track.clips()[*index];
    }
    return nullptr;
}

bool sequenceReferences(const bl::Sequence& sequence,
                        const std::string& nestedId) {
    const auto references = [&nestedId](const auto& tracks) {
        for (const auto& track : tracks) {
            for (const auto& clip : track.clips()) {
                if (clip.nestedSequenceId && *clip.nestedSequenceId == nestedId) {
                    return true;
                }
            }
        }
        return false;
    };
    return references(sequence.videoTracks) ||
           references(sequence.audioTracks);
}

} // namespace

TimelineDock::TimelineDock(ProjectController* controller, QWidget* parent)
    : QWidget(parent),
      tabBar_(new TimelineTabBar(this)),
      stacked_(new QStackedWidget(this)),
      activePanel_(nullptr),
      controller_(controller) {
    tabBar_->setObjectName(QStringLiteral("timelineTabBar"));

    breadcrumb_ = new QToolButton(this);
    breadcrumb_->setObjectName(QStringLiteral("sequenceBreadcrumb"));
    breadcrumb_->setAutoRaise(true);
    breadcrumb_->setVisible(false);
    breadcrumb_->setToolTip(tr("Back to the parent sequence"));
    breadcrumb_->setAccessibleName(tr("Back to parent sequence"));
    connect(breadcrumb_, &QToolButton::clicked, this,
            &TimelineDock::returnToParent);

    auto* tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(0, 0, 0, 0);
    tabRow->setSpacing(4);
    tabRow->addWidget(breadcrumb_);
    tabRow->addWidget(tabBar_, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(tabRow);
    layout->addWidget(stacked_);

    tabBar_->addSequenceTab("", tr("Timeline"));
    mainPanel_ = new TimelinePanel(controller_, this);
    mainPanel_->setTimelineState(editState_);
    stacked_->addWidget(mainPanel_);
    activePanel_ = mainPanel_;
    activeSequenceId_.clear();
    connectPanel(mainPanel_);

    connect(tabBar_, &TimelineTabBar::closeSequenceRequested, this,
            [this](const std::string& sequenceId) {
                closeSequence(sequenceId);
            });
    connect(tabBar_, &TimelineTabBar::unnestSequenceRequested, this,
            &TimelineDock::unnestSequence);
    connect(tabBar_, &QTabBar::currentChanged, this,
            &TimelineDock::onTabChanged);
    connect(tabBar_, &TimelineTabBar::tabDoubleClicked, this,
            [this](int index) {
                const std::string seqId = tabBar_->sequenceIdForTab(index);
                if (!seqId.empty()) openNestedSequence(seqId);
            });
}

TimelineDock::~TimelineDock() = default;

void TimelineDock::connectPanel(TimelinePanel* panel) {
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
    connect(panel, &TimelinePanel::openNestedSequenceRequested, this,
            &TimelineDock::openNestedSequence);
}

void TimelineDock::persistSequenceToStore(const std::string& sequenceId) {
    if (sequenceId.empty() || !controller_) return;
    auto it = panels_.find(sequenceId);
    if (it == panels_.end() || !it->second) return;

    auto store = bl::loadNestedSequences(controller_->project().extensions);
    bool found = false;
    for (auto& ns : store) {
        if (ns.id == sequenceId) {
            ns.sequence = it->second->sequence();
            found = true;
            break;
        }
    }
    if (found) {
        bl::storeNestedSequences(controller_->project().extensions, store);
    }
}

TimelinePanel* TimelineDock::openSequence(const std::string& sequenceId,
                                          const QString& displayName) {
    (void)displayName;
    if (sequenceId.empty() || !hasSequence(sequenceId)) {
        if (!sequenceId.empty()) openNestedSequence(sequenceId);
        if (hasSequence(sequenceId)) return panels_[sequenceId];
        switchToSequence(std::string());
        return mainPanel_;
    }
    switchToSequence(sequenceId);
    return panels_[sequenceId];
}

void TimelineDock::openNestedSequence(const std::string& sequenceId) {
    if (sequenceId.empty()) return;
    if (hasSequence(sequenceId)) {
        switchToSequence(sequenceId);
        return;
    }
    auto ext = bl::loadNestedSequences(controller_->project().extensions);
    const bl::NestedSequence* ns = nullptr;
    for (const auto& s : ext) {
        if (s.id == sequenceId) {
            ns = &s;
            break;
        }
    }
    if (!ns) return;

    TimelinePanel* panel = new TimelinePanel(controller_, this);
    panel->setTimelineState(editState_);
    // The panel owns its own Timeline copy: the project timeline is never
    // replaced while a sub-sequence tab is active.
    panel->bindSequence(ns->sequence);

    int idx = tabBar_->addSequenceTab(
        sequenceId,
        QString::fromStdString(ns->sequence.name.empty() ? "Sub-sequence"
                                                        : ns->sequence.name));
    stacked_->addWidget(panel);
    panels_[sequenceId] = panel;
    connectPanel(panel);
    connect(panel, &TimelinePanel::timelineChanged, this,
            [this, sequenceId] { persistSequenceToStore(sequenceId); });

    tabBar_->setCurrentIndex(idx);
    if (activeSequenceId_ != sequenceId) onTabChanged(idx);
    emit tabOpened(sequenceId);
}

void TimelineDock::closeSequence(const std::string& sequenceId) {
    closeSequenceInternal(sequenceId, true);
}

void TimelineDock::closeSequenceInternal(const std::string& sequenceId,
                                         bool persist) {
    if (sequenceId.empty()) return;
    auto it = panels_.find(sequenceId);
    if (it == panels_.end()) return;

    TimelinePanel* panel = it->second;
    const bool wasActive = activeSequenceId_ == sequenceId;
    const int removedIndex = tabBar_->tabIndexForSequence(sequenceId);
    if (wasActive && persist) persistSequenceToStore(sequenceId);

    if (std::unique_ptr<bl::Timeline> retired = panel->takeBoundTimeline()) {
        retired_.push_back(std::move(retired));
    }
    panels_.erase(it);
    stacked_->removeWidget(panel);

    {
        const QSignalBlocker blocker(tabBar_);
        tabBar_->removeSequenceTab(sequenceId);
        if (wasActive) {
            const int next =
                std::clamp(removedIndex, 0, tabBar_->count() - 1);
            tabBar_->setCurrentIndex(next);
        }
    }
    panel->deleteLater();

    if (wasActive) {
        // Switch away from the removed sequence even when QTabBar did not emit
        // (the fallback index can equal the old current index after removal).
        onTabChanged(tabBar_->currentIndex());
    }
}

bool TimelineDock::hasSequence(const std::string& sequenceId) const {
    return panels_.find(sequenceId) != panels_.end();
}

TimelinePanel* TimelineDock::panelForSequence(
    const std::string& sequenceId) const {
    if (sequenceId.empty()) return mainPanel_;
    auto it = panels_.find(sequenceId);
    return it == panels_.end() ? nullptr : it->second;
}

QStringList TimelineDock::openSequenceIds() const {
    QStringList ids;
    for (int i = 1; i < tabBar_->count(); ++i) {
        const std::string id = tabBar_->sequenceIdForTab(i);
        if (!id.empty()) ids.append(QString::fromStdString(id));
    }
    return ids;
}

void TimelineDock::switchToSequence(const std::string& sequenceId) {
    const int idx = sequenceId.empty()
                        ? 0
                        : tabBar_->tabIndexForSequence(sequenceId);
    if (idx < 0) return;
    if (tabBar_->currentIndex() == idx) {
        onTabChanged(idx);
    } else {
        tabBar_->setCurrentIndex(idx);
    }
}

void TimelineDock::cycleTab(int delta) {
    const int count = tabBar_->count();
    if (count <= 1) return;
    int idx = (tabBar_->currentIndex() + delta) % count;
    if (idx < 0) idx += count;
    tabBar_->setCurrentIndex(idx);
}

void TimelineDock::unnestSequence(const std::string& sequenceId) {
    closeSequence(sequenceId);
}

std::string TimelineDock::parentSequenceId(
    const std::string& sequenceId) const {
    if (sequenceId.empty() || !controller_) return {};
    // A sequence nested directly in the main timeline has the main sequence as
    // its parent.
    if (sequenceReferences(controller_->timeline().sequence(), sequenceId)) {
        return {};
    }
    const auto store = bl::loadNestedSequences(controller_->project().extensions);
    for (const auto& ns : store) {
        if (ns.id == sequenceId) continue;
        if (sequenceReferences(ns.sequence, sequenceId)) return ns.id;
    }
    return {};
}

void TimelineDock::returnToParent() {
    if (activeSequenceId_.empty()) return;
    const std::string parent = parentSequenceId(activeSequenceId_);
    if (parent.empty()) {
        switchToSequence(std::string());
        return;
    }
    if (!hasSequence(parent)) openNestedSequence(parent);
    switchToSequence(parent);
}

void TimelineDock::closeAllSequences() {
    const QStringList ids = openSequenceIds();
    for (const QString& id : ids) closeSequence(id.toStdString());
    switchToSequence(std::string());
}

void TimelineDock::restoreSequences(const QStringList& sequenceIds,
                                    const QString& activeId) {
    if (!controller_) return;
    // The project document may just have been replaced; do not mirror the old
    // tabs back into the new store on the way out.
    const QStringList ids = openSequenceIds();
    for (const QString& id : ids) {
        closeSequenceInternal(id.toStdString(), false);
    }
    switchToSequence(std::string());

    const auto store = bl::loadNestedSequences(controller_->project().extensions);
    const auto exists = [&store](const std::string& id) {
        return std::any_of(store.begin(), store.end(),
                           [&id](const bl::NestedSequence& ns) {
                               return ns.id == id;
                           });
    };

    for (const QString& id : sequenceIds) {
        const std::string sequenceId = id.toStdString();
        if (sequenceId.empty() || hasSequence(sequenceId)) continue;
        if (!exists(sequenceId)) continue; // stale id: ignore
        openNestedSequence(sequenceId);
    }

    const std::string active = activeId.toStdString();
    if (!active.empty() && hasSequence(active)) {
        switchToSequence(active);
    } else {
        switchToSequence(std::string());
    }
}

void TimelineDock::updateBreadcrumb() {
    if (!breadcrumb_) return;
    if (activeSequenceId_.empty()) {
        breadcrumb_->setVisible(false);
        return;
    }

    const std::string parent = parentSequenceId(activeSequenceId_);
    QString label = tr("Timeline");
    if (!parent.empty()) {
        label = tr("Sub-sequence");
        const auto store =
            controller_ ? bl::loadNestedSequences(controller_->project().extensions)
                        : std::vector<bl::NestedSequence>{};
        for (const auto& ns : store) {
            if (ns.id == parent) {
                if (!ns.sequence.name.empty()) {
                    label = QString::fromStdString(ns.sequence.name);
                }
                break;
            }
        }
    }
    breadcrumb_->setText(QStringLiteral("\u2190 %1").arg(label));
    breadcrumb_->setToolTip(tr("Back to parent sequence (%1)").arg(label));
    breadcrumb_->setVisible(true);
}

void TimelineDock::setPlayhead(const bl::Time& t) {
    if (activePanel_) activePanel_->setPlayhead(t);
}

void TimelineDock::setAllEditState(const TimelineState& state) {
    editState_ = state;
    for (auto& [id, panel] : panels_)
        panel->setTimelineState(state);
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
    persistSequenceToStore(activeSequenceId_);
    return nsId;
}

bool TimelineDock::unnestClip(const bl::ClipId& id) {
    if (!activePanel_ || !controller_) return false;
    auto& seq = const_cast<bl::Sequence&>(activePanel_->sequence());
    // Remember which sub-sequence the clip referenced so its tab can be
    // closed once the clip no longer exists (the tab is just an editor view).
    std::string nestedId;
    if (const bl::Clip* clip = findClipInSequence(seq, id)) {
        if (clip->nestedSequenceId) nestedId = *clip->nestedSequenceId;
    }
    auto ext = bl::loadNestedSequences(controller_->project().extensions);
    bool ok = bl::unnestClip(seq, id, ext);
    if (ok) {
        persistSequenceToStore(activeSequenceId_);
        if (!nestedId.empty()) closeSequence(nestedId);
    }
    return ok;
}

std::vector<NestedSequence> TimelineDock::nestedSequences() const {
    if (!controller_) return {};
    return bl::loadNestedSequences(controller_->project().extensions);
}

void TimelineDock::setMainTimeline(const bl::Timeline& timeline) {
    if (!controller_) return;
    controller_->timeline() = timeline;
    if (mainPanel_) mainPanel_->rebuildFromModel();
}

void TimelineDock::onTabChanged(int index) {
    const std::string sequenceId = tabBar_->sequenceIdForTab(index);
    if (TimelinePanel* panel = panelForSequence(sequenceId)) {
        activePanel_ = panel;
        activeSequenceId_ = sequenceId;
        if (stacked_->indexOf(panel) >= 0) {
            stacked_->setCurrentWidget(panel);
        }
        updateBreadcrumb();
    }
    emit tabChanged();
}

} // namespace bl::ui
