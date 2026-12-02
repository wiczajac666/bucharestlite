#pragma once

#include <bl_timeline/nested_sequence.hpp>
#include <bl_timeline/timeline.hpp>

#include "panels/timeline_items.hpp"
#include "panels/timeline_panel.hpp"

#include <QSet>
#include <QStackedWidget>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bl {
struct ClipThumbnailSpec;
struct ClipThumbnailStrip;
struct Duration;
struct Sequence;
struct SubtitleCue;
struct Time;
} // namespace bl

class QToolButton;

namespace bl::ui {
class ProjectController;
class TimelinePanel;
class TimelineTabBar;

// ---------------------------------------------------------------------------
// TimelineDock: a tabbed container holding the main timeline + zero or more
// sub-sequence TimelinePanels.
// ---------------------------------------------------------------------------
class TimelineDock : public QWidget {
    Q_OBJECT
public:
    explicit TimelineDock(ProjectController* controller, QWidget* parent = nullptr);
    ~TimelineDock() override;

    TimelinePanel* activePanel() const { return activePanel_; }

    const bl::Sequence& sequence() const;
    void rebuildFromModel();
    void setWaveformResolver(bl::SourceMeterResolver resolver);
    void refreshWaveforms();
    void setThumbnailResolver(
        std::function<std::shared_ptr<const bl::ClipThumbnailStrip>(
            const bl::ClipThumbnailSpec&)> resolver);
    void refreshThumbnails();
    bool hasZone() const;
    bl::Time zoneIn() const;
    bl::Time zoneOut() const;
    void setZoneIn(const bl::Time& t);
    void setZoneOut(const bl::Time& t);
    void clearZone();
    bool liftZone();
    bool extractZone();
    bool removeSpaceAtPlayhead();
    bool removeAllSpacesAfterPlayhead();
    bool removeAllSpacesInSequenceAfterPlayhead();
    bool rippleTrimToPlayhead(bool leftEdge);
    const TimelineState& timelineState() const;
    void setTimelineState(const TimelineState& state);
    bool insertFromSource(const std::string& mediaId, bl::Time sourceIn,
                          bl::Time sourceOut);
    bool overwriteFromSource(const std::string& mediaId, bl::Time sourceIn,
                             bl::Time sourceOut);
    bool insertFromSourceAtZone(const std::string& mediaId, bl::Time sourceIn,
                                bl::Time sourceOut);
    bool overwriteFromSourceAtZone(const std::string& mediaId,
                                   bl::Time sourceIn, bl::Time sourceOut);
    int importSubtitleCues(const std::vector<bl::SubtitleCue>& cues);
    bool selectedClipRange(bl::Time& in, bl::Time& out) const;
    QSet<std::string> selection() const;
    void setSelection(const QSet<std::string>& ids);
    int copySelection();
    int cutSelection();
    int pasteAtPlayhead();
    int pasteAt(const bl::Time& at);
    bool addMarkerAt(const bl::Time& at, const QString& label);
    bool gotoNextMarker();
    bool gotoPreviousMarker();
    void setPlayhead(const bl::Time& t);
    void fitZoomToViewport();
    void addMediaToTimeline(const std::string& mediaId,
                            std::optional<bl::Duration> durationOverride = std::nullopt);
    void showSelection(const QSet<std::string>& ids);
    void setPlaybackActive(bool active);
    void setEditMode(TimelineState::EditMode mode);
    TimelineState::EditMode editMode() const;
    bl::Time playhead() const;
    std::string mediaItemIdForClip(const std::string& id) const;
    void setUseProxies(bool use);
    void setClipProxyOverride(const std::string& id,
                              std::optional<bool> useProxy);
    nlohmann::json clipProxyOverridesToJson() const;
    void restoreClipProxyOverridesFromJson(const nlohmann::json& j);
    int activeTrack() const;
    void setActiveTrack(int flat);
    void collapseAllTracks();
    void expandAllTracks();
    void resetActiveTrackHeight();
    int expandSelectionToFillGaps();
    int setSelectionDuration(const bl::Duration& dur);

    timeline_geometry::LaneOrder laneOrder() const;
    void setLaneOrder(timeline_geometry::LaneOrder order);

    std::string nestSelectedClips(const QString& name);
    bool unnestClip(const std::string& id);
    void openNestedSequence(const std::string& sequenceId);
    std::vector<NestedSequence> nestedSequences() const;

    void setMainTimeline(const bl::Timeline& timeline);

    void setAllEditState(const TimelineState& state);

    TimelinePanel* openSequence(const std::string& sequenceId,
                                const QString& displayName);
    void closeSequence(const std::string& sequenceId);
    bool hasSequence(const std::string& sequenceId) const;
    void switchToSequence(const std::string& sequenceId);

    // --- Tab navigation / persistence helpers --------------------------------
    TimelinePanel* mainPanel() const { return mainPanel_; }
    TimelinePanel* panelForSequence(const std::string& sequenceId) const;
    TimelineTabBar* tabBar() const { return tabBar_; }
    // Sequence ids of the open sub-sequence tabs, in tab order (main excluded).
    QStringList openSequenceIds() const;
    // "" for the main sequence, otherwise the active sub-sequence id.
    std::string activeSequenceId() const { return activeSequenceId_; }
    // Cycles through every open tab (main included); `delta` is usually +1/-1
    // and wraps around.
    void cycleTab(int delta);
    // Request that a sub-sequence tab be torn down (tab context menu
    // "Unnest Sequence"). The tab and its panel are removed; the model itself
    // is not edited here.
    void unnestSequence(const std::string& sequenceId);
    // Parent sequence of `sequenceId`: the sequence whose clips reference it,
    // or "" (the main sequence) when no parent is found.
    std::string parentSequenceId(const std::string& sequenceId) const;
    // Returns to the parent tab, opening it when it is not already open.
    void returnToParent();
    // Restores a persisted set of open tabs. Ids missing from the project's
    // nested-sequence store are ignored. `activeId` is chosen when it was
    // restored, otherwise the main tab stays active.
    void restoreSequences(const QStringList& sequenceIds,
                          const QString& activeId);
    // Closes every sub-sequence tab, leaving the main sequence active.
    void closeAllSequences();

signals:
    void playheadChanged(const bl::Time& current);
    void selectionChanged();
    void timelineChanged();
    void activeTrackChanged(int flat);
    void laneOrderChanged(timeline_geometry::LaneOrder order);
    void timelineStateChanged();
    void useProxiesChanged(bool use);
    void zoneChanged();
    void clipProxyOverrideChanged(const std::string& id,
                                  std::optional<bool> useProxy);
    void editTitleRequested(const std::string& mediaId);

    void tabOpened(const std::string& sequenceId);
    void tabChanged();

public slots:
    void onDocumentChanged();

private:
    void onTabChanged(int index);
    // `persist` mirrors the tab's sequence into the project store before the
    // panel goes away; restoration skips it because the document was replaced.
    void closeSequenceInternal(const std::string& sequenceId, bool persist);

    // Shared wiring for the main panel and every sub-sequence panel.
    void connectPanel(TimelinePanel* panel);
    // Mirrors a sub-sequence panel's edited timeline back into the project's
    // nested-sequence store so the next save/export sees it. This is a
    // persistence mirror of an already-undoable edit, not a model command.
    void persistSequenceToStore(const std::string& sequenceId);
    void updateBreadcrumb();

    TimelineTabBar* tabBar_{nullptr};
    QStackedWidget* stacked_{nullptr};
    QToolButton* breadcrumb_{nullptr};
    TimelinePanel* mainPanel_{nullptr};
    TimelinePanel* activePanel_{nullptr};
    std::string activeSequenceId_;
    std::unordered_map<std::string, TimelinePanel*> panels_;
    // Timeline objects detached from closed sub-sequence tabs. Undo commands
    // pushed by a panel hold a raw Timeline*, so the dock keeps these alive for
    // the rest of the dock's lifetime instead of dangling.
    std::vector<std::unique_ptr<bl::Timeline>> retired_;
    TimelineState editState_;
    ProjectController* controller_{nullptr};
};

} // namespace bl::ui
