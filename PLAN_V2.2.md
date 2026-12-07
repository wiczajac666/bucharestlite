# Bucharest Lite — v2.2 Execution Plan: Grading, Tracking, Titles, SVG

Status: **implemented** (see each section for what shipped); awaiting the full
serial release gate. This plan turns four existing *foundations* into working,
tested features without expanding v2 scope into a new product area.

The four foundations were landed as headers + core algorithms but are not all
reachable from the editor:

| Area | Foundation today | Missing |
|---|---|---|
| Color grading | `ColorGradeGraph` (DAG, topo sort, JSON) and a BCG-only `applyFrame` | Graph is not used by preview/export; no saturation/temperature; no UI |
| Motion tracking | `MotionTracker` (SSD tracker) + `StabilizationAnalyzer` | No track→keyframe bridge, no UI, and the compositor ignores position/scale keyframes |
| Title templates | 20+ built-ins, dialog combo applies them | Picker is a flat list; no category grouping |
| SVG titles | `loadSvgTitle`, `TitleSpec::svgPath` | Renderer ignores `svgPath`; no import path in the editor |

Each work package below is a vertical slice: model → pipeline → UI where it
matters → tests. Features that need external services or model downloads stay
out (multi-cam, online resources, auto-subtitles are in `PLAN_V3.0.md`).

---

## V2.2.3a — Color grading effect (graph-backed)

**Goal:** a usable primary grade that runs identically in preview and export.

- New built-in effect `color.grade` ("Color Grade"):
  - Params: `brightness` (-1..1), `contrast` (0..3), `gamma` (0.1..5),
    `saturation` (0..3), `temperature` (-1..1 warm/cool).
  - `apply()` builds a one-node `ColorGradeGraph` from its params and calls
    `ColorGradeGraph::applyFrame`, so the graph is the single implementation.
  - Exposes `ParamSpec`s, so the Inspector renders sliders automatically.
- Extend `ColorGradeGraph`:
  - `Correction` nodes honour `brightness`, `contrast`, `gamma`,
    `saturation`, `temperature`.
  - `Curve` nodes apply a 256-entry LUT built from `points` (`[[x,y],...]`,
    0..1, piecewise-linear).
  - `Custom` nodes delegate to an `IEffect` id in `params["effectId"]` when
    the effect exists (allows LUT/wheels/levels as graph nodes later).
- Because the grade is an `EffectInstance`, it is undoable, serialized, and
  already exported by the same compositor path as other effects.

**Tests**
- Unit: brightness lifts mid-grey, saturation desaturates red, temperature
  warms/cools, curve LUT maps mid-tone.
- Unit: effect params round-trip and `ParamSpec` count/ids are stable.
- Offscreen UI: adding `color.grade` to a clip creates slider widgets.

**Out of scope:** a node-canvas editor. The graph is the runtime model; a
visual canvas can be layered on later without changing the effect contract.

---

## V2.2.2a — Motion tracking → position keyframes

**Goal:** select a region, analyze a clip, and get a visible, editable track.

- Compositor honours clip `PosX`, `PosY` and `Scale` keyframes:
  - `PosX`/`PosY` are pixel offsets; `Scale` is a uniform multiplier.
  - Applied to the clip layer *before* the effect chain, so masks/effects see
    the moved picture and both CPU and GL backends share the transform.
- Bridge `MotionTrack` → `KeyframeTrackSet`:
  - `bl::motionTrackToKeyframes(track, fps)` produces `PosX`/`PosY` samples
    keyed at clip-relative time; the first sample is the anchor.
  - Values are the **correction** that keeps the region where it started
    (inverse of the tracked delta), i.e. tracking stabilizes the region.
- Editor:
  - Inspector gains a "Motion Tracking" group: ROI X/Y/W/H, frame count,
    "Analyze" button, status label.
  - `PreviewEngine::decodeSourceFrames` / `PreviewPanel::decodeSourceFrames`
    decode the clip's *source* frames (not the composited preview), so
    re-running a track cannot chase its own correction.
  - `ClipEditController::setKeyframes` replaces the position tracks as one
    undo step.
- Documented limitation: translation only for the keyframe path; the tracker
  emits per-frame points, no rotation/scale yet.

**Tests**
- Unit: `motionTrackToKeyframes` direction, sample times, empty track.
- Render: a clip with PosX/PosY keyframes shifts by the expected pixels.
- Unit/UI: inspector exposes the tracking controls; empty ROI is rejected.

---

## V2.3.5a — Title templates polish

**Goal:** make the existing template catalog easy to browse.

- Group the dialog picker by category (separators + category-prefixed labels)
  and keep template ids stable.
- Add a small category filter is *not* needed; grouping is enough at this
  catalog size.
- Keep the live preview: selecting a template already fills every field and
  re-renders.

**Tests**
- Unit: every template has a category, unique id, and clamps exactly.
- Offscreen UI: picker contains every template id and groups do not reorder
  the catalog.

**Out of scope:** per-frame title animation. Titles are baked stills; a real
animated title needs a title *clip* renderer or keyframed transforms and is a
separate design decision.

---

## V2.2.2b — SVG title rendering

**Goal:** importing an SVG actually renders it.

- `renderTitleImage` renders `spec.svgPath` through Qt's SVG image plugin
  (`QImageReader`), aspect-fit and centred, under the text layer. No new link
  dependency: the runtime `libqsvg.so` plugin is already used by Qt image I/O.
  A missing/invalid file falls back to the text-only title (logged, no crash).
- `TitleEditorDialog` gains "Import SVG…" + "Clear SVG" controls; the live
  preview shows the result. `saveTitlePng` therefore bakes the SVG.
- `svgToTitleSpec` overload that records the source path.
- Document that SVG support depends on the platform's Qt SVG image plugin
  (`qt6-svg-plugins` on Linux, part of the usual Qt install elsewhere).

**Tests**
- Offscreen render: a temp SVG produces non-transparent pixels; text still
  renders on top; a missing path yields a valid (text-only) image.
- UI: import/clear buttons exist and update `spec().svgPath`.

---

## Sequencing and gates

1. SVG + title template picker (small, low risk).
2. Color grading effect + graph extensions.
3. Motion tracking (compositor transform + bridge + inspector + source decode).

Build each slice, run its targeted tests, then one serial release gate
(`ctest --preset linux-release -j1`) before committing the batch. `-j8` is
known to flake under load; `-j1` is authoritative.

## Acceptance

- Default build unchanged (no new required dependencies; SVG uses the runtime
  plugin).
- `linux-release` full suite green.
- New behaviour covered by unit/UI tests; limitations stated in the user and
  developer guides.

---

*Created: 2026-12-06. Source items: PLAN_V2.0 §V2.2.2, §V2.2.3, §V2.3.5 and
the SVG title foundation.*
