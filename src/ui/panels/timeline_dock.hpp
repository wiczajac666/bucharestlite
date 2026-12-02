#pragma once

#include <bl_timeline/nested_sequence.hpp>
#include <bl_timeline/timeline.hpp>

#include "panels/timeline_items.hpp"
#include "panels/timeline_panel.hpp"

#include <QSet>
#include <QStackedWidget>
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
    void setActivePanel(TimelinePanel* panel);
    void onTabCloseRequested(const std::string& sequenceId);
    void onTabChanged(int index);

    TimelineTabBar* tabBar_{nullptr};
    QStackedWidget* stacked_{nullptr};
    TimelinePanel* activePanel_{nullptr};
    std::unordered_map<std::string, TimelinePanel*> panels_;
    TimelineState editState_;
    ProjectController* controller_{nullptr};
};

} // namespace bl::ui
