#include "panels/timeline_tab_bar.hpp"

#include <QContextMenuEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QStyle>
#include <QToolButton>

namespace bl::ui {

TimelineTabBar::TimelineTabBar(QWidget* parent)
    : QTabBar(parent) {
    setMovable(true);
    setTabsClosable(true);
    setDrawBase(false);
}

int TimelineTabBar::addSequenceTab(const std::string& sequenceId,
                                    const QString& displayName) {
    int idx = count();
    insertTab(idx, displayName);
    if (!sequenceId.empty()) {
        setTabIcon(idx, QIcon::fromTheme("folder"));
    }
    // Main tab (index 0) is never closeable; sub-sequence tabs are.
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

void TimelineTabBar::removeSequenceTab(const std::string& sequenceId) {
    for (int i = sequenceIds_.size() - 1; i >= 0; --i) {
        if (sequenceIds_[i] == sequenceId) {
            removeTab(i);
            sequenceIds_.erase(sequenceIds_.begin() + i);
            return;
        }
    }
}

std::string TimelineTabBar::sequenceIdForTab(int index) const {
    if (index < 0 || index >= static_cast<int>(sequenceIds_.size())) return {};
    return sequenceIds_[static_cast<size_t>(index)];
}

int TimelineTabBar::tabIndexForSequence(const std::string& sequenceId) const {
    for (size_t i = 0; i < sequenceIds_.size(); ++i) {
        if (sequenceIds_[i] == sequenceId) return static_cast<int>(i);
    }
    return -1;
}

void TimelineTabBar::mouseDoubleClickEvent(QMouseEvent* event) {
    QTabBar::mouseDoubleClickEvent(event);
    int idx = tabAt(event->pos());
    if (idx >= 0) {
        setCurrentIndex(idx);
        // Only emit for sub-sequence tabs (index > 0).
        if (idx > 0) {
            emit tabDoubleClicked(idx);
        }
    }
}

void TimelineTabBar::contextMenuEvent(QContextMenuEvent* event) {
    int idx = tabAt(event->pos());
    if (idx < 0 || idx == 0) {
        QTabBar::contextMenuEvent(event);
        return;
    }
    // Context menu for sub-sequence tabs.
    std::string seqId = sequenceIds_[static_cast<size_t>(idx)];
    QMenu menu(this);
    auto* unnest = menu.addAction(tr("Unnest Sequence"));
    auto* result = menu.exec(event->globalPos());
    if (result == unnest) {
        emit tabContextMenu(seqId);
    }
}

} // namespace bl::ui
