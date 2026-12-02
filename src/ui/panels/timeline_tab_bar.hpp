#pragma once

#include <QTabBar>

#include <string>
#include <vector>

namespace bl::ui {

// ---------------------------------------------------------------------------
// TimelineTabBar: a tab bar where each tab represents one open sequence:
//   - The main (parent) sequence at index 0.
//   - One tab per open sub-sequence (NestedSequence), identified by the
//     sub-sequence's id.
// Tabs are closeable. Closing a sub-sequence tab hides that sub-sequence's
// TimelinePanel; closing the main tab switches to the first available
// sub-sequence tab (or stays on the main one if nothing is open).
// A context menu on sub-sequence tabs offers "Unnest sequence".
// ---------------------------------------------------------------------------
class TimelineTabBar : public QTabBar {
    Q_OBJECT
public:
    explicit TimelineTabBar(QWidget* parent = nullptr);

    // Adds a tab for a sub-sequence. Returns the new tab index.
    int addSequenceTab(const std::string& sequenceId,
                       const QString& displayName);

    // Removes a sub-sequence tab (or the main tab when sub == "").
    void removeSequenceTab(const std::string& sequenceId);

    // Returns the sequence id of the tab at `index`, or "" for the main tab.
    std::string sequenceIdForTab(int index) const;

    // Finds the tab index for a sub-sequence id, or -1.
    int tabIndexForSequence(const std::string& sequenceId) const;

signals:
    // Fired when a sub-sequence tab is requested to close. The caller decides
    // whether to actually remove it (the widget does not own the panels).
    void closeSequenceRequested(const std::string& sequenceId);
    // Fired when a sub-sequence tab is double-clicked (open/edit).
    void tabDoubleClicked(int index);
    // Fired when a context menu action is triggered (e.g. unnest).
    void tabContextMenu(const std::string& sequenceId);

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    // Stores the sequence id associated with each tab. Index 0 is always the
    // main (parent) sequence, which is never closeable.
    std::vector<std::string> sequenceIds_;
};

} // namespace bl::ui
