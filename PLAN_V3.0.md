# Bucharest Lite — v3.0 Feature Plan

## Why a separate plan

v2.0 is deliberately scoped to the editing core and the plugin foundation:
nested sequences, the three third-party effect formats (frei0r, OpenFX,
LADSPA), pitch compensation, and the existing render/export pipeline. Three
features originally listed under v2.1 are **deferred to v3.0** because they do
not fit that scope:

- **Multi-cam** needs a new workflow layer (multi-stream probing, sync, a
  viewer, angle-aware export) on top of the editing core. The `MultiCamClip`
  data model landed as a foundation, but the workflow is a project of its own.
- **Online resources** adds network I/O, third-party API contracts, OAuth,
  download management, and licensing/ToS obligations. That is an integration
  effort, not an editing feature, and it should not block a v2 release.
- **Auto-subtitles** needs a real Whisper/VOSK backend, model distribution and
  an offline test strategy. The dialog shell exists, but the generator is a
  documented stub; shipping it is a v3 integration effort.

Keeping them out of v2.0 means the v2 exit gate is about editing correctness,
the render/export path, and stable plugin hosting — all of which are testable
offline and have no external service dependency.

The specs below are carried over from `PLAN_V2.0.md` (V2.1.3, V2.1.5 and
V2.1.6) so nothing is lost; they remain proposals until scheduled.

---

## V3.0.1 — Multi-Cam Workflow

**Priority:** P1 | **Effort:** High | **Risk:** Medium

**Status:** Deferred from v2.0. Foundation present: `MultiCamClip` (angles,
segments, `switchAngle`, `flatten`, JSON) in `bl_timeline`, with no tests, no
multi-stream probe, no sync, no viewer, and no export yet.

Design note in `PHASE5_DESIGN_NOTES.md`. Requires model changes.

**Spec:**
- `MultiCamClip` — a clip wrapping N video angles + reference audio
- Angle switching: clicking an angle in the viewer cuts a new segment
- Sync points: from timecode (SMPTE) or audio cross-correlation
- Viewer grid: shows all angles simultaneously, click to select
- Flatten on commit: collapses angles to a single clip
- Export honours chosen angles per segment

**Architecture:**
- Finish the `MultiCamClip` domain object in `bl_timeline`
- Media source probe detects multi-angle containers (e.g., `.mxf`, multi-track
  `.mp4`)
- `MultiCamViewer` panel in `bl_ui` — 2×2 grid by default, configurable
- Audio cross-correlation via a simple FFT in `bl_audio`
- Timecode parsing from container metadata

**Tests:**
- Probe: multi-angle file → N video streams identified
- Sync: audio cross-correlation finds correct offset
- Angle switch: cutting angle 2 at t=10s produces correct segment
- Flatten: multi-cam clip → single clip with correct angle choices
- Export: multi-cam export produces correct angle sequence

**Deliverables:**
- `include/bl_timeline/multi_cam.{hpp,cpp}` (extend the existing foundation)
- `src/ui/panels/preview/multi_cam_viewer.{hpp,cpp}`
- Unit tests: `MultiCamClipTest.*`, `AudioSyncTest.*`
- Offscreen UI tests: `MultiCamViewer.*`
- Docs: user-guide multi-cam workflow

**Entry criteria:** v2.0 shipped; multi-stream probe support in the demuxer;
a decision on whether angle sync is timecode-first or audio-first.

---

## V3.0.2 — Online Resource Integration

**Priority:** P2 | **Effort:** Medium | **Risk:** Low (technical) / Medium
(legal, external APIs)

**Status:** Deferred from v2.0. Not started.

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
- OAuth token persistence (never in the project file — use the OS keyring or
  a dedicated credentials store)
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

**Entry criteria:** v2.0 shipped; API keys/ToS reviewed; a decision on
credential storage; a network-mocking strategy so the test suite stays offline.

---

## V3.0.3 — Auto-Subtitle Generation (Whisper/VOSK)

**Priority:** P2 | **Effort:** Medium | **Risk:** Medium

**Status:** Deferred from v2.0. UI shell exists (`File → Auto-Generate
Subtitles…` + `AutoSubtitleDialog`), but `SubtitleGenerator` returns
*unavailable* — there is no Whisper/VOSK backend yet.

**Spec:**
- `File → Auto-Generate Subtitles…` opens a dialog (model selection, language,
  output track)
- Whisper (local) for accuracy; VOSK (faster, offline) as lightweight
  alternative
- Results placed on a new "Subtitles" video track (same model as manual SRT
  import)
- Progress bar + cancel support via `JobManager`
- Editable transcription (user can correct errors before export)

**Architecture:**
- `SubtitleGenerator` interface — already present; add real backends
- `WhisperGenerator` — calls `whisper.cpp` CLI or C API
- `VOSKGenerator` — uses VOSK's streaming API for fast results
- Model download: first run prompts for model size (tiny/base/small/medium/large)
- Result → `SubtitleCue[]` → placed via
  `TimelineEditController::importSubtitleCues`

**Tests:**
- Generator: known audio file → expected transcript (fuzzy match)
- Placement: generated cues placed on new subtitle track, valid SRT export
- Cancel: cancellation stops generation, partial results preserved

**Deliverables:**
- Backends under `src/core/subtitle_generator/` (interface already in
  `include/bl_timeline/subtitle_generator.hpp`)
- Unit tests: `SubtitleGeneratorTest.*`
- Docs: user-guide section, model requirements

**Entry criteria:** v2.0 shipped; a decision on the default backend
(whisper.cpp vendored vs optional system dependency), model distribution and
licensing, and an offline test strategy (a tiny fixture model or a mocked
backend so CI does not download multi-GB weights).

---

## v3.0 sequencing (not yet approved)

1. Multi-cam workflow (V3.0.1) — highest user value, depends only on internal
   code.
2. Online resources (V3.0.2) — independent, can run in parallel once the API
   and credential decisions are made.
3. Auto-subtitles (V3.0.3) — independent, but needs a backend and model
   distribution decision first.

The remaining v2.2/v2.3 items (stabilization, motion tracking, color grading,
OCIO, 8K, title templates, SVG titles) stay in `PLAN_V2.0.md` unless they are
also explicitly deferred later.

---

*Created: 2026-12-06. Source: items moved out of PLAN_V2.0.md §V2.1.3,
§V2.1.5 and §V2.1.6.*
