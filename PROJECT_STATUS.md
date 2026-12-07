# Bucharest Lite — Project Status

## Phase 0: Planning
- [x] Architecture spec complete (`docs/architecture/ARCHITECTURE.md` v1.0.0)
- [x] Approved by L Hustla (2026-08-25) — **Gate 1 passed**
- [x] Open questions answered (ARCHITECTURE.md §18, decisions D1–D3)
- [x] Deviations §19 accepted

## Phase 1: Backend
- [x] CORE-1: project skeleton, logger, Result/Err, time library + unit tests (27/27 green)
- [x] CORE-2: plugin ABI header (bl_plugins v1), platform layer, PluginLoader, CodecRegistry + fixtures (44/44 green)
- [x] CORE-3: built-in passthrough plugin (video+audio, ABI v2, registerBuiltins) + docs (51/51 green)
- [x] Thread-safety retrofit: CodecRegistry shared_mutex, race-free plugin statics, TSAN preset + stress tests (55/55 green incl. linux-tsan)
- [x] CORE-4: thread-safe UndoStack + command infrastructure (ICommand/CommandBase/FunctionCommand; merge-on-push, macros, memory limit) — 71/71 green incl. linux-tsan
- [x] CORE-5: JobManager (priority queue, cooperative cancel, events) + MediaSource probe + Demuxer (FFmpeg 8) — 90/90 green incl. linux-tsan
- [x] CORE-6: ProjectRepository (JSON schema v1, atomic saves, relative media paths, migrator framework) + AutosaveRing (10-slot, recovery detection) — 106/106 green incl. linux-tsan; bl_core complete
- [x] TL-1: Timeline domain model (Sequence, Track, Clip, Marker, SpeedRemap, EffectInstance, TimelineSnapshot, Timeline) + JSON round-trip — 140/140 green incl. linux-tsan; bl_timeline module complete
- [x] TL-2: Timeline editing operations (trimLeft/Right, rippleDelete, rippleTrimLeft/Right) + speed-aware source math + splitClip fix — 163/163 green incl. linux-tsan
- [x] DecoderBridge (plugin decode adaptation) — 8/8 green incl. linux-tsan
- [x] bl_render (CPU compositor: FrameCache, Compositor, EffectRegistry, built-in effects) — 19/19 green incl. linux-tsan
- [x] bl_audio (AudioEngine, TrackStrip mixer, Mixer, IDeviceOutput/NullDeviceOutput) — 12/12 green incl. linux-tsan
- Test count: 308 total (debug + linux-tsan)
- [x] TL-4: 3-point editing (Track insertClip split-and-push / overwriteClip remnant-aware / appendClip + makeThreePointClip source-range→timeline mapping) — 190/190 green incl. linux-tsan
- [x] TL-5: speed/time retiming (setClipSpeed source-preserving retime + ripple, retimedTimelineDuration rational math, effectiveDuration semantics clarified) — 203/203 green incl. linux-tsan
- [x] TL-6: keyframeable properties (KeyframeTrack/Set, Hold/Linear/Bezier-smoothstep evaluate, 7 channels, clip-relative times, fragment rebase across split/insert/overwrite) — 225/225 green incl. linux-tsan
- [x] TL-7: clip transitions (edge-metadata model: TransitionSpec kinds, duration, alignment, params; addTransition validates adjacency+bounds; pruneInvalidTransitions sweep on all mutators; split/insert/overwrite/ripple/speed all prune gracefully) — 252/252 green incl. linux-tsan
- [x] TL-8: subtitle track data model (SubtitleStyle struct; subtitleText + subtitleStyle on Clip; setSubtitleText/getSubtitleText/setSubtitleStyle/getSubtitleStyle on Track; Sequence/Timeline wrappers) — 269/269 green incl. linux-tsan
- [x] TL-9: Kdenlive-parity timeline foundations, phase 1 (model + controller only — **zero visible UI change**) — (a) `Clip` stream flags `hasVideo`/`hasAudio`/`enabled` with additive JSON keys (`j.value` defaults keep legacy projects loading as both-streams-and-enabled, `operator==` now distinguishes them); consumers gated where clips are read: compositor skips disabled/audio-only clips and clips on hidden tracks (a revealed top clip falls through to the one below), mixdown/meterLevelsAt/EDL exporter skip `!enabled || !hasAudio`, while duration scans (export plan, preview totals) stay ungated so totals never jump when clips are muted. (b) `Track` gains `hidden`/`setHidden` (JSON default false) and `setClipEnabled`. (c) `Sequence` gains clip **groups** (member `groups` + `"groups"` JSON key; `containsClip`/`groupMembers`/`formGroup` merges overlaps, canonical no-change refusal, dead ids filtered on read and pruned on track removal), marker find/set/remove-by-position mutators, and `insert/remove/moveTrack` ops (`removeTrack` refuses `"Cannot remove the last video track"` before the has-clips check and prunes orphaned groups). (d) `TimelineEditController`: every layout mutator runs through `ensureEditable` (locked → `"Track is locked"` via `lastError`; grouping/markers/track-structure edits deliberately **not** gated; zone ops skip locked tracks) and all refusals surface through `lastError`/`success`; ~14 new mutators — `setClipEnabled`, `slipClip` (source-bounds validated), `rollTrim` (validated seam move across both neighbours, rollback on partial failure), `groupClips`/`ungroupClips`, `splitAudioVideo` (halves linked through a group), marker add/edit/remove, `insert/remove/moveTrack`, `liftZone`/`extractZone`; `snapToNearest` now considers marker positions and its clip-edge/marker loops — dead code before, the rounded-frame early return always won — were rewritten as nearest-target-within-threshold with frame rounding as fallback. (e) `timeline_geometry::LaneOrder` {Split, Mixed, MixedReverse} with `lanePermutation`/`laneForFlat`/`flatForLane`/`laneTop`; Split is byte-identical to the legacy layout, so the UI phases can adopt it without a visual delta. 39 new tests (model JSON/behaviour, compositor + meter/mixdown gating, controller lock/refusal/slip/roll/groups/splitAV/markers/tracks/zones/snap, lane round-trip) — **657/657 green** (debug + release); linux-tsan 652/657 with only the pre-existing `MainWindow`-destructor/`ExportSettings` races failing (files P1 does not touch — baseline unchanged)
- [x] bl_timeline (timeline domain model, clips, tracks, sequences, keyframes, transitions, subtitles)
- [x] Render backend implemented (bl_render — CPU compositor)
- [x] Audio engine implemented (bl_audio)
- [x] Codec plugins implemented (h264, vp9, av1, theora, mpeg4, aac, flac, vorbis, opus) — 9 dlopen FFmpeg-backed MODULEs, best-effort decoder init for extradata-driven codecs (theora/vorbis/opus), granule-aligned audio encode feed (EAGAIN-tolerant, tail-on-flush), lossless FLAC round-trip; av1 via libdav1d; staged into <build>/plugins/{video,audio}; tests `CodecPlugins/*` + `CodecPluginTest.*` — 321/321 green incl. linux-tsan; dev guide: `docs/developer-guide.md`
- Test count: 321 total (debug + linux-tsan) — after codec plugins
- Test count: 333 total (debug + linux-tsan) — after UI-1 (12 new UI tests)

## Phase 2: Frontend
- [x] UI-1: Qt6 GUI skeleton — `bl_ui` module + `bl_lite` app entry; `ProjectController` (new/open/save-as via ProjectRepository, timeline JSON in `project.extensions["timeline"]`, undoable rename & media-bin mutations); dockable `MainWindow` (Media Bin, Preview, Inspector, Mixer, Timeline docks; action bar; dark/light theme; QSettings layout+geometry+theme persistence; dirty title `*`); placeholder panels for UI-2..UI-7; offscreen QPA coverage `MainWindow.*` + `ProjectController.*` — 333/333 green incl. linux-tsan (12 new UI tests)
- [x] UI-2: Timeline panel — `TimelineEditController` (Qt-free, undoable move/trim/split/remove + group-move with track-kind agnostic drops, snap, ripple vs non-ripple semantics, every edit a single `FunctionCommand`); QGraphicsView timeline (`timeline_items`: ruler w/ tick marks + timecode, playhead, snap indicator, markers, lane, clip items w/ 6px trim zones + transition hatch + subtitle badge; `timeline_panel`: `TimelineView` with click/Ctrl-toggle!marquee/A-select, drag move, trim preview+commit, Shift+trim ripple, Ctrl+wheel zoom clamp 0.25–64 px/frame, ruler scrub, Delete=non-ripple / Backspace=ripple / S=split-at-playhead; `TrackHeader` fixed-width lane titles synced to vertical scrollbar; snap checkbox, zoom controls); MainWindow wiring (Timeline no longer a placeholder — MainWindow placeholder count 5→4); offscreen QPA coverage `TimelineEditController.*` (13) + `TimelinePanel.*` (12) — 358/358 green incl. linux-tsan (25 new UI tests; tsan preset runs with `ignore_interceptors_accesses=1` to filter Qt6/offscreen internal allocator false positives)
- Test count: 358 total (debug + linux-tsan) — after UI-2 (25 new UI tests)
- [x] UI-3: Preview panel — `transport_controller` (Qt-free play/pause/stop, tick-by-wall-clock, ±1-frame step, rate; `TransportControllerTest.*` — 13 tests); CPU preview pipeline `preview_engine` (`FrameCache` keyed by mediaItem/frame/size, `MediaDecodeSource` lazily opening `Demuxer`+EXTRA-data codec awareness + `CodecRegistry` fallback lookup by `caps.ff_decoder`, divergence-aware decode loops with mid-loop `DecoderBridge::flush`; `PreviewEngineTest.*` — 7 tests incl. real theora fixture through full pipeline, repeat-request cache hits, reopen-on-demand); `preview_panel` (`PreviewSurface` paints BGRA→`QImage::Format_RGB32` letterboxed on black; transport bar ▶/⏸/■/⏮/⏭ + timecode label, 33ms `PreciseTimer` tick, engine rebuilt on project/sequence-settings change; `playheadChanged` synced BOTH ways with TimelinePanel — equality no-op prevents recursion; `timelineChanged` → refresh); MainWindow wiring + Preview dock is real (placeholder count 6→5); fixed demuxer PTS conversion (AVRational `time_base` → ticks-per-second `Time` rate was inverted `num/den`, folding every frame to time 0 → identical frames; now `Rational::make(time_base.den, time_base.num)`) and NaN-safe fps probe fallback on zero/unknown rates; offscreen QPA coverage `PreviewPanelTest.*` (5) incl. scrub-loop finite-coupling and play-until-duration — 382/382 green (debug + release), 358/358 incl. linux-tsan (UI tests excluded from tsan preset)
- [x] UI-4: Media Bin panel — `MediaBinPanel` replaces the placeholder (placeholder count 5→4): `QListWidget` of media rows keyed by media-bin id, Add... (`QFileDialog` multi-select) + Remove button/activated-key, case-insensitive live name filter (`mediaBinFilter`); every mutation goes through the existing undoable `ProjectController::addToMediaBin`/`removeFromMediaBin` and the panel reloads on `projectChanged`, so add/remove/undo/redo/open/new all reflect; Qt-widget-free `media_bin_detail::matchesFilter` helper for plain unit tests; MainWindow wiring `new MediaBinPanel(controller_, this)`; offscreen QPA coverage `MediaBinPanel.*` (9) — 389/389 green (debug + release); drag-to-timeline shipped in UI-10
- [x] UI-5: Inspector panel — model: clip-property mutators on `Track`/`Sequence`/`Timeline` (setClipName/ColorLabel/SourceRange/Gain/Pan, add/remove/reorderClipEffect, setEffectEnabled/Params, all with audio+video wrappers) tested in tests/unit (6 `ClipInspectorMutators.*`); `ClipEditController` Qt-free successor to `TimelineEditController` (flat-index track addressing, validate-then-push-single-`FunctionCommand`, effect remove/reorder preserves stack position, set/remove keyframe with old-value undo; `ClipEditControllerTest.*` in tests/ui — 19 tests); `InspectorPanel` replaces the placeholder (placeholder count 4→3, Mixer only): stacked "Select a single clip" ↔ editor pages, name (undoable), source/timeline readouts, speed rate + reverse display, gain (dB)/pan for audio tracks, 8 color-label buttons, list-based keyframes (channel combo + time/value/interp table with undoable Add/Remove/value edits), effect stack (add blur.box, remove, Up/Down reorder, enable toggle, params JSON editor); single-clip editing only — 0/2+ selected shows placeholder; MainWindow wiring `TimelinePanel::selectionChanged → InspectorPanel::showSelection`; offscreen QPA coverage `InspectorPanel.*` (10) + MainWindow placeholder assertion — 424/424 green (debug + release), 358 core + 37 UI green incl. linux-tsan (UI suite runs via preset with `ignore_interceptors_accesses=1`; timeline-panel tsan races are Qt6-internal `QArrayData::reallocateUnaligned` filtered by the preset env)
- [x] UI-6: Export + Batch UI — `ExportSettings`/`ExportPlan`/`ExportRunner` (container/codec scoping: **MP4 + WebM only**; mkv dropped — matroska header write `AVERROR_INVALIDDATA` because plugin encoder buffers carry no SPS/PPS extradata), `ExportWorker` thread object + ExportDialog (`File → Export…` Ctrl+E, output path + format combo + estimate, worker thread, inline progress/cancel), BatchExportDialog (`Export jobs…`: table of queued jobs persisted to `export_queue.json` in `AppLocalDataLocation`, Add/Remove/Run/Cancel, sequential worker, auto-chain only `Pending` jobs so a `Failed` job stays queued for manual retry), MainWindow wiring (thread teardown in destructor, `PreviewPanel::pluginDirs()` for decode plugin dirs); user-guide reconciliation (MP4/WebM only, no audio mixdown, whole-timeline only, v1 limitations incl. mkv extradata rationale); offscreen coverage `ExportSettings.*`/`ExportRunner.*`/`ExportUi.*`/`ExportBatch.*` incl. a real mp4+webm 2-job batch E2E — 111/111 UI (15 suites) green in debug + release; stale MUX-side `fprintf` debug reverted
- [x] UI-7: Mixer panel — model: track-level `gain`/`pan` on `Track` (+ M/S/lock already present) and master `masterGain`/`masterPan` on `SequenceSettings`, both serialized with backward-compatible defaults (`src/timeline/track.cpp`, `src/timeline/sequence.cpp`; `operator==` updated); `MixerController` rewritten from dead code on the `ClipEditController` pattern (flat-index addressing, validate-then-push-single-`FunctionCommand`, track gain/pan/mute/solo/lock + master gain/pan; 7 tests); `MixerPanel` replaces the placeholder (one strip per audio track — fader 0–1.5 + dB readout, pan −1…1, M/S toggles, empty-state; rebuilds on `projectChanged`/`undoChanged`), `MasterFaderPanel` becomes the functional master strip (fader + dB + pan bound to `SequenceSettings` via `MixerController`, TODO resolved); `src/ui/CMakeLists.txt` adds `mixer_controller.cpp` + `master_fader_panel.cpp`; MainWindow Mixer dock = MixerPanel + MasterFaderPanel; live meters deferred (no audio pipeline to tap) — dB readouts only; offscreen coverage `MixerController.*` (7) + `MixerPanel.*`/`MasterFaderPanel.*` (8) + strengthened MainWindow assembly assertion — 462/462 green (debug + release: 336 core + 126 UI)

## Phase 3: Export
- [x] Export pipeline implemented (bl_export)

## Phase 4: Testing & Documentation
- [x] Core tests: 308/308 green (debug + linux-tsan) ✅
- [x] UI tests: 424/424 green (debug + release + linux-tsan) ✅
- [x] Export unit tests: Conditional on BL_BUILD_EXPORT; nlohmann/json dependency required
- [x] Test verification complete: 424/424 core+UI tests passing; Windows/MSVC release build green 424/424 (CTest) on VM 10.42.0.207 (MSVC cl 14.44 + Qt 6.8.3 + Gyan FFmpeg 9.0.2 shared)
- [x] Current suites green: 336 core + 126 UI = 462/462 (linux-debug + linux-release) — after UI-6 + UI-7
- [x] UI-8: Autosave + keyboard shortcuts — dirty tracking is now derived from the undo index (`savedIndex_` vs `undoStack_.index()`, recomputed via `setStateCallback` on push/undo/redo/macro-end/clear), so every edit kind (clip/mixer/…) — not just rename/media-bin — drives the title `*`, close prompt and autosave; `ProjectRepository::toJson` feeds `AutosaveManager` (60s timer + on window focus-loss, dirty-only, keyed by project name into a rolling 10-slot `AutosaveRing` under `userDataRoot()`); on open/new a newer-than-saved snapshot prompts to restore (`restoreFromAutosave` adopts against the original project dir, later `save()` rewrites the real file); `ActionRegistry` centralizes remappable shortcuts (Ctrl+Shift+E batch export, Ctrl+1..5 panel toggles, Space playback, undo/redo, quit) persisted to QSettings `shortcuts` group with an inline-capture Keyboard Shortcuts dialog in the Help menu; `paths.hpp` moved to the public include tree — 486/486 green (debug + release + Windows/msvc 14.44: 338 core + 148 UI; recovery tie-break added for NTFS lazy timestamps)
- [x] UI-9: Video effects — effect catalog + slider params — `EffectRegistry` gains `catalog()` (sorted ids) and `IEffect` gains `displayName()`/`paramSpecs()` (`ParamSpec` = key/label/min/max/default; Color Correction = brightness/contrast/gamma −1..1/0..3/0.1..5, Box Blur = radius 0..20); the Inspector's Add… menu lists all built-ins and adds identity defaults via `makeDefaultParams`; the raw JSON params line is replaced by `ParamSlider` rows (label + integer-scaled slider + readout, one undoable command per release gesture, mixer-fader pattern) with a JSON-line fallback for spec-less effects (greyscale/transform_2d); builtins register on first use of the singleton so the shipped app catalogs them (previously only unit tests populated the registry); orphaned `src/ui/panels/color/` scratch absorbed/deleted — 496/496 green (debug + release + Windows/msvc 14.44: 344 core + 152 UI)
- [x] UI-10: Media bin → timeline drag-and-drop — `MediaBinList` drag source carries each row's media-bin id under `application/x-bucharest-media` (`dragData()` public for offscreen assertions); `TimelineView` accepts the mimetype, probes the source once per drag (`MediaSource::probe` → duration + stream kinds), routes video-only to video lanes / audio-only to audio lanes / A/V to either, snaps the drop start (frame grid + edge snapping as in moves), renders a `timelineDropGhost` placement ghost (accent green valid / hidden-red-on-overlap, rejected drops keep the cursor forbidden until a valid spot), and commits a single undoable `Add clip` on drop via the new `TimelineEditController::addClip` mutator (empty-id → `ui:N` generation, `canPlaceAt` validation, redo/undo symmetric; foreign mime ignored explicitly); `MediaBinPanel` now `DragOnly`, `setDragEnabled` on; offscreen coverage `TimelineEditController.addClip*` (4) + `MediaBinPanel.Drag*` (2) + `TimelinePanel.Drop*/DragEnter*` (5, real A/V + WAV fixtures through synthesized enter/move/drop) — 507/507 green (debug + release + Windows/msvc 14.44: 344 core + 163 UI)
- [x] UI-11: Live mixer level meters — per-strip + master L/R peak-dB meters driven by the playhead. `bl_audio` gains `audio_meter_analysis.{hpp,cpp}` (Qt-free `analyzeAudio` decodes the first audio stream through `Demuxer`/`DecoderBridge`/ffmpeg into 60 Hz peak/RMS envelopes; `meterLevelsAt` maps timeline→source per clip, then shapes by clip/track gain/pan, mute/solo and master gain/pan with the same constant-power laws as `TrackStrip`) and `audio_meter_engine.{hpp,cpp}` (JobManager-backed background analysis cache with an event-pump thread decoupling cache bookkeeping from the JobManager mutex). UI: `LevelMeterWidget` (green/amber/red zones, peak-hold cap, paint-driven release); `MixerPanel`/`MasterFaderPanel` take a `SourceMeterResolver`, recompute on `playheadChanged`; `MainWindow` owns the engine, reconciles it against the media bin on `projectChanged` and marshals `onAnalyzed` onto the GUI thread. Unit tests `AudioMeterAnalysisTest.*` (3, real ogg/opus/mp4 fixtures + no-audio rejection) + `AudioMeterQueryTest.*` (6, incl. stereo/mono mapping, speed, mute/solo/master-gain) + `AudioMeterEngineTest.*` (2, background settle + cancel-in-flight); offscreen UI tests `MixerMeters.*`/`MasterFaderPanelMeters.*` (6, deterministic via the widget's `level()` accessor) — **524/524 green** (debug + release: 344 core + 180 UI)
- [x] UI-12: External media drag-and-drop import (`FEATURES.md` wishlist item "drag n drop media import to media library and timeline") — **the feature had never been implemented**: `MediaBinList` was `DragOnly` and `TimelineView` matched only the internal `application/x-bucharest-media`, so dropping files from Nautilus/Explorer did nothing anywhere. Both panels now accept `text/uri-list` through a shared `media_bin_detail::localFilePaths()` helper (local files only; remote URLs and directories filtered). Media bin imports every dropped file through the existing undoable `addToMediaBin`, while deliberately still rejecting the internal mime so `QListWidget` cannot reorder rows on a drop. Timeline imports **and** places: `DropSession` became a vector of `DropCandidate`s, files are probed on drag-enter so ghosts show real durations without importing anything until the drop commits (an abandoned drag leaves no bin entry), and a multi-file drop places in sequence from the drop point, spilling onto the next compatible lane — the first file must fit exactly where dropped, preserving UI-10's reject-rather-than-relocate behaviour. Importing drops run inside one `UndoStack` macro so N imports + N clips are one Ctrl+Z. Two traps found while wiring it: committing emits `projectChanged`/`timelineChanged` → panel rebuild → `cancelActiveGesture()` → `clearDropSession()`, so the session has to be snapshotted and cleared *before* the first push (reading it after asserted on `items.front()`); and multi-item validation must run against a copy of the sequence with each planned clip inserted, or every candidate is checked against the same free space. Offscreen coverage `MediaBinPanel.LocalFilePaths*`/`Drop*`/`DragEnterRejects*` (6) + `TimelinePanel.DropExternal*`/`DropMultiple*`/`DragLeaveCancels*` (6) through synthesized enter/move/drop with real fixtures — **608/608 green** (debug)
- [x] UI-13: Media bin context menu + add-to-timeline without a drag, and silent-drop hardening — two gaps in the DnD surface: `MediaBinPanel` set `Qt::CustomContextMenu` back in UI-4 but never connected `customContextMenuRequested` (right-click did nothing), and `itemActivated` was wired to `removeSelected()`, so double-click/Enter on a row **deleted** it from the project. The panel now owns `showContextMenu()` (row via `itemAt`, right-click promotes the row to the selection, empty area → no menu, `QMenu` parented with `WA_DeleteOnClose`, `popup()` + per-action connects capturing the id rather than the row pointer so a `projectChanged` reload mid-menu cannot dangle) offering **Add to Timeline** / **Remove from Project**, and both the menu's add and double-click emit a new `MediaBinPanel::addToTimelineRequested(id)` consumed by `TimelinePanel::addMediaToTimeline()` in `MainWindow::buildDocks()`. The timeline slot probes → `makeThreePointClip` → picks the first lane whose kind matches (video → V1, audio-only → first audio lane) → appends at that lane's max clip end (empty lane → 0) → `canPlaceAt` → single undoable `addClip`; every refusal (id not in bin, probe failure, no streams, duration ≤ 0, no compatible lane, occupied end) returns false with a `statusMessage`. One Qt subtlety verified against Qt 6 source *and* an offscreen probe: `QAbstractScrollArea::viewportEvent` forwards `QEvent::ContextMenu` to `QFrame::event` **without remapping**, so `customContextMenuRequested` carries *viewport* coordinates — `showContextMenu()` maps them through `viewport()->mapTo()` before `itemAt()` (with a raw-pos fallback for keyboard-triggered menus, which arrive in view coords). Phase-1 hardening of the UI-10/UI-12 drop path: `DropTarget` gained a `reason` filled at every `dropTargetAt()` early-out (ruler/below-lane, no streams, unknown duration, clip-build failure, occupied vs incompatible first item, out of lanes, failed reservation) and `finishDropSession()` reports it instead of the generic "Cannot place clip here"; `reportDropProblem()` shows refusals during drag-move deduplicated against `lastDropReason_`; `startDropSession*` report drag-enter failures (media gone, unreadable file, all-unreadable batch, plus a warning when a partly readable batch still drags); `MediaBinList::startDrag()` paints the row through `itemDelegateForIndex()` into a hot-spot-centred `QDrag` pixmap. Offscreen coverage `MediaBinPanel.ContextMenu*` (3) + `MediaBinPanel.Activation*` (1) + `TimelinePanel.AddMediaToTimeline*` (5) — **617/617 green** (debug + release)
- [x] Editing & Timeline — **Phase 1 complete** (`docs/TODO_EDITING_TIMELINE.md`, commits `eaeec65`, `40429fc`, `1590c6c`, `7073030`, `27a09d8`, `b00eb31` + close commit): loop playback over zone/full sequence (`playback.loop`), remove space / remove all spaces after cursor (track + sequence scope, locked-track aware), ripple trim in/out to playhead, centered playhead during playback (persisted), numeric clip duration dialog with multi-selection macro resize and partial refusals, per-track height resize (single-step drag commit) and collapse/expand + collapse/expand-all with per-track lane geometry; controller/UI tests added for transport loop, gap removal, track height/collapse undo/restore, and selection duration resize. **973/973 tests green** (`linux-release`, 5 GL skipped).
- [x] UI-14: Kdenlive-parity timeline, phase 2 — interactive track headers. The paint-only `TrackHeader` became a container of one `TrackHeaderRow` per lane (kept in vertical scroll sync via the view's scrollbar and re-laid-out on zoom/rebuild): name label, kind-gated lock/hide (video) and lock/mute/solo (audio) `QToolButton`s, a per-row menu button, active-track highlight, inline rename (`QLineEdit`, Enter/Esc, undoable) and drag-to-reorder within a kind. `TimelinePanel` gained the header op surface (`activeTrack`/`setActiveTrack` + `activeTrackChanged`, `setTrackLocked/Muted/Hidden/Soloed`, `renameTrack`, `addTrack`/`insertTrackAt`/`removeTrackAt`/`moveTrackUp`/`moveTrackDown`/`moveTrackTo`, `flatAtGlobalY`); `+V`/`+A` toolbar buttons append empty tracks; the row context menu covers rename/insert/move/lock/hide-mute/solo/delete; clicking a clip or empty lane sets the current track. `MixerController` gained `setTrackHidden`/`setTrackName` (validate-then-push single `FunctionCommand`, mirroring the existing mutators). Every header action is one undo step; refusals surface through `statusMessage` (e.g. deleting the last video track). Offscreen coverage `TimelineTrackHeader.*` (9) + `MixerController.HiddenIsUndoable`/`NameIsUndoable` (2) — 252/252 `bl_ui_tests` green (debug)
- [x] UI-15: Kdenlive-parity timeline, phase 3 — lane order + zoom-to-fit. `TimelinePanel` carries `laneOrder_` (default `Split`) with `laneOrder()`/`setLaneOrder()` + `laneOrderChanged`; `laneRect`, `flatAtY` (now walking visual lane order via `flatForLane`), `TrackHeader::layoutRows` and `rebuildFromModel` are order-aware, while `contentHeight` stays order-independent (per-kind heights). The timeline top bar gained a **Normal / Mixed / Mixed reverse** `QComboBox` (object name `laneOrderCombo`), a logarithmic `QSlider` (1000 steps over `[0.25, 64]` px/frame, mirrored by the +/- buttons and Ctrl+wheel via `setZoom`) and a **Fit** `QToolButton` calling the new `fitZoomToViewport()` (solves content width against the viewport, clamped; the View menu's **Fit Timeline to View** action, `Ctrl+Shift+F`, shares the slot). `timeline_geometry` exports `kContentMargin` (shared with `contentWidth`) so Fit needs no duplicated margin constant. `MainWindow` persists the choice in QSettings under `timeline/laneOrder` — written on every `laneOrderChanged` (crash-safe) and restored (clamped) in `maybeRestoreLayout`. Offscreen coverage `TimelineLaneOrderPanel.*` (3) + `TimelineZoomControls.*` (2) + `MainWindow.laneOrderPersistsAcrossWindows` (1) — 258/258 `bl_ui_tests` green (debug + release)
- [x] UI-16: Kdenlive-parity timeline, phase 4 — toolbar & operation modes. `TimelinePanel` now owns a `TimelineState` value struct (edit mode, insert/overwrite, ripple, snap, lane order) exposed via `timelineState()`/`setTimelineState()` plus per-field helpers (`editMode()`/`setEditMode()`, `insertMode()`/`setInsertMode()`, `rippleEnabled()`/`setRippleEnabled()`, retained `snapEnabled()`) with one `timelineStateChanged` signal. The top bar gained an **edit-mode combo** (`Select/Range/Ripple/Roll/Slip/Spacer`) plus **Insert** and **Ripple** toggle `QToolButton`s. `TimelineView` drives every mode: `Range` drags on the ruler set a panel-level zone (`setZone()`/`clearZone()`/`hasZone()`/`zoneIn()`/`zoneOut()` + a new `ZoneItem` overlay + `zoneChanged()`, feeding Phase 5); `Ripple` drags call `rippleMove`; `Roll` seams call `rollTrim`; `Slip` bodies call `slipClip`; `Spacer` drags call `addSpacer`/`removeSpacer`; Select drags route through `insertMove` when Insert is on (else the overwrite `groupMove`), and the Ripple toggle makes plain Delete ripple (`performDelete`). Four new controller primitives (`insertMove`, `rippleMove`, `addSpacer`, `removeSpacer`) use the atomic snapshot pattern (one `FunctionCommand` per edit). `MainWindow` persists the state under `timeline/editMode`/`timeline/insertMode`/`timeline/ripple`/`timeline/snap` (written on every change, restored clamped in `maybeRestoreLayout`). Offscreen coverage `TimelineEditControllerModes.*` (5) + `TimelineEditState.*` (9) + `MainWindow.editStatePersistsAcrossWindows` (1) — 273/273 `bl_ui_tests` green (debug)
- [x] UI-17: Kdenlive-parity timeline, phase 5 — timeline zone (in/out). `TimelinePanel` gained `setZoneIn()`/`setZoneOut()` (clamped so `in <= out`; the first call opens a zero-length zone at that point) and `liftZone()`/`extractZone()` wrappers over the controller's existing ops (a missing/empty zone or a no-op refuses with a status message), alongside the existing `hasZone()`/`zoneIn()`/`zoneOut()`/`zoneDuration()`/`setZone()`/`clearZone()`. The top bar gained **Set In** / **Set Out** / **Clear Zone** buttons (`zoneInButton`/`zoneOutButton`/`clearZoneButton`, acting at the playhead). The translucent `ZoneItem` band now supports grabbing its in/out edges on the ruler (press within 6 px starts a `ZoneIn`/`ZoneOut` drag; the hover cursor becomes a horizontal resize near either edge in any mode, and a ruler click away from the handles still scrubs rather than clearing). `MainWindow` added a **Timeline** menu: Set Zone In (`I`), Set Zone Out (`O`), Clear Zone (`Shift+Z`), Lift Zone (`Ctrl+Shift+L`), Extract Zone (`Ctrl+Shift+X`). Offscreen coverage `TimelineZone.*` (7) + `MainWindow.zoneActionsDriveTimelineZone` (1) — 281/281 `bl_ui_tests` green (debug)

- [x] UI-18: Kdenlive-parity timeline, phase 6 — A/V linking. Linked selection (Ctrl+click expands to group members); Ctrl+G / Ctrl+Shift+G group/ungroup; linked move/trim/delete as single undo steps via `groupMove`/`trimLinked`/`removeClips`; auto-split on drop (A/V clip → linked video+audio halves, toggleable via toolbar A/V button); link badge drawn on `ClipItem`; `autoSplitAv` persisted through `timelineStateChanged`.

- [x] UI-19: Kdenlive-parity timeline, phase 8 — shortcuts, docs, tests. Timeline actions registered in `ActionRegistry` with remappable key chords; `autoSplitAv` and lane order persisted to QSettings round‑trip; docs updated: `CHANGELOG.md` (Phase 6 + Phase 8 entries), `PROJECT_STATUS.md` (phase entries UI‑18/UI‑19), `FEATURES.md` (Kdenlive timeline line shipped), `KDENLINE_TIMELINE.MD` (phase status blocks + header), `docs/architecture/ARCHITECTURE.md` §5.2, §8.6 deviation entries, `docs/user-guide.md` (track controls, edit modes, zone, linking, context menus), `README.md` feature table; test suites green in `linux-debug` + `linux-release`; `linux-tsan` core/model tests green.
- [x] **v1.10.0 — Linux audio, three-point editing, masks, GPU compositor** — shipped this cycle: **Linux audio output** (`IDeviceOutput` boundary, ALSA sink loaded at runtime via `dlopen` with `BL_AUDIO_DEVICE` and a null fallback, corrected interleaving WinMM sink); **audio playback polish** (one persistent `PlaybackAudioSource` per clip, linear resampling to 48 kHz, channel up/downmix, clip/track gain, pan law, mute/solo, speed/reverse, flush on seek); **Source Monitor and three-point editing** (source in/out marks, `insertClip`/`overwriteClip` with linked A/V in one undo step, `,`/`.`/Alt+I/Alt+O); **rotoscoping masks** (normalised polygons with Catmull-Rom smoothing, feather, opacity, invert, enabled; 4x supersampled rasteriser, Inspector Masks editor, project serialisation, preview+export); **pluggable GPU compositor** (`ICompositorBackend`, CPU default, OpenGL 3.3 offscreen GLSL backend reproducing the CPU blend, `BL_COMPOSITOR=gpu|auto` opt-in, transparent CPU fallback, export stays CPU). **962/962** green (`linux-release`); version bumped to **1.10.0**.
- [x] **v1.9.15 — proxy editing + undo history panel + regression fixes** — shipped this cycle: **Undo History** panel (**View → Undo History…**, `Ctrl+7`) navigating the undo stack via `jumpToIndex`; `UndoStack` gained multi-observer state notifications (`addStateCallback`/`removeStateCallback`, primary `setStateCallback` slot preserved); **proxy editing infrastructure** — global **Use Proxies** toolbar toggle, async low-res `ProxyGenerator` (`JobManager`-backed queue, FFmpeg H.264 half-res + codec-aware args, shell-free `bl::runProcess` spawn, auto-queue ≥ configurable width, status badges + status-bar progress, per-clip overrides persisted in project JSON, cleanup on bin removal, export relinks to full-res originals); regression fixes — timeline lane heights (`heightCustom_`), `EditMode` restore clamp, proxy FFmpeg args. **913/913** green (`linux-release`); version bumped to **1.9.15**.

- [x] API docs complete: Doxygen generation finished
- [x] User guide complete: Export workflow documentation added
- [x] Developer guide complete: Format/codec extensibility docs added

## Phase 5: Documentation & Finalization
- [x] API docs complete
- [x] User guide complete
- [x] Developer guide complete
- [x] Version bump consideration: 0.1.0 → 1.0.0
- [x] Release tag preparation: v1.0.0
- [x] Patch release 1.0.1 — duplicate CMake option fixed, redundant BL_BUILD_EXPORT removed
- [x] Unit tests written: 308/308 core green (debug + linux-tsan), 424/424 UI green (debug + release + linux-tsan)
- [x] Integration tests written: All module integration tests passing
- [x] All tests passing: 308 core + 424 UI tests green across debug/release/TSAN
- [x] Packaging: .deb (rebuilt+verified on current system Ubuntu 26.04.1 LTS: bucharest-lite_1.7.38-1_amd64.deb; shlibdeps-generated Depends; vendored nlohmann/json at third_party/), .rpm (Fedora 44 build+verify: bucharest-lite-1.7.38-1.fc44.x86_64.rpm on VM 10.42.0.238), .flatpak (**built + launch-verified** on org.kde.Platform/Sdk 6.8 via `packaging/linux/build_flatpak.sh` (flatpak-CLI-only, no flatpak-builder), `packaging/flatpak/bucharest-lite-app.flatpak` (11 MiB); the freedesktop SDK ships FFmpeg 7 but the codec plugins target FFmpeg 8 (`avcodec_get_supported_config`, opaque `SwsContext`), so the manifest builds/bundles FFmpeg 8.0.1 with libaom/libopus/libtheora/libvorbis — h264 falls back to FFmpeg's native encoder, VP9 encode omitted (no libvpx); bundle installed from the `.flatpak` and launched offscreen), Windows installer + portable zip: **rebuilt for 1.7.38** on VM 10.42.0.207 (`bucharest-lite-1.7.38-windows-x64-setup.exe` (49 MiB) + `bucharest-lite-1.7.38-windows-x64-portable.zip` (64 MiB), MSVC 19.44 + Qt 6.8.3 + Gyan FFmpeg 9.0.2 shared, **553/553 CTest green**, windeployqt runtime, 9 codec plugins staged, both artifacts uploaded to the v1.7.38 release); the prior 1.0.1 build (silent install/uninstall verified, %APPDATA% preserved on uninstall) remains on the v1.0.1 release. Two MSVC-only shadow warnings surfaced during the 1.7.38 Windows rebuild (C4458 local `mediaBin` in `MainWindow::syncMeterAnalysis`, C4456 inner `fps` in the audio pass) and were fixed by renaming the shadowing locals — the fixes are in the working tree and the regenerated v1.7.38 source tarball
- [x] Repo housekeeping: Group C scratch committed (`LICENSE`, `README.md`, `THIRD_PARTY_NOTICES.md`, `bucharest-lite-app.json`, `debian/`, `rpm/`, `packaging/`); `docs/api/` (generated Doxygen) now gitignored
- [x] Scope decision — **macOS packaging removed/never-supported** (no `.dmg`/`.app` planned; a scope decision, not a gap). Known limitations documented in `docs/user-guide.md`: Matroska export not yet exposed in the export UI (the muxer side landed in P2) and live meters are playhead snapshots rather than a tapped audio-path reading in v1
- [x] Release hygiene: **v1.7.38** GitHub release live (tag pushed, 9 assets incl. .deb/flatpak/fc44 rpms/tarball/**Windows installer + portable zip**) and **v1.0.1** backfilled (tag pushed, 5 assets: .deb/fc44 rpms/Windows exe+zip); Windows 1.7.38 installer + portable zip built and verified on VM 10.42.0.207 (553/553 CTest), source tarball regenerated with the two MSVC shadow fixes.

## Post-1.7.38 hardening
- [x] Docs accuracy pass — corrected verified-vs-planned claims in the current docs: `README.md` (CPU compositor now, GPU *planned*; Features table ✅/planned split; architecture diagram no longer implies OpenGL; platform table rows for rendering/CI/packaging, macOS marked out of scope), `CHANGELOG.md` (v1.0.0 accuracy note), `docs/architecture/ARCHITECTURE.md` §1 Non-goals (GPU/GL, proxy editing, Matroska), and `docs/developer-guide.md` media-bin section
- [x] CI workflow — `.github/workflows/ci.yml` build + test only (packaging stays on the VMs): Linux job (`ubuntu-26.04` **pinned**, not `-latest` — apt FFmpeg 8.0.1 + Qt 6.10 + GCC 15.2, the same toolchain as the dev box; `linux-release` preset, offscreen ctest, plus a `Verify FFmpeg version` guard) and Windows job (`windows-latest` + **MSVC**, Qt 6.8.3 via `jurplel/install-qt-action@v4`, Gyan `ffmpeg-release-full-shared`, `windows-release` preset). Uses the project test presets (`ctest --preset linux-release` / `windows-release`)
  - **The first three CI runs were all red**, so the earlier version of this entry overstated the workflow as validated on runners. Both causes predate the Matroska work and live entirely in the workflow file: (1) the Linux job ran on `ubuntu-latest`, which is **Ubuntu 24.04 whose apt FFmpeg is 6.1**, while the codec plugins target FFmpeg 8 APIs (opaque `SwsContext`, `avcodec_get_supported_config`, `AV_CODEC_CONFIG_*`) — it now pins `ubuntu-26.04` (FFmpeg 8.0.1), which also removes a toolchain split where "green locally" (GCC 15.2/Qt 6.10/FFmpeg 8) and "green in CI" (GCC 13/Qt 6.4/FFmpeg 6.1) meant different things; the guard turns any future FFmpeg regression into one actionable `::error::` line instead of dozens of "unknown type name" failures; (2) the Windows job configured with `generator: Ninja` and no toolchain, and since `windows-latest` ships VS2022 *and* gcc/MSYS2, CMake took whichever compiler was first on PATH — **MinGW GCC** — then linked GCC objects against the MSVC-built Qt and died on `__imp_*` undefined references. It now runs `ilammy/msvc-dev-cmd@v1` so Ninja drives `cl.exe`, mirroring what `packaging/windows/build_installer.ps1` already does via vswhere + `vcvars64.bat`. The `windows-base` preset is deliberately unchanged: Ninja is the build tool and MSVC the compiler, which is what the Windows release is built and verified with. One trap worth recording: the shipped Windows binaries still stage MinGW-w64 **runtime** DLLs such as `libgcc_s_seh-1.dll`, because Gyan's shared FFmpeg is itself compiled with MinGW-w64 — that is a dependency of the FFmpeg DLL, not our toolchain, and stripping it would make the installed app fail at startup rather than at build.
  - **CI then exposed two Windows-only test bugs that had always been passing by luck.** `ProjectRepositoryTest.RoundTripPreservesEverything` and `ProjectController.saveAndOpenRoundTripPreservesDocument` both feed a **root-relative** media path (`/absolutely/elsewhere/broll.mp4`, `/media/clip.mp4`) and asserted it against `fs::absolute(...)`. On Windows a root-relative path is not `is_absolute()`, so `resolveMediaPath` joins it onto the **project dir** and keeps that dir's drive; `fs::absolute` instead resolves against the **process CWD**. The two agree only when the temp dir and the working directory share a drive — true on the release VM (both `C:`), false on the runner (`%TEMP%` on `C:`, checkout on `D:`), where the tests failed `C:` vs `D:`. The product behavior was correct in both places; the expectations were the defect, and now derive from the project dir (which yields the right answer on Windows *and* POSIX, since an absolute right-hand path wins outright). Worth remembering: these two only ever validated the round trip when the build tree and temp dir shared a volume, so a passing Windows run previously proved less than it appeared to.
- **CI also exposed one timing-dependent test.** `PreviewPanelTest.PlayAdvancesUntilDurationThenStops` did a single `QTest::qWait(60)` and then asserted the playhead had advanced, but `onTimerTick` advances by `clock_.restart()`, which returns **0** when the 33 ms timer happens to fire in the same millisecond playback started. On a loaded runner that one zero-elapsed callback can consume the entire wait window, leaving the playhead at 0. It now polls for the advance (the idiom the rest of the same test already uses) instead of assuming a fixed wall-clock window. Verified 40/40 idle and 25/25 with all 32 cores saturated.
- **Making CI actually run then surfaced a latent MSVC-only defect.** The runner's compiler is newer than the release box's: `windows-latest` currently resolves to **VS2026 / cl 14.51** (via `ilammy/msvc-dev-cmd`, which takes the newest VS), whereas the Windows release is verified on cl 14.44. Under `/W4 /WX` the newer cl rejects `colour.setAlphaF(0.72)` in `src/ui/panels/media_bin_panel.cpp` — **C4305 truncation from 'double' to 'float'** — because Qt 6.8 narrowed the `QColor`/`QFont` `*F` setters from `qreal` to `float`. Fixed with an explicit `0.72f`. GCC does not warn without `-Wconversion`, which is why this stayed invisible to the Linux suite *and* to the cl 14.44 release build; only the newer MSVC catches it. Swept all 107 `src/` + `tests/` translation units with GCC `-Wfloat-conversion` (validated against a deliberate reproduction first) and this was the only occurrence.
  - The Linux failure also exposed a real portability wart: `std::floorl` in `src/core/time.cpp` → `std::floor`. The long-double overload returns `long double` and is portable, while `std::floorl` is only admitted to namespace `std` conditionally by libstdc++; verified bit-identical over 3.6M seconds/rate combinations including exact `.5` ties and the `24000/1001`-style rates. (Deliberately not done here: pinning the Gyan FFmpeg download, which stays on the unpinned `ffmpeg-release-full-shared` URL and will drift.)
- [x] Media-bin thumbnails + metadata — new Qt-free `bl_render` pieces: `thumbnail.{hpp,cpp}` (`readThumbnail()` decodes the first video frame through the codec-plugin registry and box-filters it to ≤96px wide; `describeMedia()` formats duration/resolution/codec) and `MediaBinThumbnailEngine` (JobManager-backed async cache mirroring `AudioMeterEngine`, with `onReady` marshalled back to the GUI thread by `MainWindow`); `MediaBinPanel` gains `applyMediaInfo()`, a `MediaBinItemDelegate` (icon + name + dim detail line via new `kMediaBinDetailRole`) and a neutral placeholder icon, leaving `text()` the bare name so filter/drag semantics are unchanged. New tests `MediaThumbnailTest.*` + `MediaBinThumbnailEngineTest.*` (unit) and `MediaBinPanel.*` (offscreen UI) — **567/567 green** (debug + release)

## Matroska support (in progress)
- [x] P0 — MKV import correctness. Audit confirmed `MediaSource::probe()` already copies `AVCodecParameters::extradata` for video/audio/subtitle and `Demuxer::open()` routes through it, so **no production-code change was needed**. Added transmuxed MKV fixtures (`test_video.mkv`, `test_av.mkv` via `ffmpeg -c copy -f matroska` in `tests/CMakeLists.txt`) and regression tests covering: MKV video/audio extradata preserved, container name reported, `Demuxer` info carries extradata, packets + keyframes readable, and first-frame thumbnail decode from an MKV source (proves extradata reaches the h264 decoder). Also added the missing `add_dependencies(bl_core_tests bl_media_fixtures)` so the POST_BUILD fixture copy cannot race the generator — **573/573 green** (debug + release)
- [x] P1 — Encoder extradata plumbing. **Root cause found was not just the missing query**: libx264 only fills `AVCodecContext::extradata` under `AV_CODEC_FLAG_GLOBAL_HEADER`; MP4 export worked before only because `movenc` re-extracts SPS/PPS in-band from the first keyframe, which `matroskaenc` does not do. So: bumped the plugin ABI to **v3** and added a trailing optional `get_extradata` vtable entry (NULL for plugins that do not implement it — passthrough and the test fixtures stay untouched); added `BlCodecConfig::enc_flags` with `BL_ENCFLAG_GLOBAL_HEADER` so the host opts the encoder into publishing parameter sets out-of-band; `ffmpeg_plugin_get_extradata()` captures a private copy after `avcodec_open2` and again after the first received packet, freed in `cleanup()`; all nine FFmpeg codec plugins wired up; `ExportEngine` caches per-stream copies (`videoExtradata()`/`audioExtradata()`, refreshed after each successful packet, cleared in `cleanup()`) and passes them to `Muxer::setVideoExtradata`/`setAudioExtradata`, which attach an `av_mallocz` copy to `AVCodecParameters` before `avformat_write_header`. Verified end to end: MP4 output still carries a correct 46-byte `avc1` configuration record, and a Matroska file written through the same path now has a non-empty `CodecPrivate` (`ExportEngineExtradata.MatroskaTrackCarriesCodecPrivate`). 13 new tests (7 plugin-side, 6 host-side) — **586/586 green** (debug + release); tsan unchanged at its pre-existing 22 failures
- [x] P2 — Matroska muxer support in the export path. **Retired the unwired `MKVMuxer`** (`src/export/mkv_muxer.cpp`, `include/bl_export/mkv_muxer.h`, dropped from the `bl_export` target and from the `ExportEngine::setMKVMuxer` hook) rather than fixing it up: it hardcoded H.264/AAC, had no `CodecPrivate` setters and unconditionally created audio+subtitle streams, so it was a strictly worse duplicate of the generic `Muxer`, which has handled Matroska since P1 by auto-detecting the format from the extension. Instead `Muxer::open()` now picks the soft-text subtitle codec per **resolved output format** rather than string-matching `.mp4`: `MOV_TEXT` for mp4/mov, **`SUBRIP`** (S_TEXT/UTF8) for Matroska, `WEBVTT` for WebM, and no stream for a container with no text codec. MOV_TEXT is MP4-only and `matroskaenc` rejects it outright; SubRip is the right Matroska fit because the authored samples are bare UTF-8 text with no in-band timing, which is exactly what S_TEXT/UTF8 expects. Subtitle time base is millisecond for Matroska/WebM (Matroska's TimecodeScale is 1 ms) so edges stop rounding to whole frames, while MP4 keeps the video time base it always used. Opened the container gate in the same change: `isSupportedContainer()` accepts `mkv` (its comment still cited the pre-P1 "no SPS/PPS extradata" cause, which P1 fixed), and `ExportPlan` audio-codec validation gained a Matroska branch accepting all four offered codecs (WebM's aac rejection is unchanged). **589/589 green** (debug + release). Verified beyond the test suite: a real exported `.mkv` probes as `matroska,webm` with h264 + subrip, its subtitle track decodes back to the authored text with correct 0→2s timing, and its video decodes to all 48 frames — so the `CodecPrivate` the muxer writes is valid to a real decoder, not merely self-consistent
- [x] P3 — MKV option in the export/batch UI
- [x] P4 — Export tests + roundtrip (MP4→MKV, MKV→MKV passthrough, MKV→MP4)
- [x] P5 — Docs: drop the "Matroska deferred" limitation once export lands

## v1 feature completion (timeline parity → import/export polish)
- [x] **Kdenlive-parity timeline, phase 7** — clip/ruler/empty-area/marker context menus; selection clipboard (copy/cut/paste, single undo step, relative offsets preserved); marker UI (add at playhead/click, rename, delete). Actions `timeline.cut/copy/paste/marker_add`. Test counts 697 → 709
- [x] **Export presets + range** — `exportPresets()` (YouTube 1080p/4K, Vimeo, WebM, DVD, Blu-ray, Mobile) applied from the export dialog; **Range** combo *Entire project / Timeline zone / Selected clip* (`setZone` + `setClipRange`, `ExportRange::InOut`/`Clip` → `frameRange`) fed by `TimelinePanel::hasZone`/`selectedClipRange` → 715 → 731
- [x] **Subtitle import (SRT / ASS / WebVTT)** — new Qt-free `bl_timeline/subtitle_import` (`parseSubtitles`/`parseSubtitleFile`/`subtitleFormatForPath`); `TimelineEditController::importSubtitleCues` places cues on a dedicated "Subtitles" video track (one undo step); **File → Import Subtitles…** → 728
- [x] **Image-sequence import** — Qt-free `bl_core/image_sequence` (`detectImageSequence`) expands a dropped frame (`frame_0001.png`) to the whole `name%04d.ext` run; `ProjectController::addToMediaBin` stores one entry under the FFmpeg pattern path and dedupes siblings (image2 demuxer decodes the run) → 740
- [x] **`.cube` LUT import** — Qt-free `bl_render/cube_lut` (`parseCubeLut`/`loadCubeLutFile`/`sampleCubeLut`, 1D + 3D trilinear); registered `lut.cube` effect with a parsed-LUT cache; Inspector **Add → LUT (.cube)** opens a file picker → 755
- [x] **Color Wheels** — registered `color_wheels` effect (per-channel lift/gamma/gain, 9 sliders, identity defaults); `levels_curves` covers curves → 758
- [x] **Title editor (renderer + dialog + timeline integration)** — `TitleSpec` model (`include/bl_timeline/title.hpp`) with font, size, bold/italic, text/outline/background colours, alignment, anchor position, padding, line-spacing, and JSON round-trip; Qt renderer (`title_renderer.{hpp,cpp}`) draws each line with a QPainterPath (outline stroke + fill, antialiased) onto an ARGB32_Premultiplied image scaled by `height/1080`, saving to PNG; `TitleEditorDialog` (font combo, size spin, colour pickers, position sliders, background/outline controls, live preview in a QLabel) returns a spec; `ProjectController::addTitleToMediaBin` stores the media item and title spec JSON under `extensions["titles"][id]` as one undoable `FunctionCommand`; `TimelinePanel::addMediaToTimeline(mediaId, duration)` accepts a `Duration` override for stills (decoder holds last frame, so a 5 s title displays for the full duration); **File → Add Title…** in MainWindow opens the dialog and appends the rendered PNG at playhead → 780
- [x] **Title re-edit (edit-in-place)** — `ProjectController::updateTitle` replaces a title's stored spec and rewrites its still from the spec at the sequence resolution as one undoable `FunctionCommand` (undo re-renders from the old spec, so the PNG stays a pure function of the design; optional bin rename); **Edit Title…** on a title's media-bin row (`MediaBinPanel::editTitleRequested`) and on a title clip's context menu (`TimelinePanel::editTitleRequested`) both open `MainWindow::editTitleClip` pre-filled with the saved design, with `applyTitleEdit` as the dialog-free tail; `TitleEditorDialog::setDurationVisible(false)` hides the creation-only Duration control → 794
- [x] **Timeline waveform display on audio clips** — Qt-free `bl::waveformColumns` (`include/bl_audio/audio_meter_analysis.hpp`) reduces an analyzed `AudioMeterEnvelope` to one normalized amplitude per output column over a source range (max |amplitude| across channels/windows, clamped to `[0,1]`, ranges past the analysis read as silence); `ClipItem::setWaveform` + paint draws the shape inside each audio-bearing clip under the name (video-only clips draw none); `TimelinePanel::setWaveformResolver` / `refreshWaveforms` resolve each clip's envelope and `MainWindow` wires the shared `AudioMeterEngine`'s cache lookup in, repainting clips as background analysis settles (no full rebuild, so an in-progress drag is not cancelled) → 790
- [x] **Video scopes (Scopes dock)** — Qt-free `bl::computeScopes` (`include/bl_render/scopes.hpp`) fills Rec.709 luma + per-channel RGB 256-bin histograms, a `waveformColumns` x 256 luma waveform grid and a 256x256 chroma vectorscope in a single pass, with a `step` subsample so large canvases cost about the same as small ones; `ScopesPanel`/`ScopeView` (`src/ui/panels/scopes_panel.*`) paint the Histogram / Waveform / Vectorscope views behind a mode combo, fed by the new `PreviewPanel::frameRendered(const bl::CompositorResult&)` tap of the composited preview frame and wired into a new **Scopes** dock (Ctrl+6) → 809
- [x] **PSNR / SSIM quality comparison** — Qt-free `bl::compareQuality` (`include/bl_render/quality_metrics.hpp` + `src/render/quality_metrics.cpp`) decodes two files through the existing `Demuxer` + `DecoderBridge` stack, normalizes frames to a common size/pixfmt via `swscale`, and returns per-frame + aggregate PSNR (dB, avg/min/max, capped when MSE = 0) and windowed 8×8 SSIM (standard C1/C2 constants) with explicit frame-count/dimension-mismatch handling; **Tools → Compare Quality…** opens `QualityMetricsDialog` (two file pickers + optional frame limit), which is UI-only and emits a request `MainWindow::compareQuality` services → 823
- [x] **Media bin folders / collections** — media can be organised into user-created folders. `ProjectData` gains a `folders` array + per-item `folderId` (additive JSON keys, schema stays v1 so legacy projects load unchanged at the root); `ProjectController` adds undoable `addFolder`/`renameFolder`/`removeFolder`/`moveMediaToFolder`/`moveFolder` (each one `FunctionCommand`; deleting a folder rehomes its media **and** child folders to the root; cycle/self/missing-parent moves are rejected). The Media Bin dock gains a folder combo (root + "Parent / Child" paths), New/Rename/Delete buttons (rename/delete enabled only for a non-root selection) and a "Move to Folder" context submenu; the name filter is scoped to the selected folder. Follows the existing test style (persistence round-trip + legacy-load, controller undo/redo, offscreen panel combo/create/move/delete) → 841
- [x] **Project templates** — starting a project from a reusable template. Qt-free `bl_timeline/project_template` (`ProjectTemplate` carries sequence settings, an ordered track skeleton, optional seed track effects and optional seed titles; `builtinTemplates`/`findTemplate`/`instantiateTemplate`); four built-ins (`1080p30-standard`, `4k-uhd`, `vertical-9x16` with a Lower Third title, `audio-podcast` with two 48kHz audio tracks + an identity colour correction). `Track` gained a serialised effect chain so a template can seed one. `ProjectController::newProjectFromTemplate` adopts a fresh project with an empty file path and forces it dirty; **File → New from Template…** opens `TemplatePickerDialog`, which lists the built-ins plus any user `*.blproj`/`*.json` in `<userDataRoot>/templates` (parsed with `ProjectRepository`, media dropped), then renders the chosen template's seed titles to stills and appends them. `file.new_from_template` action (no default chord). Follows the existing test style (Qt-free model unit tests, offscreen controller + dialog tests) → 855
- [x] **Transition rendering (shared composition path)** — `Compositor` now evaluates `Clip::transitionOut` toward the next adjacent clip as a first-class op before the per-clip pass: **crossfade**, **dissolve** (the standard alpha crossfade), **fade-through-black** (a crossfade flagged via `throughBlack`/`fade:"through_black"`), **wipe** (`direction` + integer `softness`) and **slide** (`direction`), with **alignment-aware spans** (`Left` outgoing tail, `Center` straddle, `Right` incoming head) and the non-active side held on its first/last frame. Both clips' effect chains run before blending; an incoming disabled/audio-only clip skips the transition so the outgoing clip renders normally. Replaces the old tail-only crossfade and drops the `findNextClip` helper. Preview and export share `Compositor::renderFrame` → 867 (855 + 12)
- [x] **Multi-monitor full-screen preview** — **View → Full Screen Preview** (`Ctrl+Shift+P`, remappable) picks a monitor and detaches the *single* `PreviewPanel` into a frameless top-level `FullScreenPreviewWindow` (`src/ui/widgets/fullscreen_preview_window.*`); Escape or closing the window restores the same panel into its Preview dock (`preview->setWidget(nullptr)` / `takePreview()`), so there is still one preview engine, transport and scopes frame tap rather than a duplicate surface. The screen picker (`QInputDialog::getItem`) is shown only when more than one screen exists and prefers the first non-primary display, keeping the single-screen offscreen path dialog-free. Tests `MainWindow.FullScreenPreviewActionIsRegistered` + `MainWindow.FullScreenPreviewTogglesDetachAndRestore` → 869 (867 + 2)
- [x] **Stream to IP (RTMP / UDP)** — the export target can be a network endpoint instead of a file. `ExportSettings` gained `ExportTarget` + `streamUrl` plus the Qt-free `streamFormatForUrl`/`isStreamUrl` helpers (`rtmp`/`rtmps` → FLV, `udp` → MPEG-TS); `ExportPlan::build` branches on the target, infers the container from the URL and constrains the codecs to H.264 + AAC; `Muxer::open` gained an explicit-format overload (the 2-arg form now delegates to it); `ExportRunner` passes the resolved target + muxer name and only unlinks a partial output for file targets; the export dialog gained a **Target** combo (`exportTarget`) + stream URL row (`exportStreamUrl`) that disables the file row and forces H.264/AAC while streaming. No real-time pacing and no SRT (v1 scope). Tests: `ExportSettings.StreamFormatForUrl`/`IsStreamUrl`, `ExportRunner.StreamPlan*` incl. an end-to-end `StreamsUdpToLocalReceiver` against a local POSIX UDP socket plus `ExplicitFlvFormatOverloadMuxesFlv`, `ExportDialog.StreamTargetForcesH264Aac` → 878 (869 + 9)
- [x] **Dead proxy stub removed** — the non-functional `proxy_generator` (`include/bl_core/proxy/*` + `src/core/proxy/*`) was deleted and dropped from `src/core/CMakeLists.txt`; nothing else referenced it. Proxy editing stays out of v1 scope (ARCHITECTURE §12 marked post-v1)
- [x] **v1 feature completion** — every pending row in `docs/PLAN_V1.md` is resolved. Shipped this cycle: PSNR/SSIM comparison, media-bin folders, project templates, transition rendering, multi-monitor full-screen preview, stream to IP (RTMP/UDP), the dead `proxy_generator` stub removed (proxy editing stays post-v1), and a two-row default workspace layout (Media Bin | Preview | Scopes above a full-width Timeline; Inspector/Mixer start hidden). Verified **879/879** green in `linux-debug` **and** `linux-release`; `linux-tsan` core/model suite 502/502 clean (the UI suite still shows the pre-existing `MainWindow`-destructor × `AudioMeterEngine` and `ExportWorker::Request` races documented in the Phase 1 notes — accepted for v1). Version bumped to **1.9.14**; Windows (MSVC 14.44 + Qt 6.8.3) verified **879/879** on the release VM; macOS remains out of scope.
- [x] **Release hygiene — v1.9.14 (v1 release)** — tag `v1.9.14` pushed and the GitHub release [v1.9.14](https://github.com/wiczajac666/bucharestlite/releases/tag/v1.9.14) published with **9 assets**: `bucharest-lite_1.9.14-1_amd64.deb` + `-dbgsym` ddeb (rebuilt on Ubuntu 26.04.1 and launch-checked offscreen), `bucharest-lite-1.9.14-1.fc44.x86_64.rpm` (+ debuginfo/debugsource) built on VM `10.42.0.238` (Fedora 44 — the spec's duplicated `%changelog` marker and a wrong 1.8.14 weekday were fixed), `bucharest-lite-1.9.14-x86_64.flatpak` (org.kde.Platform/Sdk 6.8 with FFmpeg 8.0.1 bundled; installed and launch-verified), `bucharest-lite-1.9.14-windows-x64-setup.exe` + `-portable.zip` (VM `10.42.0.207`, MSVC 14.44 + Qt 6.8.3) and the source tarball `bucharest-lite-1.9.14.tar.gz` (regenerated from the tagged tree). All artifacts are also mirrored to `/var/www/html/BucharestLite/`. The CI tag job's FileVersion guard was corrected to compare the numeric `FILEVERSION` (the resource's string field is 3-part `1.9.14`, the numeric is `1.9.14.0`), which would otherwise have failed every tag build.

## Editing & timeline roadmap (post-1.10.0)

Tracked in `docs/TODO_EDITING_TIMELINE.md`. Each item landed with targeted
tests, a green `ctest --preset linux-release`, doc updates and a commit.

- [x] **v1.10 items 1–5 + release 1.10.0** — Linux ALSA audio sink behind
  `IDeviceOutput` (`BL_AUDIO_DEVICE`, null fallback), per-clip preview audio
  with 48 kHz resample + gain/pan/mute/solo/speed/reverse, Source Monitor
  in/out 3-point editing, CPU mask raster path (feather/opacity/invert), and
  the pluggable `ICompositorBackend` (CPU default, optional Qt OpenGL 3.3
  backend via `BL_COMPOSITOR=gpu|auto` with CPU fallback). Windows verified.
- [x] **Phase 1 — timeline interaction & quick wins** — loop playback/zone,
  per-track height resize + collapse/all, remove space (track/sequence),
  ripple trim to playhead, numeric duration dialog + multi-selection resize,
  centered playhead during playback. Full suite **979/979** green.
- [x] **Phase 2 — edit tools & timeline targeting** — razor tool
  (`timeline.razor`, `R`), active/target track persisted and preferred for
  insert/overwrite-from-source and add-to-timeline, expand clip to fill gaps,
  insert/overwrite source range at the timeline zone, and slide trim
  (`timeline.slide`, `Y`) with a controller primitive, three-clip preview,
  snapping, bounds/source validation and one-step undo. Docs (user guide,
  changelog, Kdenlive parity §10) synced; full suite green with controller +
  offscreen UI coverage.
- [x] **Phase 3 — video filmstrips** — `readThumbnailAt()` seeks/decodes a frame
  at a source time; Qt-free `TimelineClipThumbnailEngine` is a JobManager-backed
  async cache keyed by (media id, source time, width) with a bounded LRU and
  `remove()`/`retain()` invalidation (trim re-samples, move reuses, source
  re-links re-decode). `ClipItem` paints 1–12 letterboxed cells by clip width
  with neutral placeholders while loading; the BGRA→`QImage` mapping was fixed.
  Docs (user guide, changelog, Kdenlive parity §10) synced; 9 new unit + 5 new
  offscreen UI tests plus a MainWindow resolver-wiring assertion. Full suite
  **1006/1006 green** (5 GL tests skipped without `DISPLAY`).
- [x] **Phase 3 — clip labels & effect indicators** — Qt-free
  `bl::clipEffectDisplays()` resolves effect ids to human names (raw-id fallback
  for unregistered effects, bypass preserved). `ClipItem` paints up to three
  truncated chips plus a `+N` summary at the top-left, a thin color-tag bar,
  and a translucent backing behind the name for legibility over filmstrips and
  waveforms; the palette now covers all eight Inspector labels. The `Labels`
  toolbar button / `View → Show Clip Labels & Effects` action repaints via
  `TimelinePanel::refreshClipLabels()` (no scene rebuild) and persists as
  `timeline/showClipLabels`. 2 new Qt-free unit tests, 4 new offscreen UI tests,
  and extended state/persistence tests; full suite **1012/1012 green** (5 GL
  tests skipped without `DISPLAY`).
- [x] **Phase 3 — clip-level markers & comments** — new `bl::ClipMarker`
  (`Duration` offset from the clip start + label, comment, color) stored on
  `Clip` and serialized backward-compatibly. `TimelineEditController` adds
  add/edit/remove as one undo step each, and `snapToNearest()` treats clip
  markers as absolute targets. The clipboard deep-copies the whole `Clip`, so
  markers ride along on paste with no rebasing. `ClipItem` paints colored
  triangles on the clip's bottom edge; a small `ClipMarkerDialog` (label,
  comment, color) is reached from the clip context menu, where clip markers win
  over sequence markers on hit-test. 3 model/JSON tests, 3 controller tests and
  4 offscreen UI tests; full suite **1022/1022 green** (5 GL skips).
- [x] **Phase 3 — sequence marker enhancements** — `bl::Marker` gains an
  optional `comment` (appended to its constructor and serialized
  backward-compatibly; `operator==` includes it so comment-only edits are
  undoable). `MarkerItem` now paints its triangle above the ruler and shows a
  label/comment chip below it; the `Comments` toolbar button /
  `View → Show Marker Comments` toggle repaints the items without a scene
  rebuild and persists as `timeline/showMarkerComments`. `Timeline → Next /
  Previous Marker` (`]` / `[`) move the playhead to the nearest marker on that
  side (scanning the unsorted model) and scroll it into view; right-clicking a
  marker offers **Edit Comment…**. 2 model/JSON tests, 1 controller undo test,
  5 offscreen panel tests and 1 MainWindow action test, plus extended state and
  persistence assertions; full suite **1031/1031 green** (5 GL skips).
- [x] **Phase 3 — timeline navigation aids** — a vertical zoombar beside the
  view scales every lane's rendered height (logarithmic 0.5×–4×, view-only: no
  model/undo change); `timeline_geometry::{laneHeight,laneTop,contentHeight}`
  take an optional `verticalScale` (default 1, existing layout preserved) while
  the ruler keeps its fixed height, so the header, scene rect and vertical
  scroll range follow the scaled geometry. A `Frames` toolbar button /
  `View → Show Positions in Frames` action toggles the playhead readout and
  ruler labels between timecode and plain frame counts via a shared
  `formatTimelinePosition()` and `RulerItem::showFrames`; `TimelineState`
  persists `verticalZoom`/`showFrames` (`timeline/verticalZoom`,
  `timeline/showFrames`). 4 offscreen panel tests (position label, ruler
  pixel format, vertical-zoom geometry/scroll, header alignment) and 1
  MainWindow persistence test, plus extended state assertions; full suite
  **1036/1036 green** (5 GL skips).

- [x] **Phase 4 (partial) — speed editing UX** — Ctrl+drag on a clip body retimes playback speed (10%–1000%, linked A/V together, locked-track refusal, badge feedback); `ClipEditController::setSpeed` hardened against dangling `this`. 8 new `SpeedDrag*` tests; full suite **1044/1044** green (`linux-debug`).

- [x] **Phase 4 — selection & clipboard refinements** — paste skips locked tracks, preserves clip groups on paste (new ids re-linked), and source-edit placement refuses locked destination tracks up front. Full suite **1044/1044** green.

- [x] **Phase 5 — preview render cache** — bounded LRU render cache in `PreviewEngine` (keyed by time/size, cleared on edits/proxy toggles); `PreviewPanel::preRenderRange` + `invalidateRenderCache`; `Timeline → Pre-render Timeline Zone / Pre-render Entire Sequence`. Tests: `PreviewEngineTest.RenderCache*` (3). Nested sequences and multi-cam deferred to v2 (design notes in `docs/PHASE5_DESIGN_NOTES.md`). Full suite green.

- [x] **Phase 5b — nested sequence model foundation** — `Clip::nestedSequenceId` (optional, serialized) + `NestedSequence` store over `ProjectData::extensions` with round-trip tests. Render recursion/tabbed UI deferred to v2. Full suite green.

## v2.0 (in progress)

Plan and live task database: `PLAN_V2.0.md`, `PLAN_V3.0.md`,
`docs/ORCHESTRATOR_STATE.md`.
Current gate: **Gate V2.1 signed off** — the nested-sequence tabbed UI meets its
acceptance criteria (`TimelineTabs.*`, tab persistence, `Ctrl+Tab`, breadcrumb).
V2.1.2 frei0r loading, OpenFX filter hosting, V2.1.3 LADSPA audio inserts and
V2.1.4 pitch compensation are wired and tested.

**Deferred to v3.0** (`PLAN_V3.0.md`): the multi-cam workflow, the online
resource integration (Pexels/Pixabay/Freesound) and auto-subtitles. Multi-cam
needs a new workflow layer (probe/sync/viewer/export); online resources add
network, OAuth and licensing work; auto-subtitles needs a Whisper/VOSK backend,
model distribution and an offline test strategy. None should gate an
offline-verifiable v2 release.

- [x] **v2 foundation batch** — landed the current working tree after a green
  release gate (`linux-release`: **1092/1092**, 5 GL skips). Contents:
  - **Nested-sequence tabbed timeline** — `TimelineDock` owns a `TimelineTabBar`
    plus one `TimelinePanel` per open sub-sequence; `MainWindow` now hosts the
    dock instead of a single panel.
  - **Track compositing / effects toggles** — `Track::compositingEnabled` /
    `effectsEnabled` (serialized) with undoable commands in the timeline, clip
    and mixer controllers; unit-tested.
  - **Third-party plugin foundation** — opt-in `frei0r` adapter
    (`BL_BUILD_FREE0R`, vendored header) registering filters into
    `EffectRegistry`.
  - **Pitch compensation** — `bl_audio::PitchCompensator` (phase-vocoder
    skeleton, quality tiers) + tests; not yet wired into playback/mixdown.
  - **Color grading** — `color.grade` effect backed by `ColorGradeGraph`
    (brightness/contrast/gamma/saturation/temperature, tone-curve LUT, custom
    effect nodes); runs in preview and export. `ColorSpaceManager`
    (+ `ColorSettingsPanel`) remains optional/standalone.
  - **Motion tracking** — `MotionTracker` region tracker +
    `motionTrackToKeyframes`; Inspector writes `PosX`/`PosY` keyframes (one undo
    step), and the compositor applies position/scale keyframes. Translation
    only; `StabilizationAnalyzer` is still unit-test-only.
  - **Multi-cam model** — `MultiCamClip` angles/segments/`flatten`/JSON; the
    workflow itself is deferred to v3.0 (`PLAN_V3.0.md`).
  - **Titles** — `TitleTemplate` catalog with a grouped picker, `SvgTitle`
    loader and SVG rendering via Qt's runtime image plugin (text fallback), plus
    SVG import in the Title Editor. Template animation is stored but not
    evaluated (titles are baked stills).
  - **Auto-subtitles UI** — `File → Auto-Generate Subtitles…` dialog; the
    generator backend is a documented stub (no Whisper/VOSK yet). The feature
    is deferred to v3.0 (`PLAN_V3.0.md`).

- [x] **V2.1.1 — Nested sequences tabbed UI (Done)** — closing the milestone's
  acceptance criteria:
  - **Per-tab model.** `TimelinePanel::bindSequence()` gives every sub-sequence
    tab its own `Timeline`, so opening a nested sequence no longer replaces the
    project's main timeline; undo commands stay bound to the tab's timeline.
  - **Tab lifecycle.** Double-clicking a nested clip opens its tab; the tab bar
    now actually closes tabs (Qt close buttons + context menu), the main tab has
    no close button and cannot be removed, and unnesting a clip closes the
    editor tab for the referenced sequence.
  - **Navigation.** `Ctrl+Tab` / `Ctrl+Shift+Tab` (registered as
    `timeline.next_tab` / `timeline.previous_tab`) cycle every open tab without
    stealing shortcuts from a focused text editor. A `sequenceBreadcrumb`
    button returns to the parent sequence (walking nested parents).
  - **Persistence.** `timeline/openSequences` and `timeline/activeSequence`
    are written on every tab change and in `persistLayout()`, and restored when
    a project is first opened (or a different project file is adopted). Ids
    missing from the nested-sequence store are ignored.
  - **Tests.** 13 new offscreen `TimelineTabs.*` tests. Full suite
    **1105/1105 green** (5 GL skips).

- [x] **V2.1.2 — frei0r adapter (Done)** — the opt-in adapter is wired end to
  end and has a real plugin fixture:
  - **Startup.** `src/ui/app/main.cpp` calls `bl::loadFrei0rEffects()` after
    `QApplication` and before `MainWindow`, logging the registered count via
    `bl_core`. The default `BL_BUILD_FREE0R=OFF` build uses inline no-ops and
    is unaffected.
  - **Discovery.** `BL_FREI0R_PATH` (new, wins) → `FREI0R_PATH` → standard
    `frei0r-1` directories; vendor subdirectories are recursive. Missing
    directories are ignored, and repeated loads skip already-registered ids.
  - **Inspector.** Effects register as `frei0r.<name>`; `InspectorPanel` builds
    its Add Effect menu from the live `EffectRegistry::catalog()`, so no panel
    change was needed and no ordering cache exists.
  - **Safety.** `loadFrei0rEffectsFromDirectory()` exists for tests/tooling;
    arbitrary `.so` loading stays opt-in. Non-conforming BGRA frames are
    staged through a padded copy instead of being over-read.
  - **Tests.** `tests/fixtures/frei0r/frei0r_tint.c` is built as a CMake MODULE
    plugin; `Frei0rAdapterTest.*` (3 tests, only with `BL_BUILD_FREE0R=ON`)
    covers discovery/catalog/ParamSpec, idempotency, and a real BGRA frame
    transform. Gates: OFF **1106/1106**, ON **1109/1109** (5 GL skips each).

- [x] **V2.1.2 — OpenFX filter host (Done)** — the second opt-in plugin format,
  implemented against the official SDK rather than a hand-rolled ABI:
  - **SDK.** `third_party/openfx/` vendors the upstream headers
    (BSD-3-Clause, `third_party/openfx/LICENSE.md`); no system OFX package is
    required. `BL_BUILD_OPENFX` defaults to **OFF**, and the header supplies
    inline no-ops so default builds are unchanged.
  - **Host.** `src/plugins/openfx/openfx_adapter.cpp` implements the host side
    of `OfxPropertySuiteV1`, `OfxImageEffectSuiteV1` and
    `OfxParameterSuiteV1` (property bags with int/double/string/pointer
    dimensions, clip and image handles, instance/descriptor parameter sets,
    image memory, `fetchSuite`).
  - **Discovery.** `.ofx.bundle` directories, plain directories (4 levels) and
    bare `.ofx`/`.so` binaries; `BL_OPENFX_PATH` then `OFX_PLUGIN_PATH`, then
    `$HOME/.local/share/bucharest-lite/openfx`, `$HOME/.openfx` and the
    standard `openfx` lib dirs. Effects register as
    `openfx.<sanitised plugin identifier>`, loads are idempotent, and a
    library with no usable plugin is closed again.
  - **Render.** BGRA (padded rows) → packed RGBA → `Render` action → BGRA, with
    the standard time/window/scale/project/frame properties. Double, integer
    and boolean parameters map to `ParamSpec` (label, min/max, default) and
    are set by name before rendering.
  - **Scope, honestly bounded.** Filter context with 8-bit RGBA only.
    Generators, transitions, multi-input effects, GPU/OpenGL render, overlays
    and custom interact are not hosted; plugins needing them are skipped.
    Time is fixed at 0 with a 24 fps frame rate, and an instance is created
    per frame (documented in the developer guide).
  - **Tests.** `tests/fixtures/openfx/ofx_test_gain.cpp` is a real OFX plugin
    (double `gain`, integer `offset`, boolean `enabled`) built as a CMake
    MODULE library; `OpenFXAdapterTest.*` (3 tests, only with
    `BL_BUILD_OPENFX=ON`) covers discovery/catalog/ParamSpec, idempotency, and
    a real BGRA transform including integer and boolean parameters.

- [x] **V2.1.3 — LADSPA audio-effect host (Done)** — the audio counterpart to
  the video plugin adapters, now that the project has an audio-effect chain:
  - **SDK.** `third_party/ladspa/ladspa.h` vendors the official LADSPA 1.1
    header (LGPL-2.1-or-later, `third_party/ladspa/README.md`); no system
    package is required. `BL_BUILD_LADSPA` defaults to **OFF** and the header
    supplies inline no-ops, so default builds are unchanged.
  - **Host.** `src/audio/ladspa_host.cpp` probes `ladspa_descriptor()` from
    every `.so`, skips plugins without audio in/out, maps control input ports
    to `ParamSpec` (`port_<index>`, bounds and defaults from the LADSPA hint
    table) and registers ids as `ladspa.<UniqueID>`. Search order is
    `BL_LADSPA_PATH`, `LADSPA_PATH`, `$HOME/.ladspa` and the standard `ladspa`
    dirs; loads are idempotent and unusable libraries are closed again.
  - **Processing.** `AudioEffectChain` runs the enabled `ladspa.*` entries of a
    clip's effect stack, reusing the existing clip effect list (video effects
    are ignored). Stereo plugins run once; mono plugins run once per host
    channel. The chain is rebuilt only when the id list changes and reset on
    seek. Preview playback and export mixdown both use it, before clip/track
    gain and pan.
  - **Scope, honestly bounded.** Mono and stereo inserts only; surround
    layouts, plugins with more than two audio ports, and audio generators are
    skipped rather than faked. Control outputs are connected but not shown.
  - **Tests.** `tests/fixtures/ladspa/ladspa_test_gain.c` (stereo + mono gain
    descriptors) is built as a CMake MODULE library; `LadspaHostTest.*` (7
    tests, only with `BL_BUILD_LADSPA=ON`) covers discovery/catalog, bounds,
    idempotency, stereo/mono processing, bypass and reset safety, and
    `Mixdown.LadspaInsertScalesClipAudio` proves the export path applies an
    insert.

- [x] **V2.1.4 — Audio pitch compensation (Done)** — optional, default-off
  pitch-preserving speed change in preview and export:
  - **Engine.** `PitchCompensator` is now a streaming phase vocoder (no
    librubberband; `BL_BUILD_RUBBERBAND` stays unwired) with
    `pushPlanar/pushInterleaved/pushSilence`, `pullPlanar/pullInterleaved`,
    exact input/output accounting, speed==1 bypass and Hermitian real output.
    `PitchStretcher` wraps it with logical frame counters so padded latency
    silence never drifts block accounting; `pull*` always returns exactly the
    requested length.
  - **Tiers.** Fast = 64-point FFT (1.3 ms latency at 48 kHz), Quality =
    256-point FFT (5.3 ms). Both stay within the ±2% pitch target on the
    0.5x/2.0x sine tests, so Fast remains the default tier.
  - **Settings.** `ProjectSettings::pitchCompensation{false}` and
    `pitchCompensationQuality{Fast}` serialize in the existing `"settings"`
    JSON object (`"pitchCompensation"`, `"pitchCompensationQuality":
    "fast"|"quality"`). Unknown quality strings fall back to Fast, and legacy
    projects load off/Fast.
  - **Preview.** `PreviewPanel` keeps one `PitchStretcher` per clip id,
    reuses two scratch `AudioBuffer`s, resets on seek/flush/reader reset, and
    keeps the original byte-identical path when the setting is off or the
    clip is at 1x. Reversed clips bypass compensation (documented limitation).
  - **Export.** `TimelineMixdown::render` mirrors the same behavior per
    `ActiveClip`, feeding the vocoder in `blockSamples` chunks clamped to the
    trim and padding silence past it. Settings reach the mixdown through
    `ExportRunner::Input` → `ExportWorker::Request`; batch export uses
    `BatchExportDialog::AppContext::settingsOf`.
  - **UI.** **Tools → Pitch Compensation** (checkable) plus an exclusive
    **Pitch Compensation Quality** submenu. Both go through
    `ProjectController` `FunctionCommand`s (one undo step, no-op when
    unchanged), stay synced after open/undo/redo, and are disabled with no
    project.
  - **Tests.** `PitchStretcher.*` (10), `PitchCompensator.*` (6), persistence
    (4), `Mixdown.PitchCompensation*` (3), controller (1) and
    `MainWindow.PitchCompensation*` (3).
