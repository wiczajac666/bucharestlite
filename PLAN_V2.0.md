# Bucharest Lite — v2.0 Feature Plan

> Consolidated roadmap for all features deferred from v1, based on:
> `docs/PLAN_V2.md`, `docs/PHASE5_DESIGN_NOTES.md`,
> `docs/TODO_EDITING_TIMELINE.md`, `FEATURES.md` §Advanced,
> `docs/architecture/ARCHITECTURE.md` §Non-goals.
>
> **v1 Status:** 1.10.0–1.11.0 shipped. All 20 essential features complete.
> 690+ tests passing. Packaging: .deb, .rpm, Flatpak, Windows installer+zip.
> Multi-agent architecture and build pipeline validated.

---

## What Changed from v1

The following items were planned as v2+ in early docs but **shipped in v1**:
- [x] GPU compositor (OpenGL 3.3 backend) — shipped v1.10.0
- [x] Nested sequence model foundation — shipped v1.10.0
- [x] Nested sequence rendering — shipped v1.11.0 (compositor resolver + UI ops)
- [x] Image sequence import — shipped v1
- [x] Proxy editing — shipped v1.9.15
- [x] Portable builds (Windows zip + Flatpak) — shipped v1
- [x] Scopes dock (histogram/waveform/vectorscope) — shipped v1
- [x] Title editor + re-edit — shipped v1
- [x] Mask/roto-scoping — shipped v1.10.0
- [x] LUT 3D import — shipped v1
- [x] Color wheels — shipped v1
- [x] MKV export — shipped v1

The remaining items below are the **true v2.0 candidates**.

---

## Prioritization Matrix

Each feature rated on: **User Value** (how many users benefit), **Implementation Effort** (developer hours), **Differentiation** (what makes Bucharest Lite stand out), and **Risk** (technical unknowns).

| Priority | Feature | Value | Effort | Diff | Risk | Phase |
|----------|---------|-------|--------|------|------|-------|
| **P0** | Nested sequences (tabbed UI) | High | Medium | Medium | Low | V2.1 |
| **P0** | OpenFX / frei0r / LADSPA plugin loading | High | Medium | High | Low | V2.1 |
| **P1** | Multi-cam editing | High | High | High | Medium | V2.1 |
| **P1** | Audio pitch compensation | Medium | Medium | Medium | Medium | V2.1 |
| **P1** | Video stabilization | Medium | High | Medium | Medium | V2.2 |
| **P1** | Motion tracking | Medium | High | Medium | Medium | V2.2 |
| **P2** | Online resources (Pexels/Pixabay/Freesound) | Medium | Medium | Medium | Low | V2.1 |
| **P2** | Node-based color grading | High | High | High | Medium | V2.2 |
| **P2** | OCIO color management | Medium | Medium | Medium | Low | V2.2 |
| **P2** | Auto-subtitle generation (Whisper/VOSK) | Medium | Medium | Medium | Medium | V2.1 |
| **P2** | Advanced title templates | Low | Low | Low | Low | V2.1 |
| **P2** | SVG vector titles | Low | Medium | Low | Low | V2.2 |
| **P3** | 8K timeline support | Medium | Low | Medium | Low | V2.1 |
| **P3** | Track-level compositing/effects toggles | Low | Low | Low | Low | V2.1 |
| **P3** | Selection & clipboard refinements | Medium | Low | Low | Low | V2.1 |
| **P3** | Selection & clipboard refinements | Medium | Low | Low | Low | V2.1 |
| **P3** | Razor split across selected/linked tracks | Medium | Low | Low | Low | V2.1 |

---

## Phase V2.1 — "Production Workflow"

**Target version:** 2.1.0
**Theme:** Features that significantly improve day-to-day editing and extensibility.

### V2.1.1 — Nested Sequences Tabbed UI
**Priority:** P0 | **Effort:** Medium | **Risk:** Low

Model foundation and rendering already shipped in v1.11.0. This phase adds the UI.

**Spec:**
- `QTabWidget`-based timeline tabs in `MainWindow`
- Double-clicking a nested clip opens a new tab for its sub-sequence
- "Back to parent" breadcrumb
- Active tab determines which timeline receives edits/transport
- Playhead sync across tabs when parent is playing
- `Ctrl+Tab` to cycle open tabs
- Tab persistence across sessions (saved in QSettings)

**Architecture:**
- `TimelineTabWidget` class wrapping `QTabWidget` + `TimelinePanel` per tab
- Each tab binds to a `Sequence*` (parent or sub-sequence)
- `TimelinePanel::setSequence()` routes all user actions to the correct sequence
- Transport controller propagates playhead across open tabs via `playheadChanged` signal

**Tests:**
- Model round-trip with nested sequences (existing)
- Tab open/close/nest/unnest (existing)
- Render parity: nested clip output == flattened equivalent (existing)
- Undo: nest/unnest are single undo steps (existing)
- Depth limit: recursion beyond 4 renders transparent (existing)
- New: tab state persistence, cross-tab playhead sync, tab removal on clip unnest

**Deliverables:**
- `src/ui/timeline_tabs.{hpp,cpp}`
- `include/bl_ui/timeline_tabs.hpp`
- Unit tests: `TimelineTabWidgetTest.*`
- Offscreen UI tests: `TimelineTabs.*`
- Docs: user guide, changelog, architecture §5.2 update

**Approvals:** Gate reviewed before code generation (per ORCHESTRATOR.md §4)

### V2.1.2 — Third-Party Plugin Loading (OpenFX / frei0r / LADSPA)
**Priority:** P0 | **Effort:** Medium | **Risk:** Low

Architecture exists. The plugin loading pipeline (`PluginLoader` + `CodecRegistry`) can be extended.

**Spec:**
- `IPluginAdapter` interface — standardizes effect descriptors across formats
- ` Frei0rAdapter` — scans `.so` files, reads frei0r metadata via `frei0r` API
- `OpenFXAdapter` — scans `.so`/`.dll` files, uses `OFXPlugin` loader
- `LADSPAAdapter` — scans `.so` files, reads LADSPA plugin descriptor via `sndfile` metadata
- Registry integration — effects appear in Inspector's Add Effect menu
- Parameter UI auto-generation from plugin caps (existing pattern)
- Plugin discovery on startup; refresh on settings change

**Architecture:**
- Extend `bl_plugins` ABI to include effect plugin types (`BL_EFFECT_FREE0R`, `BL_EFFECT_OPENFX`, `BL_EFFECT_LADSPA`)
- `EffectRegistry` gains `loadThirdPartyEffects(dirs)` method
- Each adapter maps its native effect params to the existing `ParamSpec` schema
- Plugin loading happens in the Jobs thread to avoid blocking UI

**Tests:**
- Adapter discovery: find known frei0r/test plugins in test fixture dir
- ParamSpec mapping: frei0r float params → ParamSpec with correct ranges
- Effect instantiation: free0r effect loads, processes a frame, returns BGRA
- Undo: applying/removing a third-party effect is one undo step
- Performance: loading 50 plugins < 500ms

**Deliverables:**
- `include/bl_plugins/frei0r_adapter.{hpp,cpp}`
- `include/bl_plugins/openfx_adapter.{hpp,cpp}` (conditional, `BL_BUILD_OPENFX`)
- `include/bl_plugins/ladspa_adapter.{hpp,cpp}` (conditional, `BL_BUILD_LADSPA`)
- New CMake options: `BL_BUILD_FREE0R`, `BL_BUILD_OPENFX`, `BL_BUILD_LADSPA`
- Unit tests: `Frei0rAdapterTest.*`, `ParamSpecMappingTest.*`
- Docs: developer guide section on third-party plugins

**Landed (2026-12-04):** frei0r (`BL_BUILD_FREE0R`), OpenFX
(`BL_BUILD_OPENFX`, vendored BSD-3-Clause headers, real filter host) and LADSPA
(`BL_BUILD_LADSPA`, vendored LGPL `ladspa.h`, real mono/stereo insert host) are
wired, opt-in, and fixture-tested. LADSPA is implemented as an audio-effect
chain (`AudioEffectChain`) shared by preview playback and export mixdown, not
as a video effect; it deliberately does not use `sndfile` metadata. It exposes
control ports as `port_<index>` params and skips surround layouts and audio
generators rather than faking them. Scope and tests are documented in the
developer guide.

### V2.1.3 — Multi-Cam Workflow
**Priority:** P1 | **Effort:** High | **Risk:** Medium

Design note in `PHASE5_DESIGN_NOTES.md`. Requires model changes.

**Spec:**
- `MultiCamClip` — a clip wrapping N video angles + reference audio
- Angle switching: clicking an angle in the viewer cuts a new segment
- Sync points: from timecode (SMPTE) or audio cross-correlation
- Viewer grid: shows all angles simultaneously, click to select
- Flatten on commit: collapses angles to a single clip
- Export honours chosen angles per segment

**Architecture:**
- New `MultiCamClip` domain object in `bl_timeline`
- Media source probe detects multi-angle containers (e.g., `.mxf`, multi-track `.mp4`)
- `MultiCamViewer` panel in `bl_ui` — 2×2 grid by default, configurable
- Audio cross-correlation via `libsndfile` + simple FFT in `bl_audio`
- Timecode parsing from container metadata

**Tests:**
- Probe: multi-angle file → N video streams identified
- Sync: audio cross-correlation finds correct offset
- Angle switch: cutting angle 2 at t=10s produces correct segment
- Flatten: multi-cam clip → single clip with correct angle choices
- Export: multi-cam export produces correct angle sequence

**Deliverables:**
- `include/bl_timeline/multi_cam.{hpp,cpp}`
- `src/ui/panels/preview/multi_cam_viewer.{hpp,cpp}`
- Unit tests: `MultiCamClipTest.*`, `AudioSyncTest.*`
- Offscreen UI tests: `MultiCamViewer.*`
- Docs: user guide multi-cam workflow

### V2.1.4 — Audio Pitch Compensation
**Priority:** P1 | **Effort:** Medium | **Risk:** Medium

**Spec:**
- Optional pitch-preserving speed change (disabled by default for v1 compatibility)
- When enabled: preview and export both use pitch-corrected audio
- Algorithm: lightweight phase-vocoder (FFT-based), not rubberband (too heavy for v1)
- Quality tiers: "fast" (64-point FFT, audible artifact) / "quality" (256-point, near-transparent)
- Configurable in project settings

**Architecture:**
- `PitchCompensator` in `bl_audio` — wraps `librubberband` or implements custom phase-vocoder
- `TrackStrip` applies pitch compensation in the mixing pass when enabled
- `PlaybackAudioSource` uses pitch-compensated resampling when enabled
- Toggle per-project (persisted in project JSON)

**Tests:**
- Pitch stability: 50% speed change → C4 stays C4, not B3
- Latency: phase-vocoder adds < 10ms to audio pipeline
- Quality: A/B test with known signal shows < 1dB PSNR loss vs pitch-shifting

**Deliverables:**
- `include/bl_audio/pitch_compensator.{hpp,cpp}`
- CMake option: `BL_BUILD_RUBBERBAND`
- Unit tests: `PitchCompensatorTest.*`
- Docs: known limitations, settings reference

### V2.1.5 — Online Resource Integration
**Priority:** P2 | **Effort:** Medium | **Risk:** Low

**Spec:**
- Integrations with Pexels (video), Pixabay (video/images), Freesound (audio)
- Browser-based auth via OAuth
- Search UI in a dedicated panel (search bar + results grid)
- Drag-and-drop from search results to media bin
- License info displayed per asset
- Download queue managed by `JobManager`

**Architecture:**
- `OnlineResourceProvider` interface — abstracts API calls
- `PexelsProvider`, `PixabayProvider`, `FreesoundProvider` implementations
- Each provider maps results to `MediaBinItem` format for drag-and-drop
- OAuth token persistence in project settings
- Download via `JobManager` with progress tracking

**Tests:**
- Provider: query returns expected result format
- Auth: token refresh on expiry
- Drag: search result → media bin creates valid `MediaBinItem`
- Download: network error handled, resume supported

**Deliverables:**
- `include/bl_core/online_resources/` — provider interfaces
- `src/core/online_resources/` — implementations
- `src/ui/panels/online_resources.{hpp,cpp}` — search panel
- Unit tests: `PexelsProviderTest.*`, `OnlineResourcesTest.*`

### V2.1.6 — Auto-Subtitle Generation (Whisper/VOSK)
**Priority:** P2 | **Effort:** Medium | **Risk:** Medium

**Spec:**
- `File → Auto-Generate Subtitles…` opens a dialog (model selection, language, output track)
- Whisper (local) for accuracy; VOSK (faster, offline) as lightweight alternative
- Results placed on a new "Subtitles" video track (same model as manual SRT import)
- Progress bar + cancel support via `JobManager`
- Editable transcription (user can correct errors before export)

**Architecture:**
- `SubtitleGenerator` interface — abstracts Whisper/VOSK backends
- `WhisperGenerator` — calls `whisper.cpp` CLI or C API
- `VOSKGenerator` — uses VOSK's streaming API for fast results
- Model download: first run prompts for model size (tiny/base/small/medium/large)
- Result → `SubtitleCue[]` → placed via `TimelineEditController::importSubtitleCues`

**Tests:**
- Generator: known audio file → expected transcript (fuzzy match)
- Placement: generated cues placed on new subtitle track, valid SRT export
- Cancel: cancellation stops generation, partial results preserved

**Deliverables:**
- `include/bl_timeline/subtitle_generator.{hpp,cpp}`
- `src/core/subtitle_generator/` — Whisper/VOSK implementations
- Unit tests: `SubtitleGeneratorTest.*`
- Docs: user guide section, model requirements

---

## Phase V2.2 — "Advanced Capabilities"

**Target version:** 2.2.0
**Theme:** Features that push Bucharest Lite into professional territory.

### V2.2.1 — Video Stabilization
**Priority:** P1 | **Effort:** High | **Risk:** Medium

Requires motion tracking as a prerequisite.

**Spec:**
- Analyze clip for camera motion (shake, pan, tilt, zoom)
- Generate stabilization transform curve over time
- Apply inverse transform via compositor (resize + pan/rotate)
- Crop or blur edges to hide transformed frame boundaries
- Adjustable smoothness, cropping mode, and analysis range

**Architecture:**
- `StabilizationAnalyzer` in `bl_render` — extracts motion vectors per frame
- Uses feature tracking (orb/corner detection) or optical flow
- `StabilizationTransform` — stores per-frame transform parameters
- Compositor applies inverse transforms during render

**Tests:**
- Analysis: known shake pattern → correct motion curve
- Rendering: stabilized output has < 10% residual motion
- Edge handling: blur mode hides boundaries, crop mode maintains aspect

**Deliverables:**
- `include/bl_render/stabilization.{hpp,cpp}`
- `src/ui/panels/effects/stabilization_panel.{hpp,cpp}`
- Unit tests: `StabilizationTest.*`

### V2.2.2 — Motion Tracking
**Priority:** P1 | **Effort:** High | **Risk:** Medium

**Spec:**
- Select a trackable region in the preview
- Track features across frames
- Output tracking data usable for stabilization or effect targeting
- Support single-point, multi-point, and plane tracking

**Architecture:**
- `MotionTracker` in `bl_render` — wraps OpenCV or FFmpeg's `libxvid` motion estimation
- `TrackableRegion` — defines the search area and target features
- Results stored as per-frame transform data attached to clips or effects
- UI: point selection in preview panel, tracking progress overlay

**Tests:**
- Tracking accuracy: known motion → correct trajectory
- Performance: 1080p at 30fps, real-time analysis on mid-range hardware
- Multi-point: 4 points tracked independently, consistent results

**Deliverables:**
- `include/bl_render/motion_tracker.{hpp,cpp}`
- `src/ui/panels/preview/motion_tracker.{hpp,cpp}`
- Unit tests: `MotionTrackerTest.*`
- Dependency: OpenCV (optional, `BL_BUILD_OPENCV`)

### V2.2.3 — Node-Based Color Grading
**Priority:** P2 | **Effort:** High | **Risk:** Medium

**Spec:**
- Visual node editor for color correction (similar to DaVinci Resolve's Color page)
- Nodes for: source correction, correction, log/curve, custom, output
- Drag-and-drop node connections
- Per-node bypass, reorder, delete
- Graph export/import for grade presets
- Integration with existing color wheels and curves

**Architecture:**
- `ColorGradeGraph` in `bl_render` — stores node graph as directed acyclic graph
- `ColorNode` base class — each node type extends with specific processing
- `NodeEditor` panel — Qt Graphics View framework, drag-and-drop connections
- Render pipeline processes nodes in topological order per frame

**Tests:**
- Graph: valid DAG validation, cycle detection, topological sort
- Processing: known input → known output through node chain (PSNR match with CPU path)
- UI: node creation, connection, bypass, deletion

**Deliverables:**
- `include/bl_render/color_grade_graph.{hpp,cpp}`
- `src/ui/panels/color/node_editor.{hpp,cpp}`
- Unit tests: `ColorGradeGraphTest.*`
- Dependencies: minimal, extends existing effect infrastructure

### V2.2.4 — OCIO Color Management
**Priority:** P2 | **Effort:** Medium | **Risk:** Low

**Spec:**
- Load `.ocio` config files (OpenColorIO standard)
- Apply color space conversions throughout the pipeline
- Support standard LUTs (Rec.709, Rec.2020, DCI-P3, sRGB)
- Per-project color space configuration
- Display-referred and scene-referred workflows

**Architecture:**
- `ColorSpaceManager` in `bl_render` — wraps OCIO library
- Color space tags on media sources and project settings
- Automatic conversion at timeline boundaries (source → timeline → display)
- Preview panel respects display color space

**Tests:**
- Conversion: known input in Rec.709 → correct Rec.2020 output
- Config loading: valid .ocio file loads, invalid file shows error
- Round-trip: conversion through multiple spaces returns to original

**Deliverables:**
- `include/bl_render/color_management.{hpp,cpp}`
- `src/ui/panels/settings/color_settings.{hpp,cpp}`
- Unit tests: `ColorSpaceManagerTest.*`
- Dependency: OCIO library (optional, `BL_BUILD_OCIO`)

---

## Phase V2.3 — "Quality of Life"

**Target version:** 2.3.0
**Theme:** Smaller features that improve daily editing workflow.

### V2.3.1 — 8K Timeline Support
**Priority:** P3 | **Effort:** Low | **Risk:** Low
**Spec:**
- Timeline resolution selector includes 3840×2160 (4K) and 7680×4320 (8K)
- Proxy generation automatically targets lower resolution for 8K sources
- GPU compositor uses appropriate surface sizes
- Export respects source resolution
**Tests:**
- 8K proxy: generates at half-res without error
- 8K export: outputs correct resolution
- 8K preview: runs at proxy quality on mid-range hardware

### V2.3.2 — Track-Level Compositing & Effects Toggles
**Priority:** P3 | **Effort:** Low | **Risk:** Low
**Spec:**
- Per-track compositing enable/disable (skip all effects on track)
- "Disable all timeline effects" preview toggle for performance testing
- Track-level bypass persists in project file
**Tests:**
- Toggle: effects disabled on track → correct render
- Performance: 30% faster preview with all effects disabled

### V2.3.3 — Selection & Clipboard Refinements
**Priority:** P3 | **Effort:** Low | **Risk:** Low
**Spec:**
- Multi-track selection: Shift+click clips on different tracks
- Paste respects active track and playhead position
- Copy/paste clips preserves all metadata (keyframes, effects, transitions)
- Cross-track paste placement relative to source timeline position
**Tests:**
- Multi-track: select clips across 3 tracks → all selected
- Paste: copied clip from track V1 pastes to V2 at playhead
- Metadata: keyframes/effects survive copy/paste round-trip

### V2.3.4 — Razor Split Across Linked Tracks
**Priority:** P3 | **Effort:** Low | **Risk:** Low
**Spec:**
- Alt+click on timeline splits all linked clips at cursor position
- Respects A/V linking (video and audio halves split together)
- Undo: single undo step restores both halves
**Tests:**
- Split: linked A/V clips split at same position
- Undo: restore original clip intact

### V2.3.5 — Advanced Title Templates
**Priority:** P2 | **Effort:** Low | **Risk:** Low
**Spec:**
- Pre-built templates: scrolling credits, lower thirds, callouts
- Templates saved as JSON specs, reusable
- "Add from Template" in Title Editor dialog
- Basic animation presets: fade in/out, slide, typewriter
**Tests:**
- Template rendering: template spec → correct PNG output
- Animation: animated titles render with correct timing

---

## Cross-Cutting Concerns

### Dependencies
| Feature | Required Dependency | Optional |
|---------|-------------------|----------|
| OpenFX loading | vendored OFX headers (`third_party/openfx`) | — |
| frei0r loading | vendored frei0r headers (`third_party/frei0r`) | — |
| LADSPA loading | vendored `ladspa.h` (`third_party/ladspa`) | — |
| Motion tracking | OpenCV | `libxvid` |
| Rubberband pitch | `librubberband` | — |
| OCIO color mgmt | `libocio` | — |
| Whisper subtitles | `whisper.cpp` | — |
| VOSK subtitles | `vosk` | — |
| Node grading | — | — |

All third-party dependencies are optional (`BL_BUILD_*` CMake options) with graceful fallbacks.

### Coding Standards (per ORCHESTRATOR.md)
- Qt-free core logic, Qt only in UI layer
- Every user-visible mutation = one undo step via `FunctionCommand`
- Locked-track safety: edits refuse or skip locked tracks consistently
- Shared preview/export semantics: timeline edits never diverge preview from export
- Incremental delivery: land phases independently with tests and docs
- Test coverage: new code ≥ 80% unit test coverage, ≥ 30% offscreen UI tests
- `ctest --preset linux-release -j4` green before commit
- No new `-Wsign-compare` or `-Wfloat-conversion` warnings

### Agent Assignment (per ORCHESTRATOR.md §5)

| Task | Assigned Agent | Context |
|------|---------------|---------|
| Nested sequences tabbed UI | Builder-Frontend | fork, subagent |
| Plugin loading adapters | Builder-Plugins | fork, subagent |
| Multi-cam workflow | Builder-Backend + Builder-Frontend | split |
| Audio pitch compensation | Builder-Backend | fork, subagent |
| Online resources | Builder-Backend | fork, subagent |
| Motion tracking | Builder-Backend | fork, subagent |
| Video stabilization | Builder-Backend | fork, subagent |
| Node grading | Builder-Backend | fork, subagent |
| OCIO color management | Builder-Backend | fork, subagent |
| Quality of life features | Builder-Frontend | fork, subagent |
| Testing | Tester | fork, subagent |
| Documentation | Docs | fork, subagent |

### Approval Gates (per ORCHESTRATOR.md §5)
- **Gate V2.1:** Nested sequences tabbed UI complete → proceed to plugin loading
- **Gate V2.2:** Plugin loading + multi-cam complete → proceed to advanced capabilities
- **Gate V2.3:** All features tested → proceed to release candidate
- **Gate V2.4:** Docs complete → release candidate tagged

---

## Timeline Estimate

| Phase | Version | Estimated Effort | Target |
|-------|---------|-----------------|--------|
| V2.1 | 2.1.0 | ~12-16 weeks | Production workflow |
| V2.2 | 2.2.0 | ~16-24 weeks | Advanced capabilities |
| V2.3 | 2.3.0 | ~4-6 weeks | Quality of life |

**Total v2.0 effort:** ~32-46 weeks (all features, single developer)
**Parallelizable:** Yes — plugin loading, online resources, and subtitle generation can proceed in parallel with core features.

---

## Appendix: Feature Traceability

| v2 Feature | FEATURES.md Reference | ARCHITECTURE.md Section | PLAN_V2.md Priority |
|-----------|----------------------|----------------------|-------------------|
| Nested sequences (UI) | §32 nested compositions | §5.2, D2 | P0 |
| Multi-cam | §108 | §18, §12 | P1 |
| Motion tracking | §109 | §18 | P1 |
| Video stabilization | §110 | §18 | P1 |
| OpenFX/frei0r/LADSPA | §113 | §10 | P0 |
| Online resources | §112 | §18 | P2 |
| Node-based grading | §77 | §18 | P2 |
| OCIO color mgmt | §77 | §18 | P2 |
| Auto-subtitles | §62 | §18 | P2 |
| Audio pitch comp | §30 | §18 | P1 |
| 8K support | §111 | §13 | P3 |
| Advanced titles | §60 | §5.2 | P2 |
| SVG titles | §59 | §5.2 | P2 |

---

*Last updated: 2026-11-27*
*Consolidated from: PLAN_V2.md, PHASE5_DESIGN_NOTES.md, TODO_EDITING_TIMELINE.md*
