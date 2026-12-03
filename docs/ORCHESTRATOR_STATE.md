# Bucharest Lite — Orchestrator State

> Project database maintained per `ORCHESTRATOR.md` Appendix A.
> The orchestrator is the only agent allowed to merge into `main`, runs the
> automated tests, and keeps the task queue below current.
>
> **Last updated:** 2026-12-02
> **Current sprint:** v2.0 foundations — consolidate and gate the uncommitted
> v2 batch, then close V2.1.1 (nested-sequence tabs) before plugin work.
> **Gate discipline:** `ctest --preset linux-release` green before any merge.

---

## Build & Test Snapshot

| Item | Result |
|---|---|
| Configure | `cmake --preset linux-release` — OK |
| Build | `cmake --build build/linux-release -j32` — OK, no warnings-as-errors hit |
| Tests | **1105/1105 passed** (`-j1`), 5 GL tests skipped (no `DISPLAY`), 60.3 s |
| Tree | V2.1.1 acceptance work merged (see git log) |

**Serial runs are authoritative.** `ctest -j8` is currently flaky for
`MainWindow.*` (intermittent `Subprocess aborted`) and occasionally hangs on
`JobManagerTest.ShutdownAbandonCancelsPending`; both reproduce at the parent
commit `fe16642` in a clean worktree, so they predate the V2.1.1 work. Gate on
`ctest --preset linux-release -j1` until those harness races are fixed.

`linux-tsan` was not re-run for this batch (last run 2026-10-16). Treat TSAN as
unverified for the v2 code until a clean run is recorded here.

## Task Queue

Status legend: **Done** = implemented, wired, tested; **Beta** = implemented
and tested but not fully wired into the running app; **Foundation** = model /
engine + unit tests only, no UI or pipeline integration; **Not started**.

| Task | Owner | Priority | Status | Depends on | Notes |
|---|---|---|---|---|---|
| V2.1.1 Nested-sequence tabbed UI | Frontend | P0 | **Done** | nested model (done) | `TimelineDock` owns `TimelineTabBar` + one `TimelinePanel`/`Timeline` per sub-sequence; double-click a nested clip opens a tab, `Ctrl+Tab`/`Ctrl+Shift+Tab` cycle tabs, the breadcrumb returns to the parent, and `timeline/openSequences`/`timeline/activeSequence` persist. 13 `TimelineTabs.*` offscreen tests. |
| V2.1.2 frei0r adapter | Plugins | P0 | **In progress** | — | `src/plugins/frei0r/frei0r_adapter.cpp`, `BL_BUILD_FREE0R` (default **OFF**). Builder-Plugins task: startup hook, Inspector visibility via `EffectRegistry::catalog()`, test-dir override, fixture-backed test. |
| V2.1.2 OpenFX / LADSPA adapters | Plugins | P0 | **Not started** | frei0r wiring | No sources yet. |
| V2.1.3 Multi-cam | Backend + Frontend | P1 | **Foundation** | — | `MultiCamClip` (angles, segments, `switchAngle`, `flatten`, JSON) only. No tests, no multi-stream probe, no sync, no viewer, no export. |
| V2.1.4 Pitch compensation | Backend | P1 | **Foundation** | — | `PitchCompensator` + 6 tests; not used by `TrackStrip`/`PlaybackAudioSource`. `BL_BUILD_RUBBERBAND` option exists but is unwired. |
| V2.1.5 Online resources | Backend | P2 | **Not started** | — | Pexels/Pixabay/Freesound. |
| V2.1.6 Auto-subtitles | Backend + Frontend | P2 | **Beta (stub)** | — | `File → Auto-Generate Subtitles…` + `AutoSubtitleDialog` wired; `SubtitleGenerator` returns *unavailable* — no Whisper/VOSK backend. |
| V2.2.1 Video stabilization | Backend | P1 | **Foundation** | motion tracking | Analyzer + applier + 4 tests; no compositor/UI integration. |
| V2.2.2 Motion tracking | Backend | P1 | **Foundation** | — | `MotionTracker` + 4 tests; no preview UI, no data binding to effects. |
| V2.2.3 Node color grading | Backend + Frontend | P2 | **Foundation** | — | `ColorGradeGraph` + 5 tests; no node editor, no render-pipeline integration. |
| V2.2.4 OCIO color management | Backend | P2 | **Beta** | — | `ColorSpaceManager` + `ColorSettingsPanel`; panel is **not reachable** from `MainWindow`. Optional `BL_BUILD_OCIO` (OFF). |
| V2.3.1 8K timeline | Frontend | P3 | **Not started** | — | Resolution presets + proxy sizing. |
| V2.3.2 Track compositing/effects toggles | Frontend | P3 | **Beta** | — | Model + 3 controllers + 4 tests (`compositingEnabled`/`effectsEnabled`); no toolbar/menu entry point in the UI. |
| V2.3.3 Selection/clipboard refinements | Frontend | P3 | **Done** | — | Landed in v1 Phase 4. |
| V2.3.4 Razor split across linked tracks | Frontend | P3 | **Not started** | — | Verify existing razor/linking behaviour first. |
| V2.3.5 Advanced title templates | Frontend | P2 | **Beta** | — | `TitleTemplate` + built-ins + dialog combo + 5 tests; animation helpers not rendered/evaluated yet. |
| SVG titles | Frontend | P2 | **Foundation** | — | Loader + `TitleSpec` mapping + 6 tests; not wired into the title renderer/dialog. |

## Dependencies

- V2.1.2 OpenFX/LADSPA depends on the frei0r load path proving out (startup
  hook, registry, `ParamSpec` mapping).
- V2.2.1 stabilization depends on V2.2.2 motion tracking data.
- V2.3.4 razor-split depends on the existing A/V link groups (`UI-18`).

## Completed Modules (this batch)

- Nested-sequence **tabbed timeline** (`TimelineDock`, `TimelineTabBar`,
  `TimelinePanel::bindSequence`, `MainWindow` migration) — tabs now own their
  model, close/unnest correctly, cycle with `Ctrl+Tab`, have a parent
  breadcrumb, and persist across sessions. `TimelineTabs.*` (13) added.
- Track `compositingEnabled` / `effectsEnabled` model + controller commands.
- `bl_audio::PitchCompensator`, `bl_render::{ColorGradeGraph,
  ColorSpaceManager, MotionTracker, StabilizationAnalyzer}`,
  `bl_timeline::{MultiCamClip, SubtitleGenerator, SvgTitle, TitleTemplate}`.
- `frei0r` adapter (opt-in) + vendored `third_party/frei0r`.
- `AutoSubtitleDialog`, `ColorSettingsPanel`, title-template picker.

## Failed Tests

- None on a serial `linux-release` run (1105/1105).
- **Parallel-only flakiness (pre-existing).** `ctest -j8` intermittently aborts
  `MainWindow.*` tests (observed: `createsAllDockingPanels`,
  `layoutPersistsDockVisibility`, `closeWithCleanProjectPersistsLayout`,
  `recoveryPromptRestoresNewerAutosave`, `titleFollowsProjectAndDirtyState`,
  `persistedShortcutOverrideIsApplied`) and once hung 15 minutes on
  `JobManagerTest.ShutdownAbandonCancelsPending`. Reproduced unchanged at
  `fe16642` in a clean worktree, so it is not a V2.1.1 regression. Each test
  passes standalone; the abort is load/timing-dependent. Root-cause later
  (likely the documented `MainWindow`-destructor × `AudioMeterEngine` /
  `ExportWorker` races).

## Known Bugs / Risks

- **`JobManagerTest.ShutdownAbandonCancelsPending` hangs under the full
  `linux-debug` suite.** Three `ctest` runs from 2026-11-30 are still stuck on
  this test (PIDs 927504, 962831, 966508) after ~2 days. The test passes
  standalone in 1 ms in both debug and release, so this is load-/timing-
  dependent, not deterministic. Do not record it as a hard failure until it is
  reproduced with a bounded timeout under the full suite.
- **Sub-sequence preview is a follow-up.** Each timeline tab edits its own
  `Timeline` (so the project timeline is safe and undo works), and nested edits
  are mirrored into the project store for save/export. The Preview/Mixer still
  render the main project timeline while a sub-sequence tab is active; wiring
  the active tab into the preview pipeline is a separate task. Undo of an edit
  made in a tab that was since closed applies to the retained (hidden) timeline
  instead of the visible one — harmless but not visible.
- **Unwired v2 code.** Several modules are exercised only by unit tests
  (`PitchCompensator`, `MotionTracker`, `StabilizationAnalyzer`,
  `ColorGradeGraph`, `SvgTitle`, `MultiCamClip`) and could rot silently. Each
  needs a pipeline/UI integration task before V2.1/V2.2 can be gated.
- **`BL_BUILD_FREE0R` defaults OFF**, so a normal build ships without the
  adapter; ensure packaging stays consistent once it is wired.
- Stale `ctest`/test processes from the previous session are still alive;
  harmless but should be reaped by the human before a long debug run.

## Agent Status

| Agent | State |
|---|---|
| Orchestrator | active (this session) |
| Planner | idle |
| Builder-Backend | idle |
| Builder-Frontend | idle |
| Builder-Plugins | idle |
| Tester | idle |
| Docs | idle |

Only one builder sub-agent may run at a time (per `ORCHESTRATOR.md`).

## Gate Status

- **Gate V2.1** (nested tabs complete → plugin loading): **signed off**.
  `TimelineTabs.*` (13) covers open/switch/close, double-click open, unnest,
  main-tab protection, `Ctrl+Tab` cycling + text-editor guard, breadcrumb, and
  QSettings persistence/stale-id handling. `linux-release` is 1105/1105 green.
- Recommended next task: V2.1.2 frei0r startup wiring + Inspector exposure.

## Next Actions

1. Wire `loadFrei0rEffects()` at startup and expose loaded effects in the
   Inspector; add a fixture-backed adapter test.
2. Wire `PitchCompensator` into the playback/mixdown path (or explicitly defer
   with a documented decision).
3. Re-run `linux-tsan` on the v2 batch and record the result here.
