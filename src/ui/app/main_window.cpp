#include "app/main_window.hpp"

#include "app/project_controller.hpp"
#include "dialogs/batch_export_dialog.hpp"
#include "dialogs/duration_dialog.hpp"
#include "dialogs/quality_metrics_dialog.hpp"
#include "dialogs/template_picker_dialog.hpp"
#include "dialogs/title_editor_dialog.hpp"
#include "export/export_queue.hpp"
#include "export/export_worker.hpp"
#include "panels/timeline_dock.hpp"
#include "app/preferences_dialog.hpp"
#include "shortcuts/shortcuts_dialog.hpp"
#include "title/title_renderer.hpp"
#include "widgets/fullscreen_preview_window.hpp"

#include <bl_core/time.hpp>
#include <bl_core/platform/paths.hpp>
#include <bl_render/timeline_clip_thumbnail_engine.hpp>
#include <bl_timeline/project_template.hpp>
#include <bl_timeline/subtitle_import.hpp>

#include <unordered_map>
#include <bl_timeline/title.hpp>

#include <nlohmann/json.hpp>
#include <filesystem>

#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QSignalBlocker>
#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImage>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QScreen>
#include <QSettings>
#include <QStatusBar>
#include <QStringList>
#include <QTextEdit>
#include <QThread>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

Q_DECLARE_METATYPE(bl::ui::ExportWorker::Request)

namespace bl::ui {

namespace {
constexpr const char* kGeometryKey = "window/geometry";
constexpr const char* kStateKey = "window/state";
constexpr const char* kThemeKey = "window/theme";
// Bumped whenever the built-in dock layout changes so a state saved by an
// older build does not resurrect the previous arrangement.
constexpr const char* kLayoutVersionKey = "window/layoutVersion";
constexpr int kLayoutVersion = 2;
constexpr const char* kLaneOrderKey = "timeline/laneOrder";
constexpr const char* kEditModeKey = "timeline/editMode";
constexpr const char* kInsertModeKey = "timeline/insertMode";
constexpr const char* kRippleKey = "timeline/ripple";
constexpr const char* kSnapKey = "timeline/snap";
constexpr const char* kShowClipLabelsKey = "timeline/showClipLabels";
constexpr const char* kShowMarkerCommentsKey = "timeline/showMarkerComments";
constexpr const char* kShowFramesKey = "timeline/showFrames";
constexpr const char* kVerticalZoomKey = "timeline/verticalZoom";
// View state for the nested-sequence tabs (not project/undo state).
constexpr const char* kOpenSequencesKey = "timeline/openSequences";
constexpr const char* kActiveSequenceKey = "timeline/activeSequence";
// Nested-sequence ids are project-local, so the persisted tab set is only
// restored for the project file it was saved from.
constexpr const char* kSequencesProjectKey = "timeline/openSequencesProject";

QString untitledTitle() {
    return QStringLiteral("Untitled");
}

// Media-bin display name for a title: the first line of its text, trimmed
// (callers substitute a fallback when this is empty).
QString firstLineOfTitle(const bl::TitleSpec& spec) {
    return QString::fromStdString(spec.text)
        .section(QLatin1Char('\n'), 0, 0)
        .trimmed();
}
} // namespace

MainWindow::MainWindow(QWidget* parent, QSettings* settings) : QMainWindow(parent) {
    qRegisterMetaType<ExportWorker::Request>();

    if (settings) {
        settings_ = settings;
    } else {
        settings_ = new QSettings(QSettings::IniFormat, QSettings::UserScope,
                                  QStringLiteral("BucharestLite"), QStringLiteral("bl_lite"));
        ownsSettings_ = true;
    }

    setWindowTitle(QStringLiteral("Bucharest Lite"));

    // Proxy queue status is always visible, even before a project is opened.
    proxyStatusLabel_ = new QLabel(this);
    proxyStatusLabel_->setObjectName(QStringLiteral("proxyStatusLabel"));
    proxyStatusLabel_->setText(tr("Proxies: idle"));
    statusBar()->addPermanentWidget(proxyStatusLabel_);

    controller_ = new ProjectController(this);
    autosaveManager_ = new AutosaveManager(controller_, this);
    autosaveManager_->setIntervalSeconds(
        settings_->value(QStringLiteral("autosave/intervalSeconds"), 60).toInt());
    connect(autosaveManager_, &AutosaveManager::snapshotFailed,
            this, [this](const QString& message) {
        statusBar()->showMessage(tr("Autosave failed: %1").arg(message), 8000);
    });

    buildDocks();
    buildActions();
    buildMenuAndToolbar();
    connectController();

    installEventFilter(this);
    maybeRestoreLayout();
    updateTitle();
}

MainWindow::~MainWindow() {
    // UndoHistoryPanel is a QObject child that keeps a raw UndoStack* owned by
    // the ProjectController child. QObject destroys children in creation order,
    // so the controller (created first) would take the stack down before the
    // panel's destructor calls removeStateCallback() on it. Detach while the
    // stack is still alive; the panel's destructor then has nothing to do.
    if (undoHistoryPanel_) {
        undoHistoryPanel_->setUndoStack(nullptr);
    }
    if (fullScreenPreviewWindow_) {
        // Put the single preview panel back in its dock before the widget tree
        // unwinds, so it is torn down in the usual place.
        if (QWidget* panel = fullScreenPreviewWindow_->takePreview()) {
            if (preview) {
                preview->setWidget(panel);
            }
        }
        delete fullScreenPreviewWindow_;
        fullScreenPreviewWindow_ = nullptr;
    }
    if (meterEngine_) {
        // Stop callbacks and cancel in-flight analysis before panels tear down.
        meterEngine_->onAnalyzed = nullptr;
        meterEngine_->clear();
    }
    if (timelineThumbnails_) {
        // Stop callbacks and cancel in-flight decodes before panels tear down.
        timelineThumbnails_->onReady = nullptr;
        timelineThumbnails_->clear();
    }
    if (thumbnailEngine_) {
        // Stop callbacks and cancel in-flight decodes before panels tear down.
        thumbnailEngine_->onReady = nullptr;
        thumbnailEngine_->clear();
    }
    if (proxyJobManager_ && proxyStatusHandler_ != 0) {
        // Unsubscribe before the generator cancels its jobs: cancellation
        // dispatches events synchronously and must not reach a half-destroyed
        // window.
        proxyJobManager_->removeEventHandler(proxyStatusHandler_);
        proxyStatusHandler_ = 0;
    }
    proxyGenerator_.reset();
    proxyJobManager_.reset();
    if (exportWorker_) {
        exportWorker_->cancel();
        exportThread_->quit();
        exportThread_->wait(3000);
        delete exportWorker_;
        delete exportThread_;
        exportWorker_ = nullptr;
        exportThread_ = nullptr;
    }
    if (ownsSettings_) {
        delete settings_;
    }
}

void MainWindow::buildDocks() {
    // Two-row default layout:
    //   top row    : Media Bin | Preview | Scopes
    //   bottom row : Timeline (full width)
    // Inspector and Mixer still exist and are reachable from the View menu,
    // but stay hidden so the workspace above the timeline stays compact.
    mediaBinPanel_ = new MediaBinPanel(controller_, this);
    mediaBin = new QDockWidget(tr("Media Bin"), this);
    mediaBin->setObjectName(QStringLiteral("MediaBinDock"));
    mediaBin->setWidget(mediaBinPanel_);

    preview = new QDockWidget(tr("Preview"), this);
    preview->setObjectName(QStringLiteral("PreviewDock"));
    std::vector<std::pair<std::string, bl::PluginOrigin>> pluginDirs;
    {
        auto roots = bl::platform::pluginRootDirectories();
        for (size_t i = 0; i < roots.size(); ++i) {
            pluginDirs.emplace_back(roots[i],
                                   i == 0 ? bl::PluginOrigin::System
                                          : bl::PluginOrigin::User);
        }
    }
    previewPanel_ = new PreviewPanel(controller_, this, pluginDirs);
    preview->setWidget(previewPanel_);

    sourceMonitor = new QDockWidget(tr("Source Monitor"), this);
    sourceMonitor->setObjectName(QStringLiteral("SourceMonitorDock"));
    sourceMonitorPanel_ =
        new SourceMonitorPanel(controller_, sourceMonitor, pluginDirs);
    sourceMonitor->setWidget(sourceMonitorPanel_);

    scopes = new QDockWidget(tr("Scopes"), this);
    scopes->setObjectName(QStringLiteral("ScopesDock"));
    scopesPanel_ = new ScopesPanel(scopes);
    scopes->setWidget(scopesPanel_);

    undoHistoryPanel_ = new UndoHistoryPanel(this);
    undoHistoryPanel_->setObjectName(QStringLiteral("UndoHistoryDock"));
    undoHistoryPanel_->setUndoStack(controller_ ? &controller_->undoStack() : nullptr);
    addDockWidget(Qt::RightDockWidgetArea, undoHistoryPanel_);
    undoHistoryPanel_->hide();  // Hidden by default, user can enable from View menu
    connect(undoHistoryPanel_, &UndoHistoryPanel::jumpToIndexRequested, this,
            [this](size_t index) {
                if (controller_) controller_->undoStack().jumpToIndex(index);
            });

    // Top row: three docks side by side (splitting the top area, so the
    addDockWidget(Qt::TopDockWidgetArea, mediaBin);
    splitDockWidget(mediaBin, preview, Qt::Horizontal);
    splitDockWidget(preview, sourceMonitor, Qt::Horizontal);
    splitDockWidget(sourceMonitor, scopes, Qt::Horizontal);

    timeline = new QDockWidget(tr("Timeline"), this);
    timeline->setObjectName(QStringLiteral("TimelineDock"));
    timelineDock_ = new TimelineDock(controller_, this);
    timeline->setWidget(timelineDock_);
    addDockWidget(Qt::BottomDockWidgetArea, timeline);

    inspector = new QDockWidget(tr("Inspector"), this);
    inspector->setObjectName(QStringLiteral("InspectorDock"));
    inspectorPanel_ = new InspectorPanel(controller_, this);
    // Motion tracking reads source frames through the preview decoder so it
    // never chases its own keyframe correction.
    inspectorPanel_->setSourceFrameProvider(
        [this](const std::string& mediaId, bl::Time start, int count, int w,
               int h) {
            if (!previewPanel_) return bl::TrackFrameSequence{};
            return previewPanel_->decodeSourceFrames(mediaId, start, count, w,
                                                     h);
        });
    inspector->setWidget(inspectorPanel_);
    addDockWidget(Qt::RightDockWidgetArea, inspector);

    mixer = new QDockWidget(tr("Mixer"), this);
    mixer->setObjectName(QStringLiteral("MixerDock"));
    auto* mixerHost = new QWidget(this);
    auto* mixerLayout = new QVBoxLayout(mixerHost);
    mixerLayout->setContentsMargins(0, 0, 0, 0);
    mixerPanel_ = new MixerPanel(controller_, mixerHost);
    masterFaderPanel_ = new MasterFaderPanel(controller_, mixerHost);
    mixerLayout->addWidget(mixerPanel_, 1);
    mixerLayout->addWidget(masterFaderPanel_, 0);
    mixer->setWidget(mixerHost);
    addDockWidget(Qt::RightDockWidgetArea, mixer);

    // Off the default workspace: the right-hand docks stay hidden until the
    // user enables them from the View menu (Ctrl+3 / Ctrl+4).
    inspector->hide();
    mixer->hide();

    // Give the preview the widest slice of the top row and the timeline a
    // generous strip at the bottom; the user can still drag the splitters.
    resizeDocks({mediaBin, preview, sourceMonitor, scopes},
                {320, 560, 420, 280}, Qt::Horizontal);
    resizeDocks({timeline}, {420}, Qt::Vertical);

    // Keep the preview transport and the timeline playhead in lockstep: a
    // ruler scrub pulls the preview along; transport playback pushes the
    // timeline playhead forward.
    connect(previewPanel_, &PreviewPanel::playheadChanged, timelineDock_,
            &TimelineDock::setPlayhead);
    connect(timelineDock_, &TimelineDock::playheadChanged, previewPanel_,
            &PreviewPanel::setPlayheadFromTimeline);
    connect(timelineDock_, &TimelineDock::timelineChanged, previewPanel_,
            &PreviewPanel::onTimelineChanged);
    connect(previewPanel_, &PreviewPanel::transportStateChanged, timelineDock_,
            &TimelineDock::setPlaybackActive);

    // Scopes sit on the post-composite preview frame.
    connect(previewPanel_, &PreviewPanel::frameRendered, scopesPanel_,
            &ScopesPanel::setFrame);

    // Feed timeline clip selection into the inspector.
    connect(timelineDock_, &TimelineDock::selectionChanged, this, [this] {
        inspectorPanel_->showSelection(timelineDock_->selection());
    });

    // Media-bin context menu / double-click → append the item to the first
    // compatible lane (no drag needed). The timeline reports its own
    // refusals through the status bar.
    connect(mediaBinPanel_, &MediaBinPanel::addToTimelineRequested,
            timelineDock_, [this](const std::string& mediaId) {
                timelineDock_->addMediaToTimeline(mediaId);
            });

    // Three-point editing: the media-bin selection loads the source monitor,
    // and its insert/overwrite buttons place the marked range at the playhead.
    connect(mediaBinPanel_, &MediaBinPanel::selectionChanged, sourceMonitorPanel_,
            [this](const std::string& mediaId) {
                sourceMonitorPanel_->setMedia(mediaId);
            });
    connect(sourceMonitorPanel_, &SourceMonitorPanel::insertRequested,
            timelineDock_,
            [this](const std::string& mediaId, bl::Time in, bl::Time out) {
                timelineDock_->insertFromSource(mediaId, in, out);
            });
    connect(sourceMonitorPanel_, &SourceMonitorPanel::overwriteRequested,
            timelineDock_,
            [this](const std::string& mediaId, bl::Time in, bl::Time out) {
                timelineDock_->overwriteFromSource(mediaId, in, out);
            });
    connect(sourceMonitorPanel_, &SourceMonitorPanel::statusMessage, this,
            [this](const QString& message) {
                statusBar()->showMessage(message, 4000);
            });

    // Re-open a title's stored design from the media bin or from the clip it
    // sits on; both funnel into the same editor.
    connect(mediaBinPanel_, &MediaBinPanel::editTitleRequested, this,
            &MainWindow::editTitleClip);
    connect(timelineDock_, &TimelineDock::editTitleRequested, this,
            &MainWindow::editTitleClip);

    // Persist the track-layout choice as soon as it changes (restored in
    // maybeRestoreLayout) so it survives even an abnormal shutdown.
    connect(timelineDock_, &TimelineDock::laneOrderChanged, this,
            [this](timeline_geometry::LaneOrder order) {
                settings_->setValue(kLaneOrderKey, static_cast<int>(order));
            });

    // Persist the open nested-sequence tabs and the active tab immediately, so
    // the next session can restore them (view state only, never undoable).
    connect(timelineDock_, &TimelineDock::tabOpened, this,
            [this](const std::string&) { persistSequenceTabs(); });
    connect(timelineDock_, &TimelineDock::tabChanged, this,
            [this] { persistSequenceTabs(); });

    // Persist the edit state (mode + insert/overwrite + ripple + snap) on every
    // change so it survives even an abnormal shutdown.
    connect(timelineDock_, &TimelineDock::timelineStateChanged, this, [this] {
        const TimelineState& state = timelineDock_->timelineState();
        // Keep the checkable tool actions in sync with the shared edit mode
        // (the combo and Cycle action also change it).
        if (razorAction_) {
            const QSignalBlocker blocker(razorAction_);
            razorAction_->setChecked(state.editMode ==
                                     TimelineState::EditMode::Razor);
        }
        if (slideAction_) {
            const QSignalBlocker blocker(slideAction_);
            slideAction_->setChecked(state.editMode ==
                                     TimelineState::EditMode::Slide);
        }
        if (showClipLabelsAction_) {
            const QSignalBlocker blocker(showClipLabelsAction_);
            showClipLabelsAction_->setChecked(state.showClipLabels);
        }
        if (showMarkerCommentsAction_) {
            const QSignalBlocker blocker(showMarkerCommentsAction_);
            showMarkerCommentsAction_->setChecked(state.showMarkerComments);
        }
        if (showFramesAction_) {
            const QSignalBlocker blocker(showFramesAction_);
            showFramesAction_->setChecked(state.showFrames);
        }
        settings_->setValue(kEditModeKey,
                            static_cast<int>(state.editMode));
        settings_->setValue(kInsertModeKey, state.insertMode);
        settings_->setValue(kRippleKey, state.ripple);
        settings_->setValue(kSnapKey, state.snap);
        settings_->setValue("timeline/autoSplitAv", state.autoSplitAv);
        settings_->setValue("timeline/useProxies", state.useProxies);
        settings_->setValue("timeline/centerPlayhead", state.centerPlayhead);
        settings_->setValue(kShowClipLabelsKey, state.showClipLabels);
        settings_->setValue(kShowMarkerCommentsKey, state.showMarkerComments);
        settings_->setValue(kShowFramesKey, state.showFrames);
        settings_->setValue(kVerticalZoomKey, state.verticalZoom);
    });

    connect(timelineDock_, &TimelineDock::zoneChanged, this,
            &MainWindow::syncLoopRangeFromTimeline);

    connect(timelineDock_, &TimelineDock::activeTrackChanged, this,
            [this](int flat) {
                settings_->setValue(QStringLiteral("timeline/activeTrack"), flat);
            });

    // Forward proxy toggle and per-clip overrides to the preview decoder. The
    // decoder resolves proxies per media item, so translate the clip id first.
    if (timelineDock_ && previewPanel_) {
        connect(timelineDock_, &TimelineDock::useProxiesChanged,
                previewPanel_, &PreviewPanel::setUseProxies);
        connect(timelineDock_, &TimelineDock::clipProxyOverrideChanged, this,
                [this](const bl::ClipId& clipId, std::optional<bool> useProxy) {
                    const std::string mediaId =
                        timelineDock_->mediaItemIdForClip(clipId);
                    if (!mediaId.empty()) {
                        previewPanel_->setMediaProxyOverride(mediaId, useProxy);
                    }
                });
    }

    setupMeterEngine();
    setupThumbnailEngine();
    setupProxyGenerator();
}

void MainWindow::setupMeterEngine() {
    meterEngine_ = std::make_unique<bl::AudioMeterEngine>();
    meterEngine_->configure(previewPanel_->pluginDirs());
    meterEngine_->onAnalyzed = [this](const std::string&) {
        // Analysis settled on a worker thread; marshal repaints onto the panel
        // objects' thread (the GUI thread).
        QMetaObject::invokeMethod(mixerPanel_, [this] {
            if (mixerPanel_) mixerPanel_->onUpdateMeters();
        }, Qt::QueuedConnection);
        QMetaObject::invokeMethod(masterFaderPanel_, [this] {
            if (masterFaderPanel_) masterFaderPanel_->onUpdateMeters();
        }, Qt::QueuedConnection);
        // Waveforms ride the same analysis: repaint each timeline clip's shape
        // now that its envelope has settled (no full rebuild, which would
        // cancel an in-progress drag).
        QMetaObject::invokeMethod(timelineDock_, [this] {
            if (timelineDock_) timelineDock_->refreshWaveforms();
        }, Qt::QueuedConnection);
    };

    const auto resolver =
        [this](const std::string& mediaItemId)
        -> std::shared_ptr<const bl::AudioMeterEnvelope> {
        return meterEngine_ ? meterEngine_->envelopeFor(mediaItemId) : nullptr;
    };
    mixerPanel_->setMeterResolver(resolver);
    masterFaderPanel_->setMeterResolver(resolver);
    if (timelineDock_) timelineDock_->setWaveformResolver(resolver);

    // Meters follow every playhead move (playback ticks and ruler scrubs alike
    // funnel through PreviewPanel::playheadChanged).
    connect(previewPanel_, &PreviewPanel::playheadChanged, mixerPanel_,
            &MixerPanel::onPlayheadChanged);
    connect(previewPanel_, &PreviewPanel::playheadChanged, masterFaderPanel_,
            &MasterFaderPanel::onPlayheadChanged);

    syncMeterAnalysis();
}

void MainWindow::syncMeterAnalysis() {
    if (!meterEngine_ || !controller_) return;

    const auto& bin = controller_->mediaBin();
    const auto requested = [&bin] {
        std::vector<std::string> ids;
        ids.reserve(bin.size());
        for (const auto& item : bin) ids.push_back(item.id);
        return ids;
    }();

    for (const auto& id : meterEngine_->mediaIds()) {
        if (std::find(requested.begin(), requested.end(), id) ==
            requested.end()) {
            meterEngine_->remove(id);
        }
    }
    meterEngine_->analyzeMedia(bin);
}

void MainWindow::setupThumbnailEngine() {
    thumbnailEngine_ = std::make_unique<bl::MediaBinThumbnailEngine>();
    thumbnailEngine_->configure(previewPanel_->pluginDirs());
    thumbnailEngine_->onReady = [this](const std::string& mediaItemId) {
        // Decoding settled on a worker thread; marshal the row update onto the
        // panel objects' thread (the GUI thread).
        QMetaObject::invokeMethod(this,
                                  [this, mediaItemId] {
                                      applyThumbnail(mediaItemId);
                                      if (timelineDock_) timelineDock_->refreshThumbnails();
                                  },
                                  Qt::QueuedConnection);
    };

    // Time-keyed, bounded filmstrip cache for video clips (Phase 3). The
    // resolver only does cache lookups and non-blocking enqueues, so calling
    // it from the GUI thread during rebuild/refresh cannot stall the UI.
    timelineThumbnails_ = std::make_unique<bl::TimelineClipThumbnailEngine>();
    timelineThumbnails_->configure(previewPanel_->pluginDirs());
    timelineThumbnails_->onReady = [this](const std::string&, bl::Time, uint32_t) {
        // A cell settled on a worker thread; repaint clips without a full
        // rebuild, which would cancel an in-progress drag.
        QMetaObject::invokeMethod(this, [this] {
            if (timelineDock_) timelineDock_->refreshThumbnails();
        }, Qt::QueuedConnection);
    };

    const auto stripResolver =
        [this](const bl::ClipThumbnailSpec& spec)
        -> std::shared_ptr<const bl::ClipThumbnailStrip> {
        if (!timelineThumbnails_ || !controller_ || spec.mediaItemId.empty() ||
            spec.sampleCount == 0) {
            return nullptr;
        }
        // Resolve the path fresh each time: a replaced source keeps its media
        // id but may point at a different file.
        std::string path;
        for (const auto& item : controller_->mediaBin()) {
            if (item.id == spec.mediaItemId) {
                path = item.path;
                break;
            }
        }
        if (path.empty()) return nullptr;

        auto strip = std::make_shared<bl::ClipThumbnailStrip>();
        strip->sampleTimes = bl::clipThumbnailSampleTimes(
            spec.sourceIn, spec.sourceOut, spec.sampleCount);
        strip->frames.reserve(strip->sampleTimes.size());
        for (bl::Time t : strip->sampleTimes) {
            auto thumb =
                timelineThumbnails_->thumbnailFor(spec.mediaItemId, t, spec.maxWidth);
            if (!thumb) {
                timelineThumbnails_->request(spec.mediaItemId, path, t, spec.maxWidth);
            }
            strip->frames.push_back(std::move(thumb));
        }
        return strip;
    };
    if (timelineDock_) timelineDock_->setThumbnailResolver(stripResolver);

    syncThumbnailJobs();
}

void MainWindow::updateProxyStatusLabel() {
    if (!proxyStatusLabel_) return;
    const size_t active = proxyGenerator_ ? proxyGenerator_->activeCount() : 0;
    const size_t pending = proxyGenerator_ ? proxyGenerator_->pendingCount() : 0;
    if (active == 0 && pending == 0) {
        proxyStatusLabel_->setText(tr("Proxies: idle"));
    } else {
        proxyStatusLabel_->setText(
            tr("Proxies: %1 running, %2 queued").arg(active).arg(pending));
    }
}

void MainWindow::loadProxyConfig() {
    settings_->beginGroup(QStringLiteral("proxy"));
    proxyConfig_.enabled =
        settings_->value(QStringLiteral("enabled"), true).toBool();
    proxyConfig_.autoProxyMinWidth =
        settings_->value(QStringLiteral("autoProxyMinWidth"), 3840).toUInt();
    proxyConfig_.resolutionFactor =
        settings_->value(QStringLiteral("resolutionFactor"), 0.5).toDouble();
    proxyConfig_.crf = settings_->value(QStringLiteral("crf"), 18).toInt();
    proxyConfig_.codec =
        settings_->value(QStringLiteral("codec"), QStringLiteral("h264"))
            .toString()
            .toStdString();
    proxyConfig_.maxConcurrentJobs =
        settings_->value(QStringLiteral("maxConcurrentJobs"), 2).toUInt();
    proxyConfig_.proxyDir =
        settings_->value(QStringLiteral("proxyDir"), QString())
            .toString()
            .toStdString();
    settings_->endGroup();
}

void MainWindow::setupProxyGenerator() {
    // Worker count and threshold both come from the persisted preferences.
    loadProxyConfig();

    const unsigned workers = std::max(1u, proxyConfig_.maxConcurrentJobs);
    proxyJobManager_ = std::make_unique<bl::JobManager>(workers);
    proxyGenerator_ =
        std::make_unique<bl::ProxyGenerator>(*proxyJobManager_, proxyConfig_);
    updateProxyStatusLabel();

    // JobManager has one primary handler, which ProxyGenerator owns. Subscribe
    // as an additional observer so the status bar sees every event.
    proxyStatusHandler_ = proxyJobManager_->addEventHandler(
        [this](const bl::JobEvent&) {
            QMetaObject::invokeMethod(
                this, [this] { updateProxyStatusLabel(); },
                Qt::QueuedConnection);
        });

    // Completion (with the media item id and the proxy path/size) arrives here.
    proxyGenerator_->setProgressCallback([this](const bl::ProxyJobResult& result) {
        QMetaObject::invokeMethod(
            this,
            [this, result] {
                if (!controller_) return;

                auto& bin = controller_->project().mediaBin;
                auto it = std::find_if(bin.begin(), bin.end(),
                                       [&result](const auto& item) {
                                           return item.id == result.mediaItemId;
                                       });
                std::string itemName = result.mediaItemId;
                if (it != bin.end()) {
                    itemName = it->name.empty() ? it->path : it->name;
                    if (result.success) {
                        it->proxyPath = result.proxyPath;
                        it->proxyWidth = result.proxyWidth;
                        it->proxyHeight = result.proxyHeight;
                        it->proxyStatus = "ready";
                    } else {
                        // Keep any previous proxy usable and let the decoder
                        // fall back to the original.
                        it->proxyStatus = "failed";
                    }
                    emit controller_->projectChanged();
                }

                updateProxyStatusLabel();
                if (result.success) {
                    statusBar()->showMessage(
                        tr("Proxy ready: %1")
                            .arg(QString::fromStdString(itemName)),
                        5000);
                } else {
                    statusBar()->showMessage(
                        tr("Proxy failed: %1")
                            .arg(QString::fromStdString(result.errorMessage)),
                        8000);
                }
            },
            Qt::QueuedConnection);
    });

    // Queue proxies for media that is already in the bin.
    syncProxyJobs();
}

void MainWindow::syncProxyJobs() {
    if (!proxyGenerator_ || !controller_) return;

    const std::string projectDir =
        std::filesystem::path(controller_->filePath().toStdString())
            .parent_path()
            .string();

    bool queuedAny = false;
    const auto& bin = controller_->mediaBin();
    for (const auto& item : bin) {
        if (!bl::ProxyGenerator::shouldAutoProxy(item, proxyConfig_)) continue;

        const uint32_t sourceWidth = item.sourceWidth > 0
                                         ? item.sourceWidth
                                         : proxyConfig_.autoProxyMinWidth;
        const uint32_t sourceHeight = item.sourceHeight > 0
                                          ? item.sourceHeight
                                          : (sourceWidth * 9u) / 16u;

        bl::ProxyJobInput input;
        input.mediaItemId = item.id;
        input.sourcePath = item.path;
        input.sourceWidth = sourceWidth;
        input.sourceHeight = sourceHeight;
        // H.264 needs even dimensions.
        input.proxyWidth = std::max<uint32_t>(
            2, static_cast<uint32_t>(sourceWidth * proxyConfig_.resolutionFactor)) &
            ~1u;
        input.proxyHeight = std::max<uint32_t>(
            2, static_cast<uint32_t>(sourceHeight * proxyConfig_.resolutionFactor)) &
            ~1u;
        input.proxyPath =
            bl::ProxyGenerator::proxyPathFor(proxyConfig_, projectDir, item.id);
        input.crf = proxyConfig_.crf;
        input.codec = proxyConfig_.codec;

        if (proxyGenerator_->queueProxy(input) == 0) {
            // Disabled, already queued, or at the concurrency limit. The next
            // completion re-enters here and picks up the remaining items.
            continue;
        }
        queuedAny = true;

        auto& mutableBin = controller_->project().mediaBin;
        for (auto& entry : mutableBin) {
            if (entry.id == item.id) {
                entry.proxyStatus = "generating";
                break;
            }
        }
    }

    if (queuedAny) emit controller_->projectChanged();
}

void MainWindow::syncThumbnailJobs() {
    if (!thumbnailEngine_ || !controller_ || !mediaBinPanel_) return;

    const auto& bin = controller_->mediaBin();
    const auto requested = [&bin] {
        std::vector<std::string> ids;
        ids.reserve(bin.size());
        for (const auto& item : bin) ids.push_back(item.id);
        return ids;
    }();

    for (const auto& id : thumbnailEngine_->mediaIds()) {
        if (std::find(requested.begin(), requested.end(), id) ==
            requested.end()) {
            thumbnailEngine_->remove(id);
        }
    }
    thumbnailEngine_->requestMedia(bin);

    // reload() has already rebuilt the rows (it is connected to the same
    // signal); re-apply anything cached so a reload does not blank icons.
    for (const auto& id : requested) {
        if (thumbnailEngine_->thumbnailFor(id)) {
            applyThumbnail(id);
        }
    }

    // Reconcile the timeline filmstrip cache: prune sources no longer in the
    // bin and invalidate cells whose backing path changed (re-link) so frames
    // are re-decoded from the new source at the same sample times.
    if (timelineThumbnails_) {
        timelineThumbnails_->retain(requested);
        for (const auto& item : bin) {
            auto it = timelineThumbPaths_.find(item.id);
            if (it != timelineThumbPaths_.end() && it->second != item.path) {
                timelineThumbnails_->remove(item.id);
            }
        }
        timelineThumbPaths_.clear();
        for (const auto& item : bin) {
            timelineThumbPaths_[item.id] = item.path;
        }
    }
    if (timelineDock_) timelineDock_->refreshThumbnails();
}

void MainWindow::applyThumbnail(const std::string& mediaItemId) {
    if (!thumbnailEngine_ || !mediaBinPanel_) return;
    const auto thumbnail = thumbnailEngine_->thumbnailFor(mediaItemId);
    if (!thumbnail) return;

    QImage image;
    if (thumbnail->hasPixels()) {
        const QImage raw(reinterpret_cast<const uchar*>(thumbnail->pixels.data()),
                         static_cast<int>(thumbnail->width),
                         static_cast<int>(thumbnail->height),
                         static_cast<int>(thumbnail->linesize),
                         QImage::Format_RGB32);
        image = raw.copy();
    }

    mediaBinPanel_->applyMediaInfo(
        mediaItemId, image,
        QString::fromStdString(bl::describeMedia(thumbnail->info)));
}

void MainWindow::buildActions() {
    auto registerAction = [this](QAction* action, const QString& id,
                                 const QString& label,
                                 const QKeySequence& sequence) {
        actionRegistry_.registerAction(action, id, label, sequence);
    };

    auto* newProject = new QAction(tr("New Project"), this);
    connect(newProject, &QAction::triggered, this, [this] {
        if (!confirmClose()) {
            return;
        }
        const QString name = QInputDialog::getText(this, tr("New Project"),
                                                   tr("Project name:"), QLineEdit::Normal,
                                                   untitledTitle());
        if (!name.isEmpty()) {
            controller_->newProject(name);
            maybePromptRecovery();
        }
    });
    registerAction(newProject, "file.new", tr("New Project"),
                   QKeySequence::New);

    newFromTemplateAction_ = new QAction(tr("New from Template..."), this);
    newFromTemplateAction_->setObjectName(
        QStringLiteral("actionNewFromTemplate"));
    connect(newFromTemplateAction_, &QAction::triggered, this,
            &MainWindow::newFromTemplate);
    registerAction(newFromTemplateAction_, "file.new_from_template",
                   tr("New from Template..."), QKeySequence());

    auto* open = new QAction(tr("Open..."), this);
    connect(open, &QAction::triggered, this, [this] {
        if (!confirmClose()) {
            return;
        }
        const QString path =
            QFileDialog::getOpenFileName(this, tr("Open Project"), QString(),
                                         tr("Bucharest Projects (*.blproj);;All Files (*)"));
        if (!path.isEmpty()) {
            if (controller_->open(path).ok()) {
                maybePromptRecovery();
                // Restore clip proxy overrides if available
                if (timelineDock_ && controller_->project().extensions.contains("clipProxyOverrides")) {
                    timelineDock_->restoreClipProxyOverridesFromJson(controller_->project().extensions["clipProxyOverrides"]);
                }
            }
        }
    });
    registerAction(open, "file.open", tr("Open..."), QKeySequence::Open);

    auto* save = new QAction(tr("Save"), this);
    connect(save, &QAction::triggered, this, [this] { doSave(); });
    registerAction(save, "file.save", tr("Save"), QKeySequence::Save);

    auto* saveAs = new QAction(tr("Save As..."), this);
    connect(saveAs, &QAction::triggered, this, [this] { doSaveAs(); });
    registerAction(saveAs, "file.save_as", tr("Save As..."),
                   QKeySequence::SaveAs);

    exportAction_ = new QAction(tr("Export..."), this);
    exportAction_->setObjectName(QStringLiteral("actionExport"));
    connect(exportAction_, &QAction::triggered, this,
            &MainWindow::startExport);
    registerAction(exportAction_, "file.export", tr("Export..."),
                   QKeySequence(Qt::CTRL | Qt::Key_E));

    batchExportAction_ = new QAction(tr("Batch Export..."), this);
    batchExportAction_->setObjectName(QStringLiteral("actionBatchExport"));
    connect(batchExportAction_, &QAction::triggered, this,
            &MainWindow::startBatchExport);
    registerAction(batchExportAction_, "file.export_batch",
                   tr("Batch Export..."),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));

    importSubtitlesAction_ = new QAction(tr("Import Subtitles..."), this);
    importSubtitlesAction_->setObjectName(
        QStringLiteral("actionImportSubtitles"));
    connect(importSubtitlesAction_, &QAction::triggered, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Import Subtitles"), QString(),
            tr("Subtitle Files (*.srt *.ass *.ssa *.vtt *.webvtt);;"
               "All Files (*)"));
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Import Subtitles"),
                                 tr("Could not read %1").arg(path));
            return;
        }
        const QByteArray bytes = file.readAll();
        const auto cues = bl::parseSubtitleFile(
            path.toStdString(), std::string(bytes.constData(),
                                            static_cast<size_t>(bytes.size())));
        if (cues.empty()) {
            QMessageBox::information(
                this, tr("Import Subtitles"),
                tr("No subtitle cues found in %1").arg(path));
            return;
        }
        if (timelineDock_) timelineDock_->importSubtitleCues(cues);
    });
    registerAction(importSubtitlesAction_, "file.import_subtitles",
                   tr("Import Subtitles..."), QKeySequence());

    autoGenerateSubtitlesAction_ = new QAction(tr("Auto-Generate Subtitles..."), this);
    autoGenerateSubtitlesAction_->setObjectName(
        QStringLiteral("actionAutoGenerateSubtitles"));
    connect(autoGenerateSubtitlesAction_, &QAction::triggered, this, [this] {
        bl::ui::AutoSubtitleDialog dialog(this);
        connect(&dialog, &bl::ui::AutoSubtitleDialog::subtitlesGenerated,
                this, [this](const std::vector<bl::SubtitleCue>& cues) {
                    if (timelineDock_) timelineDock_->importSubtitleCues(cues);
                });
        dialog.exec();
    });
    registerAction(autoGenerateSubtitlesAction_, "file.auto_generate_subtitles",
                   tr("Auto-Generate Subtitles..."), QKeySequence());

    titleEditorAction_ = new QAction(tr("Add Title..."), this);
    titleEditorAction_->setObjectName(QStringLiteral("actionAddTitle"));
    connect(titleEditorAction_, &QAction::triggered, this,
            &MainWindow::addTitleClip);
    registerAction(titleEditorAction_, "file.add_title", tr("Add Title..."),
                   QKeySequence());

    auto* quit = new QAction(tr("Quit"), this);
    connect(quit, &QAction::triggered, this, &QWidget::close);
    registerAction(quit, "file.quit", tr("Quit"),
                   QKeySequence(Qt::CTRL | Qt::Key_Q));

    undoAction_ = new QAction(tr("Undo"), this);
    connect(undoAction_, &QAction::triggered, this, [this] { controller_->undoStack().undo(); });
    registerAction(undoAction_, "edit.undo", tr("Undo"), QKeySequence::Undo);

    redoAction_ = new QAction(tr("Redo"), this);
    connect(redoAction_, &QAction::triggered, this, [this] { controller_->undoStack().redo(); });
    registerAction(redoAction_, "edit.redo", tr("Redo"), QKeySequence::Redo);

    playPauseAction_ = new QAction(tr("Play/Pause"), this);
    connect(playPauseAction_, &QAction::triggered, this, [this] {
        if (previewPanel_) {
            previewPanel_->transport().togglePlay();
        }
    });
    registerAction(playPauseAction_, "playback.toggle", tr("Play/Pause"),
                   QKeySequence(Qt::Key_Space));

    loopPlaybackAction_ = new QAction(tr("Loop Playback"), this);
    loopPlaybackAction_->setObjectName(QStringLiteral("actionLoopPlayback"));
    loopPlaybackAction_->setCheckable(true);
    connect(loopPlaybackAction_, &QAction::toggled, this, [this](bool checked) {
        if (previewPanel_) {
            previewPanel_->setLoop(checked);
        }
        syncLoopRangeFromTimeline();
    });
    registerAction(loopPlaybackAction_, "playback.loop", tr("Loop Playback"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Space));

    fitTimelineAction_ = new QAction(tr("Fit Timeline to View"), this);
    fitTimelineAction_->setObjectName(QStringLiteral("actionFitTimeline"));
    connect(fitTimelineAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) {
            timelineDock_->fitZoomToViewport();
        }
    });
    registerAction(fitTimelineAction_, "timeline.fit",
                   tr("Fit Timeline to View"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));

    // Timeline zone (Phase 5): set the in/out points at the playhead, clear,
    // and lift/extract the range.
    zoneInAction_ = new QAction(tr("Set Zone In"), this);
    zoneInAction_->setObjectName(QStringLiteral("actionZoneIn"));
    connect(zoneInAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->setZoneIn(timelineDock_->playhead());
    });
    registerAction(zoneInAction_, "timeline.zone_in", tr("Set Zone In"),
                   QKeySequence(Qt::Key_I));

    zoneOutAction_ = new QAction(tr("Set Zone Out"), this);
    zoneOutAction_->setObjectName(QStringLiteral("actionZoneOut"));
    connect(zoneOutAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->setZoneOut(timelineDock_->playhead());
    });
    registerAction(zoneOutAction_, "timeline.zone_out", tr("Set Zone Out"),
                   QKeySequence(Qt::Key_O));

    clearZoneAction_ = new QAction(tr("Clear Zone"), this);
    clearZoneAction_->setObjectName(QStringLiteral("actionClearZone"));
    connect(clearZoneAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->clearZone();
    });
    registerAction(clearZoneAction_, "timeline.zone_clear", tr("Clear Zone"),
                   QKeySequence(Qt::SHIFT | Qt::Key_Z));

    liftZoneAction_ = new QAction(tr("Lift Zone"), this);
    liftZoneAction_->setObjectName(QStringLiteral("actionLiftZone"));
    connect(liftZoneAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->liftZone();
    });
    registerAction(liftZoneAction_, "timeline.lift", tr("Lift Zone"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));

    extractZoneAction_ = new QAction(tr("Extract Zone"), this);
    extractZoneAction_->setObjectName(QStringLiteral("actionExtractZone"));
    connect(extractZoneAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->extractZone();
    });
    registerAction(extractZoneAction_, "timeline.extract", tr("Extract Zone"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_X));

    removeSpaceAction_ = new QAction(tr("Remove Space at Playhead"), this);
    removeSpaceAction_->setObjectName(QStringLiteral("actionRemoveSpace"));
    connect(removeSpaceAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->removeSpaceAtPlayhead();
    });
    registerAction(removeSpaceAction_, "timeline.remove_space",
                   tr("Remove Space at Playhead"), QKeySequence());

    removeAllSpacesAction_ = new QAction(tr("Remove All Spaces After Playhead"), this);
    removeAllSpacesAction_->setObjectName(QStringLiteral("actionRemoveAllSpaces"));
    connect(removeAllSpacesAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->removeAllSpacesAfterPlayhead();
    });
    registerAction(removeAllSpacesAction_, "timeline.remove_all_spaces",
                   tr("Remove All Spaces After Playhead"), QKeySequence());

    removeAllSpacesSequenceAction_ =
        new QAction(tr("Remove All Spaces in Sequence After Playhead"), this);
    removeAllSpacesSequenceAction_->setObjectName(
        QStringLiteral("actionRemoveAllSpacesSequence"));
    connect(removeAllSpacesSequenceAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->removeAllSpacesInSequenceAfterPlayhead();
    });
    registerAction(removeAllSpacesSequenceAction_,
                   "timeline.remove_all_spaces_sequence",
                   tr("Remove All Spaces in Sequence After Playhead"),
                   QKeySequence());

    rippleTrimInAction_ = new QAction(tr("Ripple Trim In to Playhead"), this);
    rippleTrimInAction_->setObjectName(QStringLiteral("actionRippleTrimIn"));
    connect(rippleTrimInAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->rippleTrimToPlayhead(true);
    });
    registerAction(rippleTrimInAction_, "timeline.ripple_trim_in",
                   tr("Ripple Trim In to Playhead"), QKeySequence());

    rippleTrimOutAction_ = new QAction(tr("Ripple Trim Out to Playhead"), this);
    rippleTrimOutAction_->setObjectName(QStringLiteral("actionRippleTrimOut"));
    connect(rippleTrimOutAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->rippleTrimToPlayhead(false);
    });
    registerAction(rippleTrimOutAction_, "timeline.ripple_trim_out",
                   tr("Ripple Trim Out to Playhead"), QKeySequence());

    centerPlayheadAction_ = new QAction(tr("Center Playhead During Playback"), this);
    centerPlayheadAction_->setObjectName(QStringLiteral("actionCenterPlayhead"));
    centerPlayheadAction_->setCheckable(true);
    connect(centerPlayheadAction_, &QAction::toggled, this, [this](bool on) {
        if (!timelineDock_) return;
        TimelineState state = timelineDock_->timelineState();
        state.centerPlayhead = on;
        timelineDock_->setTimelineState(state);
    });
    registerAction(centerPlayheadAction_, "timeline.center_playhead",
                   tr("Center Playhead During Playback"), QKeySequence());

    showClipLabelsAction_ = new QAction(tr("Show Clip Labels & Effects"), this);
    showClipLabelsAction_->setObjectName(
        QStringLiteral("actionShowClipLabels"));
    showClipLabelsAction_->setCheckable(true);
    showClipLabelsAction_->setChecked(true);
    connect(showClipLabelsAction_, &QAction::toggled, this, [this](bool on) {
        if (!timelineDock_) return;
        TimelineState state = timelineDock_->timelineState();
        state.showClipLabels = on;
        timelineDock_->setTimelineState(state);
    });
    registerAction(showClipLabelsAction_, "timeline.show_clip_labels",
                   tr("Show Clip Labels & Effects"), QKeySequence());

    setClipDurationAction_ = new QAction(tr("Set Clip Duration..."), this);
    setClipDurationAction_->setObjectName(QStringLiteral("actionSetClipDuration"));
    connect(setClipDurationAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_ || !controller_) return;
        const auto& seq = controller_->timeline().sequence();
        bl::Duration initial = bl::Duration::fromFrames(1, seq.settings.fps);
        const QSet<bl::ClipId> sel = timelineDock_->selection();
        bool found = false;
        if (!sel.isEmpty()) {
            for (const auto& trk : seq.videoTracks) {
                for (const auto& c : trk.clips()) {
                    if (sel.contains(c.id)) { initial = c.timelineDuration; found = true; break; }
                }
                if (found) break;
            }
            if (!found) {
                for (const auto& trk : seq.audioTracks) {
                    for (const auto& c : trk.clips()) {
                        if (sel.contains(c.id)) { initial = c.timelineDuration; found = true; break; }
                    }
                    if (found) break;
                }
            }
        }
        DurationDialog dialog(initial, seq.settings.fps, this);
        if (dialog.exec() == QDialog::Accepted) {
            timelineDock_->setSelectionDuration(dialog.duration());
        }
    });
    registerAction(setClipDurationAction_, "timeline.set_clip_duration",
                   tr("Set Clip Duration..."), QKeySequence());

    expandClipAction_ = new QAction(tr("Expand Clip to Fill Gaps"), this);
    expandClipAction_->setObjectName(QStringLiteral("actionExpandClip"));
    connect(expandClipAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->expandSelectionToFillGaps();
    });
    registerAction(expandClipAction_, "timeline.expand_clip",
                   tr("Expand Clip to Fill Gaps"), QKeySequence());

    collapseAllTracksAction_ = new QAction(tr("Collapse All Tracks"), this);
    collapseAllTracksAction_->setObjectName(QStringLiteral("actionCollapseAllTracks"));
    connect(collapseAllTracksAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->collapseAllTracks();
    });
    registerAction(collapseAllTracksAction_, "timeline.collapse_all_tracks",
                   tr("Collapse All Tracks"), QKeySequence());

    expandAllTracksAction_ = new QAction(tr("Expand All Tracks"), this);
    expandAllTracksAction_->setObjectName(QStringLiteral("actionExpandAllTracks"));
    connect(expandAllTracksAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->expandAllTracks();
    });
    registerAction(expandAllTracksAction_, "timeline.expand_all_tracks",
                   tr("Expand All Tracks"), QKeySequence());

    // Timeline edit modes (Phase 4+).
    razorAction_ = new QAction(tr("Razor Tool"), this);
    razorAction_->setObjectName(QStringLiteral("actionRazorTool"));
    razorAction_->setCheckable(true);
    connect(razorAction_, &QAction::toggled, this, [this](bool on) {
        if (timelineDock_) {
            if (on) timelineDock_->setEditMode(bl::ui::TimelineState::EditMode::Razor);
            else timelineDock_->setEditMode(bl::ui::TimelineState::EditMode::Select);
        }
    });
    registerAction(razorAction_, "timeline.razor", tr("Razor Tool"), QKeySequence(Qt::Key_R));

    slideAction_ = new QAction(tr("Slide Tool"), this);
    slideAction_->setObjectName(QStringLiteral("actionSlideTool"));
    slideAction_->setCheckable(true);
    connect(slideAction_, &QAction::toggled, this, [this](bool on) {
        if (timelineDock_) {
            if (on) timelineDock_->setEditMode(bl::ui::TimelineState::EditMode::Slide);
            else timelineDock_->setEditMode(bl::ui::TimelineState::EditMode::Select);
        }
    });
    registerAction(slideAction_, "timeline.slide", tr("Slide Tool"), QKeySequence(Qt::Key_Y));

    cycleEditModeAction_ = new QAction(tr("Cycle Edit Mode"), this);
    cycleEditModeAction_->setObjectName(QStringLiteral("actionCycleEditMode"));
    connect(cycleEditModeAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_) return;
        const int count = 8; // Select, Range, Ripple, Roll, Slip, Spacer, Razor, Slide
        int next = static_cast<int>(timelineDock_->editMode()) + 1;
        if (next >= count) next = 0;
        timelineDock_->setEditMode(static_cast<bl::ui::TimelineState::EditMode>(next));
    });
    registerAction(cycleEditModeAction_, "timeline.cycle_edit_mode", tr("Cycle Edit Mode"),
                   QKeySequence(Qt::Key_E));

    resetTrackHeightAction_ = new QAction(tr("Reset Track Height"), this);
    resetTrackHeightAction_->setObjectName(QStringLiteral("actionResetTrackHeight"));
    connect(resetTrackHeightAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->resetActiveTrackHeight();
    });
    registerAction(resetTrackHeightAction_, "timeline.reset_track_height", tr("Reset Track Height"),
                   QKeySequence(Qt::CTRL | Qt::Key_H));

    // Timeline clipboard and markers (Phase 7). Cut/Copy/Paste operate on the
    // timeline selection; Ctrl+C/X/V inside a text field are handled by the
    // widget itself (ShortcutOverride), so renaming a track still copies text.
    cutAction_ = new QAction(tr("Cut Clips"), this);
    cutAction_->setObjectName(QStringLiteral("actionCutClips"));
    connect(cutAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->cutSelection();
    });
    registerAction(cutAction_, "timeline.cut", tr("Cut Clips"),
                   QKeySequence::Cut);

    copyAction_ = new QAction(tr("Copy Clips"), this);
    copyAction_->setObjectName(QStringLiteral("actionCopyClips"));
    connect(copyAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->copySelection();
    });
    registerAction(copyAction_, "timeline.copy", tr("Copy Clips"),
                   QKeySequence::Copy);

    pasteAction_ = new QAction(tr("Paste Clips"), this);
    pasteAction_->setObjectName(QStringLiteral("actionPasteClips"));
    connect(pasteAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->pasteAtPlayhead();
    });
    registerAction(pasteAction_, "timeline.paste", tr("Paste Clips"),
                   QKeySequence::Paste);

    addMarkerAction_ = new QAction(tr("Add Marker"), this);
    addMarkerAction_->setObjectName(QStringLiteral("actionAddMarker"));
    connect(addMarkerAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) {
            timelineDock_->addMarkerAt(timelineDock_->playhead(), QString());
        }
    });
    registerAction(addMarkerAction_, "timeline.marker_add", tr("Add Marker"),
                   QKeySequence(Qt::Key_M));

    // Phase 3 item 4: jump between markers in timeline order. Bracket keys are
    // the common NLE convention and are not used by any other action here.
    nextMarkerAction_ = new QAction(tr("Next Marker"), this);
    nextMarkerAction_->setObjectName(QStringLiteral("actionNextMarker"));
    connect(nextMarkerAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->gotoNextMarker();
    });
    registerAction(nextMarkerAction_, "timeline.marker_next",
                   tr("Next Marker"),
                   QKeySequence(Qt::Key_BracketRight));

    previousMarkerAction_ = new QAction(tr("Previous Marker"), this);
    previousMarkerAction_->setObjectName(
        QStringLiteral("actionPreviousMarker"));
    connect(previousMarkerAction_, &QAction::triggered, this, [this] {
        if (timelineDock_) timelineDock_->gotoPreviousMarker();
    });
    registerAction(previousMarkerAction_, "timeline.marker_previous",
                   tr("Previous Marker"),
                   QKeySequence(Qt::Key_BracketLeft));

    // Ctrl+Tab / Ctrl+Shift+Tab cycle the open nested-sequence tabs. The
    // handlers are guarded so a focused text editor keeps printable shortcuts
    // (see timelineTabShortcutAllowed).
    nextTimelineTabAction_ = new QAction(tr("Next Timeline Tab"), this);
    nextTimelineTabAction_->setObjectName(
        QStringLiteral("actionNextTimelineTab"));
    connect(nextTimelineTabAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_ || !timelineTabShortcutAllowed()) return;
        timelineDock_->cycleTab(1);
    });
    registerAction(nextTimelineTabAction_, "timeline.next_tab",
                   tr("Next Timeline Tab"),
                   QKeySequence(Qt::CTRL | Qt::Key_Tab));

    previousTimelineTabAction_ =
        new QAction(tr("Previous Timeline Tab"), this);
    previousTimelineTabAction_->setObjectName(
        QStringLiteral("actionPreviousTimelineTab"));
    connect(previousTimelineTabAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_ || !timelineTabShortcutAllowed()) return;
        timelineDock_->cycleTab(-1);
    });
    registerAction(previousTimelineTabAction_, "timeline.previous_tab",
                   tr("Previous Timeline Tab"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab));

    showMarkerCommentsAction_ =
        new QAction(tr("Show Marker Comments"), this);
    showMarkerCommentsAction_->setObjectName(
        QStringLiteral("actionShowMarkerComments"));
    showMarkerCommentsAction_->setCheckable(true);
    showMarkerCommentsAction_->setChecked(true);
    connect(showMarkerCommentsAction_, &QAction::toggled, this,
            [this](bool on) {
                if (!timelineDock_) return;
                TimelineState state = timelineDock_->timelineState();
                state.showMarkerComments = on;
                timelineDock_->setTimelineState(state);
            });
    registerAction(showMarkerCommentsAction_, "timeline.show_marker_comments",
                   tr("Show Marker Comments"), QKeySequence());

    // Phase 3 item 5: Kdenlive-style position unit toggle. The ruler and the
    // toolbar readout switch together through one TimelineState field.
    showFramesAction_ = new QAction(tr("Show Positions in Frames"), this);
    showFramesAction_->setObjectName(QStringLiteral("actionShowFrames"));
    showFramesAction_->setCheckable(true);
    showFramesAction_->setChecked(false);
    connect(showFramesAction_, &QAction::toggled, this, [this](bool on) {
        if (!timelineDock_) return;
        TimelineState state = timelineDock_->timelineState();
        state.showFrames = on;
        timelineDock_->setTimelineState(state);
    });
    registerAction(showFramesAction_, "timeline.show_frames",
                   tr("Show Positions in Frames"), QKeySequence());

    // Three-point editing. Zone in/out already own plain I/O, so the source
    // marks use Alt+I/Alt+O; insert/overwrite use the NLE-standard , and .
    // keys.
    sourceMarkInAction_ = new QAction(tr("Source Mark In"), this);
    sourceMarkInAction_->setObjectName(QStringLiteral("actionSourceMarkIn"));
    connect(sourceMarkInAction_, &QAction::triggered, this, [this] {
        if (sourceMonitorPanel_) sourceMonitorPanel_->markInHere();
    });
    registerAction(sourceMarkInAction_, "source.mark_in",
                   tr("Source Mark In"),
                   QKeySequence(Qt::ALT | Qt::Key_I));

    sourceMarkOutAction_ = new QAction(tr("Source Mark Out"), this);
    sourceMarkOutAction_->setObjectName(QStringLiteral("actionSourceMarkOut"));
    connect(sourceMarkOutAction_, &QAction::triggered, this, [this] {
        if (sourceMonitorPanel_) sourceMonitorPanel_->markOutHere();
    });
    registerAction(sourceMarkOutAction_, "source.mark_out",
                   tr("Source Mark Out"),
                   QKeySequence(Qt::ALT | Qt::Key_O));

    sourceInsertAction_ = new QAction(tr("Insert Source"), this);
    sourceInsertAction_->setObjectName(QStringLiteral("actionSourceInsert"));
    connect(sourceInsertAction_, &QAction::triggered, this, [this] {
        if (sourceMonitorPanel_) sourceMonitorPanel_->insertEdit();
    });
    registerAction(sourceInsertAction_, "source.insert",
                   tr("Insert Source Range"),
                   QKeySequence(Qt::Key_Comma));

    sourceOverwriteAction_ = new QAction(tr("Overwrite Source"), this);
    sourceOverwriteAction_->setObjectName(
        QStringLiteral("actionSourceOverwrite"));
    connect(sourceOverwriteAction_, &QAction::triggered, this, [this] {
        if (sourceMonitorPanel_) sourceMonitorPanel_->overwriteEdit();
    });
    registerAction(sourceOverwriteAction_, "source.overwrite",
                   tr("Overwrite Source Range"),
                   QKeySequence(Qt::Key_Period));

    sourceInsertAtZoneAction_ =
        new QAction(tr("Insert Source at Zone"), this);
    sourceInsertAtZoneAction_->setObjectName(
        QStringLiteral("actionSourceInsertAtZone"));
    connect(sourceInsertAtZoneAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_ || !sourceMonitorPanel_) return;
        timelineDock_->insertFromSourceAtZone(
            sourceMonitorPanel_->mediaId(),
            sourceMonitorPanel_->markIn(),
            sourceMonitorPanel_->markOut());
    });
    registerAction(sourceInsertAtZoneAction_, "source.insert_at_zone",
                   tr("Insert Source at Zone"), QKeySequence());

    sourceOverwriteAtZoneAction_ =
        new QAction(tr("Overwrite Source at Zone"), this);
    sourceOverwriteAtZoneAction_->setObjectName(
        QStringLiteral("actionSourceOverwriteAtZone"));
    connect(sourceOverwriteAtZoneAction_, &QAction::triggered, this, [this] {
        if (!timelineDock_ || !sourceMonitorPanel_) return;
        timelineDock_->overwriteFromSourceAtZone(
            sourceMonitorPanel_->mediaId(),
            sourceMonitorPanel_->markIn(),
            sourceMonitorPanel_->markOut());
    });
    registerAction(sourceOverwriteAtZoneAction_, "source.overwrite_at_zone",
                   tr("Overwrite Source at Zone"), QKeySequence());

    compareQualityAction_ = new QAction(tr("Compare Quality..."), this);
    compareQualityAction_->setObjectName(QStringLiteral("actionCompareQuality"));
    connect(compareQualityAction_, &QAction::triggered, this,
            &MainWindow::compareQuality);
    registerAction(compareQualityAction_, "tools.compare_quality",
                   tr("Compare Quality..."), QKeySequence());

    pitchCompensationAction_ = new QAction(tr("Pitch Compensation"), this);
    pitchCompensationAction_->setObjectName(
        QStringLiteral("actionPitchCompensation"));
    pitchCompensationAction_->setCheckable(true);
    pitchCompensationAction_->setToolTip(
        tr("Preserve pitch when clips play faster or slower (off by default)"));
    connect(pitchCompensationAction_, &QAction::toggled, this, [this](bool on) {
        if (!controller_ || !controller_->isOpen()) return;
        controller_->setPitchCompensation(on);
    });
    registerAction(pitchCompensationAction_, "tools.pitch_compensation",
                   tr("Pitch Compensation"), QKeySequence());

    pitchQualityFastAction_ = new QAction(tr("Fast (64-point FFT)"), this);
    pitchQualityFastAction_->setObjectName(
        QStringLiteral("actionPitchQualityFast"));
    pitchQualityFastAction_->setCheckable(true);
    connect(pitchQualityFastAction_, &QAction::triggered, this, [this] {
        if (!controller_ || !controller_->isOpen()) return;
        controller_->setPitchCompensationQuality(bl::PitchQuality::Fast);
    });
    registerAction(pitchQualityFastAction_, "tools.pitch_quality_fast",
                   tr("Fast (64-point FFT)"), QKeySequence());

    pitchQualityQualityAction_ = new QAction(tr("Quality (256-point FFT)"),
                                             this);
    pitchQualityQualityAction_->setObjectName(
        QStringLiteral("actionPitchQualityQuality"));
    pitchQualityQualityAction_->setCheckable(true);
    connect(pitchQualityQualityAction_, &QAction::triggered, this, [this] {
        if (!controller_ || !controller_->isOpen()) return;
        controller_->setPitchCompensationQuality(bl::PitchQuality::Quality);
    });
    registerAction(pitchQualityQualityAction_, "tools.pitch_quality_quality",
                   tr("Quality (256-point FFT)"), QKeySequence());

    fullScreenPreviewAction_ = new QAction(tr("Full Screen Preview"), this);
    fullScreenPreviewAction_->setObjectName(
        QStringLiteral("actionFullScreenPreview"));
    fullScreenPreviewAction_->setCheckable(true);
    connect(fullScreenPreviewAction_, &QAction::triggered, this,
            &MainWindow::toggleFullScreenPreview);
    registerAction(fullScreenPreviewAction_, "view.fullscreen_preview",
                   tr("Full Screen Preview"),
                   QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));

    darkThemeAction_ = new QAction(tr("Dark Theme"), this);
    darkThemeAction_->setCheckable(true);
    lightThemeAction_ = new QAction(tr("Light Theme"), this);
    lightThemeAction_->setCheckable(true);
    connect(darkThemeAction_, &QAction::triggered, this, [this] { applyTheme(Theme::Dark); });
    connect(lightThemeAction_, &QAction::triggered, this, [this] { applyTheme(Theme::Light); });
    registerAction(darkThemeAction_, "theme.dark", tr("Dark Theme"),
                   QKeySequence());
    registerAction(lightThemeAction_, "theme.light", tr("Light Theme"),
                   QKeySequence());

    const std::vector<std::pair<QDockWidget*, std::pair<QString, QKeySequence>>> docks = {
        {mediaBin, {"view.toggle.media_bin", QKeySequence(Qt::CTRL | Qt::Key_1)}},
        {preview, {"view.toggle.preview", QKeySequence(Qt::CTRL | Qt::Key_2)}},
        {sourceMonitor,
         {"view.toggle.source_monitor", QKeySequence(Qt::CTRL | Qt::Key_8)}},
        {inspector, {"view.toggle.inspector", QKeySequence(Qt::CTRL | Qt::Key_3)}},
        {mixer, {"view.toggle.mixer", QKeySequence(Qt::CTRL | Qt::Key_4)}},
        {timeline, {"view.toggle.timeline", QKeySequence(Qt::CTRL | Qt::Key_5)}},
        {scopes, {"view.toggle.scopes", QKeySequence(Qt::CTRL | Qt::Key_6)}},
        {undoHistoryPanel_,
         {"view.toggle.undo_history", QKeySequence(Qt::CTRL | Qt::Key_7)}},
    };
    for (const auto& [dock, spec] : docks) {
        QAction* toggle = dock->toggleViewAction();
        const QString& id = spec.first;
        const QKeySequence& sequence = spec.second;
        registerAction(toggle, id, dock->windowTitle(), sequence);
    }

    applyActionsFromRegistry();
}

void MainWindow::applyActionsFromRegistry() {
    actionRegistry_.loadOverrides(*settings_, QStringLiteral("shortcuts"));
}

void MainWindow::buildMenuAndToolbar() {
    auto* fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(actionRegistry_.action("file.new"));
    fileMenu->addAction(newFromTemplateAction_);
    fileMenu->addAction(actionRegistry_.action("file.open"));
    fileMenu->addAction(actionRegistry_.action("file.save"));
    fileMenu->addAction(actionRegistry_.action("file.save_as"));
    fileMenu->addSeparator();
    fileMenu->addAction(importSubtitlesAction_);
    fileMenu->addAction(autoGenerateSubtitlesAction_);
    fileMenu->addAction(titleEditorAction_);
    fileMenu->addSeparator();
    fileMenu->addAction(exportAction_);
    fileMenu->addAction(batchExportAction_);
    fileMenu->addSeparator();
    fileMenu->addAction(actionRegistry_.action("file.quit"));

    auto* editMenu = menuBar()->addMenu(tr("&Edit"));
    editMenu->addAction(undoAction_);
    editMenu->addAction(redoAction_);
    editMenu->addSeparator();
    editMenu->addAction(cutAction_);
    editMenu->addAction(copyAction_);
    editMenu->addAction(pasteAction_);
    editMenu->addSeparator();
    editMenu->addAction(playPauseAction_);
    editMenu->addAction(loopPlaybackAction_);

    auto* viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(mediaBin->toggleViewAction());
    viewMenu->addAction(preview->toggleViewAction());
    viewMenu->addAction(inspector->toggleViewAction());
    viewMenu->addAction(mixer->toggleViewAction());
    viewMenu->addAction(timeline->toggleViewAction());
    viewMenu->addAction(scopes->toggleViewAction());
    viewMenu->addAction(undoHistoryPanel_->toggleViewAction());
    viewMenu->addSeparator();
    viewMenu->addAction(fitTimelineAction_);
    viewMenu->addAction(centerPlayheadAction_);
    viewMenu->addAction(showClipLabelsAction_);
    viewMenu->addAction(showMarkerCommentsAction_);
    viewMenu->addAction(showFramesAction_);
    viewMenu->addAction(collapseAllTracksAction_);
    viewMenu->addAction(expandAllTracksAction_);
    viewMenu->addAction(fullScreenPreviewAction_);
    viewMenu->addSeparator();
    viewMenu->addAction(darkThemeAction_);
    viewMenu->addAction(lightThemeAction_);

    auto* timelineMenu = menuBar()->addMenu(tr("&Timeline"));
    timelineMenu->addAction(nextTimelineTabAction_);
    timelineMenu->addAction(previousTimelineTabAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(cutAction_);
    timelineMenu->addAction(copyAction_);
    timelineMenu->addAction(pasteAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(addMarkerAction_);
    timelineMenu->addAction(nextMarkerAction_);
    timelineMenu->addAction(previousMarkerAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(zoneInAction_);
    timelineMenu->addAction(zoneOutAction_);
    timelineMenu->addAction(clearZoneAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(liftZoneAction_);
    timelineMenu->addAction(extractZoneAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(sourceInsertAtZoneAction_);
    timelineMenu->addAction(sourceOverwriteAtZoneAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(removeSpaceAction_);
    timelineMenu->addAction(removeAllSpacesAction_);
    timelineMenu->addAction(removeAllSpacesSequenceAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(rippleTrimInAction_);
    timelineMenu->addAction(rippleTrimOutAction_);
    timelineMenu->addAction(setClipDurationAction_);
    timelineMenu->addAction(expandClipAction_);
    timelineMenu->addSeparator();
    timelineMenu->addAction(loopPlaybackAction_);
    timelineMenu->addSeparator();
    auto* preRenderZoneAction = new QAction(tr("Pre-render Timeline Zone"), this);
    connect(preRenderZoneAction, &QAction::triggered, this, [this]() {
        if (!timelineDock_ || !timelineDock_->hasZone() || !previewPanel_) {
            statusBar()->showMessage(tr("Set a timeline zone first"), 4000);
            return;
        }
        const int n = previewPanel_->preRenderRange(timelineDock_->zoneIn(),
                                                    timelineDock_->zoneOut());
        statusBar()->showMessage(
            tr("Pre-rendered %1 frame(s) into the preview cache").arg(n), 4000);
    });
    timelineMenu->addAction(preRenderZoneAction);
    auto* preRenderSeqAction = new QAction(tr("Pre-render Entire Sequence"), this);
    connect(preRenderSeqAction, &QAction::triggered, this, [this]() {
        if (!timelineDock_ || !previewPanel_) return;
        const bl::Time dur = previewPanel_->transport().duration();
        const int n = previewPanel_->preRenderRange(bl::Time{}, dur);
        statusBar()->showMessage(
            tr("Pre-rendered %1 frame(s) into the preview cache").arg(n), 4000);
    });
    timelineMenu->addAction(preRenderSeqAction);

    auto* toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(compareQualityAction_);
    toolsMenu->addSeparator();
    toolsMenu->addAction(pitchCompensationAction_);
    auto* pitchQualityMenu =
        toolsMenu->addMenu(tr("Pitch Compensation Quality"));
    auto* pitchQualityGroup = new QActionGroup(this);
    pitchQualityGroup->setExclusive(true);
    pitchQualityGroup->addAction(pitchQualityFastAction_);
    pitchQualityGroup->addAction(pitchQualityQualityAction_);
    pitchQualityMenu->addAction(pitchQualityFastAction_);
    pitchQualityMenu->addAction(pitchQualityQualityAction_);
    toolsMenu->addSeparator();
    auto* preferencesAction = new QAction(tr("Preferences..."), this);
    connect(preferencesAction, &QAction::triggered, this,
            &MainWindow::showPreferencesDialog);
    toolsMenu->addAction(preferencesAction);

    auto* helpMenu = menuBar()->addMenu(tr("&Help"));
    auto* shortcutsAction = new QAction(tr("Keyboard Shortcuts..."), this);
    connect(shortcutsAction, &QAction::triggered, this,
            &MainWindow::showShortcutsDialog);
    helpMenu->addAction(shortcutsAction);

    auto* toolbar = addToolBar(tr("Main"));
    toolbar->setObjectName(QStringLiteral("MainToolBar"));
    toolbar->setMovable(false);
    toolbar->addAction(actionRegistry_.action("file.new"));
    toolbar->addAction(actionRegistry_.action("file.open"));
    toolbar->addAction(actionRegistry_.action("file.save"));
    toolbar->addAction(actionRegistry_.action("file.save_as"));
    toolbar->addAction(exportAction_);
    toolbar->addSeparator();
    toolbar->addAction(undoAction_);
    toolbar->addAction(redoAction_);
    toolbar->addAction(playPauseAction_);
    toolbar->addAction(loopPlaybackAction_);

    undoAction_->setEnabled(false);
    redoAction_->setEnabled(false);
}

void MainWindow::showShortcutsDialog() {
    ShortcutsDialog dialog(actionRegistry_, *settings_, this);
    dialog.exec();
}

void MainWindow::showPreferencesDialog() {
    PreferencesDialog dialog(*settings_, this);
    if (dialog.exec() != QDialog::Accepted) return;

    // Preferences are persisted by the dialog; reload them into the live
    // generator. The worker count is fixed for the lifetime of the manager.
    loadProxyConfig();
    if (proxyGenerator_) {
        proxyGenerator_->setConfig(proxyConfig_);
    }
    updateProxyStatusLabel();
    syncProxyJobs();
}

void MainWindow::compareQuality() {
    QualityMetricsDialog dialog(this);
    connect(&dialog, &QualityMetricsDialog::compareRequested, this,
            [this, &dialog](const QString& reference, const QString& test,
                            int maxFrames) {
                ExportPluginSet plugins;
                MediaDecodeSource::Spec spec;
                if (previewPanel_) {
                    spec.pluginDirs = previewPanel_->pluginDirs();
                }
                if (auto loaded = plugins.load(spec); !loaded.ok()) {
                    dialog.showError(
                        tr("could not load codec plugins: %1")
                            .arg(QString::fromStdString(loaded.message())));
                    return;
                }
                QApplication::setOverrideCursor(Qt::WaitCursor);
                auto report = bl::compareVideo(reference.toStdString(),
                                               test.toStdString(),
                                               plugins.registry, maxFrames);
                QApplication::restoreOverrideCursor();
                if (!report.ok()) {
                    dialog.showError(QString::fromStdString(report.message()));
                    return;
                }
                dialog.showReport(report.value());
            });
    dialog.exec();
}

void MainWindow::toggleFullScreenPreview() {
    if (!previewPanel_ || !preview) {
        return;
    }

    if (fullScreenPreviewWindow_) {
        // Exiting: reclaim the single panel into its dock.
        previewPanel_ =
            static_cast<PreviewPanel*>(fullScreenPreviewWindow_->takePreview());
        preview->setWidget(previewPanel_);
        previewPanel_->show();

        QObject::disconnect(fullScreenPreviewWindow_, nullptr, this, nullptr);
        fullScreenPreviewWindow_->hide();
        fullScreenPreviewWindow_->deleteLater();
        fullScreenPreviewWindow_ = nullptr;

        if (fullScreenPreviewAction_) {
            fullScreenPreviewAction_->setChecked(false);
        }
        statusBar()->showMessage(tr("Preview docked."), 3000);
        return;
    }

    // Entering: pick the monitor to fill. With a single screen (the offscreen
    // test platform included) this is dialog-free.
    QScreen* target = QGuiApplication::primaryScreen();
    const QList<QScreen*> screens = QGuiApplication::screens();
    if (screens.size() > 1) {
        QStringList names;
        names.reserve(screens.size());
        for (QScreen* screen : screens) {
            names << screen->name();
        }
        // Default to the first non-primary monitor when there is one.
        int defaultIndex = 0;
        for (int i = 0; i < screens.size(); ++i) {
            if (screens[i] != QGuiApplication::primaryScreen()) {
                defaultIndex = i;
                break;
            }
        }
        bool ok = false;
        const QString chosen = QInputDialog::getItem(
            this, tr("Full Screen Preview"),
            tr("Show the preview on monitor:"), names, defaultIndex, false, &ok);
        if (!ok || chosen.isEmpty()) {
            if (fullScreenPreviewAction_) {
                fullScreenPreviewAction_->setChecked(false);
            }
            return;
        }
        const int index = names.indexOf(chosen);
        if (index >= 0) {
            target = screens[index];
        }
    }

    fullScreenPreviewWindow_ = new FullScreenPreviewWindow(this);
    // Detach the one existing panel from the dock; no second preview pipeline
    // is created (transport, engine and scopes tap all move with it).
    preview->setWidget(nullptr);
    fullScreenPreviewWindow_->setPreview(previewPanel_);
    if (target) {
        fullScreenPreviewWindow_->setScreen(target);
    }
    fullScreenPreviewWindow_->showFullScreen();
    // The window loses focus to the panel's transport buttons; keep Escape a
    // window-level trigger by giving the window itself focus.
    fullScreenPreviewWindow_->setFocus();

    connect(fullScreenPreviewWindow_,
            &FullScreenPreviewWindow::closeRequested, this, [this] {
                if (fullScreenPreviewWindow_) {
                    toggleFullScreenPreview();
                }
            });

    if (fullScreenPreviewAction_) {
        fullScreenPreviewAction_->setChecked(true);
    }
    statusBar()->showMessage(
        tr("Full-screen preview on %1. Press Escape to return.")
            .arg(target ? target->name() : QString()),
        5000);
}

void MainWindow::addTitleClip() {
    if (!controller_ || !timelineDock_) {
        return;
    }

    const bl::Sequence& seq = timelineDock_->sequence();
    const int width = seq.settings.width;
    const int height = seq.settings.height;

    TitleEditorDialog dialog(this);
    dialog.setCanvasSize(width, height);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const bl::TitleSpec spec = dialog.spec();
    const QString path = newTitleFilePath();
    if (!saveTitlePng(spec, width, height, path)) {
        QMessageBox::warning(this, tr("Add Title"),
                             tr("Could not write the title image to %1")
                                 .arg(path));
        return;
    }

    QString name = firstLineOfTitle(spec);
    if (name.isEmpty()) {
        name = tr("Title");
    }

    if (!controller_->addTitleToMediaBin(path, name, nlohmann::json(spec))) {
        QMessageBox::warning(this, tr("Add Title"),
                             tr("Could not add the title to the project."));
        return;
    }
    const std::string id = controller_->mediaIdForPath(path);
    if (id.empty()) {
        return;
    }

    const bl::Duration duration = bl::Duration::fromSeconds(
        dialog.durationSeconds(), bl::Rational{1'000'000, 1});
    timelineDock_->addMediaToTimeline(id, duration);
    statusBar()->showMessage(tr("Added title: %1").arg(name), 3000);
}

void MainWindow::editTitleClip(const std::string& mediaId) {
    if (!controller_ || !timelineDock_) {
        return;
    }
    const nlohmann::json stored = controller_->titleSpecFor(mediaId);
    if (stored.is_null()) {
        return;  // not a title
    }

    bl::TitleSpec spec;
    try {
        spec = stored.get<bl::TitleSpec>();
    } catch (const std::exception&) {
        statusBar()->showMessage(
            tr("Could not read the stored title design."), 4000);
        return;
    }

    const bl::Sequence& seq = timelineDock_->sequence();
    const int width = seq.settings.width;
    const int height = seq.settings.height;

    TitleEditorDialog dialog(this);
    dialog.setCanvasSize(width, height);
    dialog.setSpec(spec);
    // The timeline owns the clip length; the Duration control would only
    // mislead here, so it is hidden in edit mode.
    dialog.setDurationVisible(false);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    QString name = firstLineOfTitle(dialog.spec());
    if (name.isEmpty()) {
        name = tr("Title");
    }
    if (!applyTitleEdit(mediaId, dialog.spec(), width, height, name)) {
        QMessageBox::warning(this, tr("Edit Title"),
                             tr("Could not update the title image."));
    }
}

bool MainWindow::applyTitleEdit(const std::string& mediaId,
                                const bl::TitleSpec& spec, int canvasWidth,
                                int canvasHeight, const QString& displayName) {
    if (!controller_) {
        return false;
    }
    if (!controller_->updateTitle(mediaId, spec, canvasWidth, canvasHeight,
                                  displayName)) {
        return false;  // caller reports it (kept modal-free for tests)
    }
    statusBar()->showMessage(tr("Updated title: %1").arg(displayName), 3000);
    return true;
}

void MainWindow::newFromTemplate() {
    if (!controller_ || !timelineDock_) {
        return;
    }
    if (!confirmClose()) {
        return;
    }

    const std::vector<ProjectTemplate> templates = discoverTemplates();
    TemplatePickerDialog dialog(this, templates);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const std::string templateId = dialog.selectedTemplateId();
    if (templateId.empty()) {
        return;
    }

    // Resolve from the local copy: this survives even if the registry is
    // rebuilt while the dialog is up, and carries the seed titles.
    const ProjectTemplate* tmpl = nullptr;
    for (const ProjectTemplate& candidate : templates) {
        if (candidate.id == templateId) {
            tmpl = &candidate;
            break;
        }
    }

    const QString defaultName =
        tmpl ? QString::fromStdString(tmpl->name) : untitledTitle();
    const QString name = QInputDialog::getText(this, tr("New from Template"),
                                               tr("Project name:"),
                                               QLineEdit::Normal, defaultName);
    if (name.isEmpty()) {
        return;
    }

    if (!controller_->newProjectFromTemplate(templateId, name)) {
        QMessageBox::warning(
            this, tr("New from Template"),
            tr("Could not create a project from the selected template."));
        return;
    }

    if (tmpl) {
        addTemplateTitles(*tmpl);
    }
}

void MainWindow::addTemplateTitles(const bl::ProjectTemplate& tmpl) {
    if (!controller_ || !timelineDock_) {
        return;
    }
    const bl::Sequence& seq = timelineDock_->sequence();
    const int width = seq.settings.width;
    const int height = seq.settings.height;

    int added = 0;
    for (const TemplateTitle& title : tmpl.titles) {
        QString name = QString::fromStdString(title.name);
        if (name.isEmpty()) {
            name = firstLineOfTitle(title.spec);
        }
        if (name.isEmpty()) {
            name = tr("Title");
        }

        const QString path = newTitleFilePath();
        if (!saveTitlePng(title.spec, width, height, path)) {
            statusBar()->showMessage(
                tr("Skipped template title \"%1\": could not render it.")
                    .arg(name),
                4000);
            continue;
        }
        if (!controller_->addTitleToMediaBin(path, name,
                                             nlohmann::json(title.spec))) {
            statusBar()->showMessage(
                tr("Skipped template title \"%1\": could not add it.")
                    .arg(name),
                4000);
            continue;
        }
        const std::string id = controller_->mediaIdForPath(path);
        if (id.empty()) {
            continue;
        }
        timelineDock_->addMediaToTimeline(id, title.duration);
        ++added;
    }

    if (added > 0) {
        statusBar()->showMessage(
            tr("Created from template \"%1\" with %2 title(s).")
                .arg(QString::fromStdString(tmpl.name))
                .arg(added),
            3000);
    }
}

void MainWindow::startBatchExport() {
    BatchExportDialog::AppContext context;
    context.snapshotOf = [this] { return controller_->timeline().snapshot(); };
    context.mediaBinOf = [this] { return controller_->mediaBin(); };
    context.pluginSpecOf = [this] {
        bl::MediaDecodeSource::Spec spec;
        spec.pluginDirs = previewPanel_->pluginDirs();
        return spec;
    };
    context.nestedSequencesOf = [this] { return controller_->nestedSequences(); };
    context.settingsOf = [this] { return controller_->project().settings; };
    context.exportBusy = [this] { return exportBusy(); };
    context.queuePath =
        QString::fromStdString(defaultExportQueuePath());

    BatchExportDialog dialog(context, this);
    dialog.setJobs(loadExportQueue(context.queuePath.toStdString()));
    dialog.exec();
}

bool MainWindow::exportBusy() const {
    return exportBusy_;
}

void MainWindow::ensureExportWorker() {
    if (exportWorker_) {
        return;
    }
    exportThread_ = new QThread(this);
    exportThread_->setObjectName(QStringLiteral("ExportThread"));
    exportWorker_ = new ExportWorker();
    exportWorker_->moveToThread(exportThread_);
    exportThread_->start();
}

void MainWindow::startExport() {
    if (exportBusy()) {
        statusBar()->showMessage(tr("An export is already running."), 3000);
        return;
    }

    if (controller_->mediaBin().empty()) {
        QMessageBox::information(this, tr("Export"),
                                 tr("Add media to the media bin first."));
        return;
    }
    if (controller_->timeline().sequence().videoTracks.empty()) {
        QMessageBox::information(this, tr("Export"),
                                 tr("The timeline has no video tracks yet."));
        return;
    }

    ExportDialog dialog(this);
    dialog.setSequenceDefaults(
        controller_->timeline().sequence().settings);
    if (timelineDock_) {
        dialog.setZone(timelineDock_->hasZone(), timelineDock_->zoneIn(),
                       timelineDock_->zoneOut());
        bl::Time clipIn{};
        bl::Time clipOut{};
        if (timelineDock_->selectedClipRange(clipIn, clipOut)) {
            dialog.setClipRange(true, clipIn, clipOut);
        } else {
            dialog.setClipRange(false, bl::Time{}, bl::Time{});
        }
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    ensureExportWorker();
    exportBusy_ = true;
    exportAction_->setEnabled(false);

    ExportWorker::Request request{
        dialog.settings(),
        controller_->timeline().snapshot(),
        controller_->mediaBin(),
        previewPanel_->pluginDirs(),
        controller_->nestedSequences(),
        controller_->project().settings.pitchCompensation,
        controller_->project().settings.pitchCompensationQuality};

    auto* progress = new ExportProgressDialog(this);
    progress->attach(exportWorker_);
    QObject::connect(exportWorker_, &ExportWorker::finished, this,
                     [this, progress](bool ok, const QString&) {
                         exportBusy_ = false;
                         exportAction_->setEnabled(true);
                         statusBar()->showMessage(
                             ok ? tr("Export complete.")
                                : tr("Export stopped."),
                             5000);
                         progress->deleteLater();
                     });

    QMetaObject::invokeMethod(exportWorker_, "run", Qt::QueuedConnection,
                              Q_ARG(ExportWorker::Request, request));
    progress->exec();
}

void MainWindow::connectController() {
    connect(controller_, &ProjectController::projectChanged, this, &MainWindow::updateTitle);
    connect(controller_, &ProjectController::projectChanged, this,
            &MainWindow::syncPitchCompensationActions);
    connect(controller_, &ProjectController::undoChanged, this,
            &MainWindow::syncPitchCompensationActions);
    connect(controller_, &ProjectController::projectChanged, this, &MainWindow::syncMeterAnalysis);
    connect(controller_, &ProjectController::projectChanged, this, &MainWindow::syncThumbnailJobs);
    // New imports (and finished proxy jobs) can make more media eligible.
    connect(controller_, &ProjectController::projectChanged, this, &MainWindow::syncProxyJobs);
    // Restore the persisted tab set once a project is first available, or when
    // a different project file is adopted. Ordinary edits/renames keep the
    // current tabs untouched.
    connect(controller_, &ProjectController::projectChanged, this, [this] {
        const bool open = controller_->isOpen();
        const QString path = controller_->filePath();
        const bool projectChanged =
            open && (!hadOpenProject_ || path != lastProjectPath_);
        hadOpenProject_ = open;
        lastProjectPath_ = path;
        if (projectChanged) restoreSequenceTabs();
    });
    connect(controller_, &ProjectController::dirtyChanged, this, &MainWindow::updateTitle);
    connect(controller_, &ProjectController::undoChanged, this, [this] {
        undoAction_->setEnabled(controller_->canUndo());
        redoAction_->setEnabled(controller_->canRedo());
    });
    connect(controller_, &ProjectController::statusMessage,
            this, [this](const QString& message) { statusBar()->showMessage(message, 3000); });
    syncPitchCompensationActions();
}

void MainWindow::syncPitchCompensationActions() {
    if (!pitchCompensationAction_) return;
    const bool open = controller_ && controller_->isOpen();
    const bool enabled =
        open && controller_->project().settings.pitchCompensation;
    const bl::PitchQuality quality =
        controller_ ? controller_->project().settings.pitchCompensationQuality
                    : bl::PitchQuality::Fast;

    {
        const QSignalBlocker block(pitchCompensationAction_);
        pitchCompensationAction_->setEnabled(open);
        pitchCompensationAction_->setChecked(enabled);
    }
    if (pitchQualityFastAction_) {
        const QSignalBlocker block(pitchQualityFastAction_);
        pitchQualityFastAction_->setEnabled(open);
        pitchQualityFastAction_->setChecked(quality == bl::PitchQuality::Fast);
    }
    if (pitchQualityQualityAction_) {
        const QSignalBlocker block(pitchQualityQualityAction_);
        pitchQualityQualityAction_->setEnabled(open);
        pitchQualityQualityAction_->setChecked(
            quality == bl::PitchQuality::Quality);
    }
}

void MainWindow::updateTitle() {
    QString title = controller_->projectName();
    if (title.isEmpty()) {
        title = untitledTitle();
    }
    if (controller_->dirty()) {
        title += QStringLiteral(" *");
    }
    title += QStringLiteral(" — Bucharest Lite");
    setWindowTitle(title);
}

void MainWindow::toggleTheme() {
    applyTheme(theme_ == Theme::Dark ? Theme::Light : Theme::Dark);
}

void MainWindow::syncLoopRangeFromTimeline() {
    if (!previewPanel_) return;
    const bool loopEnabled =
        loopPlaybackAction_ && loopPlaybackAction_->isChecked();
    previewPanel_->setLoop(loopEnabled);
    if (!loopEnabled || !timelineDock_ || !timelineDock_->hasZone()) {
        previewPanel_->clearLoopRange();
        return;
    }
    previewPanel_->setLoopRange(timelineDock_->zoneIn(),
                                timelineDock_->zoneOut());
}

void MainWindow::applyTheme(Theme theme) {
    theme_ = theme;
    if (darkThemeAction_) {
        darkThemeAction_->setChecked(theme == Theme::Dark);
    }
    if (lightThemeAction_) {
        lightThemeAction_->setChecked(theme == Theme::Light);
    }
    qApp->setStyleSheet(themeStylesheet(theme));
}

void MainWindow::persistLayout() {
    Q_ASSERT(settings_);
    settings_->setValue(kGeometryKey, saveGeometry());
    settings_->setValue(kStateKey, saveState());
    settings_->setValue(kThemeKey, themeKey(theme_));
    if (timelineDock_) {
        settings_->setValue(kLaneOrderKey,
                            static_cast<int>(timelineDock_->laneOrder()));
        const TimelineState& state = timelineDock_->timelineState();
        settings_->setValue(kEditModeKey, static_cast<int>(state.editMode));
        settings_->setValue(kInsertModeKey, state.insertMode);
        settings_->setValue(kRippleKey, state.ripple);
        settings_->setValue(kSnapKey, state.snap);
        settings_->setValue(kShowClipLabelsKey, state.showClipLabels);
        settings_->setValue(kShowMarkerCommentsKey, state.showMarkerComments);
        settings_->setValue(kShowFramesKey, state.showFrames);
        settings_->setValue(kVerticalZoomKey, state.verticalZoom);
        settings_->setValue(QStringLiteral("timeline/activeTrack"),
                            timelineDock_->activeTrack());
    }
    if (loopPlaybackAction_) {
        settings_->setValue(QStringLiteral("timeline/loopPlayback"),
                            loopPlaybackAction_->isChecked());
    }
    persistSequenceTabs();
    actionRegistry_.saveOverrides(*settings_, QStringLiteral("shortcuts"));
}

void MainWindow::persistSequenceTabs() {
    if (!settings_ || !timelineDock_) return;
    settings_->setValue(kSequencesProjectKey, controller_->filePath());
    settings_->setValue(kOpenSequencesKey, timelineDock_->openSequenceIds());
    settings_->setValue(kActiveSequenceKey,
                        QString::fromStdString(
                            timelineDock_->activeSequenceId()));
}

void MainWindow::restoreSequenceTabs() {
    if (!settings_ || !timelineDock_) return;
    // Tabs belong to a project's nested-sequence store; there is nothing to
    // restore before a project exists.
    if (!controller_->isOpen()) return;
    // Nested-sequence ids ("0", "1", …) are only unique inside one project, so
    // never carry a tab set over to a different project file.
    const QString savedPath =
        settings_->value(kSequencesProjectKey).toString();
    if (savedPath.isEmpty() || savedPath != controller_->filePath()) return;
    const QStringList open =
        settings_->value(kOpenSequencesKey).toStringList();
    const QString active =
        settings_->value(kActiveSequenceKey).toString();
    timelineDock_->restoreSequences(open, active);
}

bool MainWindow::timelineTabShortcutAllowed() const {
    // A focused text editor owns typing, including Ctrl+Tab-like combinations;
    // never hijack it. The shortcuts are window-scoped, so they are active
    // whenever this window has focus (matching the rest of the action set).
    const QWidget* focus = QApplication::focusWidget();
    if (!focus) return true;
    if (qobject_cast<const QLineEdit*>(focus) ||
        qobject_cast<const QTextEdit*>(focus) ||
        qobject_cast<const QPlainTextEdit*>(focus) ||
        qobject_cast<const QAbstractSpinBox*>(focus)) {
        return false;
    }
    return true;
}

void MainWindow::maybeRestoreLayout() {
    Q_ASSERT(settings_);
    const QByteArray geometry = settings_->value(kGeometryKey).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
    // Only restore a saved dock arrangement if it was written by this layout
    // generation; otherwise keep the new built-in default (see kLayoutVersion).
    const int savedLayoutVersion = settings_->value(kLayoutVersionKey, 0).toInt();
    if (savedLayoutVersion >= kLayoutVersion) {
        const QByteArray state = settings_->value(kStateKey).toByteArray();
        if (!state.isEmpty()) {
            restoreState(state);
        }
    }
    settings_->setValue(kLayoutVersionKey, kLayoutVersion);
    const QString theme = settings_->value(kThemeKey).toString();
    applyTheme(theme == QStringLiteral("light") ? Theme::Light : Theme::Dark);

    // Restore the track layout (Kdenlive parity); clamp against a stale file.
    if (timelineDock_) {
        const int laneOrder = settings_->value(kLaneOrderKey, 0).toInt();
        timelineDock_->setLaneOrder(static_cast<timeline_geometry::LaneOrder>(
            std::clamp(laneOrder, 0, 2)));

        // Named distinctly from the saved-window `state` above: MSVC's /W4
        // /WX treats the shadowing C4456 as an error (GCC does not warn).
        TimelineState timelineState = timelineDock_->timelineState();
        timelineState.editMode = static_cast<TimelineState::EditMode>(
            std::clamp(settings_->value(kEditModeKey, 0).toInt(), 0,
                       static_cast<int>(TimelineState::EditMode::Slide)));
        timelineState.insertMode = settings_->value(kInsertModeKey, false).toBool();
        timelineState.ripple = settings_->value(kRippleKey, false).toBool();
        timelineState.snap = settings_->value(kSnapKey, true).toBool();
        timelineState.autoSplitAv = settings_->value("timeline/autoSplitAv", true).toBool();
        timelineState.useProxies = settings_->value("timeline/useProxies", false).toBool();
        timelineState.centerPlayhead =
            settings_->value("timeline/centerPlayhead", false).toBool();
        timelineState.showClipLabels =
            settings_->value(kShowClipLabelsKey, true).toBool();
        timelineState.showMarkerComments =
            settings_->value(kShowMarkerCommentsKey, true).toBool();
        timelineState.showFrames =
            settings_->value(kShowFramesKey, false).toBool();
        timelineState.verticalZoom = std::clamp(
            settings_->value(kVerticalZoomKey, 1.0).toDouble(), 0.5, 4.0);
        timelineDock_->setTimelineState(timelineState);
        if (centerPlayheadAction_) {
            centerPlayheadAction_->setChecked(timelineState.centerPlayhead);
        }
        if (showClipLabelsAction_) {
            const QSignalBlocker blocker(showClipLabelsAction_);
            showClipLabelsAction_->setChecked(timelineState.showClipLabels);
        }
        if (showMarkerCommentsAction_) {
            const QSignalBlocker blocker(showMarkerCommentsAction_);
            showMarkerCommentsAction_->setChecked(
                timelineState.showMarkerComments);
        }
        if (showFramesAction_) {
            const QSignalBlocker blocker(showFramesAction_);
            showFramesAction_->setChecked(timelineState.showFrames);
        }
        const int activeTrack =
            settings_->value(QStringLiteral("timeline/activeTrack"), 0).toInt();
        timelineDock_->setActiveTrack(activeTrack);
    }

    if (loopPlaybackAction_) {
        const bool loop = settings_->value(
            QStringLiteral("timeline/loopPlayback"), false).toBool();
        loopPlaybackAction_->setChecked(loop);
    }
    // A window starts without a project, so this is normally a no-op; the
    // projectChanged hook in connectController retries once a project exists.
    lastProjectPath_ = controller_->filePath();
    hadOpenProject_ = controller_->isOpen();
    restoreSequenceTabs();
    syncLoopRangeFromTimeline();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (confirmClose()) {
        persistLayout();
        event->accept();
    } else {
        event->ignore();
    }
}

bool MainWindow::confirmClose() {
    // Flush the latest state to the autosave ring before any discard prompt,
    // so a crash while closing still leaves recoverable work behind.
    autosaveManager_->maybeAutosave();
    if (!promptOnClose_ || !controller_->dirty()) {
        return true;
    }
    const QMessageBox::StandardButton choice = QMessageBox::question(
        this, tr("Unsaved changes"),
        tr("The project has unsaved changes. Save them before closing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    switch (choice) {
    case QMessageBox::Save:
        return doSave();
    case QMessageBox::Discard:
        return true;
    default:
        return false;
    }
}

bool MainWindow::doSave() {
    if (controller_->filePath().isEmpty()) {
        return doSaveAs();
    }
    if (timelineDock_) {
        controller_->setClipProxyOverrides(timelineDock_->clipProxyOverridesToJson());
    }
    return controller_->save().ok();
}

bool MainWindow::doSaveAs() {
    const QString path =
        QFileDialog::getSaveFileName(this, tr("Save Project"), QString(),
                                     tr("Bucharest Projects (*.blproj);;All Files (*)"));
    if (path.isEmpty()) {
        return false;
    }
    if (timelineDock_) {
        controller_->setClipProxyOverrides(timelineDock_->clipProxyOverridesToJson());
    }
    return controller_->saveAs(path).ok();
}

void MainWindow::setAutosaveRoot(const QString& root) {
    autosaveManager_->setAutosaveRoot(root);
}

void MainWindow::setRecoveryDecider(std::function<bool()> decider) {
    recoveryDecider_ = std::move(decider);
}

bool MainWindow::maybePromptRecovery() {
    const QString autosave = autosaveManager_->autosaveNewerThanMain();
    if (autosave.isEmpty()) {
        return false;
    }

    bool restore = false;
    if (recoveryDecider_) {
        restore = recoveryDecider_();
    } else {
        const QMessageBox::StandardButton choice = QMessageBox::question(
            this, tr("Recover unsaved changes"),
            tr("An autosave of this project is newer than the last saved "
               "version. Restore the autosaved changes?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        restore = choice == QMessageBox::Yes;
    }
    if (!restore) {
        return false;
    }

    const auto result = controller_->restoreFromAutosave(
        autosave, controller_->filePath());
    if (!result.ok()) {
        statusBar()->showMessage(
            tr("Recovery failed: %1").arg(QString::fromStdString(result.message())),
            8000);
        return false;
    }
    // Restore clip proxy overrides if available
    if (timelineDock_ && controller_->project().extensions.contains("clipProxyOverrides")) {
        timelineDock_->restoreClipProxyOverridesFromJson(controller_->project().extensions["clipProxyOverrides"]);
    }
    return true;
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == this && event->type() == QEvent::WindowDeactivate) {
        autosaveManager_->maybeAutosave();
    }
    return QMainWindow::eventFilter(watched, event);
}

int MainWindow::dockCount() const {
    return findChildren<QDockWidget*>().size();
}

QDockWidget* MainWindow::dock(const QString& title) const {
    const auto docks = findChildren<QDockWidget*>();
    for (QDockWidget* d : docks) {
        if (d->windowTitle() == title) {
            return d;
        }
    }
    return nullptr;
}

} // namespace bl::ui