#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include <bl_core/demuxer.hpp>
#include <bl_core/plugin_loader.hpp>
#include <bl_core/project_data.hpp>
#include <bl_core/time.hpp>
#include <bl_export/audio_pcm_source.hpp>
#include <bl_export/export_types.h>
#include <bl_export/muxer.h>
#include <bl_plugins/codec_plugin.h>
#include <bl_timeline/clip.hpp>
#include <bl_timeline/timeline.hpp>

#include <export/export_plan.hpp>
#include <export/export_runner.hpp>
#include <export/export_settings.hpp>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QtTest/QTest>

#include <gtest/gtest.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#ifndef BL_TEST_PLUGIN_DIR
#define BL_TEST_PLUGIN_DIR "."
#endif

#ifndef BL_TEST_MEDIA_DIR
#define BL_TEST_MEDIA_DIR "."
#endif

namespace {

#ifdef _WIN32
// Winsock needs a process-wide WSAStartup before any socket call.
struct WinsockScope {
    WinsockScope() {
        WSADATA data;
        ::WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WinsockScope() { ::WSACleanup(); }
};
const WinsockScope kWinsockScope;

using SocketLen = int;
inline int closeSocket(int s) { return ::closesocket(s); }
#else
using SocketLen = socklen_t;
inline int closeSocket(int s) { return ::close(s); }
#endif

using bl::Duration;
using bl::Rational;
using bl::Time;
using bl::ui::ExportRange;
using bl::ui::ExportSettings;
using bl::ui::ExportTarget;
using bl::ui::sequenceDuration;

const Rational kFps{24, 1};
const Rational kRate{1'000'000, 1};

QApplication* ensureApp() {
    static QApplication* app = [] {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        static int argc = 1;
        static char argv0[] = "bl_ui_tests";
        static char* argv[] = {argv0, nullptr};
        return new QApplication(argc, argv);
    }();
    return app;
}

Time fr(int64_t frame) { return Time::fromFrameAt(frame, kFps, kRate); }
Duration durF(int64_t frames) { return Duration::fromFrames(frames, kFps); }

std::string mediaDir() { return std::string(BL_TEST_MEDIA_DIR); }
std::string pluginDir() { return std::string(BL_TEST_PLUGIN_DIR) + "/plugins"; }

struct ExportFixture {
    bl::Timeline timeline;
    std::vector<bl::MediaBinItem> mediaBin;

    explicit ExportFixture() {
        ensureApp();
        timeline.sequence().settings.fps = kFps;
        timeline.sequence().settings.width = 320;
        timeline.sequence().settings.height = 240;
        timeline.sequence().addVideoTrack("V1");

        bl::MediaBinItem item;
        item.id = "1";
        item.path = mediaDir() + "/test_video.mp4";
        item.name = "test_video.mp4";
        mediaBin.push_back(item);

        bl::Clip clip;
        clip.id = "c1";
        clip.source.mediaItemId = "1";
        clip.source.sourceIn = fr(0);
        clip.source.sourceOut = fr(48);
        clip.timelineStart = fr(0);
        clip.timelineDuration = durF(48);
        timeline.sequence().videoTracks[0].addClip(clip);
    }

    bl::TimelineSnapshot snapshot() const {
        return timeline.snapshot();
    }

    bl::ui::ExportSettings settings(std::string outPath) const {
        bl::ui::ExportSettings s;
        s.range = bl::ui::ExportRange::EntireProject;
        s.outputPath = std::move(outPath);
        s.container = "mp4";
        s.videoCodec = "h264";
        s.includeAudio = false;
        s.videoCq = 23;
        return s;
    }
};

std::string tempOutputPath(const char* tag, const char* ext) {
    return QDir::temp()
        .filePath(QStringLiteral("bl_exporter_%1_%2%3")
                      .arg(tag)
                      .arg(QDateTime::currentMSecsSinceEpoch())
                      .arg(QString::fromUtf8(ext)))
        .toStdString();
}

// Builds a timeline with a video and an audio clip both fed from test_av.mp4
// (320x240@24, 2s, with a 440 Hz sine track), so an include-audio export must
// mux a real, non-silent audio stream.
struct AudioExportFixture {
    bl::Timeline timeline;
    std::vector<bl::MediaBinItem> mediaBin;

    explicit AudioExportFixture() {
        ensureApp();
        timeline.sequence().settings.fps = kFps;
        timeline.sequence().settings.width = 320;
        timeline.sequence().settings.height = 240;
        timeline.sequence().addVideoTrack("V1");
        timeline.sequence().addAudioTrack("A1");

        bl::MediaBinItem video;
        video.id = "1";
        video.path = mediaDir() + "/test_av.mp4";
        video.name = "test_av.mp4";
        mediaBin.push_back(video);

        bl::MediaBinItem audio;
        audio.id = "2";
        audio.path = mediaDir() + "/test_av.mp4";
        audio.name = "test_av_audio.mp4";
        mediaBin.push_back(audio);

        bl::Clip vclip;
        vclip.id = "c1";
        vclip.source.mediaItemId = "1";
        vclip.source.sourceIn = fr(0);
        vclip.source.sourceOut = fr(48);
        vclip.timelineStart = fr(0);
        vclip.timelineDuration = durF(48);
        timeline.sequence().videoTracks[0].addClip(vclip);

        bl::Clip aclip;
        aclip.id = "c2";
        aclip.source.mediaItemId = "2";
        aclip.source.sourceIn = fr(0);
        aclip.source.sourceOut = fr(48);
        aclip.timelineStart = fr(0);
        aclip.timelineDuration = durF(48);
        timeline.sequence().audioTracks[0].addClip(aclip);
    }

    bl::TimelineSnapshot snapshot() const { return timeline.snapshot(); }
};

// Open a previously exported container and probe it: returns true when it has
// at least one audio stream whose decoded samples contain audible content.
bool probeHasAudibleAudio(const std::string& path) {
    auto demuxed = bl::Demuxer::open(path);
    if (!demuxed.ok()) {
        return false;
    }
    const bl::StreamInfo& info = demuxed.value().info();
    if (info.audioStreams.empty()) {
        return false;
    }

    bl::CodecRegistry registry;
    bl::PluginLoader loader;
    auto report = loader.scanDirectory(pluginDir(), bl::PluginOrigin::User);
    if (report.ok()) {
        for (auto& handle : report.value().plugins) {
            const BlCodecPlugin* plugin = handle->plugin();
            if (plugin) {
                (void)registry.registerPlugin(
                    const_cast<BlCodecPlugin*>(plugin));
            }
        }
    }

    BlHostApi host{};
    host.host_abi_version = BL_PLUGIN_ABI_VERSION;
    host.alloc = [](size_t size, void*) { return std::malloc(size); };
    host.free = [](void* ptr, void*) { std::free(ptr); };

    bl::export_::PcmAudioSource::OpenRequest req;
    req.path = path;
    req.targetSampleRate = 48000;
    req.host = &host;
    auto src = bl::export_::PcmAudioSource::open(req, registry);
    if (!src.ok()) {
        return false;
    }
    float left[8192];
    float right[8192];
    double sum = 0.0;
    uint64_t count = 0;
    int guard = 0;
    for (;;) {
        uint32_t got = src.value().pull(left, right, 8192);
        if (got == 0) break;
        for (uint32_t i = 0; i < got; ++i) {
            sum += left[i] * left[i];
        }
        count += got;
        if (++guard > 200) break;
    }
    return count > 0 && std::sqrt(sum / static_cast<double>(count)) > 0.001;
}

TEST(ExportRunner, ExportsWebmFromTimeline) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("webm", ".webm");
    bl::ui::ExportSettings settings = fx.settings(out);
    settings.container = "webm";
    settings.videoCodec = "vp9";
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};

    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok())
        << "webm export failed: " << result.message();

    QFileInfo fi(QString::fromStdString(out));
    EXPECT_TRUE(fi.exists()) << "output file missing: " << out;
    EXPECT_GT(fi.size(), 1024);
    std::remove(out.c_str());
}

TEST(ExportRunner, ExportsMp4FromTimeline) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("ok", ".mp4");
    bl::ui::ExportPlan plan;
    plan.settings = fx.settings(out);
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();
    ASSERT_EQ(plan.range.frameCount, 48);

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};

    int lastPercent = -1;
    size_t lastFrame = 0;
    auto result = bl::ui::ExportRunner::run(
        input, [&](const bl::ui::ExportProgressInfo& info) {
            lastPercent = info.percent;
            lastFrame = info.frame;
        });

    ASSERT_TRUE(result.ok()) << "export failed: " << result.message();
    EXPECT_GE(lastPercent, 100);

    QFileInfo fi(QString::fromStdString(out));
    EXPECT_TRUE(fi.exists()) << "output file missing: " << out;
    EXPECT_GT(fi.size(), 1024) << "output too small to contain video data";

    if (QFileInfo::exists(QString::fromStdString(out + ".keep"))) {
        std::remove((out + ".keep").c_str());
    }
    if (qEnvironmentVariableIsSet("BL_KEEP_EXPORT")) {
        QFile::copy(QString::fromStdString(out),
                    QString::fromStdString(out + ".keep"));
    }
    std::remove(out.c_str());
}

TEST(ExportRunner, CancellationRemovesPartialFile) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("cancel", ".mp4");
    bl::ui::ExportPlan plan;
    plan.settings = fx.settings(out);
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok());
    ASSERT_TRUE(plan.range.frameCount > 1);

    std::atomic<bool> abort{true};
    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      &abort};

    auto result = bl::ui::ExportRunner::run(input, nullptr);

    EXPECT_FALSE(result.ok());
    EXPECT_EQ(result.code(), bl::Err::Cancelled);
    EXPECT_TRUE(!std::ifstream(out).good())
        << "partial output not removed: " << out;
}

TEST(ExportRunner, ExportsMp4WithAacAudio) {
    AudioExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("aac", ".mp4");
    bl::ui::ExportSettings settings;
    settings.range = bl::ui::ExportRange::EntireProject;
    settings.outputPath = out;
    settings.container = "mp4";
    settings.videoCodec = "h264";
    settings.includeAudio = true;
    settings.audioCodec = "aac";
    settings.videoCq = 23;
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok()) << "mp4+aac export failed: " << result.message();

    EXPECT_TRUE(probeHasAudibleAudio(out))
        << "mp4 output should contain a decodable, non-silent audio stream";
    std::remove(out.c_str());
}

bool probeHasSubtitleText(const std::string& path,
                          const std::string& expected) {
    auto demuxed = bl::Demuxer::open(path);
    if (!demuxed.ok()) {
        return false;
    }
    const bl::StreamInfo& info = demuxed.value().info();
    if (info.subtitleStreams.empty()) {
        return false;
    }
    for (;;) {
        auto packet = demuxed.value().nextPacket();
        if (!packet.ok() || !packet.value().has_value()) break;
        const bl::Packet& pkt = *packet.value();
        if (pkt.streamIndex != info.subtitleStreams.front().index) continue;
        const std::string payload(pkt.data.begin(), pkt.data.end());
        if (payload.find(expected) != std::string::npos) return true;
    }
    return false;
}

// Subtitle clips export as a soft MOV_TEXT stream: the sample bytes carry the
// authored text and the stream must exist even for video-only exports.
TEST(ExportRunner, ExportsSoftSubtitleStreamFromTimeline) {
    ExportFixture fx;
    ASSERT_TRUE(
        fx.timeline.sequence().videoTracks[0].setSubtitleText(
            "c1", "Bonjour neuf du sous-titre"));

    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("sub", ".mp4");
    bl::ui::ExportPlan plan;
    plan.settings = fx.settings(out);
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok()) << "mp4 subtitle export failed: "
                             << result.message();

    auto demuxed = bl::Demuxer::open(out);
    ASSERT_TRUE(demuxed.ok());
    EXPECT_EQ(demuxed.value().info().subtitleStreams.size(), 1u)
        << "mp4 must carry one subtitle stream";
    EXPECT_TRUE(probeHasSubtitleText(out, "Bonjour"))
        << "subtitle samples must contain the authored text";
    std::remove(out.c_str());
}

// Matroska carries soft text subtitles as SubRip (S_TEXT/UTF8). MOV_TEXT is
// MP4-only -- matroskaenc rejects it outright -- so the muxer has to pick the
// codec per container for a subtitle clip to survive an MKV export.
TEST(ExportRunner, ExportsSoftSubtitleStreamToMatroska) {
    ExportFixture fx;
    ASSERT_TRUE(
        fx.timeline.sequence().videoTracks[0].setSubtitleText(
            "c1", "Bonjour neuf du sous-titre"));

    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("sub", ".mkv");
    bl::ui::ExportSettings settings = fx.settings(out);
    settings.container = "mkv";
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok())
        << "mkv subtitle export failed: " << result.message();

    auto demuxed = bl::Demuxer::open(out);
    ASSERT_TRUE(demuxed.ok());
    const bl::StreamInfo& info = demuxed.value().info();
    // FFmpeg reports the Matroska demuxer as "matroska,webm", so match on the
// prefix the way the media-source tests do.
    EXPECT_NE(info.containerName.find("matroska"), std::string::npos);
    ASSERT_EQ(info.subtitleStreams.size(), 1u)
        << "mkv must carry one subtitle stream";
    EXPECT_EQ(info.subtitleStreams.front().codecName, "subrip");
    EXPECT_TRUE(probeHasSubtitleText(out, "Bonjour"))
        << "mkv subtitle samples must contain the authored text";
    std::remove(out.c_str());
}

// Matroska accepts every audio codec the app offers, including AAC, which the
// WebM path rejects.
TEST(ExportRunner, ExportsMatroskaWithAacAudio) {
    AudioExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("mkvaac", ".mkv");
    bl::ui::ExportSettings settings;
    settings.range = bl::ui::ExportRange::EntireProject;
    settings.outputPath = out;
    settings.container = "mkv";
    settings.videoCodec = "h264";
    settings.includeAudio = true;
    settings.audioCodec = "aac";
    settings.videoCq = 23;
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok()) << "mkv+aac export failed: " << result.message();

    EXPECT_TRUE(probeHasAudibleAudio(out))
        << "mkv output should contain a decodable, non-silent audio stream";
    std::remove(out.c_str());
}

// The container gate is still enforced for the two restricted containers, and
// Matroska is not a wildcard for codecs the app does not offer.
TEST(ExportRunner, MatroskaPlanAcceptsEveryOfferedAudioCodec) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();
    const std::string out = tempOutputPath("plangate", ".mkv");

    for (const char* codec : {"aac", "flac", "opus", "vorbis"}) {
        bl::ui::ExportSettings settings = fx.settings(out);
        settings.container = "mkv";
        settings.includeAudio = true;
        settings.audioCodec = codec;
        bl::ui::ExportPlan plan;
        plan.settings = settings;
        auto build = plan.build(snapshot.sequence(),
                                sequenceDuration(snapshot.sequence()));
        EXPECT_TRUE(build.ok()) << codec << " should be valid in mkv: "
                                << build.message();
    }

    bl::ui::ExportSettings settings = fx.settings(out);
    settings.container = "mkv";
    settings.includeAudio = true;
    settings.audioCodec = "not-a-codec";
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    EXPECT_FALSE(plan.build(snapshot.sequence(),
                            sequenceDuration(snapshot.sequence()))
                     .ok())
        << "mkv must not accept an unknown audio codec";

    settings = fx.settings(out);
    settings.container = "webm";
    settings.includeAudio = true;
    settings.audioCodec = "aac";
    plan.settings = settings;
    EXPECT_FALSE(plan.build(snapshot.sequence(),
                            sequenceDuration(snapshot.sequence()))
                     .ok())
        << "webm must still reject aac";

    settings = fx.settings(tempOutputPath("plangate", ".avi"));
    settings.container = "avi";
    plan.settings = settings;
    EXPECT_FALSE(plan.build(snapshot.sequence(),
                            sequenceDuration(snapshot.sequence()))
                     .ok())
        << "an unsupported container must still be rejected";
}

TEST(ExportRunner, ExportsWebmWithOpusAudio) {
    AudioExportFixture fx;
    auto snapshot = fx.snapshot();

    const std::string out = tempOutputPath("opus", ".webm");
    bl::ui::ExportSettings settings;
    settings.range = bl::ui::ExportRange::EntireProject;
    settings.outputPath = out;
    settings.container = "webm";
    settings.videoCodec = "vp9";
    settings.includeAudio = true;
    settings.audioCodec = "opus";
    settings.videoCq = 23;
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    ASSERT_TRUE(result.ok()) << "webm+opus export failed: " << result.message();

    EXPECT_TRUE(probeHasAudibleAudio(out))
        << "webm output should contain a decodable, non-silent audio stream";
    std::remove(out.c_str());
}

// ---------------------------------------------------------------------------
// Stream to IP (RTMP/UDP publish instead of a file)
// ---------------------------------------------------------------------------

// A video-only H.264 stream target; the caller only supplies the URL.
ExportSettings streamSettings(const std::string& url) {
    ExportSettings s;
    s.range = ExportRange::EntireProject;
    s.target = ExportTarget::Stream;
    s.streamUrl = url;
    s.videoCodec = "h264";
    s.includeAudio = false;
    s.videoCq = 23;
    return s;
}

TEST(ExportRunner, StreamPlanInfersFlvForRtmp) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    bl::ui::ExportPlan plan;
    plan.settings = streamSettings("rtmp://localhost:1935/live/key");
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    EXPECT_TRUE(plan.isStream());
    ASSERT_NE(plan.formatName(), nullptr);
    EXPECT_EQ(std::string(plan.formatName()), "flv");
    // A stream plan has no file path; build() must not require one.
    EXPECT_TRUE(plan.settings.outputPath.empty());
}

TEST(ExportRunner, StreamPlanInfersMpegtsForUdp) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    bl::ui::ExportPlan plan;
    plan.settings = streamSettings("udp://127.0.0.1:5000");
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();

    EXPECT_TRUE(plan.isStream());
    ASSERT_NE(plan.formatName(), nullptr);
    EXPECT_EQ(std::string(plan.formatName()), "mpegts");
}

TEST(ExportRunner, StreamPlanRejectsNonH264) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    bl::ui::ExportSettings settings = streamSettings("rtmp://localhost/live");
    settings.videoCodec = "vp9";
    bl::ui::ExportPlan plan;
    plan.settings = settings;
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    EXPECT_FALSE(build.ok());
    EXPECT_NE(build.message().find("H.264"), std::string::npos)
        << "message was: " << build.message();
}

TEST(ExportRunner, StreamPlanRejectsUnknownScheme) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    for (const char* url : {"srt://host:9000", "http://example.com/x.mp4"}) {
        bl::ui::ExportPlan plan;
        plan.settings = streamSettings(url);
        auto build = plan.build(snapshot.sequence(),
                                sequenceDuration(snapshot.sequence()));
        EXPECT_FALSE(build.ok()) << url << " must not be a stream target";
        EXPECT_NE(build.message().find("unsupported stream URL"),
                  std::string::npos)
            << url << " message was: " << build.message();
    }

    // An empty URL is its own, clearer error.
    bl::ui::ExportPlan plan;
    plan.settings = streamSettings("");
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    EXPECT_FALSE(build.ok());
    EXPECT_NE(build.message().find("stream URL is empty"), std::string::npos)
        << "message was: " << build.message();
}

// End-to-end UDP publish with no external server: a local receiver socket is
// bound to an ephemeral loopback port and must see at least one datagram.
TEST(ExportRunner, StreamsUdpToLocalReceiver) {
    ExportFixture fx;
    auto snapshot = fx.snapshot();

    const int sock = ::socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(sock, 0) << "failed to create UDP socket";

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        closeSocket(sock);
        FAIL() << "failed to bind UDP receiver socket";
    }
    SocketLen addrLen = sizeof(addr);
    if (::getsockname(sock, reinterpret_cast<sockaddr*>(&addr), &addrLen) != 0) {
        closeSocket(sock);
        FAIL() << "failed to read the assigned UDP port";
    }
#ifdef _WIN32
    // Winsock's SO_RCVTIMEO takes a DWORD in milliseconds, not a timeval.
    DWORD tv = 3000;
    ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char*>(&tv), sizeof(tv));
#else
    timeval tv{};
    tv.tv_sec = 3;
    ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    const std::string url =
        "udp://127.0.0.1:" + std::to_string(ntohs(addr.sin_port));

    bl::ui::ExportPlan plan;
    plan.settings = streamSettings(url);
    auto build =
        plan.build(snapshot.sequence(), sequenceDuration(snapshot.sequence()));
    ASSERT_TRUE(build.ok()) << build.message();
    ASSERT_EQ(std::string(plan.formatName()), "mpegts");

    bl::MediaDecodeSource::Spec plugins{
        {std::make_pair(pluginDir(), bl::PluginOrigin::User)}};
    bl::ui::ExportRunner::Input input{plan, snapshot, fx.mediaBin, {}, plugins,
                                      nullptr};
    auto result = bl::ui::ExportRunner::run(input, nullptr);
    if (!result.ok()) {
        closeSocket(sock);
        FAIL() << "udp stream failed: " << result.message();
    }

    char buf[2048];
    sockaddr_in from{};
    SocketLen fromLen = sizeof(from);
    const auto got = ::recvfrom(sock, buf, sizeof(buf), 0,
                                reinterpret_cast<sockaddr*>(&from), &fromLen);
    closeSocket(sock);
    EXPECT_GT(got, 0)
        << "no UDP datagram received within the timeout at " << url;
}

// ---------------------------------------------------------------------------
// Encoder extradata cache (host side, ABI v3 get_extradata)
// ---------------------------------------------------------------------------

// Registers the staged codec plugins. The PluginHandle objects own the dlopen
// handles, so `keep` must outlive `registry` -- a registry that outlives its
// handles holds dangling plugin pointers.
bool loadPluginRegistry(bl::CodecRegistry* registry,
                        std::vector<std::unique_ptr<bl::PluginHandle>>* keep) {
    bl::PluginLoader loader;
    auto report = loader.scanDirectory(pluginDir(), bl::PluginOrigin::User);
    if (!report.ok()) return false;
    *keep = std::move(report.value().plugins);
    bool found = false;
    for (auto& handle : *keep) {
        const BlCodecPlugin* plugin = handle->plugin();
        if (!plugin) continue;
        if (registry->registerPlugin(const_cast<BlCodecPlugin*>(plugin)).ok()) {
            found = true;
        }
    }
    return found;
}

BlHostApi makeHostApi() {
    BlHostApi host{};
    host.host_abi_version = BL_PLUGIN_ABI_VERSION;
    host.alloc = [](size_t size, void*) { return std::malloc(size); };
    host.free = [](void* ptr, void*) { std::free(ptr); };
    return host;
}

// Drives ExportEngine directly (no muxer) to inspect the extradata cache.
struct EngineHarness {
    // Declaration order matters: the handles own the dlopen'd plugins, so they
    // must outlive the registry that points into them and the engine that
    // resolves codecs through it.
    std::vector<std::unique_ptr<bl::PluginHandle>> handles;
    bl::CodecRegistry registry;
    BlHostApi host{makeHostApi()};
    bl::export_::ExportEngine engine{registry, host};
    bl::export_::BlFormatPreset preset{};

    explicit EngineHarness(const char* videoCodec, const char* audioCodec) {
        preset.name = "test";
        preset.container = "mkv";
        preset.video_codec = videoCodec;
        preset.audio_codec = audioCodec;
        preset.video.width = 64;
        preset.video.height = 48;
        preset.video.fps = {24, 1};
        preset.video.pix_fmt = BL_PIXFMT_BGRA32;
        preset.audio.sample_rate = 48000;
        preset.audio.channels = 2;
        preset.audio.sample_fmt = BL_SAMPFMT_F32_PLANAR;
        preset.audio_enabled = audioCodec != nullptr;
    }

    // Returns false when the plugins could not be staged at all; callers that
    // need a specific encoder check init() instead and skip.
    bool loadPlugins() { return loadPluginRegistry(&registry, &handles); }
    bool init() { return engine.initialize(&preset).ok(); }
};

TEST(ExportEngineExtradata, CachesVideoAndAudioExtradataAfterInitialize) {
    EngineHarness fx("h264", "aac");
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264/aac encoders unavailable in this build";
    }

    // Both encoders publish their parameter sets during avcodec_open2, so the
    // cache is already filled right after initialize().
    EXPECT_FALSE(fx.engine.videoExtradata().empty())
        << "H.264 SPS/PPS must reach the host without a mux round-trip";
    EXPECT_FALSE(fx.engine.audioExtradata().empty())
        << "AAC AudioSpecificConfig must reach the host";
    fx.engine.cleanup();
}

TEST(ExportEngineExtradata, CacheSurvivesCleanupAndIsNotReused) {
    EngineHarness fx("h264", "aac");
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264/aac encoders unavailable in this build";
    }
    const std::vector<uint8_t> before = fx.engine.videoExtradata();
    ASSERT_FALSE(before.empty());
    fx.engine.cleanup();

    // cleanup() drops the cache along with the encoder contexts, so a stale
    // buffer can never be handed to a muxer of a later run.
    EXPECT_TRUE(fx.engine.videoExtradata().empty());
    EXPECT_TRUE(fx.engine.audioExtradata().empty());
}

TEST(ExportEngineExtradata, StaysPopulatedAcrossTheFirstEncodedPacket) {
    EngineHarness fx("h264", nullptr);
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264 encoder unavailable in this build";
    }
    const std::vector<uint8_t> at_init = fx.engine.videoExtradata();
    ASSERT_FALSE(at_init.empty())
        << "BL_ENCFLAG_GLOBAL_HEADER must publish parameter sets at init(), "
           "since the muxer header is written before the first packet";

    // The re-poll after each packet must not disturb a cache that is already
    // correct, nor overwrite it with something different.
    std::vector<uint8_t> frame(64 * 48 * 4, 0x40);
    for (int i = 0; i < 12; ++i) {
        BlFrameMeta meta{};
        meta.width = 64;
        meta.height = 48;
        meta.linesize = 64 * 4;
        meta.keyframe = (i == 0) ? 1 : 0;
        const auto r = fx.engine.encodeFrameVideo(frame.data(), &meta);
        ASSERT_TRUE(r.ok()) << r.message();
    }

    EXPECT_EQ(fx.engine.videoExtradata(), at_init)
        << "re-polling after packets must not change an already-captured buffer";
    fx.engine.cleanup();
}

TEST(ExportEngineExtradata, AudioExtradataIsCachedForTheMuxer) {
    EngineHarness fx("h264", "aac");
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264/aac encoders unavailable in this build";
    }

    const std::vector<uint8_t> at_init = fx.engine.audioExtradata();
    ASSERT_FALSE(at_init.empty())
        << "the AudioSpecificConfig must be available before the muxer opens";

    // Silence, but shaped as 8 stereo blocks of 1024 f32 samples. Left is
    // never written to, so the "planar" layout below is really just zeros for
    // channel 0 and a ramp for channel 1.
    std::vector<float> planar(2048);
    for (int i = 0; i < 8; ++i) {
        for (int s = 0; s < 1024; ++s) {
            planar[s] = 0.0f;
            planar[1024 + s] = 0.01f * static_cast<float>(s);
        }
        BlFrameMeta meta{};
        meta.sample_count = 1024;
        meta.channels = 2;
        const auto r = fx.engine.encodeFrameAudio(
            reinterpret_cast<const uint8_t*>(planar.data()), &meta);
        ASSERT_TRUE(r.ok()) << r.message();
    }

    EXPECT_EQ(fx.engine.audioExtradata(), at_init)
        << "re-polling after packets must not change an already-captured buffer";
    fx.engine.cleanup();
}

TEST(ExportEngineExtradata, CacheIsStableAcrossRepeatedReads) {
    EngineHarness fx("h264", "aac");
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264/aac encoders unavailable in this build";
    }

    const std::vector<uint8_t> first = fx.engine.videoExtradata();
    const std::vector<uint8_t> second = fx.engine.videoExtradata();
    EXPECT_EQ(first, second) << "reads must not re-copy or move the buffer";
    EXPECT_FALSE(first.empty());
    fx.engine.cleanup();
}

// The point of the plumbing: a Matroska track must come out self-describing.
// matroskaenc writes CodecPrivate from codecpar->extradata at header time and
// has no in-band fallback, so an H.264 track written without it is unusable.
TEST(ExportEngineExtradata, MatroskaTrackCarriesCodecPrivate) {
    EngineHarness fx("h264", nullptr);
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264 encoder unavailable in this build";
    }

    const std::string out = tempOutputPath("extradata", ".mkv");
    bl::export_::Muxer muxer;
    fx.engine.configureMuxer(&muxer);
    const auto opened = muxer.open(&fx.preset, out.c_str());
    ASSERT_TRUE(opened.ok()) << opened.message();
    fx.engine.setMuxer(&muxer);

    std::vector<uint8_t> frame(64 * 48 * 4, 0x30);
    for (int i = 0; i < 24; ++i) {
        BlFrameMeta meta{};
        meta.width = 64;
        meta.height = 48;
        meta.linesize = 64 * 4;
        meta.pts = static_cast<uint64_t>(i);
        meta.keyframe = (i == 0) ? 1 : 0;
        const auto r = fx.engine.encodeFrameVideo(frame.data(), &meta);
        ASSERT_TRUE(r.ok()) << r.message();
    }
    const auto finalized = fx.engine.finalize();
    EXPECT_TRUE(finalized.ok()) << finalized.message();
    fx.engine.setMuxer(nullptr);
    muxer.close();
    fx.engine.cleanup();

    AVFormatContext* probe = nullptr;
    ASSERT_EQ(avformat_open_input(&probe, out.c_str(), nullptr, nullptr), 0)
        << "Matroska output must be openable: " << out;
    avformat_find_stream_info(probe, nullptr);
    ASSERT_GT(probe->nb_streams, 0u);
    const AVCodecParameters* par = probe->streams[0]->codecpar;
    EXPECT_GT(par->extradata_size, 0)
        << "H.264 track has no CodecPrivate, so players cannot decode it";
    avformat_close_input(&probe);
    std::remove(out.c_str());
}

// The streaming path has no file extension for avformat to guess a muxer from,
// so the explicit-format overload is what makes FLV work. A ".bin" path would
// never resolve to the FLV muxer on its own.
TEST(ExportRunner, ExplicitFlvFormatOverloadMuxesFlv) {
    EngineHarness fx("h264", nullptr);
    if (!fx.loadPlugins()) {
        GTEST_SKIP() << "codec plugins not staged";
    }
    if (!fx.init()) {
        GTEST_SKIP() << "h264 encoder unavailable in this build";
    }

    const std::string out = tempOutputPath("flvprobe", ".bin");
    bl::export_::Muxer muxer;
    muxer.setAudioEnabled(false);
    fx.engine.configureMuxer(&muxer);
    fx.engine.setMuxer(&muxer);
    auto openResult = muxer.open(&fx.preset, out.c_str(), "flv");
    ASSERT_TRUE(openResult.ok()) << openResult.message();

    std::vector<uint8_t> frame(64 * 48 * 4, 0x30);
    for (int i = 0; i < 24; ++i) {
        BlFrameMeta meta{};
        meta.width = 64;
        meta.height = 48;
        meta.linesize = 64 * 4;
        meta.pts = static_cast<uint64_t>(i);
        meta.keyframe = (i == 0) ? 1 : 0;
        const auto r = fx.engine.encodeFrameVideo(frame.data(), &meta);
        ASSERT_TRUE(r.ok()) << r.message();
    }
    const auto finalized = fx.engine.finalize();
    EXPECT_TRUE(finalized.ok()) << finalized.message();
    fx.engine.setMuxer(nullptr);
    muxer.close();
    fx.engine.cleanup();

    AVFormatContext* probe = nullptr;
    ASSERT_EQ(avformat_open_input(&probe, out.c_str(), nullptr, nullptr), 0)
        << "FLV output must be openable: " << out;
    avformat_find_stream_info(probe, nullptr);
    ASSERT_GT(probe->nb_streams, 0u);
    EXPECT_STREQ(probe->iformat->name, "flv")
        << "the explicit format name must select the FLV muxer";
    EXPECT_EQ(probe->streams[0]->codecpar->codec_id, AV_CODEC_ID_H264);
    avformat_close_input(&probe);
    std::remove(out.c_str());
}

} // namespace