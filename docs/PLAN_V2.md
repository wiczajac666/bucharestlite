# Bucharest Lite — v2 Feature Plan

Draft roadmap for the work deferred from v1 (see `docs/PHASE5_DESIGN_NOTES.md`
and `docs/TODO_EDITING_TIMELINE.md`). Rows ordered by priority; each item
needs a short design note before implementation (per the v1 roadmap rules).

## P0 — Nested sequences (rendering + UI)
- [ ] Tabbed timeline: open a sub-sequence in a new tab bound to its own
      `Timeline`; edits propagate to the stored `NestedSequence`.
- [ ] Compositor recursion: render a `Clip` with `nestedSequenceId` by
      evaluating the sub-sequence through a nested compositor pass, applying
      the parent clip's transforms/effects on top. Depth limit (e.g. 4).
- [ ] `NestedSequence` registry CRUD in `ProjectController` (undoable), plus
      "Nest Selected Clips" action and a media-bin entry for sub-sequences.
- [ ] Flatten on export: inline sub-sequence clips into the parent sequence.
- [ ] Tests: model round-trip (done), render parity, undo, depth limit.

## P1 — Multi-cam workflow
- [ ] Multi-stream demuxer path: a media item carrying N video angles + a
      reference audio track.
- [ ] Sync points from timecode or audio cross-correlation.
- [ ] Viewer grid + angle switching (cuts a new segment with the chosen angle).
- [ ] Flatten to a single clip on commit; export honouring the chosen angle.
- [ ] Tests: sync, switch, flatten, export.

## P2 — Audio pitch compensation
- [ ] Feasibility spike: evaluate a lightweight phase-vocoder / rubberband
      stage in `bl_audio` (TrackStrip or PlaybackAudioSource).
- [ ] If tractable: pitch-preserving speed changes in preview + export
      mixdown; otherwise document permanent deferral.
- [ ] Tests: pitch stability across speed changes.

## P3 — Track compositing / effects toggles
- [ ] Per-track compositing enable/disable + "disable all timeline effects"
      preview toggle (evaluate; implement if low-risk).

## P4 — Razor split across selected/linked tracks
- [ ] Optional modifier to split across selected/linked tracks; document
      behaviour.

## P5 — Online resources & plugin ecosystem
- [ ] OpenFX / frei0r / LADSPA plugin loading (architecture exists; loader TBD).
- [ ] Online resource integration (Pexels/Pixabay/Freesound) — v2+.

## Cross-cutting
- [ ] Each item: design note → implementation → tests → docs → commit.
- [ ] Version target: 2.0.0.