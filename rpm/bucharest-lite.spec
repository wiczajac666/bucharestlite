Name:           bucharest-lite
Version:        1.11.0
Release:        1%{?dist}
Summary:        Bucharest Lite - open-source non-linear video editor (NLE)

License:        GPL-3.0-or-later
URL:            https://github.com/wiczajac666/bucharestlite
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  pkgconf-pkg-config
BuildRequires:  qt6-qtbase-devel
BuildRequires:  ffmpeg-devel
BuildRequires:  json-devel
BuildRequires:  desktop-file-utils
BuildRequires:  appstream

# SVG titles are rasterised by Qt's image-format plugin (libqsvg.so) at
# runtime, so no binary links libQt6Svg and the automatic ELF Requires cannot
# pick it up. qt6-qtsvg ships both the library and the plugin.
Requires:       qt6-qtsvg

%description
Bucharest Lite is an open-source (GPL-3.0-or-later) cross-platform non-linear
video editor (NLE) built on Qt6/C++17 with FFmpeg for media IO and GPU-accelerated
compositing.

It implements 20 essential NLE features including multi-track timeline, timeline
editing (trim/split/ripple), 3-point editing, frame-accurate playback, speed/time
remapping, keyframeable clip properties, transitions, video effects (color
correction, chroma key), layer-based compositing, titles/subtitles, multi-track
audio, scopes, modular codec support, proxy editing, project auto-save, unlimited
undo/redo, custom export, and cross-platform support.

%prep
%autosetup

%build
%cmake \
    -DBL_BUILD_TESTS=OFF \
    -DBL_BUILD_UI=ON \
    -DBL_BUILD_PLUGINS=ON \
    -DBL_BUILD_EXPORT=ON
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/bucharest-lite.desktop
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/com.github.harlemi.bucharestlite.metainfo.xml

%post
update-desktop-database %{_datadir}/applications &> /dev/null || :
gtk-update-icon-cache %{_datadir}/icons/hicolor &> /dev/null || :

%postun
gtk-update-icon-cache %{_datadir}/icons/hicolor &> /dev/null || :

%files
%{_bindir}/bucharest-lite
%{_datadir}/applications/bucharest-lite.desktop
%{_datadir}/metainfo/com.github.harlemi.bucharestlite.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/bucharest-lite.png
%{_datadir}/icons/hicolor/scalable/apps/bucharest-lite.svg
# Arch-dependent files belong under libdir, not datadir.
%{_libdir}/bucharest-lite/plugins/video/*.so
%{_libdir}/bucharest-lite/plugins/audio/*.so
%doc README.md FEATURES.md CHANGELOG.md PROJECT_STATUS.md

%changelog
* Thu Nov 26 2026 Wictoria Zajac <wiczajac666@github.com> - 1.11.0-1
- Release 1.11.0: editing & timeline roadmap (Phases 1-5): loop playback,
  remove space, ripple trim to playhead, centered playhead, numeric duration,
  track height resize/collapse, razor/slide/expand-to-fill-gaps, active track
  routing, insert/overwrite at zone, filmstrips, clip labels and markers,
  timeline navigation aids, speed-editing UX and preview render cache.
- Also includes the v2 plugin host (frei0r, OpenFX, LADSPA), nested sequences,
  colour grading, motion tracking, grouped title templates and SVG titles.

* Sat Nov 07 2026 Wictoria Zajac <wiczajac666@github.com> - 1.10.0-1
- Release 1.10.0: Linux audio output via ALSA (runtime-loaded, BL_AUDIO_DEVICE,
  null fallback) and a corrected interleaving WinMM sink; persistent preview
  audio readers with resampling, channel mapping, gain/pan/mute/solo and
  speed/reverse playback; Source Monitor dock plus insert/overwrite three-point
  editing with linked A/V in one undo step; polygon rotoscoping masks with
  Catmull-Rom smoothing, feather, opacity, invert and an Inspector editor;
  pluggable compositor with an opt-in OpenGL 3.3 backend (BL_COMPOSITOR) and
  transparent CPU fallback.

* Thu Oct 29 2026 Wictoria Zajac <wiczajac666@github.com> - 1.9.15-1
- Release 1.9.15: proxy editing infrastructure (global "Use Proxies" toggle,
  per-clip overrides, status badges, preferences dialog, automatic generation
  and cleanup, status-bar progress), undo/redo history dock (Ctrl+7),
  per-kind timeline lane heights, EditMode restore clamp fix, codec-aware
  FFmpeg proxy arguments, and shell-free process helpers for POSIX/Windows.
- Fix black preview in production builds by handing the platform plugin
  directories to the preview panel; add clip selection highlight.
- Wire AudioEngine into the preview panel with a Windows waveOut output
  backend (null sink on other platforms).
- Clean up the malformed 1.9.14 Debian changelog entry.

* Wed Oct 14 2026 Wictoria Zajac <wiczajac666@github.com> - 1.9.14-1
- Release 1.9.14: completes the v1 feature backlog. PSNR/SSIM quality
  comparison (Tools -> Compare Quality...), media-bin folders/collections,
  project templates (File -> New from Template...), transition rendering on the
  shared composition path (crossfade, dissolve, fade-through-black, wipe,
  slide), multi-monitor full-screen preview, and stream to IP (RTMP/FLV and
  UDP/MPEG-TS, H.264 + AAC, no real-time pacing; SRT not supported in v1).
  Removed the dead proxy_generator stub (proxy editing remains post-v1).
* Wed Oct 14 2026 Wictoria Zajac <wiczajac666@github.com> - 1.9.11-1
- Release 1.9.11: video scopes (luma/RGB histogram, luma waveform, chroma
  vectorscope in a new Scopes dock), in-place title re-editing, timeline audio
  waveform display, and the title editor / subtitle-import / image-sequence
  import workflows.
* Sat Oct 10 2026 Wictoria Zajac <wiczajac666@github.com> - 1.8.14-1
- Release 1.8.14: media bin context menu with "Add to Timeline", double-click
  to add a clip without dragging, and precise status-bar reasons for every
  refused drag or drop; double-click no longer removes the row.
* Tue Oct 06 2026 Wictoria Zajac <wiczajac666@github.com> - 1.8.12-1
- Release 1.8.12: Matroska subtitle export in the engine, plugin ABI v3 with
  codec extradata publication, and packaging fixes.
- Codec plugins moved from %{_datadir} to %{_libdir}/bucharest-lite/plugins to
  match the runtime scan root; arch-dependent files do not belong in /usr/share.

* Sun Sep 27 2026 Wictoria Zajac <wiczajac666@github.com> - 1.7.38-1
- Release 1.7.38: alpha compositing, 5 new effects, speed/reverse editing, soft subtitles
- Rebuilt from v1.7.38 sources for x86_64

* Fri Sep 18 2026 Wictoria Zajac <wiczajac666@github.com> - 1.0.1-1
- Initial Fedora RPM packaging for Bucharest Lite 1.0.1
- Wire bl_export module into the cmake build (BL_BUILD_EXPORT)
- Install desktop entry, AppStream metainfo and hicolor icon set
- Bundle 9 FFmpeg-backed codec plugins (h264 vp9 av1 theora mpeg4 aac flac vorbis opus)
