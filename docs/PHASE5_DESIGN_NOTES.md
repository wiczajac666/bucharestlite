# Phase 5 / v2 — Design Notes

## Nested sequences / containers — v2 P0

### Status: IMPLEMENTED (v2)

Nested sequence rendering shipped in commits `8c0b095` (compositor resolver hook)
and `6d7d2a4` (nest/unnest/flatten operations). The following items from this
design are complete:

- [x] `INestedSequenceResolver` interface — `include/bl_render/nested_sequence_resolver.hpp`
- [x] `NestedResolver` concrete impl — `src/render/preview_engine.cpp` (inline, depth limit 4)
- [x] Compositor `renderNested` call path — `src/render/compositor.cpp` (passive: clips with `nestedSequenceId` delegate to resolver)
- [x] `ProjectController` CRUD for nested sequences — `src/controller/project_controller.cpp`
- [x] `Timeline` UI operations (nest, unnest, flatten) — `src/ui/timeline.cpp` + `TimelineController::onTimelineNestAction()`
- [x] Backward-compatible serialization — `src/timeline/nested_sequence.cpp`

Depth limit: hardcoded at 4 (`depth > 4`). No stack overflow guard beyond that.

Allow a `Clip` to reference another `Sequence` (a "sub-sequence") instead of a
media item, so a group of clips can be edited as a reusable container and
rendered in place on the parent timeline.

### Model (already shipped in v1.11.0)
- `Clip::nestedSequenceId` (`std::optional<std::string>`), serialized
  backward-compatibly (`"nestedSequenceId"` key, absent → none) and included in
  `operator==`.
- `NestedSequence` struct (`id` + `Sequence`) stored in
  `ProjectData::extensions["sequences"]` via `loadNestedSequences` /
  `storeNestedSequences` (`include/bl_timeline/nested_sequence.hpp`).
- Rendering/UI deferred to v2.

### Interface specs (v2)

#### 1. NestedSequenceResolver
A new abstract interface in `bl_render` (or `bl_timeline`) that the compositor
uses to obtain a rendered frame for a sub-sequence:

```cpp
class INestedSequenceResolver {
public:
    virtual ~INestedSequenceResolver() = default;
    // Render the sub-sequence `sequenceId` at source time `t` into a
    // CompositorResult of size (w, h). Returns an error if the id is unknown
    // or the depth limit is exceeded.
    virtual Result<CompositorResult> renderNested(
        const std::string& sequenceId, Time t,
        uint32_t w, uint32_t h, int depth) = 0;
};
```

#### 2. Compositor changes
- `Compositor::create` gains an optional `INestedSequenceResolver*` (nullable;
  null disables nested rendering, clips with `nestedSequenceId` render as
  transparent).
- In the per-clip pass, when `clip.nestedSequenceId` is set, instead of
  calling `IDecodeProvider::getFrame`, call `resolver->renderNested(...)` with
  `depth + 1`. If depth exceeds the limit (4), skip the clip.
- The sub-sequence's source time maps from the parent clip's timeline position:
  `subTime = clip.source.sourceIn + (t - clip.timelineStart)` scaled by the
  clip's speed, clamped to `[sourceIn, sourceOut]`.
- The parent clip's effects/masks/transforms apply on top of the sub-sequence's
  composited output (treated as the source frame).

#### 3. IDecodeProvider extension (alternative)
Instead of a separate resolver, extend `IDecodeProvider` with
`getNestedFrame(sequenceId, sourceTime, w, h)` defaulting to "not supported".
`MediaDecodeSource` implements it by delegating to the resolver. The compositor
prefers the resolver when available.

#### 4. ProjectController (undoable CRUD)
```cpp
bool addNestedSequence(const NestedSequence& ns);   // refuses duplicate id
bool removeNestedSequence(const std::string& id);   // refuses if referenced by a clip
bool updateNestedSequence(const NestedSequence& ns); // replaces by id
std::optional<NestedSequence> nestedSequence(const std::string& id) const;
std::vector<std::string> nestedSequenceIds() const;
```
Each mutation is a single `FunctionCommand` (undoable). Removing a sequence
that is still referenced by a clip is refused with a status message.

#### 5. Tabbed timeline UI
- `TimelinePanel` gains a "target sequence" concept: `setSequence(Timeline*)`
  / `sequence()` already exists via `controller_->timeline()`. A new
  `SequenceTabWidget` (or `QTabWidget` in `MainWindow`) holds one `TimelinePanel`
  per open sequence (parent + sub-sequences).
- Double-clicking a nested clip switches to that sub-sequence's tab (creates
  the tab if not open).
- A "Back to parent" breadcrumb / tab switch returns to the parent.
- The active tab's timeline is the one that receives edits, playhead sync, and
  the source monitor's insert/overwrite.

#### 6. Flatten on export
- Before rendering, `ExportRunner` walks the sequence and replaces each nested
  clip with the sub-sequence's clips (offset by the nested clip's
  `timelineStart` and scaled by its speed), applying the parent clip's effects
  to each inlined clip. This keeps the export path single-pass and avoids
  recursion in the encoder.

#### 7. Nest / unnest actions
- `Timeline → Nest Selected Clips`: creates a `NestedSequence` from the
  selected clips (their relative positions preserved), replaces them with a
  single nested clip spanning the selection's extent.
- `Timeline → Unnest Clip`: replaces a nested clip with the sub-sequence's
  clips inlined at the nested clip's position.

### Data flow
```
Parent TimelineSnapshot
  └─ Clip (nestedSequenceId = "sub-1")
       └─ Compositor per-clip pass
            └─ INestedSequenceResolver::renderNested("sub-1", t, w, h, depth)
                 └─ Sub-sequence Compositor::renderFrame(subSnapshot, subT, provider)
                      └─ (depth+1; stop at 4)
```

### Interaction with preview render cache
The render cache key (time + size) is unchanged; nested frames are cached under
the same key because the cache is cleared on any edit (which bumps the
generation). No separate cache for sub-sequences.

### Interaction with proxies
Proxies apply to media items, not sub-sequences. A nested clip's sub-sequence
renders at full resolution; proxy toggles do not affect it.

### Testing (v2)
- Model round-trip (done in v1.11.0).
- Render parity: nested clip output == flattened equivalent.
- Undo: nest/unnest are single undo steps.
- Depth limit: recursion beyond 4 renders transparent.
- Flatten on export: exported frames match preview.

### Approval gate
Review this design note before any code generation (per ORCHESTRATOR.md §4).

---

## Multi-cam workflow — v2 P1 (deferred)

See `docs/PLAN_V2.md` §P1. No model changes in v1; design note only.

### Sync/group model
A multi-cam source is a single media item carrying N video angles + a reference
audio track, or a group of synced media items. A `MultiCamClip` holds an active
angle index and switches the underlying stream without changing timeline
position. Sync points come from timecode or an audio cross-correlation spike.

### Angle switching UI
A viewer grid shows all angles; clicking an angle cuts a new segment with that
angle (Kdenlive-style). Flatten collapses angles to a single clip.

### Export
Export honours the chosen angle per segment.

### Approval gate
Review before implementation.

---

## Audio pitch compensation — v2 P2 (deferred)

See `docs/PLAN_V2.md` §P2. Feasibility spike required first.

---

## Track compositing / effects toggles — v2 P3 (deferred)

See `docs/PLAN_V2.md` §P3.

---

## Razor split across selected/linked tracks — v2 P4 (deferred)

See `docs/PLAN_V2.md` §P4.