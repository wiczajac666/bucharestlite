#include "panels/timeline_panel.hpp"

#include "app/project_controller.hpp"
#include "dialogs/clip_marker_dialog.hpp"
#include "panels/clip_edit_controller.hpp"
#include "panels/media_bin_panel.hpp"
#include "panels/timeline_edit_controller.hpp"
#include "panels/timeline_items.hpp"

#include <bl_render/effect.hpp>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <utility>

namespace bl::ui {

namespace {

constexpr qreal kMinZoom = 0.25;
constexpr qreal kMaxZoom = 64.0;
constexpr qreal kDefaultZoom = 6.0;
constexpr qreal kSnapTolerancePx = 6.0;
constexpr qreal kDragStartTolerancePx = 4.0;
// How close (px) the pointer must be to a zone edge on the ruler to grab it.
constexpr qreal kZoneHandleGrabPx = 6.0;
const bl::Rational kTimelineRate{1'000'000, 1};

// Phase 4: Ctrl+drag speed retime clamps playback rate to [10%, 1000%].
constexpr double kMinSpeedDragRatio = 0.1;
constexpr double kMaxSpeedDragRatio = 10.0;

// Build the thumbnail request for a video clip. The cell count follows the
// clip's on-screen width so zooming in adds filmstrip detail (up to the core's
// cap); trimming changes the source window, which naturally re-keys the cache.
bl::ClipThumbnailSpec thumbnailSpecFor(const bl::Clip& clip, qreal clipWidthPx) {
    bl::ClipThumbnailSpec spec;
    spec.mediaItemId = clip.source.mediaItemId;
    spec.sourceIn = clip.source.sourceIn;
    spec.sourceOut = clip.source.sourceOut;
    spec.sampleCount = bl::clipThumbnailCellCount(clipWidthPx);
    return spec;
}

// The zoom slider spans [kMinZoom, kMaxZoom] logarithmically so equal slider
// steps give a constant zoom factor.
constexpr int kZoomSliderSteps = 1000;

int zoomToSlider(qreal pxPerFrame) {
    const qreal lo = std::log(kMinZoom);
    const qreal hi = std::log(kMaxZoom);
    const qreal z = std::clamp(pxPerFrame, kMinZoom, kMaxZoom);
    const qreal t = (std::log(z) - lo) / (hi - lo);
    return static_cast<int>(std::lround(t * kZoomSliderSteps));
}

qreal sliderToZoom(int value) {
    const qreal lo = std::log(kMinZoom);
    const qreal hi = std::log(kMaxZoom);
    const qreal t = std::clamp(value, 0, kZoomSliderSteps) /
                    static_cast<qreal>(kZoomSliderSteps);
    return std::exp(lo + t * (hi - lo));
}

// Vertical zoom is logarithmic too, over the narrower [0.5, 4] band that
// keeps lanes readable while still fitting a tall stack into a short viewport.
constexpr qreal kMinVerticalZoom = 0.5;
constexpr qreal kMaxVerticalZoom = 4.0;

int verticalZoomToSlider(qreal scale) {
    const qreal lo = std::log(kMinVerticalZoom);
    const qreal hi = std::log(kMaxVerticalZoom);
    const qreal z = std::clamp(scale, kMinVerticalZoom, kMaxVerticalZoom);
    return static_cast<int>(
        std::lround((std::log(z) - lo) / (hi - lo) * kZoomSliderSteps));
}

qreal sliderToVerticalZoom(int value) {
    const qreal lo = std::log(kMinVerticalZoom);
    const qreal hi = std::log(kMaxVerticalZoom);
    const qreal t = std::clamp(value, 0, kZoomSliderSteps) /
                    static_cast<qreal>(kZoomSliderSteps);
    return std::exp(lo + t * (hi - lo));
}

const QColor kBackground{0x20, 0x22, 0x25};
const QColor kRulerFill{0x2a, 0x2d, 0x30};
const QColor kHeaderFill{0x26, 0x28, 0x2b};
const QColor kHeaderRowVideo{0x2e, 0x3a, 0x46};
const QColor kHeaderRowVideoActive{0x3c, 0x4e, 0x60};
const QColor kHeaderRowAudio{0x2c, 0x40, 0x35};
const QColor kHeaderRowAudioActive{0x38, 0x54, 0x46};
const QColor kBorder{0x3a, 0x3d, 0x40};
const QColor kText{0xc8, 0xcc, 0xd1};
const QColor kDropGhostValid{0x3f, 0xa9, 0x5a};
const QColor kDropGhostInvalid{0xc0, 0x4a, 0x4a};
const char kDropGhostObjectName[] = "timelineDropGhost";

// Width of the fixed left-hand track header column.
constexpr int kHeaderWidth = 176;

int64_t toFrame(const bl::Time& t, const bl::Rational& fps) {
    return static_cast<int64_t>(
        std::llround(t.toSeconds() * static_cast<double>(fps.num) /
                     static_cast<double>(fps.den)));
}

bl::Time fromFrames(int64_t frame, const bl::Rational& fps) {
    return bl::Time::fromFrameAt(std::max<int64_t>(0, frame), fps, kTimelineRate);
}

int64_t snapToleranceFrames(qreal pxPerFrame) {
    const qreal frames = kSnapTolerancePx / std::max(pxPerFrame, 0.001);
    return std::max<int64_t>(1, static_cast<int64_t>(std::llround(frames)));
}

} // namespace

// ---------------------------------------------------------------------------
// TrackHeaderRow
// ---------------------------------------------------------------------------
TrackHeaderRow::TrackHeaderRow(TimelinePanel* host, int flat, QWidget* parent)
    : QWidget(parent), host_(host), flat_(flat) {
    setObjectName(QStringLiteral("trackHeaderRow"));
    setProperty("flatTrack", flat);
    setMouseTracking(true);

    const auto makeToggle = [this](const QString& text, const QString& name,
                                   const QString& tip) {
        auto* b = new QToolButton(this);
        b->setObjectName(name);
        b->setText(text);
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setFixedSize(22, 20);
        return b;
    };

    nameLabel_ = new QLabel(this);
    nameLabel_->setObjectName(QStringLiteral("trackNameLabel"));
    nameLabel_->setToolTip(tr("Double-click to rename"));
    nameLabel_->setTextInteractionFlags(Qt::NoTextInteraction);

    nameEdit_ = new QLineEdit(this);
    nameEdit_->setObjectName(QStringLiteral("trackNameEdit"));
    nameEdit_->setVisible(false);
    nameEdit_->installEventFilter(this);

    lockBtn_ = makeToggle(QStringLiteral("L"), QStringLiteral("trackLockButton"),
                          tr("Lock track"));
    avBtn_ = makeToggle(QStringLiteral("H"), QStringLiteral("trackAvButton"),
                        tr("Hide track"));
    soloBtn_ = makeToggle(QStringLiteral("S"), QStringLiteral("trackSoloButton"),
                          tr("Solo track"));
    menuBtn_ = makeToggle(QString::fromUtf8("\u2261"),
                          QStringLiteral("trackMenuButton"), tr("Track menu"));
    menuBtn_->setCheckable(false);

    collapseBtn_ = makeToggle(QStringLiteral("C"), QStringLiteral("trackCollapseButton"),
                              tr("Collapse/expand track"));
    collapseBtn_->setFixedSize(20, 20);

    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 0, 4, 0);
    lay->setSpacing(2);
    lay->addWidget(nameLabel_, 1);
    lay->addWidget(nameEdit_, 1);
    lay->addWidget(lockBtn_);
    lay->addWidget(avBtn_);
    lay->addWidget(soloBtn_);
    lay->addWidget(collapseBtn_);
    lay->addWidget(menuBtn_);

    connect(lockBtn_, &QToolButton::toggled, this, [this](bool on) {
        if (!host_->setTrackLocked(flat_, on)) refresh();
    });
    connect(avBtn_, &QToolButton::toggled, this, [this](bool on) {
        const bool ok = video_ ? host_->setTrackHidden(flat_, on)
                               : host_->setTrackMuted(flat_, on);
        if (!ok) refresh();
    });
    connect(soloBtn_, &QToolButton::toggled, this, [this](bool on) {
        if (!host_->setTrackSoloed(flat_, on)) refresh();
    });
    connect(collapseBtn_, &QToolButton::toggled, this, [this](bool on) {
        if (!host_->setTrackCollapsed(flat_, on)) refresh();
    });
    connect(menuBtn_, &QToolButton::clicked, this, [this] {
        openMenu(menuBtn_->mapToGlobal(QPoint(0, menuBtn_->height())));
    });

    refresh();
}

void TrackHeaderRow::refresh() {
    if (!host_) return;
    const bl::Sequence& seq = host_->sequence();
    video_ = host_->editor().isVideoTrack(seq, flat_);

    QString name;
    bool locked = false;
    bool toggled = false;  // hidden (video) / muted (audio)
    bool soloed = false;
    bool collapsed = false;
    QString fallback;
    if (video_) {
        const auto& t = seq.videoTracks[static_cast<size_t>(flat_)];
        name = QString::fromStdString(t.name());
        locked = t.locked();
        toggled = t.hidden();
        soloed = t.soloed();
        collapsed = t.height() <= 20;
        fallback = QStringLiteral("V%1").arg(flat_ + 1);
    } else {
        const int ai = flat_ - static_cast<int>(seq.videoTracks.size());
        const auto& t = seq.audioTracks[static_cast<size_t>(ai)];
        name = QString::fromStdString(t.name());
        locked = t.locked();
        toggled = t.muted();
        soloed = t.soloed();
        collapsed = t.height() <= 20;
        fallback = QStringLiteral("A%1").arg(ai + 1);
    }

    nameLabel_->setText(name.isEmpty() ? fallback : name);
    {
        const QSignalBlocker b1(lockBtn_);
        lockBtn_->setChecked(locked);
        const QSignalBlocker b2(avBtn_);
        avBtn_->setChecked(toggled);
        const QSignalBlocker b3(soloBtn_);
        soloBtn_->setChecked(soloed);
        const QSignalBlocker b4(collapseBtn_);
        collapseBtn_->setChecked(collapsed);
    }
    soloBtn_->setVisible(!video_);
    avBtn_->setText(video_ ? QStringLiteral("H") : QStringLiteral("M"));
    avBtn_->setToolTip(video_ ? tr("Hide track") : tr("Mute track"));
    collapseBtn_->setToolTip(collapsed ? tr("Expand track") : tr("Collapse track"));
    active_ = host_->activeTrack() == flat_;
    update();
}

void TrackHeaderRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    QColor fill = video_ ? kHeaderRowVideo : kHeaderRowAudio;
    if (active_) fill = video_ ? kHeaderRowVideoActive : kHeaderRowAudioActive;
    p.fillRect(rect(), fill);
    p.setPen(kBorder);
    p.drawLine(0, height() - 1, width(), height() - 1);
    if (active_) {
        p.setPen(QColor(0x4d, 0xa3, 0xf0));
        p.drawLine(0, 0, 0, height() - 1);
    }

    // Draw height resize handle at the bottom edge.
    constexpr int kResizeHandleHeight = 4;
    const QRect handleRect(0, height() - kResizeHandleHeight, width(), kResizeHandleHeight);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x55, 0x5a, 0x60));
    p.drawRect(handleRect);
    // Two small dots to indicate draggability.
    p.setBrush(QColor(0x88, 0x8d, 0x93));
    const int dotSize = 3;
    const int dotSpacing = 8;
    const int startX = (width() - (dotSize * 3 + dotSpacing * 2)) / 2;
    const int dotY = height() - kResizeHandleHeight + (kResizeHandleHeight - dotSize) / 2;
    for (int i = 0; i < 3; ++i) {
        p.drawEllipse(startX + i * (dotSize + dotSpacing), dotY, dotSize, dotSize);
    }
}

void TrackHeaderRow::enterEvent(QEnterEvent* event) {
    updateHeightHandleCursor(event->position().toPoint());
    QWidget::enterEvent(event);
}

void TrackHeaderRow::leaveEvent(QEvent* event) {
    if (!heightResizeActive_) {
        unsetCursor();
    }
    QWidget::leaveEvent(event);
}

void TrackHeaderRow::updateHeightHandleCursor(const QPoint& pos) {
    constexpr int kResizeHandleHeight = 4;
    if (pos.y() >= height() - kResizeHandleHeight && !heightResizeActive_) {
        setCursor(Qt::SizeVerCursor);
    } else if (!heightResizeActive_) {
        unsetCursor();
    }
}

void TrackHeaderRow::mousePressEvent(QMouseEvent* event) {
    constexpr int kResizeHandleHeight = 4;
    if (event->button() == Qt::LeftButton) {
        if (pos().y() >= height() - kResizeHandleHeight) {
            // Start height resize. Preview during drag; commit as one undo step
            // on release.
            heightResizeActive_ = true;
            heightResizeStartY_ = event->globalPosition().toPoint().y();
            const bl::Sequence& seq = host_->sequence();
            if (video_) {
                heightResizeStartHeight_ =
                    seq.videoTracks[static_cast<size_t>(flat_)].height();
            } else {
                const int ai = flat_ - static_cast<int>(seq.videoTracks.size());
                heightResizeStartHeight_ =
                    seq.audioTracks[static_cast<size_t>(ai)].height();
            }
            setCursor(Qt::SizeVerCursor);
            event->accept();
            return;
        }
        if (host_) {
            host_->setActiveTrack(flat_);
            pressGlobal_ = event->globalPosition().toPoint();
            dragArmed_ = !renameActive_;
            dragActive_ = false;
        }
    }
    QWidget::mousePressEvent(event);
}

void TrackHeaderRow::mouseMoveEvent(QMouseEvent* event) {
    if (heightResizeActive_ && (event->buttons() & Qt::LeftButton)) {
        const int deltaY = heightResizeStartY_ - event->globalPosition().toPoint().y();
        int newHeight = heightResizeStartHeight_ + deltaY;
        newHeight = std::clamp(newHeight, 18, 200);
        if (host_) {
            host_->previewTrackHeight(flat_, newHeight);
        }
        event->accept();
        return;
    }

    if (!dragArmed_ || !(event->buttons() & Qt::LeftButton)) {
        updateHeightHandleCursor(event->pos());
        QWidget::mouseMoveEvent(event);
        return;
    }
    if (!dragActive_) {
        const QPoint delta = event->globalPosition().toPoint() - pressGlobal_;
        if (delta.manhattanLength() < 6) return;
        dragActive_ = true;
        setCursor(Qt::ClosedHandCursor);
    }
    event->accept();
}

void TrackHeaderRow::mouseReleaseEvent(QMouseEvent* event) {
    if (heightResizeActive_ && event->button() == Qt::LeftButton) {
        heightResizeActive_ = false;
        unsetCursor();
        updateHeightHandleCursor(event->pos());
        if (host_) {
            host_->commitTrackHeightResize(flat_, heightResizeStartHeight_);
        }
        event->accept();
        return;
    }
    if (dragActive_ && event->button() == Qt::LeftButton && host_) {
        setCursor(Qt::ArrowCursor);
        const int target = host_->flatAtGlobalY(event->globalPosition().toPoint().y());
        if (target >= 0 && target != flat_ &&
            host_->editor().isVideoTrack(host_->sequence(), target) == video_) {
            host_->moveTrackTo(flat_, target);
        }
    }
    dragArmed_ = false;
    dragActive_ = false;
    updateHeightHandleCursor(event->pos());
    QWidget::mouseReleaseEvent(event);
}

void TrackHeaderRow::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        beginRename();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void TrackHeaderRow::contextMenuEvent(QContextMenuEvent* event) {
    openMenu(event->globalPos());
    event->accept();
}

bool TrackHeaderRow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == nameEdit_) {
        if (event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) {
                cancelRename();
                return true;
            }
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                commitRename();
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            if (renameActive_) commitRename();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TrackHeaderRow::beginRename() {
    if (!host_ || renameActive_) return;
    const bl::Sequence& seq = host_->sequence();
    const std::string raw =
        host_->editor().isVideoTrack(seq, flat_)
            ? seq.videoTracks[static_cast<size_t>(flat_)].name()
            : seq.audioTracks[static_cast<size_t>(
                  flat_ - static_cast<int>(seq.videoTracks.size()))]
                  .name();
    renameActive_ = true;
    nameEdit_->setText(QString::fromStdString(raw));
    nameEdit_->setVisible(true);
    nameLabel_->setVisible(false);
    nameEdit_->selectAll();
    nameEdit_->setFocus(Qt::OtherFocusReason);
}

void TrackHeaderRow::commitRename() {
    if (!renameActive_) return;
    renameActive_ = false;
    const QString text = nameEdit_->text();
    nameEdit_->setVisible(false);
    nameLabel_->setVisible(true);
    if (host_) host_->renameTrack(flat_, text);
    refresh();  // no-op rename path emits no undoChanged
}

void TrackHeaderRow::cancelRename() {
    renameActive_ = false;
    nameEdit_->setVisible(false);
    nameLabel_->setVisible(true);
}

void TrackHeaderRow::openMenu(const QPoint& globalPos) {
    if (!host_) return;
    const bl::Sequence& seq = host_->sequence();
    const bool video = host_->editor().isVideoTrack(seq, flat_);
    const int ki = host_->editor().kindIndex(seq, flat_);
    const int kindCount = video ? static_cast<int>(seq.videoTracks.size())
                                : static_cast<int>(seq.audioTracks.size());
    const bool locked = video
                            ? seq.videoTracks[static_cast<size_t>(flat_)].locked()
                            : seq.audioTracks[static_cast<size_t>(ki)].locked();
    const bool toggled = video
                             ? seq.videoTracks[static_cast<size_t>(flat_)].hidden()
                             : seq.audioTracks[static_cast<size_t>(ki)].muted();
    const bool soloed = !video && seq.audioTracks[static_cast<size_t>(ki)].soloed();

    QMenu menu(this);
    QAction* rename = menu.addAction(tr("Rename Track"));
    menu.addSeparator();
    QAction* insertAbove = menu.addAction(
        video ? tr("Insert Video Track Above") : tr("Insert Audio Track Above"));
    QAction* insertBelow = menu.addAction(
        video ? tr("Insert Video Track Below") : tr("Insert Audio Track Below"));
    menu.addSeparator();
    QAction* moveUp = menu.addAction(tr("Move Track Up"));
    moveUp->setEnabled(ki > 0);
    QAction* moveDown = menu.addAction(tr("Move Track Down"));
    moveDown->setEnabled(ki + 1 < kindCount);
    menu.addSeparator();
    QAction* toggleLock =
        menu.addAction(locked ? tr("Unlock Track") : tr("Lock Track"));
    QAction* toggleAv = menu.addAction(
        video ? (toggled ? tr("Show Track") : tr("Hide Track"))
              : (toggled ? tr("Unmute Track") : tr("Mute Track")));
    QAction* toggleSolo = nullptr;
    if (!video) {
        toggleSolo =
            menu.addAction(soloed ? tr("Unsolo Track") : tr("Solo Track"));
    }
    menu.addSeparator();
    QAction* remove = menu.addAction(tr("Delete Track"));
    remove->setEnabled(video ? kindCount > 1 : true);

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == rename) {
        beginRename();
    } else if (chosen == insertAbove) {
        host_->insertTrackAt(flat_, true);
    } else if (chosen == insertBelow) {
        host_->insertTrackAt(flat_, false);
    } else if (chosen == moveUp) {
        host_->moveTrackUp(flat_);
    } else if (chosen == moveDown) {
        host_->moveTrackDown(flat_);
    } else if (chosen == toggleLock) {
        host_->setTrackLocked(flat_, !locked);
    } else if (chosen == toggleAv) {
        if (video) {
            host_->setTrackHidden(flat_, !toggled);
        } else {
            host_->setTrackMuted(flat_, !toggled);
        }
    } else if (toggleSolo && chosen == toggleSolo) {
        host_->setTrackSoloed(flat_, !soloed);
    } else if (chosen == remove) {
        host_->removeTrackAt(flat_);
    }
}

// ---------------------------------------------------------------------------
// TrackHeader
// ---------------------------------------------------------------------------
TrackHeader::TrackHeader(TimelinePanel* host, QWidget* parent)
    : QWidget(parent), host_(host) {
    setFixedWidth(kHeaderWidth);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
}

void TrackHeader::setScrollOffset(int offset) {
    if (offset_ == offset) return;
    offset_ = offset;
    layoutRows();
    update();
}

QSize TrackHeader::sizeHint() const { return {kHeaderWidth, 320}; }

TrackHeaderRow* TrackHeader::rowFor(int flat) const {
    for (TrackHeaderRow* row : rows_) {
        if (row && row->flatTrack() == flat) return row;
    }
    return nullptr;
}

void TrackHeader::rebuild() {
    if (!host_) return;
    const bl::Sequence& seq = host_->sequence();
    const int count =
        static_cast<int>(seq.videoTracks.size() + seq.audioTracks.size());
    if (static_cast<int>(rows_.size()) != count) {
        for (TrackHeaderRow* row : rows_) {
            if (!row) continue;
            row->hide();
            row->setParent(nullptr);
            row->deleteLater();
        }
        rows_.clear();
        for (int flat = 0; flat < count; ++flat) {
            auto* row = new TrackHeaderRow(host_, flat, this);
            row->show();
            rows_.push_back(row);
        }
    }
    for (TrackHeaderRow* row : rows_) {
        if (row) row->refresh();
    }
    layoutRows();
    update();
}

void TrackHeader::layoutRows() {
    if (!host_) return;
    const bl::Sequence& seq = host_->sequence();
    const int vc = static_cast<int>(seq.videoTracks.size());
    for (TrackHeaderRow* row : rows_) {
        if (!row) continue;
        const int flat = row->flatTrack();
        const qreal top =
            timeline_geometry::laneTop(seq, flat, vc, host_->laneOrder(),
                                       host_->verticalZoom()) -
            static_cast<qreal>(offset_);
        const qreal h = timeline_geometry::laneHeight(
            seq, flat, vc, host_->verticalZoom());
        row->setGeometry(0, static_cast<int>(std::lround(top)), width(),
                         static_cast<int>(std::lround(h)));
    }
}

void TrackHeader::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    layoutRows();
}

void TrackHeader::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), kHeaderFill);

    // Ruler band label.
    p.fillRect(QRect(0, 0, width(), static_cast<int>(timeline_geometry::kRulerHeight)),
               kRulerFill);
    p.setPen(kText);
    p.drawText(QRect(6, 0, width() - 8,
                     static_cast<int>(timeline_geometry::kRulerHeight)),
               Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Timeline"));
}

// ---------------------------------------------------------------------------
// TimelineView
// ---------------------------------------------------------------------------
TimelineView::TimelineView(TimelinePanel* host, QWidget* parent)
    : QGraphicsView(parent), host_(host) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setDragMode(QGraphicsView::NoDrag);
    setAcceptDrops(true);
    viewport()->setCursor(Qt::ArrowCursor);
}

ClipItem* TimelineView::clipItemAt(const QPointF& scenePos) const {
    const auto items = scene()->items(scenePos, Qt::IntersectsItemShape,
                                      Qt::DescendingOrder);
    for (QGraphicsItem* item : items) {
        auto* clip = dynamic_cast<ClipItem*>(item);
        if (clip && clip->isVisible()) return clip;
    }
    return nullptr;
}

void TimelineView::cancelActiveGesture() {
    clearSnapIndicator();
    if (marqueeItem_ && scene()) {
        scene()->removeItem(marqueeItem_);
        delete marqueeItem_;
        marqueeItem_ = nullptr;
    }
    clearDropSession();
    pendingMoves_.clear();
    mode_ = Mode::None;
    dragging_ = false;
}

int64_t TimelineView::snapToleranceFrames() const {
    if (!host_ || !host_->controller()) return 1;
    return ::bl::ui::snapToleranceFrames(host_->zoom());
}

void TimelineView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QGraphicsView::mousePressEvent(event);
        return;
    }

    setFocus();
    pressViewportPos_ = event->pos();
    pressScenePos_ = mapToScene(event->pos());
    pressTime_ = host_->rawTimeAtX(pressScenePos_.x());
    pressLane_ = host_->flatAtY(pressScenePos_.y());
    pressClip_.clear();
    pendingMoves_.clear();
    dragging_ = false;
    const Qt::KeyboardModifiers mods = event->modifiers();
    const TimelineState::EditMode edit = host_->editMode();

    // Ruler: grab a zone edge if near one, otherwise Range mode sets the in/out
    // zone and every other mode scrubs.
    if (pressScenePos_.y() <= timeline_geometry::kRulerHeight) {
        if (host_->hasZone()) {
            const qreal x0 = host_->xForTime(host_->zoneIn());
            const qreal x1 = host_->xForTime(host_->zoneOut());
            const qreal px = pressScenePos_.x();
            if (std::abs(px - x0) <= kZoneHandleGrabPx) {
                mode_ = Mode::ZoneIn;
                return;
            }
            if (std::abs(px - x1) <= kZoneHandleGrabPx) {
                mode_ = Mode::ZoneOut;
                return;
            }
        }
        if (edit == TimelineState::EditMode::Range) {
            mode_ = Mode::Range;
            rangeAnchor_ = host_->timeAtX(pressScenePos_.x());
            host_->setZone(rangeAnchor_, rangeAnchor_);
            return;
        }
        mode_ = Mode::Scrub;
        host_->setPlayhead(host_->timeAtX(pressScenePos_.x()));
        return;
    }

    ClipItem* item = clipItemAt(pressScenePos_);
    if (item) {
        pressClip_ = item->clip().id;
        pressLane_ = item->flatTrack();
        host_->setActiveTrack(pressLane_);

        // Select mode: Shift toggles selection immediately. Ctrl+click toggles
        // too, but Ctrl is also the speed-drag modifier on a clip body, so
        // defer the toggle until release in case the user drags to retime.
        if (edit == TimelineState::EditMode::Select &&
            (mods & (Qt::ControlModifier | Qt::ShiftModifier))) {
            const bool ctrlOnly = (mods & Qt::ControlModifier) &&
                                  !(mods & Qt::ShiftModifier);
            const bool body =
                item->edgeAt(pressScenePos_) == ClipItem::Edge::None;
            if (ctrlOnly && body) {
                pendingCtrlToggle_ = true;
                ctrlToggleId_ = pressClip_;
                // Keep the existing selection untouched so a no-drag Ctrl+click
                // can toggle on release; a drag promotes to a speed retime.
                // Set mode to Move so the dragging block can promote to Speed
                mode_ = Mode::Move;
            } else {
                QSet<bl::ClipId> sel = host_->selection();
                if (sel.contains(pressClip_)) {
                    sel.remove(pressClip_);
                } else {
                    sel.insert(pressClip_);
                }
                host_->setSelection(sel);
                mode_ = Mode::None;
                return;
            }
        } else if (!host_->selection().contains(pressClip_)) {
            host_->setSelection({pressClip_});
        }

        const auto buildSingleMove = [&] {
            PendingMove pm;
            pm.id = pressClip_;
            pm.fromTrack = item->flatTrack();
            pm.toTrack = pm.fromTrack;
            pm.oldStart = item->clip().timelineStart;
            pm.newStart = pm.oldStart;
            pendingMoves_.push_back(pm);
        };

        switch (edit) {
        case TimelineState::EditMode::Select: {
            const ClipItem::Edge edge = item->edgeAt(pressScenePos_);
            if (edge == ClipItem::Edge::Left || edge == ClipItem::Edge::Right) {
                // Edges always trim; don't confuse a deferred Ctrl-toggle with a
                // potential speed drag when the user grabbed a handle.
                pendingCtrlToggle_ = false;
                mode_ = edge == ClipItem::Edge::Left ? Mode::TrimLeft
                                                     : Mode::TrimRight;
                trimRipple_ =
                    (mods & Qt::ShiftModifier) || host_->rippleEnabled();
                trimFlat_ = item->flatTrack();
                trimAnchorStart_ = item->clip().timelineStart;
                trimAnchorEnd_ =
                    item->clip().timelineStart + item->clip().timelineDuration;
                trimCurrent_ = trimAnchorStart_;
            } else {
                // Record the whole selection for a group move; offsets persist.
                // If a deferred Ctrl-toggle is pending, the gesture may be
                // promoted to a speed drag once the drag threshold is crossed.
                for (const auto& entry : host_->clipItems_) {
                    if (!host_->selection().contains(entry.first)) continue;
                    PendingMove pm;
                    pm.id = entry.second->clip().id;
                    pm.fromTrack = entry.second->flatTrack();
                    pm.toTrack = pm.fromTrack;
                    pm.oldStart = entry.second->clip().timelineStart;
                    pm.newStart = pm.oldStart;
                    pendingMoves_.push_back(pm);
                }
                mode_ = Mode::Move;
            }
            break;
        }
        case TimelineState::EditMode::Ripple:
            buildSingleMove();
            mode_ = Mode::Ripple;
            break;
        case TimelineState::EditMode::Slip:
            slipAnchor_ = host_->timeAtX(pressScenePos_.x());
            slipCurrent_ = slipAnchor_;
            mode_ = Mode::Slip;
            break;
        case TimelineState::EditMode::Slide:
            // Slide moves the clip between its two neighbors; require both
            // so the drag can be clamped to their bounds during preview.
            if (editorHasSlideNeighbors(pressLane_, pressClip_)) {
                slideFlat_ = pressLane_;
                slideOriginalStart_ = item->clip().timelineStart;
                slideAnchor_ = host_->rawTimeAtX(pressScenePos_.x());
                slideCurrent_ = slideAnchor_;
                mode_ = Mode::Slide;
            } else {
                mode_ = Mode::None;
            }
            break;
        case TimelineState::EditMode::Roll: {
            ClipId left;
            ClipId right;
            bl::Time boundary{0, {1'000'000, 1}};
            if (seamNear(pressLane_, pressScenePos_.x(), left, right,
                         boundary)) {
                rollFlat_ = pressLane_;
                rollLeftId_ = left;
                rollRightId_ = right;
                rollAnchor_ = boundary;
                rollCurrent_ = boundary;
                mode_ = Mode::Roll;
            } else {
                mode_ = Mode::None;
            }
            break;
        }
        case TimelineState::EditMode::Spacer:
            spacerFlat_ = item->flatTrack();
            spacerAnchor_ = host_->timeAtX(pressScenePos_.x());
            spacerCurrent_ = spacerAnchor_;
            mode_ = Mode::Spacer;
            break;
        case TimelineState::EditMode::Range:
            // Range only acts on the ruler.
            mode_ = Mode::None;
            break;
        case TimelineState::EditMode::Razor: {
            // Razor splits the clip at the click position. When Alt is held,
            // also split every linked (grouped) clip on its own track.
            const bl::Time at = host_->timeAtX(pressScenePos_.x());
            const bl::Clip& clip = item->clip();
            if (at > clip.timelineStart &&
                at < clip.timelineStart + clip.timelineDuration) {
                const bool altHeld = (QApplication::keyboardModifiers() &
                                      Qt::AltModifier) != 0;
                bool ok;
                if (altHeld) {
                    ok = host_->editor().splitLinkedClips(pressLane_, pressClip_, at);
                } else {
                    ok = host_->editor().splitClip(pressLane_, pressClip_, at);
                }
                if (!ok) {
                    host_->reportEditorError();
                }
            }
            mode_ = Mode::None;
            break;
        }
        }
        return;
    }

    // Empty lane area.
    if (pressLane_ >= 0) host_->setActiveTrack(pressLane_);

    if (edit == TimelineState::EditMode::Spacer) {
        if (!mods) host_->clearSelection();
        spacerFlat_ = pressLane_;
        spacerAnchor_ = host_->timeAtX(pressScenePos_.x());
        spacerCurrent_ = spacerAnchor_;
        mode_ = Mode::Spacer;
        return;
    }

    pendingCtrlToggle_ = false;
    // Click = clear, drag = marquee (Ctrl/Shift preserves).
    if (!(mods)) {
        host_->clearSelection();
    }
    mode_ = Mode::Marquee;
    marqueeItem_ =
        scene()->addRect(QRectF(pressScenePos_, pressScenePos_),
                         QPen(QColor(0x4d, 0xa3, 0xf0), 1),
                         QBrush(QColor(0x4d, 0xa3, 0xf0, 40)));
    marqueeItem_->setZValue(120);
}

void TimelineView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QPointF scenePos = mapToScene(event->pos());
        if (const ClipItem* item = clipItemAt(scenePos)) {
            if (item->clip().nestedSequenceId) {
                // Nested clip: open its sub-sequence in a timeline tab. This is
                // view navigation, not a model edit, so no undo step.
                event->accept();
                emit host_->openNestedSequenceRequested(
                    *item->clip().nestedSequenceId);
                return;
            }
        }
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void TimelineView::mouseMoveEvent(QMouseEvent* event) {
    if (mode_ == Mode::None) {
        updateHoverCursor(mapToScene(event->pos()));
        QGraphicsView::mouseMoveEvent(event);
        return;
    }

    if (!(event->buttons() & Qt::LeftButton)) {
        return;
    }

    if (!dragging_) {
        const QPoint delta = event->pos() - pressViewportPos_;
        if (delta.manhattanLength() < kDragStartTolerancePx) return;

        // Phase 4: Ctrl+drag on a clip body in Select mode retimes the clip
        // (speed remap) instead of moving it. A plain Ctrl+click with no drag
        // remains a selection toggle, handled on mouse release.
        // Note: QTest in Qt6 does not preserve modifiers in mouseMove, so we
        // rely on pendingCtrlToggle_ which is set at press time.
        // Also: when the user clicks on body in Select mode, mode_ stays None
        // (no Move mode assigned at press), so the promotion must also accept
        // mode_==None with a non-empty pendingMoves_ set.
        if ((mode_ == Mode::Move ||
             (mode_ == Mode::None && !pendingMoves_.empty())) &&
            host_->editMode() == TimelineState::EditMode::Select) {
            if (pendingCtrlToggle_) {
                ClipItem* item = host_->clipItemFor(pressClip_);
                const bl::Sequence& seq = host_->sequence();
                const bool video =
                    host_->editor().isVideoTrack(seq, pressLane_);
                const int ki = host_->editor().kindIndex(seq, pressLane_);
                const bool trackLocked =
                    !item || pressLane_ < 0 ||
                    pressLane_ >= host_->trackCount() ||
                    (video
                         ? seq.videoTracks[static_cast<size_t>(ki)].locked()
                         : seq.audioTracks[static_cast<size_t>(ki)].locked());
                if (trackLocked) {
                    // Locked tracks refuse speed changes (consistent with other
                    // layout-affecting edits). Cancel the gesture and report.
                    if (item && host_->controller()) {
                        host_->controller()->statusMessage(
                            tr("Cannot change speed: track is locked"));
                    }
                    for (auto& pm : pendingMoves_) {
                        ClipItem* mitem = host_->clipItemFor(pm.id);
                        if (mitem) mitem->clearPreview();
                    }
                    pendingMoves_.clear();
                    pendingCtrlToggle_ = false;
                    mode_ = Mode::None;
                    dragging_ = false;
                    return;
                }
                // Promote the armed move into a speed drag: drop move previews
                // and capture the original speed/duration for retiming.
                for (auto& pm : pendingMoves_) {
                    ClipItem* mitem = host_->clipItemFor(pm.id);
                    if (mitem) mitem->clearPreview();
                }
                pendingMoves_.clear();
                host_->setSelection({pressClip_});
                startSpeedDrag(*item);
                mode_ = Mode::Speed;
            } else {
                // No pending toggle: normal move.
            }
        }

        dragging_ = true;
    }

    const QPointF scenePos = mapToScene(event->pos());
    switch (mode_) {
    case Mode::Scrub:
        host_->setPlayhead(host_->timeAtX(scenePos.x()));
        break;
    case Mode::Move:
        updateMovePreview(scenePos);
        break;
    case Mode::TrimLeft:
        updateTrimPreview(scenePos, true);
        break;
    case Mode::TrimRight:
        updateTrimPreview(scenePos, false);
        break;
    case Mode::Marquee:
        if (marqueeItem_) {
            marqueeItem_->setRect(QRectF(pressScenePos_, scenePos).normalized());
        }
        break;
    case Mode::Range:
        updateRangePreview(scenePos);
        break;
    case Mode::Ripple:
        updateRipplePreview(scenePos);
        break;
    case Mode::Slip:
        updateSlipPreview(scenePos);
        break;
    case Mode::Roll:
        updateRollPreview(scenePos);
        break;
    case Mode::Slide:
        updateSlidePreview(scenePos);
        break;
    case Mode::Spacer:
        updateSpacerPreview(scenePos);
        break;
    case Mode::Speed:
        updateSpeedDrag(scenePos);
        break;
    case Mode::ZoneIn:
        host_->setZoneIn(host_->timeAtX(scenePos.x()));
        break;
    case Mode::ZoneOut:
        host_->setZoneOut(host_->timeAtX(scenePos.x()));
        break;
    default:
        break;
    }
}

void TimelineView::updateMovePreview(const QPointF& scenePos) {
    if (pendingMoves_.empty() || !host_->controller()) return;
    const bl::Sequence& seq = host_->sequence();

    PendingMove* anchor = nullptr;
    for (auto& pm : pendingMoves_) {
        if (pm.id == pressClip_) {
            anchor = &pm;
            break;
        }
    }
    if (!anchor) anchor = &pendingMoves_.front();

    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    const bl::Time snapped =
        host_->snapEnabled()
            ? host_->editor().snapToNearest(seq, raw, snapToleranceFrames(), pressClip_)
            : raw;
    const bl::Time anchorSnap =
        host_->snapEnabled()
            ? host_->editor().snapToNearest(seq, anchor->oldStart + (raw - pressTime_),
                                            snapToleranceFrames(), pressClip_)
            : anchor->oldStart + (raw - pressTime_);
    const bl::Time anchorFinal = anchorSnap < bl::Time{} ? bl::Time{} : anchorSnap;
    const bl::Duration groupOffset = anchorFinal - anchor->oldStart;

    for (auto& pm : pendingMoves_) {
        bl::Time ns = pm.oldStart + groupOffset;
        if (ns < bl::Time{}) ns = bl::Time{};
        pm.newStart = ns;
        ClipItem* item = host_->clipItemFor(pm.id);
        if (!item) continue;
        const QRectF lr = host_->laneRect(pm.fromTrack);
        const QRectF prev(host_->xForTime(ns), lr.top(), item->rect().width(),
                          lr.height());
        item->setPreviewRect(prev);
    }

    if (host_->snapIndicator_ && snapped != raw && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(snapped), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

void TimelineView::updateTrimPreview(const QPointF& scenePos, bool leftEdge) {
    ClipItem* item = host_->clipItemFor(pressClip_);
    if (!item || !host_->controller()) return;
    const bl::Sequence& seq = host_->sequence();

    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    const bl::Time snapped =
        host_->snapEnabled()
            ? host_->editor().snapToNearest(seq, raw, snapToleranceFrames(), pressClip_)
            : raw;
    trimCurrent_ = snapped;

    const QRectF lr = host_->laneRect(trimFlat_);
    if (leftEdge) {
        const qreal x = host_->xForTime(snapped);
        item->setPreviewRect(QRectF(x, lr.top(), host_->xForTime(trimAnchorEnd_) - x, lr.height()));
    } else {
        const qreal x = host_->xForTime(trimAnchorStart_);
        item->setPreviewRect(QRectF(x, lr.top(), host_->xForTime(snapped) - x, lr.height()));
    }

    if (host_->snapIndicator_ && snapped != raw && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(snapped), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

bool TimelineView::seamNear(int track, qreal sceneX, ClipId& leftId,
                            ClipId& rightId, bl::Time& boundary) const {
    if (!host_ || track < 0 || track >= host_->trackCount()) return false;
    const bl::Sequence& seq = host_->sequence();
    const std::vector<Clip>& clips =
        host_->editor().isVideoTrack(seq, track)
            ? seq.videoTracks[static_cast<size_t>(track)].clips()
            : seq.audioTracks[static_cast<size_t>(
                  track - static_cast<int>(seq.videoTracks.size()))]
                  .clips();

    constexpr qreal kSeamTolerancePx = 8.0;
    bool found = false;
    qreal best = 0.0;
    for (size_t i = 0; i + 1 < clips.size(); ++i) {
        const bl::Time leftEnd =
            clips[i].timelineStart + clips[i].timelineDuration;
        if (leftEnd != clips[i + 1].timelineStart) continue;
        const qreal x = host_->xForTime(leftEnd);
        const qreal d = std::abs(x - sceneX);
        if (d <= kSeamTolerancePx && (!found || d < best)) {
            found = true;
            best = d;
            leftId = clips[i].id;
            rightId = clips[i + 1].id;
            boundary = leftEnd;
        }
    }
    return found;
}

bool TimelineView::editorHasSlideNeighbors(int track,
                                           const ClipId& id) const {
    if (!host_ || track < 0 || track >= host_->trackCount()) return false;
    const bl::Sequence& seq = host_->sequence();
    const std::vector<Clip>& clips =
        host_->editor().isVideoTrack(seq, track)
            ? seq.videoTracks[static_cast<size_t>(track)].clips()
            : seq.audioTracks[static_cast<size_t>(
                  track - static_cast<int>(seq.videoTracks.size()))]
                  .clips();
    size_t idx = clips.size();
    for (size_t i = 0; i < clips.size(); ++i) {
        if (clips[i].id == id) {
            idx = i;
            break;
        }
    }
    if (idx == 0 || idx + 1 >= clips.size()) return false;
    const bl::Time leftEnd =
        clips[idx - 1].timelineStart + clips[idx - 1].timelineDuration;
    const bl::Time midEnd = clips[idx].timelineStart + clips[idx].timelineDuration;
    return leftEnd == clips[idx].timelineStart &&
           midEnd == clips[idx + 1].timelineStart;
}

void TimelineView::updateRangePreview(const QPointF& scenePos) {
    const bl::Time t = host_->timeAtX(scenePos.x());
    host_->setZone(rangeAnchor_, t);
}

void TimelineView::updateRipplePreview(const QPointF& scenePos) {
    updateMovePreview(scenePos);
}

void TimelineView::updateSlipPreview(const QPointF& scenePos) {
    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    slipCurrent_ = host_->timeAtX(scenePos.x());
    if (host_->snapIndicator_ && slipCurrent_ != raw && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(slipCurrent_), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

void TimelineView::updateRollPreview(const QPointF& scenePos) {
    if (rollFlat_ < 0) return;
    const bl::Sequence& seq = host_->sequence();
    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    rollCurrent_ = host_->snapEnabled()
                       ? host_->editor().snapToNearest(seq, raw,
                                                       snapToleranceFrames())
                       : raw;

    ClipItem* left = host_->clipItemFor(rollLeftId_);
    ClipItem* right = host_->clipItemFor(rollRightId_);
    if (left && right) {
        const QRectF lr = host_->laneRect(rollFlat_);
        const qreal x = host_->xForTime(rollCurrent_);
        const qreal lx = host_->xForTime(left->clip().timelineStart);
        const qreal rx = host_->xForTime(right->clip().timelineStart +
                                         right->clip().timelineDuration);
        left->setPreviewRect(QRectF(lx, lr.top(), x - lx, lr.height()));
        right->setPreviewRect(QRectF(x, lr.top(), rx - x, lr.height()));
    }

    if (host_->snapIndicator_ && rollCurrent_ != raw && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(rollCurrent_), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

void TimelineView::updateSlidePreview(const QPointF& scenePos) {
    if (slideFlat_ < 0 || pressClip_.empty()) return;
    const bl::Sequence& seq = host_->sequence();
    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    slideCurrent_ = raw;

    // Snap the clip's target start (not the pointer) to frames / neighboring
    // edges, excluding the clip being slid.
    const bl::Time rawTarget = slideOriginalStart_ + (raw - slideAnchor_);
    bl::Time target = rawTarget;
    if (host_->snapEnabled()) {
        target = host_->editor().snapToNearest(seq, target,
                                               snapToleranceFrames(),
                                               pressClip_);
    }
    if (target < bl::Time{}) target = bl::Time{};
    slideTarget_ = target;

    const std::vector<Clip>& clips =
        host_->editor().isVideoTrack(seq, slideFlat_)
            ? seq.videoTracks[static_cast<size_t>(slideFlat_)].clips()
            : seq.audioTracks[static_cast<size_t>(
                  slideFlat_ - static_cast<int>(seq.videoTracks.size()))]
                  .clips();
    size_t idx = clips.size();
    for (size_t i = 0; i < clips.size(); ++i) {
        if (clips[i].id == pressClip_) {
            idx = i;
            break;
        }
    }
    if (idx == 0 || idx + 1 >= clips.size()) return;

    const bl::Time leftStart = clips[idx - 1].timelineStart;
    const bl::Time rightEnd =
        clips[idx + 1].timelineStart + clips[idx + 1].timelineDuration;
    const bl::Time midEnd = target + clips[idx].timelineDuration;
    const QRectF lr = host_->laneRect(slideFlat_);

    ClipItem* left = host_->clipItemFor(clips[idx - 1].id);
    ClipItem* mid = host_->clipItemFor(pressClip_);
    ClipItem* right = host_->clipItemFor(clips[idx + 1].id);
    if (left && target > leftStart) {
        left->setPreviewRect(QRectF(host_->xForTime(leftStart), lr.top(),
                                    host_->xForTime(target) -
                                        host_->xForTime(leftStart),
                                    lr.height()));
    }
    if (mid) {
        mid->setPreviewRect(QRectF(host_->xForTime(target), lr.top(),
                                   host_->xForTime(midEnd) -
                                       host_->xForTime(target),
                                   lr.height()));
    }
    if (right && midEnd < rightEnd) {
        right->setPreviewRect(QRectF(host_->xForTime(midEnd), lr.top(),
                                     host_->xForTime(rightEnd) -
                                         host_->xForTime(midEnd),
                                     lr.height()));
    }

    if (host_->snapIndicator_ && target != rawTarget && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(target), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

void TimelineView::updateSpacerPreview(const QPointF& scenePos) {
    const bl::Time raw = host_->rawTimeAtX(scenePos.x());
    spacerCurrent_ = host_->timeAtX(scenePos.x());
    if (host_->snapIndicator_ && spacerCurrent_ != raw && host_->snapEnabled()) {
        host_->snapIndicator_->setPos(host_->xForTime(spacerCurrent_), 0.0);
        host_->snapIndicator_->setActive(true);
    } else {
        clearSnapIndicator();
    }
}

void TimelineView::commitMove() {
    if (!host_->controller()) return;
    const bool single = pendingMoves_.size() == 1;

    std::vector<TimelineEditController::MoveEntry> entries;
    for (auto& pm : pendingMoves_) {
        if (pm.id == pressClip_ && single) {
            const int target = host_->flatAtY(pressScenePos_.y());
            if (target >= 0 && target < host_->trackCount() &&
                target != pm.fromTrack) {
                pm.toTrack = target;
            }
        }
        TimelineEditController::MoveEntry e;
        e.id = pm.id;
        e.fromTrack = pm.fromTrack;
        e.toTrack = pm.toTrack;
        e.oldStart = pm.oldStart;
        e.newStart = pm.newStart;
        entries.push_back(e);
    }

    if (host_->insertMode()) {
        if (!host_->editor().insertMove(entries)) {
            host_->reportEditorError();
            host_->rebuildFromModel();
        }
    } else if (!host_->editor().groupMove(entries)) {
        host_->rebuildFromModel();
    }
    pendingMoves_.clear();
}

void TimelineView::commitRipple() {
    if (pendingMoves_.empty()) return;
    const PendingMove pm = pendingMoves_.front();
    if (!host_->editor().rippleMove(pm.fromTrack, pm.id, pm.newStart)) {
        host_->reportEditorError();
        host_->rebuildFromModel();
    }
    pendingMoves_.clear();
}

void TimelineView::commitSlip() {
    if (pressClip_.empty()) return;
    const bl::Duration delta = slipCurrent_ - slipAnchor_;
    if (delta == bl::Duration{}) return;
    if (!host_->editor().slipClip(pressLane_, pressClip_, delta)) {
        host_->reportEditorError();
        host_->rebuildFromModel();
    }
}

void TimelineView::commitRoll() {
    if (rollFlat_ < 0) return;
    if (!host_->editor().rollTrim(rollFlat_, rollLeftId_, rollCurrent_)) {
        host_->reportEditorError();
        host_->rebuildFromModel();
    }
    rollFlat_ = -1;
}

void TimelineView::commitSlide() {
    if (slideFlat_ < 0 || pressClip_.empty()) return;
    if (slideTarget_ != slideOriginalStart_) {
        if (!host_->editor().slideClip(slideFlat_, pressClip_, slideTarget_)) {
            host_->reportEditorError();
            host_->rebuildFromModel();
        }
    }
    slideFlat_ = -1;
}

void TimelineView::startSpeedDrag(ClipItem& item) {
    speedDragFlat_ = item.flatTrack();
    speedDragOrigDuration_ = item.clip().timelineDuration;
    speedDragOrigSpeed_ = item.clip().speed;
    speedDragCurrent_ = item.clip().speed;
    speedDragOrigReversed_ = item.clip().speed.reversed;
    item.setSpeedBadge(QStringLiteral("100%"));
}

void TimelineView::updateSpeedDrag(const QPointF& scenePos) {
    ClipItem* item = host_->clipItemFor(pressClip_);
    if (!item || speedDragOrigDuration_ <= bl::Duration{}) return;

    const bl::Rational& fps = host_->sequence().settings.fps;
    const qreal deltaPx = scenePos.x() - pressScenePos_.x();
    const int64_t deltaFrames = static_cast<int64_t>(
        std::llround(deltaPx / std::max(host_->zoom(), 0.001)));
    const int64_t origFrames =
        std::max<int64_t>(1, speedDragOrigDuration_.toFramesAt(fps));
    int64_t newFrames = origFrames + deltaFrames;

    // Crossing the original start flips playback direction relative to the
    // drag start (Kdenlive-style): dragging past zero reverses the clip.
    bool reversed = speedDragOrigReversed_;
    if (newFrames <= 0) {
        reversed = !speedDragOrigReversed_;
        newFrames = std::max<int64_t>(1, 1 - newFrames);
    }

    // Preserve the source range: newSpeed = origSpeed * origFrames / newFrames.
    const int64_t baseNum =
        std::max<int64_t>(1, origFrames *
                                 static_cast<int64_t>(
                                     speedDragOrigSpeed_.rateNum));
    const int64_t baseDen =
        std::max<int64_t>(1, newFrames *
                                 static_cast<int64_t>(
                                     speedDragOrigSpeed_.rateDen));
    const int64_t g = std::gcd(baseNum, baseDen);
    int64_t num = baseNum / g;
    int64_t den = baseDen / g;

    // Clamp speed factor to [10%, 1000%] (1/10 .. 10/1).
    double factor = static_cast<double>(num) / static_cast<double>(den);
    if (factor < kMinSpeedDragRatio) {
        num = 1;
        den = 10;
        factor = kMinSpeedDragRatio;
    } else if (factor > kMaxSpeedDragRatio) {
        num = 10;
        den = 1;
        factor = kMaxSpeedDragRatio;
    }

    speedDragCurrent_.rateNum = static_cast<int32_t>(num);
    speedDragCurrent_.rateDen = static_cast<int32_t>(den);
    speedDragCurrent_.reversed = reversed;

    // Preview the retimed timeline length anchored at the original start.
    // retimedTimelineDuration keeps the source range intact for the clamped
    // speed, which matches Track::setClipSpeed's commit behavior.
    const bl::Duration newTimelineDur = bl::retimedTimelineDuration(
        speedDragOrigDuration_, speedDragOrigSpeed_, speedDragCurrent_);
    const bl::Time start = item->clip().timelineStart;
    const QRectF lane = host_->laneRect(speedDragFlat_);
    const qreal endX = host_->xForTime(start + newTimelineDur);
    const qreal w = std::max<qreal>(1.0, endX - host_->xForTime(start));
    item->setPreviewRect(
        QRectF(host_->xForTime(start), lane.top(), w, lane.height()));

    const int pct = static_cast<int>(std::llround(factor * 100.0));
    QString badge = QStringLiteral("%1%").arg(pct);
    if (reversed) badge += QStringLiteral(" REVERSED");
    item->setSpeedBadge(badge);
}

void TimelineView::commitSpeedDrag() {
    ClipItem* item = host_->clipItemFor(pressClip_);
    if (!item) {
        cancelSpeedDrag();
        return;
    }
    item->clearPreview();
    item->clearSpeedBadge();

    // No-op: speed (including direction) unchanged.
    if (speedDragCurrent_ == speedDragOrigSpeed_) {
        speedDragFlat_ = -1;
        return;
    }

    if (!host_->controller()) {
        speedDragFlat_ = -1;
        return;
    }

    const bl::Sequence& seq = host_->sequence();
    // Collect the pressed clip plus every live linked A/V group member so the
    // pair stays consistent. Each target is (flat, id).
    struct Target {
        int flat;
        bl::ClipId id;
    };
    std::vector<Target> targets;
    auto addTarget = [&](int flat, const bl::ClipId& id) {
        if (flat < 0 || id.empty()) return;
        if (std::any_of(targets.begin(), targets.end(),
                        [&](const Target& t) { return t.id == id; })) {
            return;
        }
        targets.push_back({flat, id});
    };
    addTarget(speedDragFlat_, pressClip_);
    for (const bl::ClipId& member : seq.groupMembers(pressClip_)) {
        // Locate the member's current flat track (it may live on a different
        // lane than the pressed clip, as with linked A/V pairs).
        int memberFlat = -1;
        auto it = host_->clipItems_.find(member);
        if (it != host_->clipItems_.end() && it->second) {
            memberFlat = it->second->flatTrack();
        }
        if (memberFlat >= 0) addTarget(memberFlat, member);
    }

    bl::UndoStack& undoStack = host_->controller()->undoStack();
    const bool macro = targets.size() > 1;
    if (macro) undoStack.beginMacro("Change clip speed");

    bl::ui::ClipEditController speedEditor(host_->controller()->timeline(),
                                           undoStack);
    bool ok = true;
    for (const Target& t : targets) {
        // Locked tracks refuse layout-affecting speed edits.
        if (t.flat < 0 || t.flat >= host_->trackCount()) {
            ok = false;
            continue;
        }
        const bl::Sequence& cur = host_->controller()->timeline().sequence();
        const bool video = host_->editor().isVideoTrack(cur, t.flat);
        const int ki = host_->editor().kindIndex(cur, t.flat);
        const bool locked =
            video ? cur.videoTracks[static_cast<size_t>(ki)].locked()
                  : cur.audioTracks[static_cast<size_t>(ki)].locked();
        if (locked) {
            ok = false;
            continue;
        }
        if (!speedEditor.setSpeed(t.flat, t.id, speedDragCurrent_)) {
            ok = false;
        }
    }

    if (macro) undoStack.endMacro();

    if (!ok) {
        // A refused/partial multi-target edit: report and resync the view to
        // the committed model state.
        host_->controller()->statusMessage(
            tr("Cannot change speed on one or more clips"));
        host_->rebuildFromModel();
    }

    speedDragFlat_ = -1;
}

void TimelineView::cancelSpeedDrag() {
    ClipItem* item = host_->clipItemFor(pressClip_);
    if (item) {
        item->clearPreview();
        item->clearSpeedBadge();
    }
    speedDragFlat_ = -1;
}

void TimelineView::commitSpacer() {
    if (spacerFlat_ < 0) return;
    const bl::Duration delta = spacerCurrent_ - spacerAnchor_;
    if (delta == bl::Duration{}) return;
    const bool ok =
        delta > bl::Duration{}
            ? host_->editor().addSpacer(spacerFlat_, spacerAnchor_, delta)
            : host_->editor().removeSpacer(spacerFlat_, spacerAnchor_, -delta);
    if (!ok) {
        host_->reportEditorError();
        host_->rebuildFromModel();
    }
    spacerFlat_ = -1;
}

void TimelineView::commitTrim(bool leftEdge) {
    const bool ok =
        host_->editor().trimLinked(trimFlat_, pressClip_, trimCurrent_, leftEdge,
                                   trimRipple_);
    if (!ok) {
        host_->reportEditorError();
        host_->rebuildFromModel();
    }
}

void TimelineView::finishMarquee(const QPointF& scenePos, Qt::KeyboardModifiers mods) {
    if (marqueeItem_) {
        const QRectF sel = marqueeItem_->rect();
        scene()->removeItem(marqueeItem_);
        delete marqueeItem_;
        marqueeItem_ = nullptr;

        if (sel.width() >= kDragStartTolerancePx && sel.height() >= kDragStartTolerancePx) {
            QSet<bl::ClipId> selection;
            for (const auto& entry : host_->clipItems_) {
                if (entry.second->sceneBoundingRect().intersects(sel)) {
                    selection.insert(entry.first);
                }
            }
            if (mods & (Qt::ControlModifier | Qt::ShiftModifier)) {
                QSet<bl::ClipId> merged = host_->selection();
                for (const auto& id : selection) merged.insert(id);
                host_->setSelection(merged);
            } else {
                host_->setSelection(selection);
            }
        }
    }
    static_cast<void>(scenePos);
}

void TimelineView::updateHoverCursor(const QPointF& scenePos) {
    const TimelineState::EditMode edit = host_->editMode();
    ClipItem* item = clipItemAt(scenePos);
    Qt::CursorShape shape = Qt::ArrowCursor;

    // A zone edge grabs in any mode while the pointer is over the ruler.
    if (scenePos.y() <= timeline_geometry::kRulerHeight && host_->hasZone()) {
        const qreal x0 = host_->xForTime(host_->zoneIn());
        const qreal x1 = host_->xForTime(host_->zoneOut());
        if (std::abs(scenePos.x() - x0) <= kZoneHandleGrabPx ||
            std::abs(scenePos.x() - x1) <= kZoneHandleGrabPx) {
            viewport()->setCursor(Qt::SizeHorCursor);
            return;
        }
    }

    switch (edit) {
    case TimelineState::EditMode::Slip:
    case TimelineState::EditMode::Slide:
        if (item) shape = Qt::SizeHorCursor;
        break;
    case TimelineState::EditMode::Roll: {
        ClipId left;
        ClipId right;
        bl::Time boundary{0, {1'000'000, 1}};
        const int lane = host_->flatAtY(scenePos.y());
        if (lane >= 0 && seamNear(lane, scenePos.x(), left, right, boundary)) {
            shape = Qt::SplitHCursor;
        }
        break;
    }
    case TimelineState::EditMode::Spacer:
        if (scenePos.y() > timeline_geometry::kRulerHeight) {
            shape = Qt::SplitHCursor;
        }
        break;
    case TimelineState::EditMode::Range:
        if (scenePos.y() <= timeline_geometry::kRulerHeight) {
            shape = Qt::SizeHorCursor;
        }
        break;
    case TimelineState::EditMode::Razor:
        if (item) shape = Qt::CrossCursor;
        break;
    default:
        if (item && item->edgeAt(scenePos) != ClipItem::Edge::None) {
            shape = Qt::SizeHorCursor;
        }
        break;
    }
    viewport()->setCursor(shape);
}

void TimelineView::clearSnapIndicator() {
    if (host_->snapIndicator_) {
        host_->snapIndicator_->setActive(false);
    }
}

// ---------------------------------------------------------------------------
// External drop (media bin row, or OS file-manager payload → timeline).
// ---------------------------------------------------------------------------

bool TimelineView::startDropSession(const std::string& mediaId) {
    clearDropSession();
    ProjectController* controller = host_ ? host_->controller() : nullptr;
    if (!controller || mediaId.empty()) return false;

    const MediaBinItem* entry = nullptr;
    for (const auto& item : controller->mediaBin()) {
        if (item.id == mediaId) {
            entry = &item;
            break;
        }
    }
    if (!entry) {
        reportDropProblem(tr("Media is no longer in the project"));
        return false;
    }

    auto probe = MediaSource::probe(MediaLocator{entry->path});
    if (!probe) {
        reportDropProblem(
            tr("Cannot read media: %1")
                .arg(QString::fromStdString(entry->name)));
        return false;
    }

    DropCandidate candidate;
    candidate.mediaId = mediaId;
    candidate.probe = std::move(probe.value());
    dropSession_.items.push_back(std::move(candidate));
    return true;
}

bool TimelineView::startDropSessionFromFiles(const QStringList& paths) {
    clearDropSession();
    if (!host_ || !host_->controller() || paths.isEmpty()) return false;

    // Probe now, on drag-enter, so the placement ghost can show real durations
    // before the user releases the button. Nothing is imported yet: an
    // abandoned drag must leave the project untouched.
    int skipped = 0;
    for (const QString& path : paths) {
        if (path.isEmpty()) continue;
        auto probe = MediaSource::probe(MediaLocator{path.toStdString()});
        if (!probe) {
            ++skipped;  // unreadable / not media
            continue;
        }
        DropCandidate candidate;
        candidate.path = path;
        candidate.probe = std::move(probe.value());
        dropSession_.items.push_back(std::move(candidate));
    }
    if (dropSession_.items.empty()) {
        dropSession_ = DropSession{};
        reportDropProblem(
            tr("None of the dropped files could be read as media"));
        return false;
    }
    if (skipped > 0) {
        // A partly readable batch still drags, but the user should know some
        // of the files will not come along before they release the drop.
        reportDropProblem(tr("%n dropped file(s) could not be read", nullptr,
                             skipped));
    }
    return true;
}

void TimelineView::dropTargetAt(const QPointF& scenePos, DropTarget& target) const {
    target = DropTarget{};
    if (!host_ || dropSession_.items.empty()) return;

    int lane = host_->flatAtY(scenePos.y());
    const int trackCount = host_->trackCount();
    if (lane < 0 || lane >= trackCount) {
        target.reason = tr("Drop onto a track, not the ruler");
        return;
    }

    const bl::Sequence& seq = host_->sequence();
    // Planned clips are validated against a running copy of the sequence so a
    // multi-file drop does not stack every item on top of the first.
    bl::Sequence working = seq;

    bl::Time cursor = host_->timeAtX(scenePos.x());
    for (size_t i = 0; i < dropSession_.items.size(); ++i) {
        const DropCandidate& candidate = dropSession_.items[i];
        if (!candidate.probe) {
            target.reason = tr("Cannot read this media");
            return;
        }

        const bool hasVideo = !candidate.probe->videoStreams.empty();
        const bool hasAudio = !candidate.probe->audioStreams.empty();
        if (!hasVideo && !hasAudio) {
            target.reason = tr("File has no video or audio streams");
            return;
        }

        const bl::Duration mediaDuration = candidate.probe->duration;
        if (mediaDuration.ticks <= 0) {
            target.reason = tr("Unknown media duration");
            return;
        }

        // The media id is unresolved for an external file (it is assigned on
        // import). A placeholder is fine for planning: only the duration and
        // stream kinds are consulted, and the committed clip is rebuilt with
        // the real id.
        auto clipOpt = makeThreePointClip(
            SourceRef{candidate.mediaId.empty() ? std::string("pending")
                                                : candidate.mediaId,
                      bl::Time{},
                      bl::Time{mediaDuration.ticks, mediaDuration.rate}},
            SpeedRemap{}, std::string());
        if (!clipOpt) {
            target.reason = tr("Cannot build a clip from this media");
            return;
        }
        bl::Clip clip = *clipOpt;
        clip.timelineStart = cursor;

        // The first item must fit exactly where it was dropped, matching the
        // single-item behaviour (an occupied slot rejects the drop rather than
        // silently relocating it). Later items of the same drag spill onto the
        // next compatible lane, which is what makes a multi-file drop usable.
        // `lane` only ever moves downwards across items: a multi-file drop
        // stacks into the lanes below the cursor instead of jumping back up.
        while (lane < trackCount) {
            const bool videoLane = host_->editor().isVideoTrack(working, lane);
            const bool compatible =
                (videoLane && hasVideo) || (!videoLane && hasAudio);
            if (compatible && host_->editor().canPlaceAt(working, lane, clip,
                                                         cursor)) {
                break;
            }
            if (i == 0) {
                // never relocate the item under the cursor
                target.reason =
                    compatible ? tr("That spot is occupied")
                               : tr("No compatible track at the cursor");
                return;
            }
            ++lane;
        }
        if (lane >= trackCount) {
            target.reason = tr("Not enough room for all dropped files");
            return;
        }

        DropPlacement placement;
        placement.flat = lane;
        placement.start = cursor;
        placement.clip = clip;
        target.placements.push_back(std::move(placement));

        // Record the reservation on the working copy so the next item sees it.
        // A failed reservation would leave the next item free to plan into the
        // same space, so treat it as an invalid plan rather than carry on.
        const bool videoLane = host_->editor().isVideoTrack(working, lane);
        const bool reserved =
            videoLane
                ? working.videoTracks[static_cast<size_t>(lane)].addClip(clip)
                : working.audioTracks[static_cast<size_t>(
                      lane - static_cast<int>(working.videoTracks.size()))]
                      .addClip(clip);
        if (!reserved) {
            target.placements.pop_back();
            target.reason = tr("Not enough room for all dropped files");
            return;
        }
        cursor = cursor + clip.timelineDuration;
    }

    target.valid = !target.placements.empty();
}

void TimelineView::hideDropGhosts() {
    for (QGraphicsRectItem* ghost : dropGhosts_) {
        if (ghost) ghost->setVisible(false);
    }
}

void TimelineView::updateDropSession(const QPointF& scenePos) {
    if (dropSession_.items.empty()) return;

    DropTarget target;
    dropTargetAt(scenePos, target);
    dropTarget_ = target;

    if (!target.valid) {
        hideDropGhosts();
        reportDropProblem(target.reason);
        return;
    }
    lastDropReason_.clear();  // a valid plan supersedes any shown refusal

    while (dropGhosts_.size() < target.placements.size()) {
        auto* ghost = new QGraphicsRectItem;
        ghost->setData(0, QString::fromLatin1(kDropGhostObjectName));
        ghost->setPen(QPen(kDropGhostValid, 2));
        ghost->setBrush(QBrush(kDropGhostValid));
        ghost->setOpacity(0.35);
        ghost->setZValue(2000);
        scene()->addItem(ghost);
        dropGhosts_.push_back(ghost);
    }
    for (size_t i = 0; i < dropGhosts_.size(); ++i) {
        QGraphicsRectItem* ghost = dropGhosts_[i];
        if (!ghost) continue;
        if (i >= target.placements.size()) {
            ghost->setVisible(false);  // stale ghost from a longer previous plan
            continue;
        }
        const DropPlacement& placement = target.placements[i];
        const QRectF lane = host_->laneRect(placement.flat);
        const qreal x0 = host_->xForTime(placement.start);
        const qreal x1 = host_->xForTime(placement.start +
                                        placement.clip.timelineDuration);
        ghost->setRect(QRectF(x0, lane.top(), std::max<qreal>(1.0, x1 - x0),
                              lane.height()));
        ghost->setVisible(true);
    }
}

void TimelineView::finishDropSession(const QPointF& scenePos) {
    if (dropSession_.items.empty()) {
        clearDropSession();
        return;
    }
    ProjectController* controller = host_ ? host_->controller() : nullptr;
    if (!controller) {
        clearDropSession();
        return;
    }

    DropTarget target;
    dropTargetAt(scenePos, target);
    if (!target.valid) {
        emit controller->statusMessage(target.reason.isEmpty()
                                           ? QStringLiteral("Cannot place clip here")
                                           : target.reason);
        clearDropSession();
        return;
    }

    // Snapshot the session before touching the model. Importing or adding a
    // clip emits projectChanged/timelineChanged, which rebuilds the view and
    // calls cancelActiveGesture() — that tears the drop session down, so
    // anything still needed after the commit must be copied out first.
    const std::vector<DropCandidate> items = dropSession_.items;
    clearDropSession();

    // Import first: an external file only gets a media-bin id here, and the
    // committed clips must reference the real id. addToMediaBin() is a no-op
    // for a path already in the bin, so re-dropping a known file just reuses
    // the existing entry.
    const bool importing =
        std::any_of(items.begin(), items.end(),
                    [](const DropCandidate& c) { return !c.path.isEmpty(); });

    UndoStack& undoStack = controller->undoStack();
    // A file-manager drop is one user action, so it collapses to one undo step
    // however many files it carried: the imports and the clips go together and
    // revert with a single Ctrl+Z. A media-bin row drag pushes no import, so
    // it stays the plain single "Add clip" command it has always been.
    const bool macro = importing;
    if (macro) undoStack.beginMacro("Import media and add clips");

    std::vector<std::string> ids(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        const DropCandidate& candidate = items[i];
        if (candidate.path.isEmpty()) {
            ids[i] = candidate.mediaId;
            continue;
        }
        const QString path = candidate.path;
        controller->addToMediaBin(path);
        for (const MediaBinItem& item : controller->mediaBin()) {
            if (item.path == path.toStdString()) {
                ids[i] = item.id;
                break;
            }
        }
    }

    int placed = 0;
    for (size_t i = 0; i < target.placements.size() && i < ids.size(); ++i) {
        DropPlacement placement = target.placements[i];
        const std::string& id = ids[i];
        if (id.empty()) continue;

        // Rebuild with the resolved id so the clip points at real media.
        // makeThreePointClip() leaves Clip::id empty, which is exactly what
        // TimelineEditController::addClip() expects (it generates "ui:N").
        auto clipOpt = makeThreePointClip(
            SourceRef{id, placement.clip.source.sourceIn,
                      placement.clip.source.sourceOut},
            placement.clip.speed, placement.clip.name);
        if (!clipOpt) continue;
        clipOpt->timelineStart = placement.start;
        if (host_->editor().addClip(placement.flat, *clipOpt)) ++placed;
    }

    if (macro) undoStack.endMacro();

    if (placed > 0) {
        if (macro) {
            emit controller->statusMessage(
                tr("Imported %n clip(s)", nullptr, placed));
        } else {
            const DropCandidate& candidate = items.front();
            const QString label = candidate.path.isEmpty()
                                      ? QString::fromStdString(candidate.mediaId)
                                      : QFileInfo(candidate.path).fileName();
            emit controller->statusMessage(
                QStringLiteral("Added %1").arg(label));
        }
    } else {
        emit controller->statusMessage(QStringLiteral("Cannot place clip here"));
    }
    if (placed != static_cast<int>(target.placements.size())) {
        // A partial placement is still consistent with the planned layout, but
        // repaint so the view matches the model that actually landed.
        host_->rebuildFromModel();
    }
}

void TimelineView::clearDropSession() {
    for (QGraphicsRectItem* ghost : dropGhosts_) {
        if (!ghost) continue;
        if (scene()) scene()->removeItem(ghost);
        delete ghost;
    }
    dropGhosts_.clear();
    dropSession_ = DropSession{};
    dropTarget_ = DropTarget{};
    lastDropReason_.clear();
}

void TimelineView::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasFormat(QString::fromLatin1(kMediaBinMime))) {
        const std::string mediaId =
            QString::fromLatin1(event->mimeData()->data(
                                    QString::fromLatin1(kMediaBinMime)))
                .toStdString();
        // On failure startDropSession() has already reported why (missing
        // media, unreadable file) — a refused drag is never silent.
        if (startDropSession(mediaId)) {
            event->acceptProposedAction();
            return;
        }
    } else {
        const QStringList paths =
            media_bin_detail::localFilePaths(event->mimeData());
        // Foreign payloads (plain text etc.) produce an empty path list and
        // are ignored without a status message; a real file drag that cannot
        // be read reports why inside startDropSessionFromFiles().
        if (!paths.isEmpty() && startDropSessionFromFiles(paths)) {
            // Media files dragged straight from the file manager: imported
            // into the bin and placed on the timeline by the drop.
            event->acceptProposedAction();
            return;
        }
    }
    event->ignore();
}

void TimelineView::reportDropProblem(const QString& reason) {
    if (reason.isEmpty() || reason == lastDropReason_) return;
    lastDropReason_ = reason;
    if (host_ && host_->controller()) {
        emit host_->controller()->statusMessage(reason);
    }
}

void TimelineView::dragMoveEvent(QDragMoveEvent* event) {
    if (!dropSession_.items.empty()) {
        updateDropSession(mapToScene(event->position().toPoint()));
        if (dropTarget_.valid) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
        return;
    }
    event->ignore();
}

void TimelineView::dragLeaveEvent(QDragLeaveEvent* event) {
    clearDropSession();
    QGraphicsView::dragLeaveEvent(event);
}

void TimelineView::dropEvent(QDropEvent* event) {
    if (!dropSession_.items.empty()) {
        finishDropSession(mapToScene(event->position().toPoint()));
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void TimelineView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QGraphicsView::mouseReleaseEvent(event);
        return;
    }

    const QPointF scenePos = mapToScene(event->pos());
    switch (mode_) {
    case Mode::Scrub:
        if (dragging_) host_->setPlayhead(host_->timeAtX(scenePos.x()));
        break;
    case Mode::Move:
        if (dragging_) {
            pressScenePos_.setY(scenePos.y());
            commitMove();
        } else if (pendingCtrlToggle_ && !ctrlToggleId_.empty()) {
            // Ctrl+click on a clip body with no drag: toggle selection now.
            QSet<bl::ClipId> sel = host_->selection();
            if (sel.contains(ctrlToggleId_)) {
                sel.remove(ctrlToggleId_);
            } else {
                sel.insert(ctrlToggleId_);
            }
            host_->setSelection(sel);
        }
        break;
    case Mode::TrimLeft:
        if (dragging_) commitTrim(true);
        break;
    case Mode::TrimRight:
        if (dragging_) commitTrim(false);
        break;
    case Mode::Marquee:
        finishMarquee(scenePos, event->modifiers());
        break;
    case Mode::Range:
        if (!dragging_) host_->clearZone();
        break;
    case Mode::Ripple:
        if (dragging_) {
            commitRipple();
        }
        break;
    case Mode::Slip:
        if (dragging_) commitSlip();
        break;
    case Mode::Roll:
        if (dragging_) commitRoll();
        break;
    case Mode::Slide:
        if (dragging_) commitSlide();
        break;
    case Mode::Spacer:
        if (dragging_) commitSpacer();
        break;
    case Mode::Speed:
        if (dragging_) commitSpeedDrag();
        break;
    default:
        break;
    }

    pendingCtrlToggle_ = false;
    ctrlToggleId_.clear();
    clearSnapIndicator();
    mode_ = Mode::None;
    dragging_ = false;
    updateHoverCursor(scenePos);
}

void TimelineView::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Delete:
        performDelete(host_->rippleEnabled());
        event->accept();
        return;
    case Qt::Key_Backspace:
        performDelete(true);
        event->accept();
        return;
    case Qt::Key_S:
        if (!(event->modifiers() & Qt::ControlModifier)) {
            performSplit();
            event->accept();
            return;
        }
        break;
    case Qt::Key_A:
        if (event->modifiers() & Qt::ControlModifier) {
            performSelectAll();
            event->accept();
            return;
        }
        break;
    case Qt::Key_C:
        if (event->modifiers() & Qt::ControlModifier) {
            host_->copySelection();
            event->accept();
            return;
        }
        break;
    case Qt::Key_X:
        if (event->modifiers() & Qt::ControlModifier) {
            host_->cutSelection();
            event->accept();
            return;
        }
        break;
    case Qt::Key_V:
        if (event->modifiers() & Qt::ControlModifier) {
            host_->pasteAtPlayhead();
            event->accept();
            return;
        }
        break;
    case Qt::Key_M:
        // Add a sequence marker at the playhead (with or without Ctrl).
        if (!(event->modifiers() & (Qt::ShiftModifier | Qt::AltModifier))) {
            host_->addMarkerAt(host_->playhead());
            event->accept();
            return;
        }
        break;
    case Qt::Key_G:
        if (event->modifiers() & Qt::ControlModifier) {
            if (event->modifiers() & Qt::ShiftModifier) {
                // Ungroup: find any selected clip that's in a group and ungroup it.
                for (const auto& entry : host_->clipItems_) {
                    if (host_->selection().contains(entry.first)) {
                        host_->editor().ungroupClips(entry.second->flatTrack(), entry.first);
                        break;
                    }
                }
            } else {
                // Group: collect selected clips and pass to groupClips.
                std::vector<std::pair<int, bl::ClipId>> members;
                for (const auto& entry : host_->clipItems_) {
                    if (host_->selection().contains(entry.first)) {
                        members.push_back({entry.second->flatTrack(), entry.first});
                    }
                }
                if (members.size() >= 2) {
                    host_->editor().groupClips(members);
                } else if (host_->controller()) {
                    host_->controller()->statusMessage(
                        tr("Select at least two clips to group"));
                }
            }
            event->accept();
            return;
        }
        break;
    default:
        break;
    }
    QGraphicsView::keyPressEvent(event);
}

// Right-click menus: on a marker (rename/delete), on the ruler (marker + zone
// commands at the clicked time), on a clip (clipboard / edit / enable), or on
// empty lane space (paste / select all). Everything funnels through the
// panel's undoable operations so the menu and the shortcuts stay in sync.
void TimelineView::contextMenuEvent(QContextMenuEvent* event) {
    if (!host_) {
        QGraphicsView::contextMenuEvent(event);
        return;
    }
    const QPointF scenePos = mapToScene(event->pos());
    const bl::Time at = host_->rawTimeAtX(scenePos.x());
    const qreal pxPerFrame = std::max<qreal>(host_->zoom(), 1e-6);
    const int hitRadius =
        std::max(1, static_cast<int>(std::llround(6.0 / pxPerFrame)));

    QMenu menu(this);

    // 1) A clip marker under the cursor wins: edit/delete with its comment.
    // Checking this before sequence markers lets clip-local cues win when both
    // kinds happen to overlap the clicked frame.
    ClipItem* hoveredClip = clipItemAt(scenePos);
    if (hoveredClip) {
        bl::Duration offset;
        if (host_->clipMarkerNear(hoveredClip->clip().id, at, hitRadius,
                                  offset)) {
            const auto idx = hoveredClip->clip().findMarkerAt(offset);
            const bl::ClipMarker* marker =
                idx ? &hoveredClip->clip().markers[*idx] : nullptr;
            QAction* editAct = menu.addAction(tr("Edit Clip Marker…"));
            QAction* deleteAct = menu.addAction(tr("Delete Clip Marker"));
            QAction* picked = menu.exec(event->globalPos());
            if (picked == editAct && marker) {
                ClipMarkerDialog dialog(
                    QString::fromStdString(marker->label),
                    QString::fromStdString(marker->comment), marker->color,
                    this);
                if (dialog.exec() == QDialog::Accepted) {
                    bl::ClipMarker revised = *marker;
                    revised.label = dialog.label().toStdString();
                    revised.comment = dialog.comment().toStdString();
                    revised.color = dialog.color();
                    host_->editClipMarker(hoveredClip->clip().id, offset,
                                          revised);
                }
            } else if (picked == deleteAct) {
                host_->removeClipMarker(hoveredClip->clip().id, offset);
            }
            event->accept();
            return;
        }
    }

    // 2) A sequence marker under the cursor: rename/delete it.
    bl::Time markerPos;
    if (host_->markerNear(at, hitRadius, markerPos)) {
        const auto idx = host_->sequence().findMarkerAt(markerPos);
        const QString label =
            idx ? QString::fromStdString(host_->sequence().markers[*idx].label)
                : QString();
        QAction* renameAct = menu.addAction(tr("Rename Marker…"));
        QAction* commentAct = menu.addAction(tr("Edit Comment…"));
        QAction* deleteAct = menu.addAction(tr("Delete Marker"));
        QAction* picked = menu.exec(event->globalPos());
        if (picked == renameAct) {
            bool ok = false;
            const QString text =
                QInputDialog::getText(this, tr("Rename Marker"), tr("Label:"),
                                      QLineEdit::Normal, label, &ok);
            if (ok) host_->renameMarkerAt(markerPos, text);
        } else if (picked == commentAct && idx) {
            const QString oldComment = QString::fromStdString(
                host_->sequence().markers[*idx].comment);
            bool ok = false;
            const QString text = QInputDialog::getMultiLineText(
                this, tr("Marker Comment"), tr("Comment:"), oldComment, &ok);
            if (ok) host_->setMarkerCommentAt(markerPos, text);
        } else if (picked == deleteAct) {
            host_->removeMarkerAt(markerPos);
        }
        event->accept();
        return;
    }

    // 3) The ruler band: marker + zone commands anchored at the click.
    if (scenePos.y() <= timeline_geometry::kRulerHeight) {
        QAction* addMarker = menu.addAction(tr("Add Marker Here"));
        menu.addSeparator();
        QAction* setIn = menu.addAction(tr("Set Zone In Here"));
        QAction* setOut = menu.addAction(tr("Set Zone Out Here"));
        QAction* clearZone =
            host_->hasZone() ? menu.addAction(tr("Clear Zone")) : nullptr;
        QAction* picked = menu.exec(event->globalPos());
        if (picked == addMarker) {
            host_->addMarkerAt(at);
        } else if (picked == setIn) {
            host_->setZoneIn(at);
        } else if (picked == setOut) {
            host_->setZoneOut(at);
        } else if (picked != nullptr && picked == clearZone) {
            host_->clearZone();
        }
        event->accept();
        return;
    }

    // 4) A clip: act on the whole selection, ensuring the clip is in it.
    if (ClipItem* item = hoveredClip) {
        if (!host_->selection().contains(item->clip().id)) {
            host_->setSelection(QSet<bl::ClipId>{item->clip().id});
        }
        const bool enabled = item->clip().enabled;
        QAction* cutAct = menu.addAction(tr("Cut"));
        QAction* copyAct = menu.addAction(tr("Copy"));
        QAction* pasteAct = menu.addAction(tr("Paste"));
        pasteAct->setEnabled(host_->editor().hasClipboard());
        menu.addSeparator();
        QAction* splitAct = menu.addAction(tr("Split at Playhead"));
        QAction* deleteAct = menu.addAction(tr("Delete"));
        QAction* rippleDeleteAct = menu.addAction(tr("Ripple Delete"));
        menu.addSeparator();
        QAction* toggleAct =
            menu.addAction(enabled ? tr("Disable") : tr("Enable"));
        menu.addSeparator();
        // Proxy override actions (per-clip)
        QAction* useProxyAct = menu.addAction(tr("Use Proxy"));
        useProxyAct->setCheckable(true);
        useProxyAct->setChecked(host_->clipProxyOverride(item->clip().id).value_or(false));
        QAction* useOriginalAct = menu.addAction(tr("Use Original"));
        useOriginalAct->setCheckable(true);
        useOriginalAct->setChecked(host_->clipProxyOverride(item->clip().id) == false);
        // Make them mutually exclusive
        QActionGroup* proxyGroup = new QActionGroup(this);
        proxyGroup->addAction(useProxyAct);
        proxyGroup->addAction(useOriginalAct);
        proxyGroup->setExclusive(true);
        menu.addSeparator();
        QAction* zoneInAct = menu.addAction(tr("Set Zone In Here"));
        QAction* zoneOutAct = menu.addAction(tr("Set Zone Out Here"));
        menu.addSeparator();
        QAction* addClipMarkerAct =
            menu.addAction(tr("Add Clip Marker Here"));
        // Titles carry their stored design, so they can be re-opened in the
        // Title Editor straight from the clip they are on.
        QAction* editTitleAct = nullptr;
        if (host_->controller() &&
            !host_->controller()
                 ->titleSpecFor(item->clip().source.mediaItemId)
                 .is_null()) {
            menu.addSeparator();
            editTitleAct = menu.addAction(tr("Edit Title…"));
        }
        QAction* picked = menu.exec(event->globalPos());
        if (picked == cutAct) {
            host_->cutSelection();
        } else if (picked == copyAct) {
            host_->copySelection();
        } else if (picked == pasteAct) {
            host_->pasteAtPlayhead();
        } else if (picked == splitAct) {
            performSplit();
        } else if (picked == deleteAct) {
            performDelete(host_->rippleEnabled());
        } else if (picked == rippleDeleteAct) {
            performDelete(true);
        } else if (picked == toggleAct) {
            // Toggle every selected clip to the opposite of the clicked one.
            std::vector<std::pair<int, bl::ClipId>> clips;
            for (const auto& entry : host_->clipItems_) {
                if (host_->selection().contains(entry.first)) {
                    clips.push_back({entry.second->flatTrack(), entry.first});
                }
            }
            for (const auto& [flat, id] : clips) {
                host_->editor().setClipEnabled(flat, id, !enabled);
            }
        } else if (picked == useProxyAct) {
            // Apply "Use Proxy" to all selected clips
            for (const auto& entry : host_->clipItems_) {
                if (host_->selection().contains(entry.first)) {
                    host_->setClipProxyOverride(entry.first, true);
                }
            }
        } else if (picked == useOriginalAct) {
            // Apply "Use Original" to all selected clips
            for (const auto& entry : host_->clipItems_) {
                if (host_->selection().contains(entry.first)) {
                    host_->setClipProxyOverride(entry.first, false);
                }
            }
        } else if (picked == zoneInAct) {
            host_->setZoneIn(at);
        } else if (picked == zoneOutAct) {
            host_->setZoneOut(at);
        } else if (picked == addClipMarkerAct) {
            ClipMarkerDialog dialog(tr("Marker"), QString(), 3, this);
            if (dialog.exec() == QDialog::Accepted) {
                host_->addClipMarker(item->clip().id, at, dialog.label(),
                                     dialog.comment(), dialog.color());
            }
        } else if (editTitleAct && picked == editTitleAct) {
            emit host_->editTitleRequested(item->clip().source.mediaItemId);
        }
        event->accept();
        return;
    }

    // 5) Empty lane space.
    QAction* pasteAct = menu.addAction(tr("Paste"));
    pasteAct->setEnabled(host_->editor().hasClipboard());
    QAction* addMarker = menu.addAction(tr("Add Marker Here"));
    menu.addSeparator();
    QAction* removeSpaceAct = menu.addAction(tr("Remove Space at Playhead"));
    QAction* removeAllSpacesAct =
        menu.addAction(tr("Remove All Spaces After Playhead"));
    QAction* removeAllSpacesSeqAct =
        menu.addAction(tr("Remove All Spaces in Sequence After Playhead"));
    menu.addSeparator();
    QAction* selectAllAct = menu.addAction(tr("Select All"));
    QAction* picked = menu.exec(event->globalPos());
    if (picked == pasteAct) {
        host_->pasteAt(at);
    } else if (picked == addMarker) {
        host_->addMarkerAt(at);
    } else if (picked == removeSpaceAct) {
        host_->removeSpaceAtPlayhead();
    } else if (picked == removeAllSpacesAct) {
        host_->removeAllSpacesAfterPlayhead();
    } else if (picked == removeAllSpacesSeqAct) {
        host_->removeAllSpacesInSequenceAfterPlayhead();
    } else if (picked == selectAllAct) {
        performSelectAll();
    }
    event->accept();
}

void TimelineView::performDelete(bool ripple) {
    struct Ref {
        bl::ClipId id;
        int flat;
    };
    std::vector<Ref> refs;
    for (const auto& entry : host_->clipItems_) {
        if (host_->selection().contains(entry.first)) {
            refs.push_back({entry.first, entry.second->flatTrack()});
        }
    }
    if (refs.empty()) return;
    // Convert to (flat, id) pairs for the atomic removeClips.
    std::vector<std::pair<int, bl::ClipId>> clips;
    clips.reserve(refs.size());
    for (const auto& ref : refs) clips.push_back({ref.flat, ref.id});
    if (!host_->editor().removeClips(clips, ripple)) {
        host_->reportEditorError();
    }
    host_->clearSelection();
}

void TimelineView::performSplit() {
    const bl::Time at = host_->playhead();
    struct Ref {
        bl::ClipId id;
        int flat;
    };
    std::vector<Ref> refs;
    for (const auto& entry : host_->clipItems_) {
        if (!host_->selection().isEmpty() &&
            !host_->selection().contains(entry.first)) {
            continue;
        }
        const bl::Clip& c = entry.second->clip();
        if (c.timelineStart < at && c.timelineStart + c.effectiveDuration() > at) {
            refs.push_back({entry.first, entry.second->flatTrack()});
        }
    }
    for (const auto& ref : refs) {
        host_->editor().splitClip(ref.flat, ref.id, at);
    }
}

void TimelineView::performSelectAll() {
    QSet<bl::ClipId> all;
    for (const auto& entry : host_->clipItems_) {
        all.insert(entry.first);
    }
    host_->setSelection(all);
}

void TimelineView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const qreal factor = event->angleDelta().y() > 0 ? 1.2 : 1.0 / 1.2;
        const qreal target = host_->zoom() * factor;
        const qreal clamped = std::clamp(target, kMinZoom, kMaxZoom);
        if (clamped != host_->zoom()) {
            host_->setZoom(clamped);
        }
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

// ---------------------------------------------------------------------------
// TimelinePanel
// ---------------------------------------------------------------------------
TimelinePanel::TimelinePanel(ProjectController* controller, QWidget* parent)
    : QWidget(parent), controller_(controller) {
    setObjectName(QStringLiteral("TimelinePanel"));
    setAttribute(Qt::WA_StyledBackground, true);

    scene_ = new QGraphicsScene(this);
    scene_->setBackgroundBrush(kBackground);

    view_ = new TimelineView(this, this);
    view_->setScene(scene_);

    header_ = new TrackHeader(this, this);

    auto* topBar = new QHBoxLayout;
    topBar->setContentsMargins(2, 2, 2, 2);
    topBar->setSpacing(4);

    snapCheck_ = new QCheckBox(tr("Snap"), this);
    snapCheck_->setChecked(true);
    connect(snapCheck_, &QCheckBox::toggled, this, &TimelinePanel::setSnapEnabled);

    zoomOut_ = new QToolButton(this);
    zoomOut_->setText(QStringLiteral("-"));
    zoomOut_->setToolTip(tr("Zoom out"));
    zoomIn_ = new QToolButton(this);
    zoomIn_->setText(QStringLiteral("+"));
    zoomIn_->setToolTip(tr("Zoom in"));
    zoomLabel_ = new QLabel(this);
    zoomLabel_->setAlignment(Qt::AlignCenter);
    zoomLabel_->setFixedWidth(56);

    // Phase 3 item 5: playhead position readout in the ruler's units.
    positionLabel_ = new QLabel(this);
    positionLabel_->setObjectName(QStringLiteral("timelinePosition"));
    positionLabel_->setAlignment(Qt::AlignCenter);
    positionLabel_->setFixedWidth(104);
    positionLabel_->setToolTip(tr("Playhead position"));

    addVideoBtn_ = new QToolButton(this);
    addVideoBtn_->setObjectName(QStringLiteral("addVideoTrackButton"));
    addVideoBtn_->setText(QStringLiteral("+V"));
    addVideoBtn_->setToolTip(tr("Add video track"));
    addVideoBtn_->setAutoRaise(true);
    addVideoBtn_->setFocusPolicy(Qt::NoFocus);
    addAudioBtn_ = new QToolButton(this);
    addAudioBtn_->setObjectName(QStringLiteral("addAudioTrackButton"));
    addAudioBtn_->setText(QStringLiteral("+A"));
    addAudioBtn_->setToolTip(tr("Add audio track"));
    addAudioBtn_->setAutoRaise(true);
    addAudioBtn_->setFocusPolicy(Qt::NoFocus);

    // Lane layout picker (Kdenlive parity): Normal / Mixed / Mixed reverse.
    laneOrderCombo_ = new QComboBox(this);
    laneOrderCombo_->setObjectName(QStringLiteral("laneOrderCombo"));
    laneOrderCombo_->setToolTip(tr("Track layout"));
    laneOrderCombo_->setFocusPolicy(Qt::NoFocus);
    laneOrderCombo_->addItem(
        tr("Normal"),
        static_cast<int>(timeline_geometry::LaneOrder::Split));
    laneOrderCombo_->addItem(
        tr("Mixed"),
        static_cast<int>(timeline_geometry::LaneOrder::Mixed));
    laneOrderCombo_->addItem(
        tr("Mixed reverse"),
        static_cast<int>(timeline_geometry::LaneOrder::MixedReverse));

    // Edit-mode picker (Kdenlive parity): Select / Range / Ripple / Roll /
    // Slip / Spacer / Razor / Slide. Ordered to match EditMode (whose values
    // are persisted), so append-only additions keep saved layouts valid.
    editModeCombo_ = new QComboBox(this);
    editModeCombo_->setObjectName(QStringLiteral("editModeCombo"));
    editModeCombo_->setToolTip(tr("Timeline edit mode"));
    editModeCombo_->setFocusPolicy(Qt::NoFocus);
    const struct {
        TimelineState::EditMode mode;
        const char* label;
    } kModes[] = {
        {TimelineState::EditMode::Select, QT_TR_NOOP("Select")},
        {TimelineState::EditMode::Range, QT_TR_NOOP("Range")},
        {TimelineState::EditMode::Ripple, QT_TR_NOOP("Ripple")},
        {TimelineState::EditMode::Roll, QT_TR_NOOP("Roll")},
        {TimelineState::EditMode::Slip, QT_TR_NOOP("Slip")},
        {TimelineState::EditMode::Spacer, QT_TR_NOOP("Spacer")},
        {TimelineState::EditMode::Razor, QT_TR_NOOP("Razor")},
        {TimelineState::EditMode::Slide, QT_TR_NOOP("Slide")},
    };
    for (const auto& entry : kModes) {
        editModeCombo_->addItem(tr(entry.label),
                                static_cast<int>(entry.mode));
    }

    insertModeBtn_ = new QToolButton(this);
    insertModeBtn_->setObjectName(QStringLiteral("insertModeButton"));
    insertModeBtn_->setText(tr("Insert"));
    insertModeBtn_->setToolTip(tr("Insert clips (ripple) instead of overwriting"));
    insertModeBtn_->setCheckable(true);
    insertModeBtn_->setChecked(state_.insertMode);
    insertModeBtn_->setAutoRaise(true);
    insertModeBtn_->setFocusPolicy(Qt::NoFocus);

    rippleBtn_ = new QToolButton(this);
    rippleBtn_->setObjectName(QStringLiteral("rippleButton"));
    rippleBtn_->setText(tr("Ripple"));
    rippleBtn_->setToolTip(tr("Ripple delete and trim"));
    rippleBtn_->setCheckable(true);
    rippleBtn_->setChecked(state_.ripple);
    rippleBtn_->setAutoRaise(true);
    rippleBtn_->setFocusPolicy(Qt::NoFocus);

    // A/V auto-split (Phase 6): drop an A/V clip as a linked video+audio pair.
    avSplitBtn_ = new QToolButton(this);
    avSplitBtn_->setObjectName(QStringLiteral("avSplitButton"));
    avSplitBtn_->setText(tr("A/V"));
    avSplitBtn_->setToolTip(
        tr("Drop A/V clips as linked video + audio halves"));
    avSplitBtn_->setCheckable(true);
    avSplitBtn_->setChecked(state_.autoSplitAv);
    avSplitBtn_->setAutoRaise(true);
    avSplitBtn_->setFocusPolicy(Qt::NoFocus);

    // Global "Use Proxies" toggle: when on, preview uses proxy files if available.
    useProxyBtn_ = new QToolButton(this);
    useProxyBtn_->setObjectName(QStringLiteral("useProxyButton"));
    useProxyBtn_->setText(tr("Proxy"));
    useProxyBtn_->setToolTip(tr("Use proxy files for preview (when available)"));
    useProxyBtn_->setCheckable(true);
    useProxyBtn_->setChecked(state_.useProxies);
    useProxyBtn_->setAutoRaise(true);
    useProxyBtn_->setFocusPolicy(Qt::NoFocus);

    // Phase 3: toggle the color-tag bar and effect-name chips on clips.
    clipLabelsBtn_ = new QToolButton(this);
    clipLabelsBtn_->setObjectName(QStringLiteral("clipLabelsButton"));
    clipLabelsBtn_->setText(tr("Labels"));
    clipLabelsBtn_->setToolTip(
        tr("Show color tags and effect names on timeline clips"));
    clipLabelsBtn_->setCheckable(true);
    clipLabelsBtn_->setChecked(state_.showClipLabels);
    clipLabelsBtn_->setAutoRaise(true);
    clipLabelsBtn_->setFocusPolicy(Qt::NoFocus);

    // Phase 3 item 4: toggle marker label/comment text on the ruler.
    markerCommentsBtn_ = new QToolButton(this);
    markerCommentsBtn_->setObjectName(
        QStringLiteral("markerCommentsButton"));
    markerCommentsBtn_->setText(tr("Comments"));
    markerCommentsBtn_->setToolTip(
        tr("Show sequence marker labels and comments on the ruler"));
    markerCommentsBtn_->setCheckable(true);
    markerCommentsBtn_->setChecked(state_.showMarkerComments);
    markerCommentsBtn_->setAutoRaise(true);
    markerCommentsBtn_->setFocusPolicy(Qt::NoFocus);

    // Phase 3 item 5: switch the playhead readout and ruler labels between
    // timecode and plain frame counts (the Kdenlive position-unit toggle).
    showFramesBtn_ = new QToolButton(this);
    showFramesBtn_->setObjectName(QStringLiteral("showFramesButton"));
    showFramesBtn_->setText(tr("Frames"));
    showFramesBtn_->setToolTip(
        tr("Show positions as frame numbers instead of timecode"));
    showFramesBtn_->setCheckable(true);
    showFramesBtn_->setChecked(state_.showFrames);
    showFramesBtn_->setAutoRaise(true);
    showFramesBtn_->setFocusPolicy(Qt::NoFocus);

    // Timeline zone (Phase 5): set the in/out points at the playhead and clear.
    zoneInBtn_ = new QToolButton(this);
    zoneInBtn_->setObjectName(QStringLiteral("zoneInButton"));
    zoneInBtn_->setText(tr("Set In"));
    zoneInBtn_->setToolTip(tr("Set the timeline zone in point at the playhead"));
    zoneInBtn_->setAutoRaise(true);
    zoneInBtn_->setFocusPolicy(Qt::NoFocus);

    zoneOutBtn_ = new QToolButton(this);
    zoneOutBtn_->setObjectName(QStringLiteral("zoneOutButton"));
    zoneOutBtn_->setText(tr("Set Out"));
    zoneOutBtn_->setToolTip(tr("Set the timeline zone out point at the playhead"));
    zoneOutBtn_->setAutoRaise(true);
    zoneOutBtn_->setFocusPolicy(Qt::NoFocus);

    clearZoneBtn_ = new QToolButton(this);
    clearZoneBtn_->setObjectName(QStringLiteral("clearZoneButton"));
    clearZoneBtn_->setText(tr("Clear Zone"));
    clearZoneBtn_->setToolTip(tr("Delete the timeline zone"));
    clearZoneBtn_->setAutoRaise(true);
    clearZoneBtn_->setFocusPolicy(Qt::NoFocus);

    // Logarithmic zoom slider mirroring the +/- buttons and Ctrl+wheel.
    zoomSlider_ = new QSlider(Qt::Horizontal, this);
    zoomSlider_->setObjectName(QStringLiteral("zoomSlider"));
    zoomSlider_->setRange(0, kZoomSliderSteps);
    zoomSlider_->setFixedWidth(120);
    zoomSlider_->setToolTip(tr("Zoom"));
    zoomSlider_->setFocusPolicy(Qt::NoFocus);
    zoomSlider_->setValue(zoomToSlider(pxPerFrame_));

    // Vertical zoombar (Phase 3 item 5): scale lane heights for tall timelines.
    vZoomSlider_ = new QSlider(Qt::Vertical, this);
    vZoomSlider_->setObjectName(QStringLiteral("verticalZoomSlider"));
    vZoomSlider_->setRange(0, kZoomSliderSteps);
    vZoomSlider_->setFixedWidth(16);
    vZoomSlider_->setToolTip(tr("Vertical zoom"));
    vZoomSlider_->setFocusPolicy(Qt::NoFocus);
    vZoomSlider_->setValue(verticalZoomToSlider(state_.verticalZoom));

    fitBtn_ = new QToolButton(this);
    fitBtn_->setObjectName(QStringLiteral("fitZoomButton"));
    fitBtn_->setText(QStringLiteral("Fit"));
    fitBtn_->setToolTip(tr("Fit timeline to view"));
    fitBtn_->setAutoRaise(true);
    fitBtn_->setFocusPolicy(Qt::NoFocus);

    connect(zoomIn_, &QToolButton::clicked, this, [this] { setZoom(zoom() * 1.2); });
    connect(zoomOut_, &QToolButton::clicked, this, [this] { setZoom(zoom() / 1.2); });
    connect(addVideoBtn_, &QToolButton::clicked, this, [this] { addTrack(true); });
    connect(addAudioBtn_, &QToolButton::clicked, this, [this] { addTrack(false); });
    connect(zoomSlider_, &QSlider::valueChanged, this,
            [this](int value) { setZoom(sliderToZoom(value)); });
    connect(vZoomSlider_, &QSlider::valueChanged, this, [this](int value) {
        setVerticalZoom(sliderToVerticalZoom(value));
    });
    connect(showFramesBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setShowFrames);
    connect(fitBtn_, &QToolButton::clicked, this,
            &TimelinePanel::fitZoomToViewport);
    connect(laneOrderCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                const int orderValue = laneOrderCombo_->itemData(index).toInt();
                setLaneOrder(
                    static_cast<timeline_geometry::LaneOrder>(orderValue));
            });
    connect(editModeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                const int modeValue = editModeCombo_->itemData(index).toInt();
                setEditMode(static_cast<TimelineState::EditMode>(modeValue));
            });
    connect(insertModeBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setInsertMode);
    connect(rippleBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setRippleEnabled);
    connect(avSplitBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setAutoSplitAv);
    connect(useProxyBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setUseProxies);
    connect(clipLabelsBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setShowClipLabels);
    connect(markerCommentsBtn_, &QToolButton::toggled, this,
            &TimelinePanel::setShowMarkerComments);
    connect(zoneInBtn_, &QToolButton::clicked, this,
            [this] { setZoneIn(playhead_); });
    connect(zoneOutBtn_, &QToolButton::clicked, this,
            [this] { setZoneOut(playhead_); });
    connect(clearZoneBtn_, &QToolButton::clicked, this,
            &TimelinePanel::clearZone);

    topBar->addWidget(snapCheck_);
    topBar->addWidget(addVideoBtn_);
    topBar->addWidget(addAudioBtn_);
    topBar->addSpacing(8);
    topBar->addWidget(editModeCombo_);
    topBar->addWidget(insertModeBtn_);
    topBar->addWidget(rippleBtn_);
    topBar->addWidget(avSplitBtn_);
    topBar->addWidget(useProxyBtn_);
    topBar->addWidget(clipLabelsBtn_);
    topBar->addWidget(markerCommentsBtn_);
    topBar->addWidget(showFramesBtn_);
    topBar->addSpacing(8);
    topBar->addWidget(zoneInBtn_);
    topBar->addWidget(zoneOutBtn_);
    topBar->addWidget(clearZoneBtn_);
    topBar->addSpacing(8);
    topBar->addWidget(laneOrderCombo_);
    topBar->addStretch(1);
    topBar->addWidget(positionLabel_);
    topBar->addSpacing(8);
    topBar->addWidget(zoomOut_);
    topBar->addWidget(zoomSlider_);
    topBar->addWidget(zoomLabel_);
    topBar->addWidget(zoomIn_);
    topBar->addWidget(fitBtn_);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    body->addWidget(header_);
    body->addWidget(view_, 1);
    body->addWidget(vZoomSlider_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(topBar);
    layout->addLayout(body, 1);

    connect(view_->verticalScrollBar(), &QScrollBar::valueChanged,
            header_, &TrackHeader::setScrollOffset);

    if (controller_) {
        editor_.reset(activeTimeline(), controller_->undoStack());
        mixer_.reset(activeTimeline(), controller_->undoStack());
        connect(controller_, &ProjectController::projectChanged,
                this, &TimelinePanel::onDocumentChanged);
        connect(controller_, &ProjectController::undoChanged,
                this, &TimelinePanel::onDocumentChanged);
    }

    updateZoomLabel();
    onDocumentChanged();
}

bl::Timeline& TimelinePanel::activeTimeline() {
    return boundTimeline_ ? *boundTimeline_ : controller_->timeline();
}

const bl::Timeline& TimelinePanel::activeTimeline() const {
    return boundTimeline_ ? *boundTimeline_ : controller_->timeline();
}

void TimelinePanel::bindSequence(const bl::Sequence& sequence) {
    boundTimeline_ = std::make_unique<bl::Timeline>(sequence);
    if (controller_) {
        editor_.reset(*boundTimeline_, controller_->undoStack());
        mixer_.reset(*boundTimeline_, controller_->undoStack());
    }
    rebuildFromModel();
}

std::unique_ptr<bl::Timeline> TimelinePanel::takeBoundTimeline() {
    if (!boundTimeline_) return nullptr;
    // Point the controllers back at the project timeline before the bound
    // Timeline changes owner; the panel may outlive the tab for one event loop
    // turn (deleteLater).
    if (controller_) {
        editor_.reset(controller_->timeline(), controller_->undoStack());
        mixer_.reset(controller_->timeline(), controller_->undoStack());
    }
    return std::move(boundTimeline_);
}

void TimelinePanel::onDocumentChanged() {
    if (!controller_ || !editor_.valid()) return;
    editor_.reset(activeTimeline(), controller_->undoStack());
    mixer_.reset(activeTimeline(), controller_->undoStack());
    rebuildFromModel();
    emit timelineChanged();
}

const bl::Sequence& TimelinePanel::sequence() const {
    return activeTimeline().sequence();
}

qreal TimelinePanel::xForTime(const bl::Time& t) const {
    const bl::Rational& fps = sequence().settings.fps;
    return static_cast<qreal>(toFrame(t, fps)) * pxPerFrame_;
}

bl::Time TimelinePanel::rawTimeAtX(qreal sceneX) const {
    if (pxPerFrame_ <= 0.0) return bl::Time{};
    const qreal frameF = sceneX / pxPerFrame_;
    const int64_t frame = static_cast<int64_t>(std::llround(frameF));
    return fromFrames(frame, sequence().settings.fps);
}

bl::Time TimelinePanel::timeAtX(qreal sceneX, const bl::ClipId& dragging) const {
    const bl::Time raw = rawTimeAtX(sceneX);
    if (!state_.snap) return raw;
    return editor_.snapToNearest(sequence(), raw,
                                 snapToleranceFrames(pxPerFrame_),
                                 dragging);
}

int TimelinePanel::flatAtY(qreal sceneY) const {
    const bl::Sequence& seq = sequence();
    if (sceneY <= timeline_geometry::kRulerHeight) return -1;
    const int vc = static_cast<int>(seq.videoTracks.size());
    const int lanes = trackCount();
    // Walk in visual (lane) order so Mixed layouts hit the right flat track.
    for (int lane = 0; lane < lanes; ++lane) {
        const int flat = timeline_geometry::flatForLane(seq, lane, state_.laneOrder);
        if (flat < 0) continue;
        const qreal top = timeline_geometry::laneTop(
            seq, flat, vc, state_.laneOrder, state_.verticalZoom);
        const qreal h = timeline_geometry::laneHeight(
            seq, flat, vc, state_.verticalZoom);
        if (sceneY >= top && sceneY < top + h) return flat;
    }
    return -1;
}

QRectF TimelinePanel::laneRect(int flat) const {
    const bl::Sequence& seq = sequence();
    const int vc = static_cast<int>(seq.videoTracks.size());
    const qreal top = timeline_geometry::laneTop(
        seq, flat, vc, state_.laneOrder, state_.verticalZoom);
    const qreal h = timeline_geometry::laneHeight(
        seq, flat, vc, state_.verticalZoom);
    qreal w = timeline_geometry::contentWidth(seq, pxPerFrame_);
    if (w <= 0) w = 800;
    return QRectF(0, top, w, h);
}

int TimelinePanel::videoCount() const {
    return static_cast<int>(sequence().videoTracks.size());
}

int TimelinePanel::trackCount() const {
    return videoCount() + static_cast<int>(sequence().audioTracks.size());
}

void TimelinePanel::setZoom(qreal pxPerFrame) {
    const qreal clamped = std::clamp(pxPerFrame, kMinZoom, kMaxZoom);
    if (qFuzzyCompare(clamped, pxPerFrame_)) return;
    pxPerFrame_ = clamped;
    updateZoomLabel();
    if (zoomSlider_) {
        const QSignalBlocker blocker(zoomSlider_);
        zoomSlider_->setValue(zoomToSlider(pxPerFrame_));
    }
    rebuildFromModel();
}

void TimelinePanel::setVerticalZoom(qreal scale) {
    const qreal clamped =
        std::clamp(scale, kMinVerticalZoom, kMaxVerticalZoom);
    if (qFuzzyCompare(clamped, state_.verticalZoom)) return;
    state_.verticalZoom = clamped;
    if (vZoomSlider_) {
        const QSignalBlocker blocker(vZoomSlider_);
        vZoomSlider_->setValue(verticalZoomToSlider(clamped));
    }
    // View-only: rebuild the geometry but leave the model (and undo stack)
    // untouched. Lane heights and the header rows are derived from this scale.
    rebuildFromModel();
    emit timelineStateChanged();
}

void TimelinePanel::fitZoomToViewport() {
    if (!view_ || !controller_) return;
    const int viewportWidth = view_->viewport()->width();
    if (viewportWidth <= 0) return;
    const bl::Sequence& seq = sequence();
    // contentWidth is linear in pxPerFrame: width = endFrame*px + margin, so
    // one sample at 1px/frame recovers the sequence's frame length.
    const qreal endFrame = timeline_geometry::contentWidth(seq, 1.0) -
                           timeline_geometry::kContentMargin;
    if (endFrame <= 0.0) return;
    const qreal available = static_cast<qreal>(viewportWidth) -
                            timeline_geometry::kContentMargin;
    if (available <= 1.0) return;
    setZoom(available / endFrame);
}

void TimelinePanel::setLaneOrder(timeline_geometry::LaneOrder order) {
    if (state_.laneOrder == order) return;
    state_.laneOrder = order;
    if (laneOrderCombo_) {
        const int index = laneOrderCombo_->findData(static_cast<int>(order));
        if (index >= 0) {
            const QSignalBlocker blocker(laneOrderCombo_);
            laneOrderCombo_->setCurrentIndex(index);
        }
    }
    rebuildFromModel();
    emit laneOrderChanged(state_.laneOrder);
    emit timelineStateChanged();
}

void TimelinePanel::updateZoomLabel() {
    if (zoomLabel_) {
        zoomLabel_->setText(QString::fromLatin1("%1px").arg(pxPerFrame_, 0, 'f', 1));
    }
}

void TimelinePanel::updatePositionLabel() {
    if (!positionLabel_) return;
    const bl::Rational& fps = sequence().settings.fps;
    positionLabel_->setText(formatTimelinePosition(
        playhead_.toFrameAt(fps), fps, state_.showFrames));
}

void TimelinePanel::refreshTimeFormat() {
    if (scene_) {
        for (QGraphicsItem* item : scene_->items()) {
            auto* ruler = dynamic_cast<RulerItem*>(item);
            if (!ruler) continue;
            ruler->setShowFrames(state_.showFrames);
            ruler->update();
        }
    }
    updatePositionLabel();
}

void TimelinePanel::setPlayhead(const bl::Time& t) {
    if (t == playhead_) return;
    playhead_ = t;
    updatePlayheadItem();
    updatePositionLabel();
    if (state_.centerPlayhead && playbackActive_ && view_) {
        const qreal x = xForTime(playhead_);
        const QPointF center = view_->mapToScene(
            QPoint(view_->viewport()->width() / 2, view_->viewport()->height() / 2));
        view_->centerOn(x, center.y());
    }
    emit playheadChanged(playhead_);
}

void TimelinePanel::setPlaybackActive(bool active) {
    playbackActive_ = active;
}

void TimelinePanel::setSnapEnabled(bool on) {
    if (state_.snap == on) return;
    state_.snap = on;
    if (snapCheck_) snapCheck_->setChecked(on);
    emit timelineStateChanged();
}

void TimelinePanel::setTimelineState(const TimelineState& state) {
    setLaneOrder(state.laneOrder);
    setEditMode(state.editMode);
    setInsertMode(state.insertMode);
    setRippleEnabled(state.ripple);
    setAutoSplitAv(state.autoSplitAv);
    setUseProxies(state.useProxies);
    setShowClipLabels(state.showClipLabels);
    setShowMarkerComments(state.showMarkerComments);
    setVerticalZoom(state.verticalZoom);
    setShowFrames(state.showFrames);
    state_.centerPlayhead = state.centerPlayhead;
    setSnapEnabled(state.snap);
}

void TimelinePanel::setEditMode(TimelineState::EditMode mode) {
    if (state_.editMode == mode) return;
    state_.editMode = mode;
    if (editModeCombo_) {
        const int index = editModeCombo_->findData(static_cast<int>(mode));
        if (index >= 0) {
            const QSignalBlocker blocker(editModeCombo_);
            editModeCombo_->setCurrentIndex(index);
        }
    }
    emit timelineStateChanged();
}

void TimelinePanel::setInsertMode(bool on) {
    if (state_.insertMode == on) return;
    state_.insertMode = on;
    if (insertModeBtn_) {
        const QSignalBlocker blocker(insertModeBtn_);
        insertModeBtn_->setChecked(on);
    }
    emit timelineStateChanged();
}

void TimelinePanel::setRippleEnabled(bool on) {
    if (state_.ripple == on) return;
    state_.ripple = on;
    if (rippleBtn_) {
        const QSignalBlocker blocker(rippleBtn_);
        rippleBtn_->setChecked(on);
    }
    emit timelineStateChanged();
}

void TimelinePanel::setAutoSplitAv(bool on) {
    if (state_.autoSplitAv == on) return;
    state_.autoSplitAv = on;
    if (avSplitBtn_) {
        const QSignalBlocker blocker(avSplitBtn_);
        avSplitBtn_->setChecked(on);
    }
    emit timelineStateChanged();
}

void TimelinePanel::setUseProxies(bool on) {
    if (state_.useProxies == on) return;
    state_.useProxies = on;
    if (useProxyBtn_) {
        const QSignalBlocker blocker(useProxyBtn_);
        useProxyBtn_->setChecked(on);
    }
    emit timelineStateChanged();
    emit useProxiesChanged(on);
}

void TimelinePanel::setShowClipLabels(bool on) {
    if (state_.showClipLabels == on) return;
    state_.showClipLabels = on;
    if (clipLabelsBtn_) {
        const QSignalBlocker blocker(clipLabelsBtn_);
        clipLabelsBtn_->setChecked(on);
    }
    refreshClipLabels();
    emit timelineStateChanged();
}

void TimelinePanel::refreshClipLabels() {
    for (auto& [id, item] : clipItems_) {
        (void)id;
        if (!item) continue;
        item->setShowLabels(state_.showClipLabels);
        item->setEffectDisplays(bl::clipEffectDisplays(item->clip().effects));
        item->update();
    }
}

void TimelinePanel::setShowMarkerComments(bool on) {
    if (state_.showMarkerComments == on) return;
    state_.showMarkerComments = on;
    if (markerCommentsBtn_) {
        const QSignalBlocker blocker(markerCommentsBtn_);
        markerCommentsBtn_->setChecked(on);
    }
    refreshMarkerComments();
    emit timelineStateChanged();
}

void TimelinePanel::refreshMarkerComments() {
    if (!scene_) return;
    // Marker items are rebuilt on model changes; walk the scene so the toggle
    // works on the items currently being displayed (no rebuild, no lost drag).
    for (QGraphicsItem* item : scene_->items()) {
        auto* marker = dynamic_cast<MarkerItem*>(item);
        if (!marker) continue;
        marker->setShowComment(state_.showMarkerComments);
        marker->update();
    }
}

void TimelinePanel::setShowFrames(bool on) {
    if (state_.showFrames == on) return;
    state_.showFrames = on;
    if (showFramesBtn_) {
        const QSignalBlocker blocker(showFramesBtn_);
        showFramesBtn_->setChecked(on);
    }
    refreshTimeFormat();
    emit timelineStateChanged();
}

void TimelinePanel::setZone(const bl::Time& in, const bl::Time& out) {
    bl::Time lo = in;
    bl::Time hi = out;
    if (hi < lo) std::swap(lo, hi);
    hasZone_ = true;
    zoneIn_ = lo;
    zoneOut_ = hi;
    updateZoneItem();
    emit zoneChanged();
}

void TimelinePanel::clearZone() {
    if (!hasZone_) return;
    hasZone_ = false;
    updateZoneItem();
    emit zoneChanged();
}

void TimelinePanel::setZoneIn(const bl::Time& t) {
    if (t.ticks < 0) return;
    if (!hasZone_) {
        hasZone_ = true;
        zoneIn_ = t;
        zoneOut_ = t;
    } else {
        zoneIn_ = (t > zoneOut_) ? zoneOut_ : t;
    }
    updateZoneItem();
    emit zoneChanged();
}

void TimelinePanel::setZoneOut(const bl::Time& t) {
    if (t.ticks < 0) return;
    if (!hasZone_) {
        hasZone_ = true;
        zoneIn_ = t;
        zoneOut_ = t;
    } else {
        zoneOut_ = (t < zoneIn_) ? zoneIn_ : t;
    }
    updateZoneItem();
    emit zoneChanged();
}

bool TimelinePanel::liftZone() {
    return applyZoneEdit(/*extract=*/false);
}

bool TimelinePanel::extractZone() {
    return applyZoneEdit(/*extract=*/true);
}

bool TimelinePanel::removeSpaceAtPlayhead() {
    if (activeTrack_ < 0) {
        if (controller_) emit controller_->statusMessage(tr("No active track"));
        return false;
    }
    if (editor_.removeSpaceAt(activeTrack_, playhead()) <= 0) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::removeAllSpacesAfterPlayhead() {
    if (activeTrack_ < 0) {
        if (controller_) emit controller_->statusMessage(tr("No active track"));
        return false;
    }
    if (editor_.removeAllSpacesAfter(activeTrack_, playhead()) <= 0) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::removeAllSpacesInSequenceAfterPlayhead() {
    if (editor_.removeAllSpacesInSequenceAfter(playhead()) <= 0) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::rippleTrimToPlayhead(bool leftEdge) {
    if (!controller_) return false;

    // Prefer a selected clip; fall back to the clip at the playhead on the
    // active track.
    int targetFlat = -1;
    bl::ClipId targetId;
    const bl::Time ph = playhead();

    if (!selection_.isEmpty()) {
        for (const auto& entry : clipItems_) {
            if (!selection_.contains(entry.first)) continue;
            targetFlat = entry.second->flatTrack();
            targetId = entry.first;
            break;
        }
    }

    if (targetFlat < 0) {
        const bl::Sequence& seq = sequence();
        if (activeTrack_ >= 0 && activeTrack_ < editor_.trackCount(seq)) {
            const bool isVideo = editor_.isVideoTrack(seq, activeTrack_);
            const int ki = editor_.kindIndex(seq, activeTrack_);
            const auto& track = isVideo ? seq.videoTracks[static_cast<size_t>(ki)]
                                        : seq.audioTracks[static_cast<size_t>(ki)];
            for (const auto& c : track.clips()) {
                const bl::Time start = c.timelineStart;
                const bl::Time end = c.timelineStart + c.timelineDuration;
                if (ph >= start && ph <= end) {
                    targetFlat = activeTrack_;
                    targetId = c.id;
                    break;
                }
            }
        }
    }

    if (targetFlat < 0 || targetId.empty()) {
        emit controller_->statusMessage(
            tr("No clip at playhead to trim"));
        return false;
    }

    const bool ok = leftEdge
                        ? editor_.trimLeft(targetFlat, targetId, ph, /*ripple=*/true)
                        : editor_.trimRight(targetFlat, targetId, ph, /*ripple=*/true);
    if (!ok) {
        reportEditorError();
        return false;
    }
    return true;
}

int TimelinePanel::setSelectionDuration(const bl::Duration& dur) {
    if (!controller_) return 0;
    if (dur.ticks <= 0) {
        emit controller_->statusMessage(tr("Duration must be greater than zero"));
        return 0;
    }

    struct Target { int flat; bl::ClipId id; bl::Time start; };
    std::vector<Target> targets;
    for (const auto& entry : clipItems_) {
        if (!selection_.contains(entry.first)) continue;
        targets.push_back({entry.second->flatTrack(), entry.first,
                           entry.second->clip().timelineStart});
    }
    if (targets.empty()) {
        emit controller_->statusMessage(tr("No clips selected"));
        return 0;
    }

    bl::UndoStack& undoStack = controller_->undoStack();
    const bool macro = targets.size() > 1;
    if (macro) undoStack.beginMacro("Set clip duration");

    int resized = 0;
    int failed = 0;
    for (const auto& t : targets) {
        const bl::Time newEnd = t.start + dur;
        if (editor_.trimRight(t.flat, t.id, newEnd, /*ripple=*/false)) {
            ++resized;
        } else {
            ++failed;
        }
    }

    if (macro) undoStack.endMacro();

    if (resized == 0) {
        emit controller_->statusMessage(
            failed > 0 ? tr("Cannot resize selected clip(s) to that duration")
                       : tr("No clips resized"));
        return 0;
    }
    if (failed > 0) {
        emit controller_->statusMessage(
            tr("Resized %1 clip(s); %2 could not be resized")
                .arg(resized).arg(failed));
    }
    return resized;
}

int TimelinePanel::expandSelectionToFillGaps() {
    if (!controller_) return 0;
    if (selection_.isEmpty()) {
        emit controller_->statusMessage(tr("No clips selected"));
        return 0;
    }

    struct Target { int flat; bl::ClipId id; };
    std::vector<Target> targets;
    for (const auto& entry : clipItems_) {
        if (!selection_.contains(entry.first)) continue;
        targets.push_back({entry.second->flatTrack(), entry.first});
    }

    bl::UndoStack& undoStack = controller_->undoStack();
    undoStack.beginMacro("Expand clip");
    int expanded = 0;

    for (const auto& t : targets) {
        // Re-read sequence each iteration so earlier expansions are visible.
        const bl::Sequence& seq = sequence();
        if (t.flat < 0 || t.flat >= editor_.trackCount(seq)) continue;
        const bool isVideo = editor_.isVideoTrack(seq, t.flat);
        const int ki = editor_.kindIndex(seq, t.flat);
        const auto& clips = isVideo ? seq.videoTracks[static_cast<size_t>(ki)].clips()
                                    : seq.audioTracks[static_cast<size_t>(ki)].clips();

        size_t idx = clips.size();
        for (size_t i = 0; i < clips.size(); ++i) {
            if (clips[i].id == t.id) { idx = i; break; }
        }
        if (idx == clips.size()) continue;

        const bl::Clip& clip = clips[idx];
        const bl::Time leftBound =
            (idx > 0) ? (clips[idx - 1].timelineStart + clips[idx - 1].timelineDuration)
                      : bl::Time{};
        const bool hasRightNeighbor = (idx + 1 < clips.size());
        const bl::Time rightBound =
            hasRightNeighbor ? clips[idx + 1].timelineStart : bl::Time{};

        // Fill left gap (if any).
        if (leftBound < clip.timelineStart) {
            if (editor_.trimLeft(t.flat, t.id, leftBound, /*ripple=*/false)) {
                ++expanded;
            }
        }
        // Fill right gap (if any) to the next clip.
        if (hasRightNeighbor) {
            const bl::Time currentEnd = clip.timelineStart + clip.timelineDuration;
            if (currentEnd < rightBound) {
                if (editor_.trimRight(t.flat, t.id, rightBound, /*ripple=*/false)) {
                    ++expanded;
                }
            }
        }
    }

    undoStack.endMacro();

    if (expanded == 0) {
        emit controller_->statusMessage(
            tr("No adjacent gaps to fill (or media limits reached)"));
        return 0;
    }
    emit controller_->statusMessage(tr("Expanded %1 edge(s)").arg(expanded));
    return expanded;
}

void TimelinePanel::updateZoneItem() {
    if (!zoneItem_) return;
    if (!hasZone_) {
        zoneItem_->setVisible(false);
        return;
    }
    const qreal x0 = xForTime(zoneIn_);
    const qreal x1 = xForTime(zoneOut_);
    const qreal height = timeline_geometry::contentHeight(
        sequence(), state_.verticalZoom);
    zoneItem_->setRange(x0, std::max<qreal>(x1 - x0, 1.0), 0.0, height);
    zoneItem_->setVisible(true);
}

void TimelinePanel::setSelection(const QSet<bl::ClipId>& ids) {
    // Selecting one half of a linked A/V pair selects the whole group.
    const QSet<bl::ClipId> expanded = expandSelection(ids);
    if (selection_ == expanded) return;
    selection_ = expanded;
    for (auto& entry : clipItems_) {
        entry.second->setSelected(selection_.contains(entry.first));
    }
    emit selectionChanged();
}

void TimelinePanel::clearSelection() { setSelection({}); }

QSet<bl::ClipId> TimelinePanel::groupMembersOf(const bl::ClipId& id) const {
    QSet<bl::ClipId> out;
    for (const bl::ClipId& m : sequence().groupMembers(id)) out.insert(m);
    return out;
}

QSet<bl::ClipId> TimelinePanel::expandSelection(
    const QSet<bl::ClipId>& ids) const {
    QSet<bl::ClipId> out = ids;
    for (const bl::ClipId& id : ids) {
        for (const bl::ClipId& m : sequence().groupMembers(id)) out.insert(m);
    }
    return out;
}

bool TimelinePanel::groupSelection() {
    std::vector<std::pair<int, bl::ClipId>> members;
    for (const auto& entry : clipItems_) {
        if (selection_.contains(entry.first)) {
            members.push_back({entry.second->flatTrack(), entry.first});
        }
    }
    if (members.size() < 2) {
        if (controller_) {
            emit controller_->statusMessage(
                tr("Select at least two clips to group"));
        }
        return false;
    }
    if (!editor_.groupClips(members)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::ungroupSelection() {
    // Ungroup every group the selection touches. ungroupClips() drops the
    // whole group containing a clip, so one call per group is enough; iterate
    // because a rebuild refreshes clipItems_ after each command.
    bool any = false;
    for (;;) {
        const ClipItem* item = nullptr;
        for (const auto& entry : clipItems_) {
            if (!selection_.contains(entry.first)) continue;
            if (sequence().groupMembers(entry.first).empty()) continue;
            item = entry.second;
            break;
        }
        if (!item) break;
        const int flat = item->flatTrack();
        const bl::ClipId cid = item->clip().id;
        if (!editor_.ungroupClips(flat, cid)) break;
        any = true;
    }
    if (!any) {
        if (controller_) {
            emit controller_->statusMessage(tr("No grouped clips selected"));
        }
        return false;
    }
    return true;
}

int TimelinePanel::clipItemCount() const { return static_cast<int>(clipItems_.size()); }

ClipItem* TimelinePanel::clipItemFor(const bl::ClipId& id) const {
    const auto it = clipItems_.find(id);
    return it == clipItems_.end() ? nullptr : it->second;
}

int TimelinePanel::markerItemCount() const {
    int count = 0;
    const auto items = scene_->items();
    for (const QGraphicsItem* item : items) {
        if (dynamic_cast<const MarkerItem*>(item) != nullptr) ++count;
    }
    return count;
}

// --- Subtitle import -------------------------------------------------------

int TimelinePanel::importSubtitleCues(const std::vector<bl::SubtitleCue>& cues) {
    if (!controller_) return 0;
    const int n = editor_.importSubtitleCues(cues, -1);
    if (n <= 0) {
        reportEditorError();
        return 0;
    }
    emit controller_->statusMessage(tr("Imported %1 subtitle(s)").arg(n));
    return n;
}

bool TimelinePanel::selectedClipRange(bl::Time& in, bl::Time& out) const {
    bool found = false;
    bl::Time lo{};
    bl::Time hi{};
    for (const auto& entry : clipItems_) {
        if (!selection_.contains(entry.first)) continue;
        const bl::Clip& c = entry.second->clip();
        const bl::Time start = c.timelineStart;
        const bl::Time end = c.timelineStart + c.timelineDuration;
        if (!found || start < lo) lo = start;
        if (!found || hi < end) hi = end;
        found = true;
    }
    if (!found || !(lo < hi)) return false;
    in = lo;
    out = hi;
    return true;
}

// --- Clipboard (Phase 7) ---------------------------------------------------

int TimelinePanel::copySelection() {
    if (!controller_) return 0;
    std::vector<TimelineEditController::ClipboardEntry> entries;
    for (const auto& entry : clipItems_) {
        if (!selection_.contains(entry.first)) continue;
        TimelineEditController::ClipboardEntry ce{entry.second->flatTrack(),
                                                 entry.second->clip(), {}};
        for (const bl::ClipId& peer :
             activeTimeline().sequence().groupMembers(entry.first)) {
            ce.groupPeerIds.push_back(peer);
        }
        entries.push_back(std::move(ce));
    }
    if (entries.empty()) {
        emit controller_->statusMessage(tr("Select a clip to copy"));
        return 0;
    }
    const int count = static_cast<int>(entries.size());
    editor_.setClipboard(std::move(entries));
    emit controller_->statusMessage(tr("Copied %1 clip(s)").arg(count));
    return count;
}

int TimelinePanel::cutSelection() {
    if (!controller_) return 0;
    std::vector<std::pair<int, bl::ClipId>> clips;
    std::vector<TimelineEditController::ClipboardEntry> entries;
    for (const auto& entry : clipItems_) {
        if (!selection_.contains(entry.first)) continue;
        clips.push_back({entry.second->flatTrack(), entry.first});
        TimelineEditController::ClipboardEntry ce{entry.second->flatTrack(),
                                                 entry.second->clip(), {}};
        // Capture group peers before the clips are removed (cut deletes them).
        for (const bl::ClipId& peer :
             activeTimeline().sequence().groupMembers(entry.first)) {
            ce.groupPeerIds.push_back(peer);
        }
        entries.push_back(std::move(ce));
    }
    if (clips.empty()) {
        emit controller_->statusMessage(tr("Select a clip to cut"));
        return 0;
    }
    const int count = static_cast<int>(clips.size());
    editor_.setClipboard(std::move(entries));
    if (!editor_.removeClips(clips, false)) {
        reportEditorError();
        return 0;
    }
    clearSelection();
    emit controller_->statusMessage(tr("Cut %1 clip(s)").arg(count));
    return count;
}

int TimelinePanel::pasteAtPlayhead() { return pasteAt(playhead_); }

int TimelinePanel::pasteAt(const bl::Time& at) {
    if (!controller_) return 0;
    if (!editor_.hasClipboard()) {
        emit controller_->statusMessage(tr("Clipboard is empty"));
        return 0;
    }
    QSet<bl::ClipId> before;
    for (const auto& entry : clipItems_) before.insert(entry.first);
    const int n = editor_.pasteClips(at, activeTrack_);
    if (n <= 0) {
        reportEditorError();
        return 0;
    }
    // Select the freshly pasted clips (ids not present before the paste).
    QSet<bl::ClipId> pasted;
    for (const auto& entry : clipItems_) {
        if (!before.contains(entry.first)) pasted.insert(entry.first);
    }
    if (!pasted.isEmpty()) setSelection(pasted);
    emit controller_->statusMessage(tr("Pasted %1 clip(s)").arg(n));
    return n;
}

// --- Markers (Phase 7) -----------------------------------------------------

bool TimelinePanel::addMarkerAt(const bl::Time& at, const QString& label) {
    if (!controller_) return false;
    bl::Marker m;
    m.position = at;
    m.label = label.isEmpty() ? tr("Marker").toStdString() : label.toStdString();
    m.color = 0xFFCC00u; // amber
    if (!editor_.addTimelineMarker(m)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::renameMarkerAt(const bl::Time& at, const QString& label) {
    if (!controller_) return false;
    const auto idx = sequence().findMarkerAt(at);
    if (!idx) {
        emit controller_->statusMessage(tr("No marker there"));
        return false;
    }
    bl::Marker revised = sequence().markers[*idx];
    revised.label = label.toStdString();
    if (!editor_.editTimelineMarker(at, revised)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::removeMarkerAt(const bl::Time& at) {
    if (!controller_) return false;
    if (!editor_.removeTimelineMarker(at)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::markerNear(const bl::Time& at, int radiusFrames,
                               bl::Time& out) const {
    const bl::Rational fps = sequence().settings.fps;
    bool found = false;
    int64_t best = 0;
    for (const bl::Marker& m : sequence().markers) {
        bl::Duration d = m.position - at;
        if (d < bl::Duration{}) d = -d;
        const int64_t frames = d.toFramesAt(fps);
        if (frames <= radiusFrames && (!found || frames < best)) {
            out = m.position;
            best = frames;
            found = true;
        }
    }
    return found;
}

bool TimelinePanel::editMarkerAt(const bl::Time& at,
                                 const bl::Marker& revised) {
    if (!controller_) return false;
    if (!editor_.editTimelineMarker(at, revised)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::setMarkerCommentAt(const bl::Time& at,
                                       const QString& comment) {
    const auto idx = sequence().findMarkerAt(at);
    if (!idx) {
        if (controller_) emit controller_->statusMessage(tr("No marker there"));
        return false;
    }
    bl::Marker revised = sequence().markers[*idx];
    revised.comment = comment.toStdString();
    return editMarkerAt(at, revised);
}

// Markers are stored in insertion order, not sorted by position, so both
// navigation directions scan every marker rather than assuming file order.
// `eligible` picks the side of `from`; `closer` ranks candidates on that side.
template <typename Eligible, typename Closer>
static bool findAdjacentMarker(const std::vector<bl::Marker>& markers,
                               const bl::Time& from, Eligible eligible,
                               Closer closer, bl::Time& out) {
    bool found = false;
    bl::Time best;
    for (const bl::Marker& m : markers) {
        if (!eligible(m.position, from)) continue;
        if (!found || closer(m.position, best)) {
            out = m.position;
            best = m.position;
            found = true;
        }
    }
    return found;
}

bool TimelinePanel::gotoNextMarker() {
    bl::Time target;
    if (!findAdjacentMarker(sequence().markers, playhead(),
                            std::greater<bl::Time>(), std::less<bl::Time>(),
                            target)) {
        if (controller_) emit controller_->statusMessage(tr("No next marker"));
        return false;
    }
    setPlayhead(target);
    ensurePlayheadVisible();
    return true;
}

bool TimelinePanel::gotoPreviousMarker() {
    bl::Time target;
    if (!findAdjacentMarker(sequence().markers, playhead(),
                            std::less<bl::Time>(), std::greater<bl::Time>(),
                            target)) {
        if (controller_) {
            emit controller_->statusMessage(tr("No previous marker"));
        }
        return false;
    }
    setPlayhead(target);
    ensurePlayheadVisible();
    return true;
}

// --- Clip-local markers (Phase 3 item 3) -----------------------------------

bool TimelinePanel::addClipMarker(const bl::ClipId& clipId,
                                  const bl::Time& at, const QString& label,
                                  const QString& comment, uint32_t color) {
    if (!controller_) return false;
    const auto it = clipItems_.find(clipId);
    if (it == clipItems_.end()) {
        emit controller_->statusMessage(tr("No such clip"));
        return false;
    }
    const int flat = it->second->flatTrack();
    const bl::Clip* clip = editor_.findClip(sequence(), flat, clipId);
    if (!clip) {
        emit controller_->statusMessage(tr("No such clip"));
        return false;
    }
    const bl::Duration offset = at - clip->timelineStart;
    const QString text = label.isEmpty() ? tr("Marker") : label;
    if (!editor_.addClipMarker(flat, clipId, offset, text.toStdString(),
                               comment.toStdString(), color)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::editClipMarker(const bl::ClipId& clipId,
                                   const bl::Duration& offset,
                                   const bl::ClipMarker& revised) {
    if (!controller_) return false;
    const auto it = clipItems_.find(clipId);
    if (it == clipItems_.end()) return false;
    if (!editor_.editClipMarker(it->second->flatTrack(), clipId, offset,
                                revised)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::removeClipMarker(const bl::ClipId& clipId,
                                     const bl::Duration& offset) {
    if (!controller_) return false;
    const auto it = clipItems_.find(clipId);
    if (it == clipItems_.end()) return false;
    if (!editor_.removeClipMarker(it->second->flatTrack(), clipId, offset)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::clipMarkerNear(const bl::ClipId& clipId,
                                   const bl::Time& at, int radiusFrames,
                                   bl::Duration& out) const {
    const auto it = clipItems_.find(clipId);
    if (it == clipItems_.end()) return false;
    const bl::Clip* clip =
        editor_.findClip(sequence(), it->second->flatTrack(), clipId);
    if (!clip) return false;

    const bl::Duration target = at - clip->timelineStart;
    const bl::Rational fps = sequence().settings.fps;
    bool found = false;
    int64_t best = 0;
    for (const bl::ClipMarker& m : clip->markers) {
        bl::Duration d = m.offset - target;
        if (d < bl::Duration{}) d = -d;
        const int64_t frames = d.toFramesAt(fps);
        if (frames <= radiusFrames && (!found || frames < best)) {
            out = m.offset;
            best = frames;
            found = true;
        }
    }
    return found;
}

bool TimelinePanel::addMediaToTimeline(
    const std::string& mediaId,
    std::optional<bl::Duration> durationOverride) {
    if (!controller_ || mediaId.empty()) return false;

    const MediaBinItem* entry = nullptr;
    for (const MediaBinItem& item : controller_->mediaBin()) {
        if (item.id == mediaId) {
            entry = &item;
            break;
        }
    }
    if (!entry) {
        emit controller_->statusMessage(
            tr("Media is no longer in the project"));
        return false;
    }

    auto probe = MediaSource::probe(MediaLocator{entry->path});
    if (!probe) {
        emit controller_->statusMessage(
            tr("Cannot read media: %1")
                .arg(QString::fromStdString(entry->name)));
        return false;
    }
    const bool hasVideo = !probe->videoStreams.empty();
    const bool hasAudio = !probe->audioStreams.empty();
    if (!hasVideo && !hasAudio) {
        emit controller_->statusMessage(
            tr("File has no video or audio streams"));
        return false;
    }
    const bl::Duration mediaDuration =
        durationOverride ? *durationOverride : probe->duration;
    if (mediaDuration.ticks <= 0) {
        emit controller_->statusMessage(tr("Unknown media duration"));
        return false;
    }

    auto clipOpt = makeThreePointClip(
        SourceRef{mediaId, bl::Time{},
                  bl::Time{mediaDuration.ticks, mediaDuration.rate}},
        SpeedRemap{}, std::string());
    if (!clipOpt) {
        emit controller_->statusMessage(tr("Cannot place clip here"));
        return false;
    }
    bl::Clip clip = *clipOpt;

    // Prefer the active track when compatible; otherwise the first lane whose
    // kind can carry the media.
    const bl::Sequence& seq = sequence();
    const int laneCount = trackCount();
    int lane = -1;
    if (activeTrack_ >= 0 && activeTrack_ < laneCount) {
        const bool videoLane = editor_.isVideoTrack(seq, activeTrack_);
        if ((videoLane && hasVideo) || (!videoLane && !hasVideo && hasAudio)) {
            lane = activeTrack_;
        }
    }
    if (lane < 0) {
        for (int i = 0; i < laneCount; ++i) {
            const bool videoLane = editor_.isVideoTrack(seq, i);
            if ((videoLane && hasVideo) || (!videoLane && hasAudio)) {
                lane = i;
                break;
            }
        }
    }
    if (lane < 0) {
        emit controller_->statusMessage(
            tr("No compatible track for this media"));
        return false;
    }

    // Append at the end of that lane so the clip never covers existing
    // material (an empty lane starts at 0).
    bl::Time start{0, kTimelineRate};
    if (editor_.isVideoTrack(seq, lane)) {
        for (const bl::Clip& c :
             seq.videoTracks[static_cast<size_t>(lane)].clips()) {
            const bl::Time end = c.timelineStart + c.timelineDuration;
            if (end > start) start = end;
        }
    } else {
        const size_t audioIndex = static_cast<size_t>(
            lane - static_cast<int>(seq.videoTracks.size()));
        for (const bl::Clip& c : seq.audioTracks[audioIndex].clips()) {
            const bl::Time end = c.timelineStart + c.timelineDuration;
            if (end > start) start = end;
        }
    }

    clip.timelineStart = start;
    if (!editor_.canPlaceAt(seq, lane, clip, start)) {
        emit controller_->statusMessage(tr("That track is occupied at its end"));
        return false;
    }
    if (!editor_.addClip(lane, clip)) {
        emit controller_->statusMessage(tr("Cannot place clip here"));
        return false;
    }
    emit controller_->statusMessage(
        QStringLiteral("Added %1").arg(QFileInfo(QString::fromStdString(
                                            entry->path))
                                           .fileName()));
    return true;
}

bool TimelinePanel::insertFromSource(const std::string& mediaId,
                                     bl::Time sourceIn, bl::Time sourceOut) {
    return placeSourceEdit(mediaId, sourceIn, sourceOut, false, playhead());
}

bool TimelinePanel::overwriteFromSource(const std::string& mediaId,
                                        bl::Time sourceIn,
                                        bl::Time sourceOut) {
    return placeSourceEdit(mediaId, sourceIn, sourceOut, true, playhead());
}

bool TimelinePanel::insertFromSourceAtZone(const std::string& mediaId,
                                           bl::Time sourceIn,
                                           bl::Time sourceOut) {
    if (!hasZone()) {
        if (controller_) {
            controller_->statusMessage(tr("Set a timeline zone first"));
        }
        return false;
    }
    return placeSourceEdit(mediaId, sourceIn, sourceOut, false, zoneIn());
}

bool TimelinePanel::overwriteFromSourceAtZone(const std::string& mediaId,
                                              bl::Time sourceIn,
                                              bl::Time sourceOut) {
    if (!hasZone()) {
        if (controller_) {
            controller_->statusMessage(tr("Set a timeline zone first"));
        }
        return false;
    }
    return placeSourceEdit(mediaId, sourceIn, sourceOut, true, zoneIn());
}

bool TimelinePanel::placeSourceEdit(const std::string& mediaId,
                                    bl::Time sourceIn, bl::Time sourceOut,
                                    bool overwrite, bl::Time at) {
    if (!controller_ || mediaId.empty()) return false;

    const MediaBinItem* entry = nullptr;
    for (const MediaBinItem& item : controller_->mediaBin()) {
        if (item.id == mediaId) {
            entry = &item;
            break;
        }
    }
    if (!entry) {
        emit controller_->statusMessage(
            tr("Media is no longer in the project"));
        return false;
    }

    auto probe = MediaSource::probe(MediaLocator{entry->path});
    if (!probe) {
        emit controller_->statusMessage(
            tr("Cannot read media: %1")
                .arg(QString::fromStdString(entry->name)));
        return false;
    }
    const bool hasVideo = !probe->videoStreams.empty();
    const bool hasAudio = !probe->audioStreams.empty();
    if (!hasVideo && !hasAudio) {
        emit controller_->statusMessage(
            tr("File has no video or audio streams"));
        return false;
    }
    if (!(sourceIn < sourceOut)) {
        emit controller_->statusMessage(
            tr("Set an in point before the out point"));
        return false;
    }

    auto clipOpt =
        makeThreePointClip(SourceRef{mediaId, sourceIn, sourceOut}, SpeedRemap{},
                           entry->name);
    if (!clipOpt) {
        emit controller_->statusMessage(tr("Cannot build a clip from those marks"));
        return false;
    }
    Clip clip = *clipOpt;
    clip.timelineStart = at;

    const bl::Sequence& seq = sequence();
    const int videoCount = static_cast<int>(seq.videoTracks.size());
    const int audioCount = static_cast<int>(seq.audioTracks.size());
    int videoFlat = videoCount > 0 ? 0 : -1;
    int audioFlat = -1;

    // Prefer the active track when it is compatible with the source kind.
    if (activeTrack_ >= 0 && activeTrack_ < trackCount()) {
        const bool activeIsVideo = editor_.isVideoTrack(seq, activeTrack_);
        if (hasVideo && activeIsVideo) {
            videoFlat = activeTrack_;
        } else if (!hasVideo && !activeIsVideo) {
            audioFlat = activeTrack_;
        }
    }

    if (audioFlat < 0 && audioCount > 0) {
        if (videoFlat >= 0 && editor_.isVideoTrack(seq, videoFlat)) {
            const int aligned =
                std::min(editor_.kindIndex(seq, videoFlat), audioCount - 1);
            audioFlat = videoCount + aligned;
        } else {
            // Prefer active audio track for A/V if set, else first audio track.
            if (activeTrack_ >= 0 && activeTrack_ < trackCount() &&
                !editor_.isVideoTrack(seq, activeTrack_)) {
                audioFlat = activeTrack_;
            } else {
                audioFlat = videoCount;
            }
        }
    }

    if (hasVideo && videoFlat < 0) {
        emit controller_->statusMessage(tr("No video track to place the clip on"));
        return false;
    }
    if (!hasVideo && audioFlat < 0) {
        emit controller_->statusMessage(tr("No audio track to place the clip on"));
        return false;
    }
    // Refuse up front when the destination track is locked, with a clear message
    // (the editor would refuse anyway, but this keeps feedback consistent with
    // the other placeSourceEdit refusals).
    auto isLockedFlat = [this](int flat) {
        const bl::Sequence& s = sequence();
        if (flat < 0 || flat >= trackCount()) return false;
        if (editor_.isVideoTrack(s, flat)) {
            const int ki = editor_.kindIndex(s, flat);
            if (ki < 0 || ki >= static_cast<int>(s.videoTracks.size()))
                return false;
            return s.videoTracks[static_cast<size_t>(ki)].locked();
        }
        const int ki = editor_.kindIndex(s, flat);
        if (ki < 0 || ki >= static_cast<int>(s.audioTracks.size()))
            return false;
        return s.audioTracks[static_cast<size_t>(ki)].locked();
    };
    if (hasVideo && videoFlat >= 0 && isLockedFlat(videoFlat)) {
        emit controller_->statusMessage(tr("Cannot place clip: track is locked"));
        return false;
    }
    if (hasAudio && audioFlat >= 0 && isLockedFlat(audioFlat)) {
        emit controller_->statusMessage(tr("Cannot place clip: track is locked"));
        return false;
    }

    const bool linked =
        hasVideo && hasAudio && autoSplitAv() && videoFlat >= 0 && audioFlat >= 0;

    bool ok = false;
    if (linked) {
        Clip videoHalf = clip;
        videoHalf.hasAudio = false;
        Clip audioHalf = clip;
        audioHalf.hasVideo = false;
        ok = overwrite
                 ? editor_.overwriteLinkedClip(videoFlat, audioFlat, videoHalf,
                                               audioHalf)
                 : editor_.insertLinkedClip(videoFlat, audioFlat, videoHalf,
                                            audioHalf);
    } else if (hasVideo) {
        ok = overwrite ? editor_.overwriteClip(videoFlat, clip)
                       : editor_.insertClip(videoFlat, clip);
    } else {
        ok = overwrite ? editor_.overwriteClip(audioFlat, clip)
                       : editor_.insertClip(audioFlat, clip);
    }

    if (!ok) {
        reportEditorError();
        return false;
    }

    emit controller_->statusMessage(
        (overwrite ? tr("Overwrote with %1") : tr("Inserted %1"))
            .arg(QString::fromStdString(entry->name)));
    return true;
}

void TimelinePanel::rebuildFromModel() {
    if (!scene_) return;
    if (view_) view_->cancelActiveGesture();
    scene_->clear();
    clipItems_.clear();
    playheadItem_ = nullptr;
    snapIndicator_ = nullptr;
    zoneItem_ = nullptr;

    const bl::Sequence& seq = sequence();
    const qreal width = timeline_geometry::contentWidth(seq, pxPerFrame_);
    const qreal height =
        timeline_geometry::contentHeight(seq, state_.verticalZoom);
    scene_->setSceneRect(0, 0, width, height);

    auto* ruler = new RulerItem(timeline_geometry::kRulerHeight);
    ruler->configure(seq.settings);
    ruler->setWidth(width);
    ruler->setZoom(pxPerFrame_);
    ruler->setShowFrames(state_.showFrames);
    scene_->addItem(ruler);

    int flat = 0;
    const auto buildLane = [&](const auto& tracks, bool video) {
        for (size_t i = 0; i < tracks.size(); ++i, ++flat) {
            const auto& track = tracks[i];
            const QRectF lr = laneRect(flat);
            scene_->addItem(new LaneItem(lr.top(), lr.height(), width, video));
            for (const auto& clip : track.clips()) {
                auto* clipItem = new ClipItem(clip, flat, pxPerFrame_, seq.settings.fps);
                clipItem->setLaneRect(lr);
                if (waveformResolver_ && clip.hasAudio) {
                    clipItem->setWaveform(
                        waveformResolver_(clip.source.mediaItemId));
                }
                if (thumbnailResolver_ && clip.hasVideo) {
                    clipItem->setThumbnail(thumbnailResolver_(
                        thumbnailSpecFor(clip, clipItem->rect().width())));
                }
                // Effects are synchronous model data: resolve display names
                // once at rebuild time. The toggle only repaints (no rebuild).
                clipItem->setEffectDisplays(
                    bl::clipEffectDisplays(clip.effects));
                clipItem->setShowLabels(state_.showClipLabels);
                clipItem->setData(kClipItemIdRole, QString::fromStdString(clip.id));
                clipItem->setData(kClipItemTrackRole, flat);
                clipItem->setSelected(selection_.contains(clip.id));
                scene_->addItem(clipItem);
                clipItems_[clip.id] = clipItem;
            }
        }
    };
    buildLane(seq.videoTracks, true);
    buildLane(seq.audioTracks, false);

    for (const auto& marker : seq.markers) {
        auto* markerItem =
            new MarkerItem(marker, xForTime(marker.position), 0, height);
        markerItem->setShowComment(state_.showMarkerComments);
        scene_->addItem(markerItem);
    }

    zoneItem_ = new ZoneItem;
    zoneItem_->setRange(0, 1, 0, height);
    zoneItem_->setVisible(hasZone_);
    scene_->addItem(zoneItem_);
    updateZoneItem();

    playheadItem_ = new PlayheadItem;
    playheadItem_->setHeight(height);
    playheadItem_->setPos(xForTime(playhead_), 0);
    scene_->addItem(playheadItem_);

    snapIndicator_ = new SnapIndicatorItem;
    snapIndicator_->setHeight(height);
    scene_->addItem(snapIndicator_);

    // Keep the active track valid after structural edits, then resync the
    // interactive header rows with the (possibly new) model.
    const int tracks = trackCount();
    if (tracks == 0) {
        activeTrack_ = -1;
    } else if (activeTrack_ < 0 || activeTrack_ >= tracks) {
        activeTrack_ = 0;
    }
    if (header_) header_->rebuild();
    applyProxyOverrides();
    // The sequence's fps may have changed with the project; refresh the
    // readout and the ruler unit against the items just rebuilt.
    refreshTimeFormat();
}

void TimelinePanel::refreshWaveforms() {
    if (!waveformResolver_) return;
    for (auto& [id, item] : clipItems_) {
        (void)id;
        if (!item) continue;
        // Mirror rebuildFromModel: only audio-bearing clips carry a waveform
        // (the video half of an A/V split shares its media id but is silent).
        item->setWaveform(item->clip().hasAudio
                              ? waveformResolver_(item->clip().source.mediaItemId)
                              : nullptr);
        item->update();
    }
}

void TimelinePanel::refreshThumbnails() {
    if (!thumbnailResolver_) return;
    for (auto& [id, item] : clipItems_) {
        (void)id;
        if (!item) continue;
        // Mirror rebuildFromModel: only video-bearing clips carry a filmstrip
        // (the audio half of an A/V split shares its media id but has no video).
        item->setThumbnail(
            item->clip().hasVideo
                ? thumbnailResolver_(thumbnailSpecFor(item->clip(),
                                                      item->rect().width()))
                : nullptr);
        item->update();
    }
}

void TimelinePanel::setActiveTrack(int flat) {
    if (flat < 0 || flat >= trackCount()) return;
    if (activeTrack_ == flat) return;
    activeTrack_ = flat;
    if (header_) header_->rebuild();
    emit activeTrackChanged(activeTrack_);
}

int TimelinePanel::flatAtGlobalY(int globalY) const {
    if (!view_) return -1;
    const QPoint viewportPos = view_->viewport()->mapFromGlobal(QPoint(0, globalY));
    const QPointF scenePos = view_->mapToScene(viewportPos);
    return flatAtY(scenePos.y());
}

void TimelinePanel::reportEditorError() {
    if (!controller_) return;
    const std::string& err = editor_.lastError();
    if (!err.empty()) {
        emit controller_->statusMessage(QString::fromStdString(err));
    }
}

bool TimelinePanel::applyZoneEdit(bool extract) {
    if (!hasZone_) {
        if (controller_) emit controller_->statusMessage(tr("No timeline zone set"));
        return false;
    }
    const bl::Duration dur = zoneOut_ - zoneIn_;
    if (dur.ticks <= 0) {
        if (controller_) emit controller_->statusMessage(tr("Zone is empty"));
        return false;
    }
    const bool ok = extract ? editor_.extractZone(zoneIn_, dur)
                            : editor_.liftZone(zoneIn_, dur);
    if (!ok) reportEditorError();
    return ok;
}

int TimelinePanel::audioLaneFor(int videoFlat, const bl::Clip& clip,
                                const bl::Time& start) const {
    const bl::Sequence& seq = sequence();
    const int vc = static_cast<int>(seq.videoTracks.size());
    const int ac = static_cast<int>(seq.audioTracks.size());
    if (ac <= 0) return -1;
    const auto fits = [&](int flat) {
        if (flat < vc || flat >= vc + ac) return false;
        return editor_.canPlaceAt(seq, flat, clip, start);
    };
    // Prefer the audio lane aligned with the video lane (V1 → A1).
    const int aligned = vc + videoFlat;
    if (fits(aligned)) return aligned;
    for (int a = 0; a < ac; ++a) {
        const int flat = vc + a;
        if (flat != aligned && fits(flat)) return flat;
    }
    return -1;
}

bool TimelinePanel::setTrackLocked(int flat, bool locked) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackLocked(flat, locked);
}

bool TimelinePanel::setTrackMuted(int flat, bool muted) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackMuted(flat, muted);
}

bool TimelinePanel::setTrackHidden(int flat, bool hidden) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackHidden(flat, hidden);
}

bool TimelinePanel::setTrackCompositingEnabled(int flat, bool enabled) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackCompositingEnabled(flat, enabled);
}

bool TimelinePanel::setTrackSoloed(int flat, bool soloed) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackSoloed(flat, soloed);
}

bool TimelinePanel::renameTrack(int flat, const QString& name) {
    if (!mixer_.valid()) return false;
    return mixer_.setTrackName(flat, name.toStdString());
}

bool TimelinePanel::setTrackHeight(int flat, int height) {
    if (!editor_.valid()) return false;
    return editor_.setTrackHeight(flat, height);
}

bool TimelinePanel::setTrackCollapsed(int flat, bool collapsed) {
    if (!editor_.valid()) return false;
    return editor_.setTrackCollapsed(flat, collapsed);
}

void TimelinePanel::previewTrackHeight(int flat, int height) {
    if (!controller_ || flat < 0) return;
    height = std::clamp(height, 18, 200);
    bl::Sequence& seq = activeTimeline().sequence();
    if (flat >= editor_.trackCount(seq)) return;
    if (editor_.isVideoTrack(seq, flat)) {
        seq.videoTracks[static_cast<size_t>(flat)].setHeight(height);
    } else {
        const int ai = editor_.kindIndex(seq, flat);
        if (ai >= 0 && ai < static_cast<int>(seq.audioTracks.size())) {
            seq.audioTracks[static_cast<size_t>(ai)].setHeight(height);
        }
    }
    rebuildFromModel();
}

void TimelinePanel::commitTrackHeightResize(int flat, int startHeight) {
    if (!controller_ || flat < 0) return;
    bl::Sequence& seq = activeTimeline().sequence();
    if (flat >= editor_.trackCount(seq)) return;

    int finalHeight = startHeight;
    if (editor_.isVideoTrack(seq, flat)) {
        finalHeight = seq.videoTracks[static_cast<size_t>(flat)].height();
    } else {
        const int ai = editor_.kindIndex(seq, flat);
        if (ai >= 0 && ai < static_cast<int>(seq.audioTracks.size())) {
            finalHeight = seq.audioTracks[static_cast<size_t>(ai)].height();
        }
    }
    if (finalHeight == startHeight) {
        return;
    }

    // Restore start height, then commit as one undoable edit.
    if (editor_.isVideoTrack(seq, flat)) {
        seq.videoTracks[static_cast<size_t>(flat)].setHeight(startHeight);
    } else {
        const int ai = editor_.kindIndex(seq, flat);
        seq.audioTracks[static_cast<size_t>(ai)].setHeight(startHeight);
    }
    if (!editor_.setTrackHeight(flat, finalHeight)) {
        // If commit fails (e.g. locked), keep the previewed height visible.
        previewTrackHeight(flat, finalHeight);
        reportEditorError();
    }
}

void TimelinePanel::resetActiveTrackHeight() {
    const int flat = activeTrack_;
    if (flat < 0 || flat >= trackCount()) return;
    const int defaultHeight = editor_.isVideoTrack(sequence(), flat) ? 44 : 36;
    setTrackHeight(flat, defaultHeight);
}

void TimelinePanel::collapseAllTracks() {
    if (!editor_.valid() || !controller_) return;
    const int n = trackCount();
    if (n <= 0) return;
    bl::UndoStack& undoStack = controller_->undoStack();
    undoStack.beginMacro("Collapse all tracks");
    for (int i = 0; i < n; ++i) {
        editor_.setTrackCollapsed(i, true);
    }
    undoStack.endMacro();
}

void TimelinePanel::expandAllTracks() {
    if (!editor_.valid() || !controller_) return;
    const int n = trackCount();
    if (n <= 0) return;
    bl::UndoStack& undoStack = controller_->undoStack();
    undoStack.beginMacro("Expand all tracks");
    for (int i = 0; i < n; ++i) {
        editor_.setTrackCollapsed(i, false);
    }
    undoStack.endMacro();
}

bool TimelinePanel::addTrack(bool video) {
    if (!editor_.valid() || !controller_) return false;
    const bl::Sequence& seq = sequence();
    const size_t index =
        video ? seq.videoTracks.size() : seq.audioTracks.size();
    if (!editor_.insertTrack(video, index, std::string())) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::insertTrackAt(int flat, bool above) {
    if (!editor_.valid() || !controller_) return false;
    const bl::Sequence& seq = sequence();
    if (flat < 0 || flat >= trackCount()) return false;
    const bool video = editor_.isVideoTrack(seq, flat);
    const size_t kindIndex =
        static_cast<size_t>(editor_.kindIndex(seq, flat));
    const size_t index = above ? kindIndex : kindIndex + 1;
    if (!editor_.insertTrack(video, index, std::string())) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::removeTrackAt(int flat) {
    if (!editor_.valid() || !controller_) return false;
    const bl::Sequence& seq = sequence();
    if (flat < 0 || flat >= trackCount()) return false;
    const bool video = editor_.isVideoTrack(seq, flat);
    const size_t kindIndex =
        static_cast<size_t>(editor_.kindIndex(seq, flat));
    if (!editor_.removeTrack(video, kindIndex, false)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::moveTrackTo(int flat, int targetFlat) {
    if (!editor_.valid() || !controller_) return false;
    const bl::Sequence& seq = sequence();
    if (flat < 0 || targetFlat < 0 || flat >= trackCount() ||
        targetFlat >= trackCount()) {
        return false;
    }
    const bool video = editor_.isVideoTrack(seq, flat);
    if (editor_.isVideoTrack(seq, targetFlat) != video) return false;
    const size_t from = static_cast<size_t>(editor_.kindIndex(seq, flat));
    const size_t to = static_cast<size_t>(editor_.kindIndex(seq, targetFlat));
    if (from == to) return false;
    if (!editor_.moveTrack(video, from, to)) {
        reportEditorError();
        return false;
    }
    return true;
}

bool TimelinePanel::moveTrackUp(int flat) {
    if (!editor_.valid()) return false;
    const bl::Sequence& seq = sequence();
    if (flat < 0 || flat >= trackCount()) return false;
    if (editor_.kindIndex(seq, flat) <= 0) return false;
    return moveTrackTo(flat, flat - 1);
}

bool TimelinePanel::moveTrackDown(int flat) {
    if (!editor_.valid()) return false;
    const bl::Sequence& seq = sequence();
    if (flat < 0 || flat >= trackCount()) return false;
    const bool video = editor_.isVideoTrack(seq, flat);
    const int kindIndex = editor_.kindIndex(seq, flat);
    const int kindCount = video ? static_cast<int>(seq.videoTracks.size())
                                : static_cast<int>(seq.audioTracks.size());
    if (kindIndex + 1 >= kindCount) return false;
    return moveTrackTo(flat, flat + 1);
}

void TimelinePanel::updatePlayheadItem() {
    if (playheadItem_) {
        playheadItem_->setPos(xForTime(playhead_), 0);
    }
}

void TimelinePanel::ensurePlayheadVisible() {
    if (!view_) return;
    const qreal x = xForTime(playhead_);
    const QRectF visible =
        view_->mapToScene(view_->viewport()->rect()).boundingRect();
    // Leave a small margin so the marker text chip beside the playhead is
    // readable too; only scroll when the target is actually off-screen.
    if (x >= visible.left() + 24.0 && x <= visible.right() - 24.0) return;
    view_->centerOn(x, visible.center().y());
}

void TimelinePanel::setClipProxyOverride(const bl::ClipId& id, std::optional<bool> useProxy) {
    if (useProxy.has_value()) {
        clipProxyOverrides_[id] = useProxy.value();
    } else {
        clipProxyOverrides_.erase(id);
    }
    applyProxyOverrides();
    emit clipProxyOverrideChanged(id, useProxy);
}

std::optional<bool> TimelinePanel::clipProxyOverride(const bl::ClipId& id) const {
    auto it = clipProxyOverrides_.find(id);
    if (it != clipProxyOverrides_.end()) {
        return it->second;
    }
    return std::nullopt;
}

std::string TimelinePanel::mediaItemIdForClip(const bl::ClipId& id) const {
    if (!controller_) return {};
    const bl::Sequence& seq = activeTimeline().sequence();
    auto lookup = [&id](const auto& tracks) -> std::string {
        for (const auto& track : tracks) {
            const auto index = track.findClipById(id);
            if (index.has_value()) {
                return track.clips()[*index].source.mediaItemId;
            }
        }
        return {};
    };
    std::string mediaId = lookup(seq.videoTracks);
    if (mediaId.empty()) mediaId = lookup(seq.audioTracks);
    return mediaId;
}

void TimelinePanel::applyProxyOverrides() {
    if (!view_ || !view_->scene()) return;
    // Update each clip item's decode source and status badge from its override
    // (or the global toggle) and the media item's proxy state.
    for (auto& [id, item] : clipItems_) {
        if (!item) continue;
        auto it = clipProxyOverrides_.find(id);
        bool useProxy = it != clipProxyOverrides_.end() ? it->second.value() : state_.useProxies;
        item->setUseProxy(useProxy);

        QString status;
        if (it != clipProxyOverrides_.end()) {
            status = it->second.value() ? "force_proxy" : "force_original";
        } else {
            const std::string mediaId = mediaItemIdForClip(id);
            const auto& bin = controller_->mediaBin();
            auto binIt = std::find_if(bin.begin(), bin.end(),
                                      [&mediaId](const auto& entry) {
                                          return entry.id == mediaId;
                                      });
            if (binIt != bin.end()) {
                if (binIt->proxyStatus == "ready") {
                    status = "ready";
                } else if (binIt->proxyStatus == "generating") {
                    status = "generating";
                } else if (binIt->proxyStatus == "failed") {
                    status = "failed";
                }
            }
        }
        item->setProxyStatus(status);
    }
}

nlohmann::json TimelinePanel::clipProxyOverridesToJson() const {
    nlohmann::json j = nlohmann::json::object();
    for (const auto& [clipId, useProxy] : clipProxyOverrides_) {
        if (useProxy.has_value()) {
            j[clipId] = useProxy.value();
        } else {
            j[clipId] = nullptr;
        }
    }
    return j;
}

void TimelinePanel::restoreClipProxyOverridesFromJson(const nlohmann::json& j) {
    clipProxyOverrides_.clear();
    if (!j.is_object()) return;
    for (auto it = j.begin(); it != j.end(); ++it) {
        const std::string& clipId = it.key();
        if (it.value().is_boolean()) {
            clipProxyOverrides_[clipId] = it.value().get<bool>();
        }
    }
    applyProxyOverrides();
    // Notify listeners (MainWindow forwards these to the preview decode
    // source, which resolves proxies per media item) so a project restored
    // from disk honors its saved overrides.
    for (const auto& [clipId, useProxy] : clipProxyOverrides_) {
        emit clipProxyOverrideChanged(clipId, useProxy);
    }
}

} // namespace bl::ui
