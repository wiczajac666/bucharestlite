#pragma once

#include <bl_timeline/nested_sequence.hpp>

#include <QTabBar>
#include <QStackedWidget>
#include <QToolButton>
#include <QWidget>

#include <string>
#include <unordered_map>
#include <vector>

class QCloseEvent;

namespace bl {
struct Time;
} // namespace bl

namespace bl::ui {

class ProjectController;
class TimelineEditController;
class TimelinePanel;

// ---------------------------------------------------------------------------
// TimelineDock: a tabbed container holding the main timeline + zero or more
// sub-sequence TimelinePanels.
//   - Index 0 is always the main (parent) sequence.
//   - Sub-sequence tabs use the nested-sequence id as their key.
//
// The dock proxies model-level signals from the active TimelinePanel through
// so MainWindow can wire them up once and have them follow the active tab.
// ---------------------------------------------------------------------------
class TimelineDock : public QWidget {
    Q_OBJECT
public:
    explicit TimelineDock(QWidget* parent = nullptr);
    ~TimelineDock() override;

    // Returns the TimelinePanel for the currently active tab.
    TimelinePanel* activePanel() const { return activePanel_; }

    // Creates a TimelinePanel for a sub-sequence and adds it as a new tab.
    // Returns the TimelinePanel (or nullptr when the panel already exists).
    TimelinePanel* openSequence(const std::string& sequenceId,
                                const QString& displayName);

    // Closes the sub-sequence tab (removes the panel). Main tab cannot close.
    void closeSequence(const std::string& sequenceId);

    // Returns true when a sub-sequence tab exists for the given id.
    bool hasSequence(const std::string& sequenceId) const;

    // Switches the active tab to the given sequence (or the main tab when "").
    void switchToSequence(const std::string& sequenceId);

    // Sets the active panel's playhead. Proxied through the active panel.
    void setPlayhead(const bl::Time& t);

    // --- Edit state persistence ------------------------------------------
    // Propagates the edit state to every timeline panel so the toolbar
    // combo/checkbox state reflects what every sub-sequence will use when
    // opened.
    void setAllEditState(const TimelineState& state);

signals:
    // Proxied from the active TimelinePanel's signals.
    void playheadChanged(const bl::Time& current);
    void selectionChanged();
    void timelineChanged();
    void activeTrackChanged(int flat);
    void laneOrderChanged(timeline_geometry::LaneOrder order);
    void timelineStateChanged();
    void useProxiesChanged(bool use);
    void zoneChanged();
    void clipProxyOverrideChanged(const bl::ClipId& id,
                                  std::optional<bool> useProxy);
    void editTitleRequested(const std::string& mediaId);

    // Emitted when the user opens a new tab (the receiver can update the UI
    // — e.g. re-breadcrumb).
    void tabOpened(const std::string& sequenceId);
    // Emitted when the current tab changes (not just when a new one opens).
    void tabChanged();

public slots:
    void onDocumentChanged();

private:
    void setActivePanel(TimelinePanel* panel);
    void onTabCloseRequested(int index);
    void onTabChanged(int index);

    // The tab bar with close buttons for sub-sequence tabs.
    class TimelineTabBar : public QTabBar {
        Q_OBJECT
    public:
        explicit TimelineTabBar(QWidget* parent = nullptr);
        int addSequenceTab(const std::string& sequenceId,
                           const QString& displayName);
        void removeSequenceTab(const std::string& sequenceId);
        std::string sequenceIdForTab(int index) const;
        int tabIndexForSequence(const std::string& sequenceId) const;
    signals:
        void closeSequenceRequested(const std::string& sequenceId);
    protected:
        void mouseDoubleClickEvent(QMouseEvent* event) override;
    private:
        std::vector<std::string> sequenceIds_;
    };

    ProjectController* controller_{nullptr};
    TimelineTabBar* tabBar_{nullptr};
    QStackedWidget* stacked_{nullptr};
    TimelinePanel* activePanel_{nullptr};
    std::unordered_map<std::string, TimelinePanel*> panels_;
    TimelineState editState_;  // shared across all panels
};

} // namespace bl::ui
