# Bucharest Lite — Orchestrator State

> Project database maintained per `ORCHESTRATOR.md` Appendix A.
> The orchestrator is the only agent allowed to merge into `main`, runs the
> automated tests, and keeps the task queue below current.
>
> **Last updated:** 2026-12-06
> **Current sprint:** v2.0 foundations — V2.1.1, V2.1.2 (frei0r + OpenFX),
> V2.1.3 (LADSPA audio inserts) and V2.1.4 (pitch compensation) are done.
> The **v2.2 vertical slices** (`PLAN_V2.2.md`: color grading, motion tracking,
> grouped title templates, SVG titles) are implemented; this table is updated
> after the full serial gate.
> Multi-cam, online resources and auto-subtitles are **deferred to v3.0**
> (`PLAN_V3.0.md`).
> **Gate discipline:** `ctest --preset linux-release` green before any merge.

---

## Build & Test Snapshot

| Item | Result |
|---|---|
| Configure | `cmake --preset linux-release` — OK |
| Build | `cmake --build build/linux-release -j32` — OK, no warnings-as-errors hit |
| Tests | **1139/1139 passed** (`-j1`, 71 s; 1144 ctest entries, 5 GL skips) — includes the v2.2 color-grade, tracking, title-template and SVG tests |
| frei0r build | `build/linux-release-frei0r` (`BL_BUILD_FREE0R=ON`) — **1130/1130 passed** (`ctest --test-dir ... -j1`); includes 3 `Frei0rAdapterTest.*` |
| OpenFX build | `build/linux-release-openfx` (`BL_BUILD_OPENFX=ON`) — **1130/1130 passed** (`ctest --test-dir ... -j1`); includes 3 `OpenFXAdapterTest.*` |
| LADSPA build | `build/linux-release-ladspa` (`BL_BUILD_LADSPA=ON`) — **1135/1135 passed** (`ctest --test-dir ... -j1`, 4331 s / 72 min); includes 7 `LadspaHostTest.*` and `Mixdown.LadspaInsertScalesClipAudio` |
| Tree | V2.1.2 frei0r + OpenFX, V2.1.3 LADSPA and teardown fix merged (see git log) |

**Serial runs are authoritative.** The intermittent `MainWindow.*` /
`TimelineTabs.*` "Subprocess aborted" failures were tracked to a real
destruction-order bug (see Failed Tests / Known Bugs) and fixed; the tab suite
and the new regression test were then re-stressed 20× clean. Gate on
`ctest --preset linux-release -j1`; `-j8` stays load-sensitive, and
`JobManagerTest.ShutdownAbandonCancelsPending` can still hang under a full run.

`linux-tsan` was not re-run for this batch (last run 2026-10-16). Treat TSAN as
unverified for the v2 code until a clean run is recorded here.

## Task Queue

Status legend: **Done** = implemented, wired, tested; **Beta** = implemented
and tested but not fully wired into the running app; **Foundation** = model /
engine + unit tests only, no UI or pipeline integration; **Not started**.

| Task | Owner | Priority | Status | Depends on | Notes |
|---|---|---|---|---|---|
| V2.1.1 Nested-sequence tabbed UI | Frontend | P0 | **Done** | nested model (done) | `TimelineDock` owns `TimelineTabBar` + one `TimelinePanel`/`Timeline` per sub-sequence; double-click a nested clip opens a tab, `Ctrl+Tab`/`Ctrl+Shift+Tab` cycle tabs, the breadcrumb returns to the parent, and `timeline/openSequences`/`timeline/activeSequence` persist. 13 `TimelineTabs.*` offscreen tests. |
| V2.1.2 frei0r adapter | Plugins | P0 | **Done** | — | `BL_BUILD_FREE0R` (default **OFF**) now loads at startup (`main.cpp`, before `MainWindow`), registers `frei0r.*` effects visible in the Inspector via `EffectRegistry::catalog()`, supports `BL_FREI0R_PATH` and `loadFrei0rEffectsFromDirectory()`, and is idempotent. Fixture-backed `Frei0rAdapterTest.*` (3) run only with the option ON. |
| V2.1.2 OpenFX adapter | Plugins | P0 | **Done** | frei0r wiring | `BL_BUILD_OPENFX` (default **OFF**) hosts real OFX filter plugins: vendored BSD-3-Clause headers in `third_party/openfx/`, host-side property/image-effect/parameter suites, `.ofx.bundle`/directory/bare-binary discovery (`BL_OPENFX_PATH`, `OFX_PLUGIN_PATH`, standard `openfx` dirs), `openfx.*` registration in `EffectRegistry`, and BGRA↔RGBA render with double/integer/boolean params. Scope is CPU filters with 8-bit RGBA only — generators, transitions, GPU/OpenGL, overlays and multi-input effects are skipped, not faked. Fixture-backed `OpenFXAdapterTest.*` (3) run only with the option ON. |
| V2.1.3 LADSPA adapter | Plugins | P3 | **Done** | — | `BL_BUILD_LADSPA` (default **OFF**) hosts real LADSPA mono/stereo inserts: vendored LGPL `ladspa.h` in `third_party/ladspa/`, `ladspa.<UniqueID>` registration, control ports as `ParamSpec` (`port_<index>`), and `AudioEffectChain` wired into both preview playback and export mixdown (before clip/track gain/pan). Discovery uses `BL_LADSPA_PATH`, `LADSPA_PATH` and the standard `ladspa` dirs; loads are idempotent. Surround layouts and audio generators are skipped, not faked. Fixture-backed `LadspaHostTest.*` (7) plus `Mixdown.LadspaInsertScalesClipAudio` run only with the option ON. |
| V2.1.3 Multi-cam | Backend + Frontend | P1 | **Deferred (v3.0)** | — | Moved to `PLAN_V3.0.md` §V3.0.1. Foundation only today: `MultiCamClip` (angles, segments, `switchAngle`, `flatten`, JSON) in `bl_timeline`, no tests/probe/sync/viewer/export. |
| V2.1.4 Pitch compensation | Backend | P1 | **Done** | — | Streaming `PitchCompensator` + `PitchStretcher`, `ProjectSettings` toggle (default off, Fast/Quality tiers), preview + export wiring, Tools menu/undo, persistence, and 21 new tests. `BL_BUILD_RUBBERBAND` stays unwired (custom phase vocoder). |
| V2.1.5 Online resources | Backend | P2 | **Deferred (v3.0)** | — | Moved to `PLAN_V3.0.md` §V3.0.2. Network/OAuth/licensing work should not gate the offline-verifiable v2 release. |
| V2.1.6 Auto-subtitles | Backend + Frontend | P2 | **Deferred (v3.0)** | — | Moved to `PLAN_V3.0.md` §V3.0.3. Dialog shell exists (`File → Auto-Generate Subtitles…`), but `SubtitleGenerator` returns *unavailable* — no Whisper/VOSK backend. |
| V2.2.1 Video stabilization | Backend | P1 | **Foundation** | motion tracking | Analyzer + applier + 4 tests; no compositor/UI integration. The tracking→keyframe bridge now exists, so a stabilization pass can reuse it. |
| V2.2.2 Motion tracking | Backend + Frontend | P1 | **Done (translation only)** | — | `MotionTracker` SSD region tracker + `motionTrackToKeyframes`; compositor honours `PosX`/`PosY`/`Scale` keyframes before effects on the normal, nested and transition paths; Inspector **Motion Tracking** group decodes source frames via `PreviewEngine::decodeSourceFrames` and writes one undoable `ClipEditController::setKeyframes`. `MotionTracker.*` (4), `MotionTrackKeyframes.*` (2), `CompositorTest.PositionKeyframesTranslateLayer`, `InspectorPanel.MotionTracking*` (2). No rotation/scale estimation, multi-point or in-preview handles yet. |
| V2.2.3 Node color grading | Backend + Frontend | P2 | **Done (no canvas)** | — | `ColorGradeGraph` is the runtime grade: `Correction` adds saturation/temperature, `Curve` applies a tone LUT, `Custom` delegates to a registered effect (recursion-guarded); built-in `color.grade` effect exposes 5 `ParamSpec`s and wraps a one-node graph so Inspector sliders and the graph share one implementation. Runs in preview and export. Node-canvas editor not built. `ColorGradeGraphTest.*` (9) + `ColorGradeEffectTest.*` (2) + `InspectorPanel.AddColorGradeSeedsFiveSliders`. |
| V2.2.4 OCIO color management | Backend | P2 | **Beta** | — | `ColorSpaceManager` + `ColorSettingsPanel`; panel is **not reachable** from `MainWindow`. Optional `BL_BUILD_OCIO` (OFF). |
| V2.3.1 8K timeline | Frontend | P3 | **Not started** | — | Resolution presets + proxy sizing. |
| V2.3.2 Track compositing/effects toggles | Frontend | P3 | **Beta** | — | Model + 3 controllers + 4 tests (`compositingEnabled`/`effectsEnabled`); no toolbar/menu entry point in the UI. |
| V2.3.3 Selection/clipboard refinements | Frontend | P3 | **Done** | — | Landed in v1 Phase 4. |
| V2.3.4 Razor split across linked tracks | Frontend | P3 | **Not started** | — | Verify existing razor/linking behaviour first. |
| V2.3.5 Advanced title templates | Frontend | P2 | **Done (no animation)** | — | Catalog picker now groups by category (separators + `Category — Name`) without reordering ids, and `animation`/`svgPath` survive `setSpec` → `spec()`. `TitleEditorDialog.TemplatePickerListsEveryTemplate` + `DEFAULT` category-contiguity coverage. Per-frame animation remains out of scope: titles are baked stills. |
| SVG titles | Frontend | P2 | **Done** | — | `renderTitleImage` draws `spec.svgPath` via `QImageReader` (runtime Qt SVG plugin, no link dependency), aspect-fit under the text; missing/invalid files fall back to text-only with a log. Dialog has Import SVG…/Clear SVG; `svgToTitleSpec(svg, path, w, h)` records the source. `SvgTitle.*`, `TitleRenderer.*`, `TitleEditorDialog.*`. |

## Dependencies

- V2.1.2 OpenFX depends on the frei0r load path proving out (startup hook,
  registry, `ParamSpec` mapping — done and fixture-tested). V2.1.3 LADSPA
  depends on `AudioEffectChain` in the preview/export audio paths (done).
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
- `frei0r` adapter (opt-in) — startup hook, `BL_FREI0R_PATH` /
  `FREI0R_PATH` discovery, Inspector visibility, and fixture-backed
  `Frei0rAdapterTest.*` (3, `BL_BUILD_FREE0R=ON` only).
- **MainWindow teardown fix** — detach `UndoHistoryPanel` from the
  controller-owned `UndoStack` before QObject child destruction; regression
  `MainWindow.destroysCleanlyWithUndoHistoryPanel` (20 cycles).
- **v2.2 vertical slices** — `color.grade` effect + graph
  correction/curve/custom modes; motion tracking bridge + compositor
  `PosX`/`PosY`/`Scale` transform + Inspector group + source-frame decode;
  grouped title-template picker; SVG titles rendered via the Qt runtime image
  plugin with text fallback. Docs updated (`PLAN_V2.2.md`, user/developer
  guides, changelog).
- `AutoSubtitleDialog`, `ColorSettingsPanel`, title-template picker.

## Failed Tests

- None on the final gates: OFF **1127/1127** (`-j1`) and ON **1130/1130**
  (`ctest --test-dir build/linux-release-frei0r -j1`), 5 GL skips each.
- **Fixed (2026-12-04): `MainWindow` teardown abort.** Repeated tab tests
  aborted with `std::system_error` ("Invalid argument"). gdb pinned it to
  `UndoHistoryPanel::~UndoHistoryPanel` calling `UndoStack::removeStateCallback`
  on an already-destroyed recursive mutex: the panel is a later QObject child
  than the `ProjectController` that owns the stack, and Qt destroys children in
  creation order. `~MainWindow` now detaches the panel
  (`setUndoStack(nullptr)`) before children unwind. Regression
  `MainWindow.destroysCleanlyWithUndoHistoryPanel` runs 20 construct/destroy
  cycles; it was repeated 20× (400 cycles) and the 13 `TimelineTabs.*` tests
  were repeated 20× — all clean.
- **`JobManagerTest.ShutdownAbandonCancelsPending`** can still take ~15 min under
  a full run; tracked separately under Known Bugs.

## Known Bugs / Risks

- **`JobManagerTest.ShutdownAbandonCancelsPending` can hang under a full run**
  (observed in `linux-debug` and once in a baseline `linux-release -j8` run,
  ~15 min). Standalone it passes in 1 ms in debug and release. Load-/timing-
  dependent; not yet root-caused. The stale PIDs from 2026-11-30 are gone.
- **Sub-sequence preview is a follow-up.** Each timeline tab edits its own
  `Timeline` (so the project timeline is safe and undo works), and nested edits
  are mirrored into the project store for save/export. The Preview/Mixer still
  render the main project timeline while a sub-sequence tab is active; wiring
  the active tab into the preview pipeline is a separate task. Undo of an edit
  made in a tab that was since closed applies to the retained (hidden) timeline
  instead of the visible one — harmless but not visible.
- **Unwired v2 code.** `StabilizationAnalyzer` and `MultiCamClip` are still
  unit-test-only; `MotionTracker`, `ColorGradeGraph` and `SvgTitle` are now wired
  into preview/render/UI. `PitchCompensator` is wired into preview and export.
  Remaining unwired modules need an integration task before their features can
  be called done.
- **`BL_BUILD_FREE0R` defaults OFF**, so a normal build ships without the
  adapter and without any frei0r effects in the Inspector. Packaging that wants
  them must configure `-DBL_BUILD_FREE0R=ON` and ship the plugin directory; the
  loader stays opt-in because it `dlopen()`s arbitrary shared objects.
- **frei0r handles are never released.** `Frei0rPlugin` has no destructor, so
  `f0r_deinit`/`dlclose` are not called when the registry drops an effect
  (pre-existing; harmless for the process-lifetime singleton, relevant to
  repeated load/clear cycles). Follow-up.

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
  QSettings persistence/stale-id handling. `linux-release` is 1106/1106 green.
- **V2.1.2 frei0r** — **Done**: startup load, Inspector visibility, env/dir
  overrides, idempotent registration, and 3 fixture-backed adapter tests
  (option ON only; ON build 1130/1130). OpenFX has since landed as its own
  opt-in slice; LADSPA stays deferred.
- **V2.1.4 pitch compensation** — **Done**: streaming phase vocoder with exact
  block accounting, Fast/Quality tiers, default-off project setting persisted
  in `"settings"`, preview + export wiring, and Tools menu undo/sync. Pitch is
  preserved at 0.5x/2.0x within 2%; latency is 1.3 ms (Fast) / 5.3 ms
  (Quality) at 48 kHz. Reversed clips bypass compensation.
- **V2.1.2 OpenFX** — **Done**: vendored official headers (`third_party/openfx`,
  BSD-3-Clause), host-side property/image-effect/parameter suites, filter
  discovery (bundles, dirs, bare binaries), idempotent `openfx.*` registration,
  and BGRA↔RGBA render with double/integer/boolean parameters. 3 fixture-backed
  `OpenFXAdapterTest.*` (option ON only) cover discovery/catalog, idempotency,
  and pixel processing. Not hosted: generators/transitions, GPU/OpenGL,
  overlays, multi-input effects.
- **V2.1.3 LADSPA** — **Done**: vendored official `ladspa.h` (LGPL),
  `ladspa.<UniqueID>` discovery/registration, control-port `ParamSpec`
  mapping, and `AudioEffectChain` shared by preview playback and export
  mixdown (stereo once, mono per channel, reset on seek). 7 fixture-backed
  `LadspaHostTest.*` plus `Mixdown.LadspaInsertScalesClipAudio` (option ON
  only). Not hosted: surround layouts, >2 audio ports, audio generators.
- **MainWindow teardown crash** — **fixed and regression-tested**.
- Recommended next task: close out the v2.2/v2.3 foundation items still listed below (stabilization/motion-tracking integration, OCIO panel reachability, title rendering). Multi-cam, online resources and auto-subtitles now live in `PLAN_V3.0.md`.

## Next Actions

1. Run `linux-tsan` on the v2 batch and record the result here.
2. Triage the remaining v2.2/v2.3 **Foundation/Beta** items:
   stabilization applier, motion-tracking UI binding, OCIO panel entry point,
   title/SVG rendering. Multi-cam, online resources and auto-subtitles are
   deferred to `PLAN_V3.0.md`.
3. LADSPA follow-ups: expose control outputs, add an audio-generator path if
   one is ever needed, and cover the preview feeder with a fixture test.
