# Bucharest Lite — Developer Guide: Codec Plugins

This guide covers the Phase 1 codec plugin layer (PLG-1..PLG-9): the loadable
plugin ABI, how the FFmpeg-backed plugins are structured, the audio encode
constraints that trip people up, and how the plugin test harness works.

## Overview

A codec plugin is a `dlopen`-loadable shared module that exports a single
entry point `bl_get_codec_plugin()` returning a `BlCodecPlugin*`
(`include/bl_plugins/codec_plugin.h`, ABI v3). Bucharest Lite ships nine
FFmpeg-backed codecs as modules:

| Plugin | Codec | encoder | decoder | module output |
|--------|-------|---------|---------|---------------|
| PLG-1 | h264 | libx264 | h264 | `plugins/video/blh264.so` |
| PLG-2 | vp9 | libvpx-vp9 | vp9 | `plugins/video/blvp9.so` |
| PLG-3 | av1 | libsvtav1 | libdav1d | `plugins/video/blav1.so` |
| PLG-4 | theora | libtheora | theora | `plugins/video/bltheora.so` |
| PLG-5 | mpeg4 | mpeg4 | mpeg4 | `plugins/video/blmpeg4.so` |
| PLG-6 | aac | aac | aac | `plugins/audio/blaac.so` |
| PLG-7 | flac | flac | flac | `plugins/audio/blflac.so` |
| PLG-8 | vorbis | libvorbis | vorbis | `plugins/audio/blvorbis.so` |
| PLG-9 | opus | libopus | opus | `plugins/audio/blopus.so` |

## ABI contract (what every plugin must honor)

- **Video interchange format**: BGRA32 packed (bottom-up not assumed; the
  wrapper converts). Audio interchange: float32 planar (each channel is a
  plane of `sample_count` floats).
- **Ownership**: decoded/encoded buffers are produced through
  `cfg->host->alloc(size, userdata)` and freed by the host via
  `cfg->host->free(ptr, userdata)`. The plugin never frees host memory itself.
- **flush()** carries no metadata: trailing decoder flush frames and encoder
  EOF frames are count-only (no geometry/keyframe guarantees).
- **decode()** is one-packet-per-call. A server is not allowed to return
  `BL_DECODE_NEED_MORE_INPUT` to a DecoderBridge caller; use
  `thread_count = 1` and hand packets one at a time.
- **Encoder availability** is reported at `init()`; if the encoder cannot be
  opened the plugin still returns `BL_OK` from `init()` and `encode()` fails
  with `BL_ERR_ENCODE_FAILED` so callers can fall back.
- **`get_extradata()` (ABI v3, optional)** returns the encoder's codec private
  data — H.264 SPS/PPS, AAC `AudioSpecificConfig`, and so on. The buffer belongs
  to the plugin and is valid until `cleanup()`, so the host must copy it. A
  `NULL` slot means "this plugin has none" and the host must handle that; so must
  a query that returns `NULL` because the encoder has not published anything
  yet. To get H.264 to publish at all the host must set
  `BlCodecConfig::enc_flags |= BL_ENCFLAG_GLOBAL_HEADER`: libx264 otherwise
  repeats SPS/PPS in-band on every keyframe and leaves `extradata` empty. That
  is fine for MP4 (movenc re-extracts them from the first packet) but Matroska
  needs them in `CodecPrivate` up front. Note the timing: a muxer writes its
  header in `open()`, so query right after `init()` — with
  `BL_ENCFLAG_GLOBAL_HEADER` every encoder here publishes there, but an encoder
  that only fills `extradata` alongside its first packet would need the header
  write deferred instead.

## FFmpeg wrapper (`src/plugins/ffmpeg/ffmpeg_plugin_common.c`)

All nine plugins are thin descriptors on top of one shared static library.
Each descriptor sets a `BlFfmpegProfile`:

```c
static const BlFfmpegProfile kProfile = {
    /*decode_id*/ AV_CODEC_ID_H264,
    /*decode_name*/ "h264",
    /*encode_id*/ AV_CODEC_ID_H264,
    /*encode_name*/ "libx264",
    /*encode_fallback_name*/ NULL,
    /*enc_pix_fmt*/ AV_PIX_FMT_YUV420P,      /* video */
    /*enc_sample_fmt*/ AV_SAMPLE_FMT_S16,     /* audio */
    /*encode_options*/ kOptions,
    /*caps_flags*/ 0u,                        /* or BL_FLAG_LOSSLESS */
    /*file_extensions*/ kExtensions,
    /*is_video*/ 1,
};
```

The wrapper:

1. Opens the decoder (`decode_name`) and encoder (`encode_name`, falling
   back to `encode_fallback_name`) against the `decode_id`/`encode_id`.
2. Open is **best-effort**: codecs that need container extradata
   (theora/vorbis/opus with raw packets) fail `avcodec_open2` at `init()`;
   the wrapper tolerates that, leaving the decoder NULL until extradata is
   attached via `cfg->extradata`/`cfg->extradata_size`. `decode()` returns
   `BL_ERR_DECODE_FAILED` until then.
3. Decode: per-call frame → swscale to BGRA32 (video) or swresample to FLTP
   (audio) → `host->alloc`.
4. Encode: converts the interchange frame to the encoder's native format and
   forwards to `avcodec_send_frame`.
5. Captures `AVCodecContext::extradata` into a plugin-owned copy (after
   `avcodec_open2`, and again after the first received packet, since a few
   encoders only publish parameter sets once a packet exists) so
   `get_extradata()` can hand them to the host. With `BL_ENCFLAG_GLOBAL_HEADER`
   set, every encoder this project ships publishes at `avcodec_open2`, which is
   what lets `ExportEngine::configureMuxer()` hand the bytes over before the
   muxer writes its header.

### The audio encode feed (read this)

`feed_one_audio_slice()` + `push_pending_samples()` implement a pending
sample batch. Incoming audio is appended to a planar FIFO and consumed in
**full `frame_size` granules** only. Why:

- `libvorbis` rejects any frame larger than its `frame_size` (64 at 48 kHz);
  the generic `avcodec_send_frame` check fails such frames outright.
- `libopus` **rejects mixed-size frames**: it internally rewrites the audio
  from `frame->data[0]` into a reusable sample buffer and produces a packet
  per `send_frame`; sending 960 then 64 then 960 triggers `EINVAL` on the
  second 960.
- Sending too much input in one burst makes `avcodec_send_frame` return
  `EAGAIN` when the encoder's internal buffering fills up.

Therefore `encode()` never hard-fails on `EAGAIN`: it stops, keeps the
remainder pending, and the next `encode()` (or `flush()`) continues. At
`flush()`, the sub-`frame_size` remainder is pushed as the **final, small
frame** before the EOF marker (`avcodec_send_frame(NULL)`).

In practice for the shipped plugins:

- aac/flac/vorbis: each 1024-sample chunk maps to exact granules, no
  remainder.
- opus (frame_size 960): a 1024-sample chunk sends one full granule and the
  64-sample remainder stays pending until the next call; the flush tail is
  the final small frame.

### Per-codec notes

- `av1`: the native `av1` decoder in some FFmpeg builds (e.g. Debian) is
  hardware-gated ("Your platform doesn't support hardware accelerated AV1
  decoding"); `av1_plugin.c` uses `libdav1d` for decode. `libsvtav1` also
  requires both dimensions >= 64, so round-trip tests use 128x64.
- `opus`: encoder sample format must be `AV_SAMPLE_FMT_S16` or
  `AV_SAMPLE_FMT_FLT` (FLTP is rejected); set a `frame_size` option (960 =
  20 ms @ 48 kHz) so granule accounting is deterministic.
- `flac`: declared `BL_FLAG_LOSSLESS`; a `frame_size` option pins framing so
  input decodes back to the exact s16 quantization of the source.
- `vp9`: `cpu-used` is clamped to the valid 0..9 range.

## Building and staging

CMake (`src/plugins/CMakeLists.txt`) builds every module with
`POSITION_INDEPENDENT_CODE` (the shared `bl_ffmpeg_plugin_common` static lib
needs PIC to link into MODULEs) and writes them to:

```
<build>/plugins/video/bl<name>.so
<build>/plugins/audio/bl<name>.so
```

Tests re-stage those into `<build>/tests/unit/plugins/…` via the
`bl_core_tests_plugins` ALL target. That copy is stamp-ordered against the
real MODULE targets (`h264 vp9 av1 … opus`) — depend on a custom aggregate
target instead and stale binaries will silently leak into the test dir.

## Testing

`tests/unit/test_codec_plugins.cpp` exercises every plugin through the real
dlopen ABI:

- `CodecPlugins/VideoRoundTripTest` — h264/vp9/av1/theora/mpeg4 raw encode ->
  decode geometry checks.
- `CodecPlugins/AudioRoundTripTest` — aac sample-count round trip.
- `CodecPlugins/AudioLosslessRoundTripTest` — flac decodes to the exact s16
  quantization of the input (eps = 1/32767 + 1e-5 per sample).
- `CodecPlugins/ExtradataCodecTest` — theora/vorbis/opus decoded from
  container fixtures (`tests/media/test_video_theora.ogv`,
  `test_audio_vorbis.ogg`, `test_audio_opus.opus`); extradata and params come
  from a libavformat probe (`probeContainer()`), packets via `Demuxer`.
- `CodecPluginTest.StandaloneEncodersProducePayload` — encode-only
  emissions for theora/vorbis/opus.
- `CodecPluginTest.*` — plugin registry loading, Annex-B fixture through
  DecoderBridge.

Run the sweep the same way the project gates CI:

```
cmake --preset linux-debug   && cmake --build --preset linux-debug   && ctest --preset linux-debug
cmake --preset linux-release && cmake --build --preset linux-release && ctest --preset linux-release
cmake --preset linux-tsan    && cmake --build --preset linux-tsan    && ctest --preset linux-tsan
```
## GUI (bl_ui)

The Qt6 frontend lives in `src/ui/` (built when `BL_BUILD_UI=ON` and Qt6 is
found). `bl_lite` is the application entry point; `bl_ui` is a static library
holding the application shell.

Layout:

- `app/main.cpp` — `QApplication` entry (`bl_lite`).
- `app/main_window.hpp/.cpp` — dockable `QMainWindow` shell with action bar,
  dark/light theme and `QSettings`-backed layout/geometry/theme persistence.
  Inject a `QSettings*` in the constructor for isolated test state.
- `app/project_controller.hpp/.cpp` — owns the open document: `bl::ProjectData`,
  the `bl::Timeline` and the `bl::UndoStack`. Persistence goes through
  `bl::core::ProjectRepository`; the timeline is serialized inside
  `project.extensions["timeline"]` so a `.blproj` round-trips both documents.
  Mutations (rename, media-bin add/remove) are pushed to the undo stack.
- `app/theme_manager.hpp/.cpp` — dark/light stylesheet builder.
- `panels/*` — dockable panels. The Inspector (UI-5), Media Bin (UI-4),
  Timeline (UI-2), Preview (UI-3), Mixer + master fader (UI-7) and the Export/
  batch dialogs (UI-6) are all real implementations described below; no
  placeholder panels remain.

GUI tests run headless through the offscreen QPA platform:

```
cmake --preset linux-debug
cmake --build --preset linux-debug --target bl_ui_tests bl_lite
QT_QPA_PLATFORM=offscreen ./build/linux-debug/tests/ui/bl_ui_tests
```

`MainWindow.*` covers dock creation, dirty-tracking on the window title, undo/
redo action enablement, and layout/theme persistence across windows.
`ProjectController.*` covers document creation, undoable mutations, and
save/load round-trips through `ProjectRepository`.

## Timeline panel (UI-2)

The Timeline replaces the UI-2 placeholder. Three layers:

- `panels/timeline_edit_controller.hpp/.cpp` — **Qt-free** edit logic. Every
  mutation validates on the flat track index (video lanes first, then audio
  lanes) before pushing a **single** `FunctionCommand` onto the project undo
  stack; `undoChanged` from the stack triggers a full panel rebuild. Covers
  move/trim/ripple-trim/split/remove, group-move (keeps relative offsets),
  and snapping (6 px tolerance). Single-clip drags may land on *any* other
  track — kind-mismatch drops are validated by `canPlaceAt`, not rejected.
- `panels/timeline_items.hpp/.cpp` — `QGraphicsItem` scene primitives: `Ruler`
  (tick marks + non-drop timecode at 1s intervals), `Playhead`, `SnapIndicator`,
  `Marker`, `Lane`, and `Clip` (6 px left/right trim zones, transition hatch on
  the out edge when `transitionSpec` is set, `»S«` badge for subtitled clips,
  live `previewRect` overlay during move/trim).
- `panels/timeline_panel.hpp/.cpp` — `TimelinePanel` (snap checkbox, zoom
  buttons/label, playhead, selection `QSet<ClipId>`, time↔x helpers,
  `rebuildFromModel`) hosting `TimelineView` and `TrackHeader`. `TrackHeader`
  is a fixed-width lane-titles column whose vertical scrollbar is synced to
  the view's so titles stay glued to their lanes.

Scene geometry (see `timeline_geometry`): origin at ruler top-left,
`kRulerHeight = 26`, video lanes 44 px, audio lanes 36 px, view space px =
`frame * pixelsPerFrame` with the playhead at 0. Zoom clamps to 0.25–64
px/frame (default 6).

`TimelineView` owns the gesture state machine:

| Input | Action |
|-------|--------|
| click | select clip |
| Ctrl/Shift click | toggle selection |
| empty-lane drag | marquee (Ctrl/Shift merges) |
| clip drag | move; drop on any track (undoable) |
| edge drag | trim; Shift = ripple |
| ruler drag | scrub playhead |
| Delete | non-ripple delete |
| Backspace / Shift+Delete | ripple delete |
| S | split at playhead |
| Ctrl+A | select all clips |
| Ctrl+wheel | zoom (centered on cursor) |

Every gestures triggers `undoChanged` mid-gesture; the rebuilding panel calls
`TimelineView::cancelActiveGesture()` so a drag/trim releasing into a rebuilt
scene can't read a stale item.

Keyframe/undo gotchas for gesture tests:
- **Frame-quantization**: `Time` arithmetic (ripples in particular) produces
  rational fractions of a frame. Compare by `llround(seconds * fps)`-style
  frame helpers, never exact `Time` equality.
- **Flat indexing**: `flat = videoTrackIndex` then `tracks().size() +
  audioTrackIndex`; the shared test fixture (1 video + 1 audio) therefore has
  video lane 0 and audio lane 1. `Fixture::find(name)` scans *both* kinds —
  assert presence via absence on the source lane, not on emptiness of the
  search.

`TimelinePanel.*`/`TimelineEditController.*` cover: clip/marker rendering,
click/Ctrl-multi/marquee selection, move (incl. cross-kind to the audio lane)
with undo, trim/ripple-trim undoability, Delete-vs-Backspace semantics, split
at playhead, ruler scrub, zoom clamping + rebuild, and scene refresh after
undo/redo. `TimelineEditController` runs offscreen-free as plain unit tests.

**TSan note**: the offscreen QPA platform and QTest's event machinery spawn
pooled threads whose internal `QArrayData` allocator traffic races inside
`libQt6Core`/`libQt6Gui` (not in app code). The `linux-tsan` *test preset*
sets `TSAN_OPTIONS=ignore_interceptors_accesses=1`, which filters
interceptor-only allocation races while still reporting any race whose
accesses have real app/`bl_*` frames. Re-run the full GUI suite under tsan
after touching the gesture handlers.

## Preview panel (UI-3)

The Preview dock composits the timeline to a `QImage` on the main thread
(no GPU yet — GL rendering is deferred). Three layers:

- `transport/transport_controller.hpp/.cpp` — **Qt-free** transport state
  machine. Play/pause/stop, `tick(Duration)` advances the playhead by wall
  clock (auto-pauses at the end), `stepForward`/`stepBackward` move exactly one
  frame at the sequence fps (clamped to `[0, duration]`), notify handlers
  (`setPlayheadHandler`/`setStateHandler`) fire on every change. Drives a
  33 ms `QTimer` in the panel.
- `bl_render::PreviewEngine` (`src/render/preview_engine.cpp`) + `MediaDecodeSource`
  (`src/render/media_decode_source.cpp`) — CPU backend. `FrameCache` keys by
  `(mediaItemId, frame, outputSize)`; `MediaDecodeSource` lazily opens a
  `Demuxer` per media item, looks the decoder up in `CodecRegistry` and
  feeds packets until the requested frame is covered, seeking backward when the
  requested frame precedes the current position. When a seek lands mid-GOP it
  decodes from the previous keyframe; an in-flight `DecoderBridge::flush()` is
  used on divergence so stale decode state can't bleed into the requested
  frame. Container codecs decode from EXTRA data (`avcodec_parameters`) instead
  of `AVCodecContext.priv_data` re-initialization.
- `panels/preview_panel.hpp/.cpp` — `PreviewSurface` + `PreviewPanel`.
  Compositor output (BGRA `Format_RGB32`) is copied into a `QImage` via
  `raw.copy()` — BGRA memory order already matches little-endian RGB32, so no
  channel shuffle is needed. `PreviewPanel` owns a `TransportController`, a
  33 ms `PreciseTimer` `QElapsedTimer`-driven tick loop, a timecode label
  (`previewTimecode`), and rebuilds the engine when the project or the base
  sequence settings change.

Playhead sync is bidirectional and recursion-safe: MainWindow connects
`PreviewPanel::playheadChanged → TimelinePanel::setPlayhead` and
`TimelinePanel::playheadChanged → PreviewPanel::setPlayheadFromTimeline`.
`TransportController::setPlayhead` is a no-op when the position is unchanged,
so a scrub pushed down to the transport doesn't echo a second `playheadChanged`
back up. Timeline edits (`TimelinePanel::timelineChanged`) pull
`PreviewPanel::onTimelineChanged`, which re-derives the sequence duration and
re-renders the current frame without moving the playhead.

The render backend is intentionally simple today: playhead-tick rendering,
no dropped-frame policy, no A/V sync (real audio + sync are AUD-3/UI-6), and
no GPU path (RND-1).

**Time-keeping gotchas** (learnt the hard way):
- FFmpeg streams report `AVRational time_base` as *seconds per tick*;
  `bl::Time` stores *ticks per second*. Converting requires
  `Rational::make(time_base.den, time_base.num)` — swapping `num`/`den`
  inflates every frame to ~576x its true time, so a seek to frame 12 stalls at
  frame 0 and every requested time renders the same picture.
- `avg_frame_rate` can be legitimately unknown (`{0,1}`). `Rational::valid()`
  only checks the denominator, so decode code must also reject zero rates and
  fall back (e.g. `{24,1}`) or every cache key collapses to time 0.
- Stepping one frame at 23.976/29.97 into a microsecond-rate playhead rounds
  (`roundHalfEven`), so compare stepped positions with `EXPECT_NEAR(..., 1e-6)`,
  not exact `Time` equality.

## Audio pitch compensation (V2.1.4)

Optional, default-off pitch-preserving speed changes live in `bl_audio` and are
used by both the preview feeder and the export mixdown.

- `PitchCompensator` (`include/bl_audio/pitch_compensator.hpp`) is a streaming
  phase vocoder. `configure(speed, quality)` builds the FFT plan (64-point
  `Fast`, 256-point `Quality`); `pushPlanar/pushInterleaved/pushSilence` accept
  arbitrary block sizes, and `pullPlanar/pullInterleaved` always return exactly
  the requested number of frames. `inputFramesForOutput()` is the exact
  cumulative input needed for a given cumulative output:
  `ceil((pulled + out) * speed) + latency`, where `latency` is one FFT frame.
  `available()` reports decoded output frames; `reset()` clears the analysis
  buffer, overlap-add tail and counters. Speed 1.0 is a byte-exact pass-through.
- `PitchStretcher` (`include/bl_audio/pitch_stretcher.hpp`) is the block
  adapter used by callers. It tracks logical pushed/pulled frames (including
  padding) so the latency priming silence can never drift block accounting,
  exposes `inputFramesNeeded(out)`, and pads short pulls with silence.
- Algorithm details: analysis/synthesis hops are anchored at FFT/4 for speed
  > 1 and speed < 1 respectively and rounded to integers per frame; phase
  advance uses the actual integer hops, overlap-add is normalized by the sum of
  squared Hann windows, and the real output is produced by Hermitian mirroring.
  No new dependency; `BL_BUILD_RUBBERBAND` stays unwired.
- **Preview** (`src/ui/panels/preview_panel.cpp`): when
  `settings.pitchCompensation` is on and `|speed - 1| > 1e-6`, the feeder uses
  a per-clip `ClipStretchState` (`audioStretchers_`, keyed by clip id) plus two
  reused `AudioBuffer` scratch planes. It resets on seek/flush/reader reset.
  With the setting off, or for reversed clips, the original v1 path runs
  unchanged.
- **Export** (`src/export/mixdown_audio_renderer.cpp`): `TimelineMixdownOptions`
  carries `pitchCompensation` / `pitchCompensationQuality`; each `ActiveClip`
  owns a `PitchStretcher`. Input is fed in `blockSamples` chunks clamped to
  `srcOut` and padded with silence past the trim. The settings flow
  `ExportRunner::Input` → `ExportWorker::Request`; batch export reads them via
  `BatchExportDialog::AppContext::settingsOf`.
- **Persistence/UI**: `ProjectSettings::pitchCompensation{false}` and
  `pitchCompensationQuality{Fast}` serialize in the existing `"settings"`
  object as `"pitchCompensation"` and `"pitchCompensationQuality":
  "fast"|"quality"`; unknown quality strings fall back to Fast. **Tools → Pitch
  Compensation** and the exclusive quality submenu mutate the setting through
  `ProjectController` `FunctionCommand`s (one undo step, no-op when unchanged)
  and stay in sync via `projectChanged`/`undoChanged`.
- **Known limitation**: reversed clips bypass compensation and keep the v1
  reverse/speed path. Pitch preservation with reverse would require
  reverse-then-stretch at the source boundary; deferred.

## Media Bin panel (UI-4)

The Media Bin dock lists the imported media of the open project. `ProjectData`
owns the rows (`std::vector<MediaBinItem>{id, path, name}`); the panel does **no
decoding** — a bin entry is just a name + id. All mutation flows through the
`ProjectController` undo stack:

- `ProjectController::addToMediaBin(path)` / `removeFromMediaBin(id)` each push
  a single `FunctionCommand` and then emit `projectChanged()`.
- `MediaBinPanel` holds a `ProjectController*`, connects `projectChanged()` →
  `reload()`, and rebuilds its `QListWidget` from `controller_->mediaBin()`.
  Because add/remove/undo/redo/open/new all funnel through `projectChanged`,
  the list stays consistent without panel-level state.

Stable identity: each `QListWidgetItem` stores the media-bin `id` in
`Qt::UserRole`. Look it up via `selectedId()` and pass it back to
`removeFromMediaBin` rather than matching on the display name (names are not
guaranteed unique).

Rows also show a first-frame thumbnail and a metadata detail line. Both are
produced off the GUI thread by `MediaBinThumbnailEngine` (`bl_render`), a
Qt-free `JobManager`-backed cache that mirrors `AudioMeterEngine`:
`readThumbnail()` opens the file through the codec-plugin registry, decodes the
first video frame and box-filters it down to at most 96px wide, while
`describeMedia(StreamInfo)` formats the probed duration/resolution/codec.
`MainWindow` owns the engine, marshals `onReady` back onto the GUI thread and
pushes results into the panel via `MediaBinPanel::applyMediaInfo()`. The row's
DisplayRole stays the bare name — the detail line lives in
`kMediaBinDetailRole` and is drawn by `MediaBinItemDelegate` — so filtering and
drag behaviour are unchanged.

Decisions kept out of scope (documented): drag-and-drop **from the media bin
onto the timeline** ships (UI-10) — media rows carry their id via
`application/x-bucharest-media`; dropping probes the source once for duration
and stream kind, snaps the start, shows a placement ghost (green valid / red
overlap), routes video/audio to matching lanes and commits one undoable "Add
clip" command per drop through `TimelineEditController::addClip`.

## External media drops (file manager → bin / timeline)

Both panels also accept `text/uri-list`, which is what every OS file manager
publishes. `media_bin_detail::localFilePaths(const QMimeData*)` is the single
reader: it keeps only `isLocalFile()` entries and drops directories, so a
selection mixing files and folders still imports the files. Both panels keep
their own drag-enter/move/drop handlers and simply ignore any other payload.

`MediaBinList` is in `DragDrop` mode (it has to be, to receive drops at all) but
its `dragEnterEvent` rejects the internal `kMediaBinMime` payload on purpose:
accepting it would hand the row back to `QListWidget`'s own move handling and
let users reorder the bin by dragging. A row drag out of the bin is unaffected.

`TimelineView::DropSession` holds a **vector** of `DropCandidate`s — one per
dragged item — rather than a single id, so a multi-file selection works. Two
consequences worth knowing:

- **External files are probed on drag-enter, not on drop.** `startDropSessionFromFiles()`
  calls `MediaSource::probe` for every candidate so the ghost can show real
  durations. Nothing is imported until the commit, so a drag that is abandoned
  (`dragLeaveEvent`) leaves no media-bin entry behind. Probing N files on the
  GUI thread is a real cost for very large selections — it is the same blocking
  work UI-10 already did once per drag, just repeated per file.
- **The session must be snapshotted before the commit mutates anything.**
  `addToMediaBin`/`addClip` emit `projectChanged`/`timelineChanged`, the panel
  rebuilds, and the rebuild calls `cancelActiveGesture()` → `clearDropSession()`.
  `finishDropSession` therefore copies `dropSession_.items` into a local and
  clears the session *before* the first push. Reading the session after a commit
  is a use-after-clear (it asserted on `items.front()`).

Placement rules in `dropTargetAt()`: the first candidate must fit exactly on the
lane under the cursor (an occupied slot rejects the drop rather than silently
relocating it — the UI-10 behaviour), while later candidates of the same drag may
spill onto the next compatible lane. Validation runs against a **copy** of the
sequence into which each planned clip is inserted, so later candidates see the
space the earlier ones reserved.

An importing drop pushes its imports and clips inside one
`UndoStack::beginMacro`/`endMacro` pair, so a multi-file drop is one Ctrl+Z.
`UndoStack` asserts on nested macros, and the macro must begin and end on the
same thread — keep the pair tight around the commit.

The filter box is a plain substring match (case-insensitive) over the item
name, implemented in the widget-free `media_bin_detail::matchesFilter` helper so
it is unit-testable without a QApplication.

## Inspector panel (UI-5)

The Inspector dock replaces the UI-5 placeholder with a clip-property editor.
Like UI-2 it is built in three layers:

- **Model mutators** on `bl_timeline` (`Track`, then `Sequence`/`Timeline`
  wrappers, audio+video per method): `setClipName`, `setClipColorLabel`,
  `setClipSourceRange` (validates `sourceIn <= sourceOut`), `setClipGain`,
  `setClipPan`, `addClipEffect`/`removeClipEffect`/`reorderClipEffect`, and
  `setEffectEnabled`/`setEffectParams` (params must be a JSON object). All
  return a bool, find the clip by id, and reject out-of-range effect indices.
  Covered by `ClipInspectorMutators.*` in `tests/unit/test_timeline.cpp`.
- **`panels/clip_edit_controller.hpp/.cpp`** — **Qt-free** controller that
  mirrors `TimelineEditController`'s contract: flat-track addressing, validate
  against the model **before** pushing a single `FunctionCommand`, every
  redo/undo re-applies a model primitive. Signature details that matter for
  undo correctness:
  - `removeEffect` reinserts at the *original* index on undo (never appends).
  - `reorderEffect` undoes with the reversed move `(to, from)`.
  - `setKeyframe` on an existing frame restores its old value+interp; on a new
    frame it removes the frame.
  - `removeKeyframe` restores the exact prior keyframe.
  No-op mutations (same value) return `false` and push nothing.
- **`panels/inspector_panel.hpp/.cpp`** — the Qt widget. Constructor takes a
  `ProjectController*`; `showSelection(const QSet<ClipId>&)` is the entry point
  wired to `TimelinePanel::selectionChanged` by `MainWindow`. A `QStackedWidget`
  swaps a "Select a single clip" placeholder with the editor. **Single-clip
  editing only**: 0 or 2+ selected clips show the placeholder.

Sections built per clip, all driven through `ClipEditController` (thus all
undoable):
- **Name**: `QLineEdit` → `setClipName`.
- **Source/Timeline readouts**: source in/out, timeline start, duration.
- **Speed**: rate `num / den` spin boxes + reverse checkbox, committed by
  `ClipEditController::setSpeed` as one undoable retime; the preview compositor
  and audio mixdown share `Clip::sourceTimeAt` so sped-up or reversed clips play
  source-truthfully on the timeline.
- **Audio**: gain (dB → linear) + pan sliders, shown only for audio tracks
  (flat index >= `videoTracks.size()`).
- **Label**: 8 checkable color buttons → `setClipColorLabel`.
- **Keyframes** (list-based, not a curve editor): channel `QComboBox`
  (7 channels) + a time/value/interpolation table. `Add` appends at the last
  sample's time + one frame (time 0 when empty), `Remove` deletes the selected
  row, and editing the value cell calls `setKeyframe` preserving time+interp.
- **Motion Tracking**: region X/Y/W/H, frame count, Analyze + status. See
  *Motion tracking pipeline* below.
- **Effects**: `QListWidget` stack with Add (catalog menu), Remove, Up/Down
  reorder, an enable checkbox, and parameter sliders driven by the effect's
  `ParamSpec`s (raw JSON field fallback for spec-less effects).

MainWindow wiring: `inspectorPanel_` is constructed with `controller_` and the
dock holds it; the Mixer placeholder was replaced by the real `MixerPanel` +
`MasterFaderPanel` (UI-7), so no panel placeholders remain.

offscreen QPA coverage: `InspectorPanel.*` (10 tests: placeholder on /multi
selection, name editing, audio gain/pan for audio clips, add/remove/undo
keyframes, effect add/remove/toggle) plus the MainWindow system test asserting
the Inspector dock hosts a real `InspectorPanel`. UI tests run under
`linux-tsan` via `ctest --preset linux-tsan` (which injects
`TSAN_OPTIONS=ignore_interceptors_accesses=1` to filter Qt6-internal allocator
races such as `QArrayData::reallocateUnaligned`).

## Third-party video effects (frei0r)

The frei0r adapter (`src/plugins/frei0r/frei0r_adapter.cpp`) is **opt-in**
because it `dlopen()`s arbitrary shared objects. Configure a build with:

```sh
cmake -S . -B build/linux-release-frei0r -DCMAKE_BUILD_TYPE=Release \
      -DBL_BUILD_TESTS=ON -DBL_BUILD_EXPORT=ON -DBL_BUILD_FREE0R=ON
cmake --build build/linux-release-frei0r -j32
```

`BL_BUILD_FREE0R` defaults to **OFF**. In that configuration
`include/bl_plugins/frei0r_adapter.hpp` provides inline no-ops, so callers do
not need their own `#ifdef`s and the app still compiles and starts normally.
The adapter itself is Unix-only (`dlopen`/`dirent`); keep the option OFF on
Windows until a LoadLibrary path exists.

**Startup and discovery.** `src/ui/app/main.cpp` calls
`bl::loadFrei0rEffects()` after `QApplication` is constructed and before
`MainWindow` (which builds the Inspector's Add Effect menu). Directories are
searched in this order:

1. `BL_FREI0R_PATH` — Bucharest Lite extension, colon-separated.
2. `FREI0R_PATH` — upstream variable, colon-separated.
3. `$HOME/.frei0r-1/lib`, `/usr/local/lib/frei0r-1`, `/usr/lib/frei0r-1`.

Either environment variable *replaces* the default list, matching the upstream
`FREI0R_PATH` contract. Vendor subdirectories are scanned recursively. A
missing or unreadable directory is ignored; startup never fails because of
plugins. Loading is idempotent — an effect name already present in the registry
is skipped.

**Registration and UI.** Each filter registers as `frei0r.<plugin name>` in
`EffectRegistry`, so it appears in `InspectorPanel`'s Add Effect menu without a
dedicated code path: the menu iterates `EffectRegistry::catalog()` when the
panel is constructed. `catalog()` is computed on demand and is not cached, so
the startup ordering above is the only requirement.

**Frame and parameter mapping.** Only filter plugins with the BGRA8888 or
RGBA8888 colour model are wrapped. frei0r requires contiguous frames whose
width and height are multiples of 8; buffers with row padding or other
dimensions are staged through a padded copy, so the adapter never reads or
writes past the source frame. Numeric/boolean/colour/position parameters become
`ParamSpec` entries keyed `param_0`, `param_1`, … and default to 0.5/0.

**Tests.** `tests/fixtures/frei0r/frei0r_tint.c` is a minimal filter (one double
`Gain` parameter; 0.5 is identity, 1.0 doubles B/G/R) built as the CMake MODULE
library `frei0r_tint` into `<build>/tests/unit/frei0r/`.
`tests/unit/test_frei0r_adapter.cpp` (`Frei0rAdapterTest.*`) is compiled only
when `BL_BUILD_FREE0R=ON`; it calls
`bl::loadFrei0rEffectsFromDirectory()` so the environment is not involved,
asserts the id is in `catalog()`, instantiates through `EffectRegistry`, and
processes a 16×16 BGRA frame with a non-identity parameter.

## Third-party video effects (OpenFX)

The OpenFX adapter (`src/plugins/openfx/openfx_adapter.cpp`) is an **opt-in**
filter host. It is the same trust model as frei0r — plugins are arbitrary
shared objects — so `BL_BUILD_OPENFX` defaults to **OFF** and the build target
is a separate directory:

```sh
cmake -S . -B build/linux-release-openfx -DCMAKE_BUILD_TYPE=Release \
      -DBL_BUILD_TESTS=ON -DBL_BUILD_EXPORT=ON -DBL_BUILD_OPENFX=ON
cmake --build build/linux-release-openfx -j32
```

With the option OFF, `include/bl_plugins/openfx_adapter.hpp` supplies inline
no-ops and no OFX code is compiled. Like the frei0r adapter it is Unix-only
(`dlopen`/`dirent`); keep the option OFF on Windows until a `LoadLibrary` path
exists.

**SDK.** The official OpenFX headers are vendored under
`third_party/openfx/` (BSD-3-Clause, see `third_party/openfx/LICENSE.md`).
There is no system OFX SDK dependency, so the build works offline and on any
Linux distribution with `dlopen`.

**Scope.** The adapter implements the host side of the OFX image-effect API
needed by simple filters:

- suites: `OfxPropertySuiteV1`, `OfxImageEffectSuiteV1`, `OfxParameterSuiteV1`;
- context: `kOfxImageEffectContextFilter` only (no generators, transitions,
  general context, or multi-input effects);
- pixel formats: 8-bit RGBA (BGRA frames are converted in and out);
- render: CPU, single-threaded per plugin (plugins are serialised behind a
  mutex; `kOfxImageEffectPluginRenderThreadSafety` is not honoured yet);
- parameters: `double`, `integer`, `boolean` (and string values internally).
  Choice/colour/2D/3D/custom parameters are skipped rather than faked.

Effects that need GPU render, OpenGL, overlays, custom interact, or multiple
source clips are outside this scope; they will load only if they also declare
the filter context and 8-bit RGBA.

**Startup and discovery.** `src/ui/app/main.cpp` calls
`bl::loadOpenFXEffects()` before `MainWindow`. Directories:

1. `BL_OPENFX_PATH` — colon-separated (plus `OFX_PLUGIN_PATH` for compatibility).
2. `$HOME/.local/share/bucharest-lite/openfx` and `$HOME/.openfx`.
3. `/usr/local/lib/openfx`, `/usr/lib/openfx`, `/usr/lib64/openfx`.

`.ofx.bundle` directories, plain directories (up to four levels deep), and bare
`.ofx`/`.so` binaries are all accepted. `bl::loadOpenFXEffectsFromDirectory()`
loads from an explicit directory for tests and tooling. Loading is idempotent;
an already-registered effect id is skipped, and a library with no usable
plugin is `dlclose`d.

**Registration and parameters.** Each plugin registers as
`openfx.<sanitised plugin identifier>` in `EffectRegistry`, so it lands in the
Inspector's Add Effect menu through `catalog()`. `paramSpecs()` exposes the
plugin's double/integer/boolean parameters with their label, min/max (falling
back to display min/max) and default from the OFX property set.

**Rendering.** `apply()` converts the caller's BGRA frame with row padding into
a packed RGBA copy, creates an OFX instance, applies `params` by name via
`paramGetHandle`/`paramSetValue`, renders through `kOfxImageEffectActionRender`
with the standard time/clip-preference properties, then converts the output
back to BGRA. A plugin that fails to load, describe, create an instance, or
render is skipped or leaves the frame untouched — the pipeline never aborts on
a bad plugin.

Two deliberate limitations follow from `IEffect::apply` not carrying a time
base: plugins are rendered at time 0 with a constant 24 fps frame rate, and an
instance is created for each frame (so per-instance state does not survive
between frames). Keyframed/time-varying OFX parameters therefore evaluate at
their time-0 value; they are not faked or silently approximated.

**Tests.** `tests/fixtures/openfx/ofx_test_gain.cpp` is a real OFX filter
(one double `gain` parameter; 0.5 is identity, 1.0 doubles R/G/B) exporting
`OfxGetNumberOfPlugins`/`OfxGetPlugin`, built as the MODULE library
`ofx_test_gain` into `<build>/tests/unit/openfx/`.
`tests/unit/test_openfx_adapter.cpp` (`OpenFXAdapterTest.*`) is compiled only
when `BL_BUILD_OPENFX=ON`; it loads the fixture directory explicitly, checks
the catalog id, confirms repeated loads are idempotent, and renders a 16×16
BGRA frame with a non-identity parameter.

## Third-party audio effects (LADSPA)

The LADSPA host (`src/audio/ladspa_host.cpp` plus
`src/audio/audio_effect_chain.cpp`) is an **opt-in** audio-insert backend.
Plugins are arbitrary shared objects, so `BL_BUILD_LADSPA` defaults to **OFF**
and a separate build directory is used:

```sh
cmake -S . -B build/linux-release-ladspa -DCMAKE_BUILD_TYPE=Release \
      -DBL_BUILD_TESTS=ON -DBL_BUILD_EXPORT=ON -DBL_BUILD_LADSPA=ON
cmake --build build/linux-release-ladspa -j32
```

With the option OFF the header supplies inline no-ops and the chain is an
empty stub, so default builds and exports are unchanged. The host is Unix-only
(`dlopen`/`dirent`), matching the frei0r and OpenFX adapters.

**SDK.** `third_party/ladspa/ladspa.h` is the official LADSPA 1.1 header
(LGPL-2.1-or-later; see `third_party/ladspa/README.md`). It is an interface
definition only — no SDK code is linked into the application.

**Discovery.** `bl::loadLadspaEffects()` searches, in order:

1. `BL_LADSPA_PATH` (colon-separated),
2. `LADSPA_PATH`,
3. `$HOME/.ladspa`, `/usr/local/lib/ladspa`, `/usr/lib/ladspa`,
   `/usr/lib64/ladspa`.

Subdirectories are scanned up to three levels deep. Every `.so` exposing
`ladspa_descriptor()` is probed; plugins without at least one audio input and
one audio output are skipped, and a library that yields no usable descriptor is
`dlclose`d. Loading is idempotent: an id that is already registered is skipped.
`bl::loadLadspaEffectsFromDirectory()` loads an explicit directory for tests.

**Registration.** Each descriptor registers as `ladspa.<UniqueID>` with its
`Name` (or `Label`) as the display label. `main.cpp` mirrors the ids into
`EffectRegistry::registerAudioEffect()` so the Inspector's Add Effect menu lists
them next to video effects; the shared clip effect stack can therefore hold
both, and video code ignores `ladspa.*` ids.

**Parameters.** Control input ports become `ParamSpec` entries keyed
`port_<index>`. Bounds come from `LADSPA_PortRangeHint` (sample-rate hints are
scaled at 48 kHz for the UI), and defaults follow the LADSPA hint table
(minimum/low/middle/high/maximum/0/1/100/440, log-interpolated when the port is
logarithmic). Values are read from the effect's JSON at render time, falling
back to the plugin default, so old projects keep working.

**Rendering.** `AudioEffectChain` owns one instance per enabled `ladspa.*`
effect in a clip's stack. A stereo plugin runs once on the L/R pair; a mono
plugin runs once per host channel. The chain is rebuilt only when the enabled
id list changes (a cheap id comparison otherwise), and `reset()` re-activates
every instance after a seek so delay/reverb tails do not leak across
positions. Preview (`PreviewPanel::audioFeederLoop`) and export
(`TimelineMixdown`) both use the same class, so a plugin sounds identical in
both. Effects run before clip/track gain and pan, matching the order of the
video effect stack.

**Scope.** Only mono and stereo inserts are hosted. Surround layouts, plugins
with more than two audio inputs/outputs, and audio generators are skipped
rather than faked. Control *output* ports are connected but not exposed in the
UI.

**Tests.** `tests/fixtures/ladspa/ladspa_test_gain.c` exports a stereo and a
mono gain descriptor (UniqueIDs 91001/91002, control 0..2, default 1.0) and is
built as the MODULE library `ladspa_test_gain`. `tests/unit/test_ladspa_host.cpp`
(`LadspaHostTest.*`, 7 tests) covers discovery/catalog/bounds, idempotency,
stereo in-place gain, the default control, mono-per-channel operation, bypass
of disabled effects, and safe reset/unknown ids. `tests/ui/test_mixdown.cpp`
adds `Mixdown.LadspaInsertScalesClipAudio`, which proves the insert runs in the
export mixdown.

## Color grading pipeline

`ColorGradeGraph` (`include/bl_render/color_grade_graph.hpp`) is both a model
(DAG of `ColorNode`, topological order, cycle rejection, JSON round-trip) and
the pixel implementation. `ColorNode::apply` dispatches on `ColorNodeType`:

- `Correction`: brightness (−1..1), contrast (0..3), gamma (0.1..5),
  saturation (0..3), temperature (−1..1). Brightness/contrast/gamma are built
  into a 256-entry LUT; temperature multiplies red/blue (warm lifts red, cool
  lifts blue); saturation interpolates each channel toward Rec.709 luma.
  Buffers are **BGRA**, and the code names channels accordingly.
- `Curve`: piecewise-linear 256-entry LUT from `params["points"]`
  (`[[x,y], ...]` in 0..1). Points are sorted; one point or none is identity;
  x beyond the endpoints clamps to the nearest endpoint.
- `Custom`: delegates to `EffectRegistry::find(params["effectId"])`, passing
  `params["params"]` through. `color.grade` is rejected so a node cannot recurse
  into itself.
- `Source`/`Output` are pass-through markers for a future graph editor.

`ColorGradeGraph::applyFrame` validates, walks the topological order and calls
every non-bypassed node. The built-in `color.grade` effect
(`src/render/effect.cpp`) wraps a one-node `Correction` graph, so the Inspector
slider path and the graph path share one implementation. Because the grade is
an ordinary `EffectInstance`, undo, project serialization and export come for
free. There is **no node-canvas editor**; `ColorNodeType` and the JSON model are
the extension point for one.

Tests: `tests/unit/test_color_grade_graph.cpp` (`ColorGradeGraphTest.*` +
`ColorGradeEffectTest.*`) covers DAG validation/order/JSON, saturation,
temperature, curve mapping, node-type ordering, effect registration/specs and
application; `InspectorPanel.AddColorGradeSeedsFiveSliders` covers the UI.

## Motion tracking pipeline

Three pieces cooperate:

1. **Track.** `MotionTracker` (`include/bl_render/motion_tracker.hpp`) takes a
   `TrackableRegion` in frame pixels and a vector of packed BGRA frames, then
   does SSD block matching for each subsequent frame inside a bounded search
   window around the previous centre. Each `TrackPoint` carries the centre and
   a 0..1 confidence derived from mean squared error. It is a built-in
   translation-only tracker — no OpenCV, no rotation/scale.
2. **Source decode.** `PreviewEngine::decodeSourceFrames` /
   `PreviewPanel::decodeSourceFrames` ask the decode provider for source frames
   at sequence fps, packing rows to a tight `width * 4` stride. Analysis reads
   the source, not the composited preview, so re-running tracking cannot chase
   the correction it produced last time. The Inspector decodes at a bounded
   size (max edge 640 px) and maps the sequence-pixel ROI into that frame.
3. **Bridge + apply.** `motionTrackToKeyframes(track, fps)` writes clip-relative
   `PosX`/`PosY` keyframes whose values are the *inverse* of the tracked motion
   (first sample anchors at 0), stepping by 1/fps. `ClipEditController::
   setKeyframes(flatTrack, id, set)` replaces the whole `KeyframeTrackSet` as
   one `FunctionCommand`, merging the generated position tracks into any
   existing opacity/scale tracks. `Compositor::applyTransformKeyframes` (called
   before the effect chain on the normal, nested and transition paths) evaluates
   `PosX`/`PosY`/`Scale` and samples the moved picture. Translation uses integer
   source coordinates; areas that move off-frame become transparent.

Model additions: `Track::setClipKeyframes` and `Sequence`/`Timeline`
`setClipKeyframesIn{Video,Audio}Track` accept the whole optional set.

Tests: `MotionTracker.*` (accuracy/rejection/empty/BGRA),
`MotionTrackKeyframes.*` (direction, sample times, empty),
`CompositorTest.PositionKeyframesTranslateLayer`, and
`InspectorPanel.MotionTracking*` (writes undoable keyframes, rejects a zero
region).

## SVG titles

SVG support deliberately avoids a link-time Qt6::Svg dependency: the renderer
reads `TitleSpec::svgPath` through `QImageReader` (`src/ui/title/
title_renderer.cpp`), which uses Qt's runtime image plugin (on Linux typically
`/usr/lib/.../qt6/plugins/imageformats/libqsvg.so`, packaged as
`qt6-svg-plugins`). The SVG is aspect-fit and centred under the text/background
layer. A missing, unreadable or invalid file logs a warning and falls back to a
text-only title; it never crashes the render. `svgToTitleSpec(svg, path, w, h)`
records the source path so a title can be re-edited. `TitleEditorDialog` exposes
**Import SVG…** / **Clear SVG** and preserves `svgPath` and `animation` through
`setSpec` → `spec()`. `saveTitlePng` bakes the SVG into the still, so later file
changes do not affect existing titles.

Tests: `SvgTitle.*` (parsing, path overload), `TitleRenderer.*` (SVG pixels,
text-on-top, missing-file fallback) and `TitleEditorDialog.*` (import/clear,
round-trip, grouped template picker).
