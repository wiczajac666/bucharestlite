# Phase 5 — Design Notes (Nested Sequences & Multi-cam)

## Nested sequences / containers — DEFERRED (v2)

**Model representation.** A `NestedClip` would reference another `Sequence` by id
rather than a media item. The timeline model already has `Sequence` and
`Timeline`; nesting needs a registry of sub-sequences in `ProjectData`
(`extensions["sequences"]`) plus a `Clip::nestedSequenceId` field. Rendering
would recurse into the sub-sequence's compositor pass at the clip's in/out
window, applying the parent clip's transforms/effects on top.

**Edit semantics.** Double-clicking a nested clip would open the sub-sequence in
a tabbed timeline (new `TimelinePanel` instance bound to a `Timeline` for
that sequence). Edits inside propagate to the stored sequence; the parent sees
the updated duration. Flatten/render would inline the sub-sequence's clips
into the parent for export.

**Why deferred.** Requires UI for tabbed timelines, deep undo scoping, and
export recursion; risk of regressions in the single-sequence invariant that the
rest of the codebase assumes. Recorded as v2 scope. The model hook
(`Clip::nestedSequenceId`, empty by default) is reserved but not consumed in v1.

## Multi-cam workflow — DEFERRED (v2)

**Sync/group model.** A multi-cam source is a single media item with multiple
audio/video streams (or a group of synced media items). A `MultiCamClip` would
hold an active angle index and switch the underlying stream without changing
timeline position. Sync points come from timecode or an audio cross-correlation
spike.

**Angle switching UI.** A viewer grid shows all angles; clicking an angle cuts
a new segment with that angle (Kdenlive-style). Flatten collapses angles to a
single clip.

**Why deferred.** Needs a multi-stream demuxer path, a dedicated viewer widget,
and angle-aware export. Out of v1 scope per `ARCHITECTURE.md` §1. Recorded as
v2 scope; no model changes in v1.