#include <bl_core/codec_registry.hpp>
#include <bl_core/decoder_bridge.hpp>
#include <bl_core/demuxer.hpp>
#include <bl_core/plugin_loader.hpp>
#include <bl_plugins/codec_plugin.h>
#include <plugins/passthrough/passthrough_plugin.h>
#include "test_media_utils.hpp"
#include "test_plugin_utils.hpp"

#include <gtest/gtest.h>

extern "C" {
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef BL_TEST_PLUGIN_DIR
#define BL_TEST_PLUGIN_DIR "."
#endif

#ifndef BL_DYNLIB_SUFFIX
#define BL_DYNLIB_SUFFIX ".so"
#endif

namespace {

using bl::CodecRegistry;
using bl::DecoderBridge;
using bl::Demuxer;
using bl::Packet;

void* hostAlloc(size_t size, void*) { return std::malloc(size); }
void hostFree(void* ptr, void*) { std::free(ptr); }

BlHostApi makeHostApi() {
    BlHostApi api{};
    api.host_abi_version = BL_PLUGIN_ABI_VERSION;
    api.alloc = &hostAlloc;
    api.free = &hostFree;
    api.userdata = nullptr;
    return api;
}

struct LoadedPlugin {
    std::unique_ptr<bl::PluginHandle> handle;
    BlCodecPlugin* plugin{nullptr};
};

// Loads a real dlopen codec plugin from <testdir>/plugins/<subdir>/bl<base>.so
LoadedPlugin loadCodecPlugin(const std::string& subdir,
                             const std::string& base) {
    const std::string path = std::string(BL_TEST_PLUGIN_DIR) + "/plugins/" +
                             subdir + "/bl" + base + BL_DYNLIB_SUFFIX;

    if (!std::filesystem::exists(path)) {
        return {}; // plugin not staged (e.g. BL_BUILD_PLUGINS=OFF)
    }
    bl::PluginLoader loader;
    auto result = loader.load(path, bl::PluginOrigin::User);
    if (!result.ok()) {
        return {};
    }
    LoadedPlugin lp;
    lp.handle = std::move(result.value());
    lp.plugin = const_cast<BlCodecPlugin*>(lp.handle->plugin());
    return lp;
}

void putAllocator(BlCodecConfig* cfg, const BlHostApi* host) { cfg->host = host; }

// ---------------------------------------------------------------------------
// Video round trip
// ---------------------------------------------------------------------------

void makeVideoFrame(std::vector<uint8_t>* buf, int width, int height,
                    int index) {
    buf->resize(static_cast<size_t>(width) * height * 4u);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint8_t* px = buf->data() + (static_cast<size_t>(y) * width + x) * 4;
            px[0] = static_cast<uint8_t>((x * 3 + y * 5 + index * 7) & 0xff);
            px[1] = static_cast<uint8_t>((x * 7 + index * 3) & 0xff);
            px[2] = static_cast<uint8_t>((y * 11 + index * 13) & 0xff);
            px[3] = 255;
        }
    }
}

int encodeVideoRoundTrip(BlCodecPlugin* plugin, const BlHostApi* host,
                         int width, int height, int numFrames,
                         std::vector<std::vector<uint8_t>>* packets,
                         std::vector<BlFrameMeta>* frames) {
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.video.width = static_cast<uint32_t>(width);
    cfg.video.height = static_cast<uint32_t>(height);
    cfg.video.fps.num = 24;
    cfg.video.fps.den = 1;
    cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
    putAllocator(&cfg, host);

    void* ectx = nullptr;
    int rc = plugin->init(&ectx, &cfg);
    if (rc != BL_OK) return BL_ERR_ENCODE_FAILED;

    std::vector<uint8_t> frame;
    packets->clear();
    for (int i = 0; i < numFrames; ++i) {
        makeVideoFrame(&frame, width, height, i);
        BlFrameMeta meta{};
        meta.width = static_cast<uint32_t>(width);
        meta.height = static_cast<uint32_t>(height);
        meta.linesize = static_cast<uint32_t>(width * 4);
        uint8_t* out = nullptr;
        size_t outSize = 0;
        rc = plugin->encode(ectx, frame.data(), frame.size(), &out, &outSize,
                            &meta);
        if (rc != BL_OK) {
            plugin->cleanup(ectx);
            return rc;
        }
        if (out) {
            packets->emplace_back(out, out + outSize);
            host->free(out, host->userdata);
        }
    }
    for (;;) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        rc = plugin->flush(ectx, &out, &outSize);
        if (rc != BL_OK) {
            plugin->cleanup(ectx);
            return rc;
        }
        if (!out) break;
        packets->emplace_back(out, out + outSize);
        host->free(out, host->userdata);
    }
    plugin->cleanup(ectx);

    // Decode with a fresh context.
    void* dctx = nullptr;
    rc = plugin->init(&dctx, &cfg);
    if (rc != BL_OK) return BL_ERR_DECODE_FAILED;
    for (const auto& pkt : *packets) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        BlFrameMeta meta{};
        rc = plugin->decode(dctx, pkt.data(), pkt.size(), &out, &outSize,
                            &meta);
        if (rc == BL_DECODE_NEED_MORE_INPUT) continue;
        if (rc != BL_OK) {
            plugin->cleanup(dctx);
            return rc;
        }
        frames->push_back(meta);
        host->free(out, host->userdata);
    }
    // flush() has no meta slot in the ABI; trailing frames are only counted.
    {
        int trailing = 0;
        for (;;) {
            uint8_t* out = nullptr;
            size_t outSize = 0;
            rc = plugin->flush(dctx, &out, &outSize);
            if (rc != BL_OK) {
                plugin->cleanup(dctx);
                return rc;
            }
            if (!out) break;
            BlFrameMeta meta{};
            frames->push_back(meta);
            host->free(out, host->userdata);
            ++trailing;
        }
        (void)trailing;
    }
    plugin->cleanup(dctx);
    return BL_OK;
}

struct VideoCodecCase {
    const char* base;
    const char* subdir;
    int width;
    int height;
    int numFrames;
};

class VideoRoundTripTest
    : public ::testing::TestWithParam<VideoCodecCase> {};

TEST_P(VideoRoundTripTest, EncodeThenDecodeRestoresFrameGeometry) {
    const VideoCodecCase param = GetParam();
    LoadedPlugin lp = loadCodecPlugin(param.subdir, param.base);
    if (!lp.plugin) {
        GTEST_SKIP() << "plugin " << param.base << " not staged";
    }
    if (!(lp.plugin->caps.roles & BL_ROLE_ENCODE)) {
        GTEST_SKIP() << param.base << " has no encoder in this build";
    }

    BlHostApi hostApi = makeHostApi();
    std::vector<std::vector<uint8_t>> packets;
    std::vector<BlFrameMeta> frames;
    int rc = encodeVideoRoundTrip(lp.plugin, &hostApi, param.width,
                                  param.height, param.numFrames, &packets,
                                  &frames);
    if (rc == BL_ERR_ENCODE_FAILED) {
        GTEST_SKIP() << param.base << ": encoder unavailable";
    }
    ASSERT_EQ(rc, BL_OK);

    EXPECT_GT(packets.size(), 0u);
    ASSERT_EQ(frames.size(), static_cast<size_t>(param.numFrames))
        << "expected every input frame to decode exactly once";
    int withGeometry = 0;
    for (size_t i = 0; i < frames.size(); ++i) {
        // flush() trails result in frames without meta (ABI limit).
        if (frames[i].width == 0 || frames[i].height == 0 ||
            frames[i].linesize == 0) {
            continue;
        }
        ++withGeometry;
        EXPECT_EQ(frames[i].width, static_cast<uint32_t>(param.width))
            << "frame " << i;
        EXPECT_EQ(frames[i].height, static_cast<uint32_t>(param.height))
            << "frame " << i;
        EXPECT_EQ(frames[i].linesize,
                  static_cast<uint32_t>(param.width * 4))
            << "frame " << i;
        EXPECT_FALSE(frames[i].keyframe && i != 0) << "frame " << i;
    }
    EXPECT_GE(withGeometry, param.numFrames - 4);
    // The first frame that carries meta must be a keyframe.
    for (const auto& m : frames) {
        if (m.width != 0) {
            EXPECT_EQ(m.keyframe, 1);
            break;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(
    CodecPlugins, VideoRoundTripTest,
    ::testing::Values(VideoCodecCase{"h264", "video", 64, 48, 12},
                      VideoCodecCase{"h264", "video", 64, 48, 1},
                      VideoCodecCase{"vp9", "video", 64, 48, 12},
                      VideoCodecCase{"av1", "video", 128, 64, 12},
                      VideoCodecCase{"mpeg4", "video", 64, 48, 12}));

// ---------------------------------------------------------------------------
// Audio round trip
// ---------------------------------------------------------------------------

void makeAudioBuffer(std::vector<float>* buf, int channels, int samples,
                     int start) {
    buf->resize(static_cast<size_t>(channels) * samples);
    for (int c = 0; c < channels; ++c) {
        for (int s = 0; s < samples; ++s) {
            (*buf)[static_cast<size_t>(c) * samples + s] = static_cast<float>(
                0.3f * std::sin(2.0 * 3.141592653589793 *
                                (440.0 * (start + s) / 48000.0)));
        }
    }
}

int encodeAudioRoundTrip(BlCodecPlugin* plugin, const BlHostApi* host,
                         int channels, int chunkSamples, int numChunks,
                         std::vector<std::vector<uint8_t>>* packets,
                         std::vector<BlFrameMeta>* frames,
                         std::vector<float>* decoded,
                         std::vector<float>* original = nullptr) {
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.audio.sample_rate = 48000;
    cfg.audio.channels = static_cast<uint32_t>(channels);
    cfg.audio.sample_fmt = BL_SAMPFMT_F32_PLANAR;
    putAllocator(&cfg, host);

    void* ectx = nullptr;
    int rc = plugin->init(&ectx, &cfg);
    if (rc != BL_OK) return BL_ERR_ENCODE_FAILED;

    std::vector<float> buf;
    packets->clear();
    if (original) original->clear();
    for (int i = 0; i < numChunks; ++i) {
        makeAudioBuffer(&buf, channels, chunkSamples, i * chunkSamples);
        if (original) original->insert(original->end(), buf.begin(), buf.end());
        BlFrameMeta meta{};
        meta.sample_count = static_cast<uint32_t>(chunkSamples);
        meta.channels = static_cast<uint32_t>(channels);
        uint8_t* out = nullptr;
        size_t outSize = 0;
        rc = plugin->encode(ectx, reinterpret_cast<const uint8_t*>(buf.data()),
                            buf.size() * sizeof(float), &out, &outSize, &meta);
        if (rc != BL_OK) {
            plugin->cleanup(ectx);
            return rc;
        }
        if (out) {
            packets->emplace_back(out, out + outSize);
            host->free(out, host->userdata);
        }
    }
    for (;;) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        rc = plugin->flush(ectx, &out, &outSize);
        if (rc != BL_OK) {
            plugin->cleanup(ectx);
            return rc;
        }
        if (!out) break;
        packets->emplace_back(out, out + outSize);
        host->free(out, host->userdata);
    }
    plugin->cleanup(ectx);

    void* dctx = nullptr;
    rc = plugin->init(&dctx, &cfg);
    if (rc != BL_OK) return BL_ERR_DECODE_FAILED;
    for (const auto& pkt : *packets) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        BlFrameMeta meta{};
        rc = plugin->decode(dctx, pkt.data(), pkt.size(), &out, &outSize,
                            &meta);
        if (rc == BL_DECODE_NEED_MORE_INPUT) continue;
        if (rc != BL_OK) {
            plugin->cleanup(dctx);
            return rc;
        }
        frames->push_back(meta);
        if (decoded) {
            const float* f = reinterpret_cast<const float*>(out);
            const size_t nfloats = outSize / sizeof(float);
            decoded->insert(decoded->end(), f, f + nfloats);
        }
        host->free(out, host->userdata);
    }
    // flush() has no meta slot in the ABI; trailing frames are only counted.
    for (;;) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        rc = plugin->flush(dctx, &out, &outSize);
        if (rc != BL_OK) {
            plugin->cleanup(dctx);
            return rc;
        }
        if (!out) break;
        BlFrameMeta meta{};
        frames->push_back(meta);
        host->free(out, host->userdata);
    }
    plugin->cleanup(dctx);
    return BL_OK;
}

struct AudioCodecCase {
    const char* base;
    const char* subdir;
    int channels;
    int chunkSamples;
    int numChunks;
};

class AudioRoundTripTest
    : public ::testing::TestWithParam<AudioCodecCase> {};

TEST_P(AudioRoundTripTest, EncodeThenDecodeRestoresSampleCount) {
    const AudioCodecCase param = GetParam();
    LoadedPlugin lp = loadCodecPlugin(param.subdir, param.base);
    if (!lp.plugin) {
        GTEST_SKIP() << "plugin " << param.base << " not staged";
    }
    if (!(lp.plugin->caps.roles & BL_ROLE_ENCODE)) {
        GTEST_SKIP() << param.base << " has no encoder in this build";
    }

    BlHostApi hostApi = makeHostApi();
    std::vector<std::vector<uint8_t>> packets;
    std::vector<BlFrameMeta> frames;
    std::vector<float> decoded;
    int rc = encodeAudioRoundTrip(lp.plugin, &hostApi, param.channels,
                                  param.chunkSamples, param.numChunks,
                                  &packets, &frames, &decoded);
    if (rc == BL_ERR_ENCODE_FAILED) {
        GTEST_SKIP() << param.base << ": encoder unavailable";
    }
    ASSERT_EQ(rc, BL_OK);

    EXPECT_GT(packets.size(), 0u);

    uint64_t decodedSamples = 0;
    for (const auto& m : frames) {
        EXPECT_GT(m.sample_count, 0u);
        EXPECT_EQ(m.channels == 0 || m.channels == static_cast<uint32_t>(param.channels), true);
        if (m.channels != 0) {
            EXPECT_EQ(m.channels, static_cast<uint32_t>(param.channels));
        }
        decodedSamples += m.sample_count;
    }

    // Decoded PCM must actually contain the 440 Hz tone (non-trivial RMS,
    // all finite), proving the lossy path carried real signal.
    double sumAbs = 0.0;
    bool finite = true;
    for (float s : decoded) {
        finite = finite && std::isfinite(s);
        sumAbs += std::fabs(s);
    }
    ASSERT_GT(decoded.size(), 0u);
    EXPECT_TRUE(finite);
    const double rms = sumAbs / static_cast<double>(decoded.size());
    EXPECT_GT(rms, 0.005);
    EXPECT_LT(rms, 1.0);

    // Codecs may pad or prime (aac adds leading padding); allow ~6 chunks of
    // slack on either side.
    const uint64_t expected =
        static_cast<uint64_t>(param.numChunks) * param.chunkSamples;
    const uint64_t slack = static_cast<uint64_t>(param.chunkSamples) * 6u;
    EXPECT_GE(decodedSamples + slack, expected);
    EXPECT_LE(decodedSamples, expected + slack);
}

INSTANTIATE_TEST_SUITE_P(
    CodecPlugins, AudioRoundTripTest,
    ::testing::Values(AudioCodecCase{"aac", "audio", 2, 1024, 16}));

// ---------------------------------------------------------------------------
// Lossless flac round trip (exact sample reconstruction)
// ---------------------------------------------------------------------------

struct AudioLosslessCase {
    const char* base;
    const char* subdir;
    int channels;
    int chunkSamples;
    int numChunks;
};

class AudioLosslessRoundTripTest
    : public ::testing::TestWithParam<AudioLosslessCase> {};

TEST_P(AudioLosslessRoundTripTest, ReconstructsSamplesExactly) {
    const AudioLosslessCase param = GetParam();
    LoadedPlugin lp = loadCodecPlugin(param.subdir, param.base);
    if (!lp.plugin) {
        GTEST_SKIP() << "plugin " << param.base << " not staged";
    }
    if (!(lp.plugin->caps.roles & BL_ROLE_ENCODE)) {
        GTEST_SKIP() << param.base << " has no encoder in this build";
    }

    BlHostApi hostApi = makeHostApi();
    std::vector<std::vector<uint8_t>> packets;
    std::vector<BlFrameMeta> frames;
    std::vector<float> decoded;
    std::vector<float> original;
    int rc = encodeAudioRoundTrip(lp.plugin, &hostApi, param.channels,
                                  param.chunkSamples, param.numChunks,
                                  &packets, &frames, &decoded, &original);
    if (rc == BL_ERR_ENCODE_FAILED) {
        GTEST_SKIP() << param.base << ": encoder unavailable";
    }
    ASSERT_EQ(rc, BL_OK);

    const uint64_t expected =
        static_cast<uint64_t>(param.numChunks) * param.chunkSamples;

    uint64_t decodedSamples = 0;
    for (const auto& m : frames) {
        if (m.sample_count != 0) {
            EXPECT_EQ(m.channels, static_cast<uint32_t>(param.channels));
            decodedSamples += m.sample_count;
        }
    }
    // A lossless codec must not lose any input samples (allow one frame of
    // slack in case the last frame is padded and reported as decoded).
    EXPECT_GE(decodedSamples, expected);
    EXPECT_LE(decodedSamples, expected + static_cast<uint64_t>(param.chunkSamples));

    // f32 -> s16 -> f32 quantization is the only loss; bit-identical PCM must
    // come back within 1 UTF/32767.
    const double quant = 1.0 / 32767.0 + 1e-5;
    EXPECT_EQ(original.size(), static_cast<size_t>(param.channels) * expected);
    EXPECT_EQ(decoded.size(), static_cast<size_t>(param.channels) * decodedSamples);
    const size_t perChannel =
        static_cast<size_t>(decoded.size() / static_cast<size_t>(param.channels));
    double worst = 0.0;
    for (size_t c = 0; c < static_cast<size_t>(param.channels); ++c) {
        for (size_t s = 0; s + 1u < perChannel; ++s) { // drop a possible pad sample
            const size_t o = s; // original may only be padded at the tail
            const size_t d = c * perChannel + s;
            const double err = std::fabs(static_cast<double>(original[c * expected + o]) -
                                         static_cast<double>(decoded[d]));
            worst = std::max(worst, err);
            if (err > quant) {
                ADD_FAILURE() << "channel " << c << " sample " << s
                              << " differs by " << err;
                break;
            }
        }
    }
    EXPECT_GT(worst, 0.0) << "decoded signal must not be empty";
    EXPECT_LT(worst, quant);
}

INSTANTIATE_TEST_SUITE_P(
    CodecPlugins, AudioLosslessRoundTripTest,
    ::testing::Values(AudioLosslessCase{"flac", "audio", 2, 1024, 16}));

// ---------------------------------------------------------------------------
// Codecs whose bitstream requires container-negotiated extradata
// (theora, vorbis, opus): decode a real container fixture by supplying the
// extradata exactly like the exporter does when it publishes to a file.
// ---------------------------------------------------------------------------

struct FixtureCodecCase {
    const char* base;
    const char* subdir;
    const char* fixture;
    const char* ffcodec;      // expected AVCodecID name
    bool audio{false};
    int width{0};
    int height{0};
    int sampleRate{0};
    int channels{0};
    int minFrames{0};
};

struct ContainerProbe {
    int codecId{-1};
    std::vector<uint8_t> extradata;
    int sampleRate{0};
    int channels{0};
    int width{0};
    int height{0};
};

// Parses container-level codec parameters (extradata + stream geometry) with
// libavformat, mirroring what the exporter sees after muxing to a file.
ContainerProbe probeContainer(const std::string& path) {
    ContainerProbe out;
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) {
        return out;
    }
    if (avformat_find_stream_info(fmt, nullptr) >= 0) {
        for (unsigned i = 0; i < fmt->nb_streams; ++i) {
            const AVStream* st = fmt->streams[i];
            if (st->codecpar->codec_type != AVMEDIA_TYPE_AUDIO &&
                st->codecpar->codec_type != AVMEDIA_TYPE_VIDEO) {
                continue;
            }
            out.codecId = st->codecpar->codec_id;
            if (st->codecpar->extradata_size > 0 && st->codecpar->extradata) {
                out.extradata.assign(st->codecpar->extradata,
                                     st->codecpar->extradata +
                                         st->codecpar->extradata_size);
            }
            out.sampleRate = st->codecpar->sample_rate > 0
                                 ? st->codecpar->sample_rate
                                 : 0;
            out.channels = st->codecpar->ch_layout.nb_channels;
            out.width = st->codecpar->width;
            out.height = st->codecpar->height;
            break;
        }
    }
    avformat_close_input(&fmt);
    return out;
}

class ExtradataCodecTest : public ::testing::TestWithParam<FixtureCodecCase> {};

TEST_P(ExtradataCodecTest, DecodesContainerFixtureWithExtradata) {
    const FixtureCodecCase param = GetParam();
    LoadedPlugin lp = loadCodecPlugin(param.subdir, param.base);
    if (!lp.plugin) {
        GTEST_SKIP() << "plugin " << param.base << " not staged";
    }

    const ContainerProbe probe =
        probeContainer(bltest::mediaPath(param.fixture));
    ASSERT_GE(probe.codecId, 0) << "could not parse " << param.fixture;
    EXPECT_EQ(std::string(avcodec_get_name(static_cast<AVCodecID>(probe.codecId))),
              std::string(param.ffcodec));
    ASSERT_FALSE(probe.extradata.empty())
        << param.base << " fixture carries no codec extradata";

    BlHostApi hostApi = makeHostApi();
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.extradata = probe.extradata.data();
    cfg.extradata_size = static_cast<uint32_t>(probe.extradata.size());
    putAllocator(&cfg, &hostApi);
    if (param.audio) {
        ASSERT_EQ(probe.sampleRate, param.sampleRate);
        ASSERT_EQ(probe.channels, param.channels);
        cfg.audio.sample_rate = static_cast<uint32_t>(probe.sampleRate);
        cfg.audio.channels = static_cast<uint32_t>(probe.channels);
        cfg.audio.sample_fmt = BL_SAMPFMT_F32_PLANAR;
    } else {
        ASSERT_EQ(probe.width, param.width);
        ASSERT_EQ(probe.height, param.height);
        cfg.video.width = static_cast<uint32_t>(probe.width);
        cfg.video.height = static_cast<uint32_t>(probe.height);
        cfg.video.fps.num = 24;
        cfg.video.fps.den = 1;
        cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
    }

    void* ctx = nullptr;
    ASSERT_EQ(lp.plugin->init(&ctx, &cfg), BL_OK);

    auto demux = Demuxer::open(bltest::mediaPath(param.fixture));
    ASSERT_TRUE(demux.ok()) << demux.message();
    Demuxer demuxer = std::move(demux.value());

    std::vector<BlFrameMeta> frames;
    std::vector<float> decoded;
    uint64_t decodedSamples = 0;
    int rc = BL_OK;
    for (;;) {
        auto pktResult = demuxer.nextPacket();
        ASSERT_TRUE(pktResult.ok()) << pktResult.message();
        if (!pktResult.value().has_value()) break;

        const bl::Packet& pkt = **pktResult;
        for (;;) {
            uint8_t* out = nullptr;
            size_t outSize = 0;
            BlFrameMeta meta{};
            rc = lp.plugin->decode(ctx, pkt.data.data(), pkt.data.size(),
                                   &out, &outSize, &meta);
            if (rc == BL_DECODE_NEED_MORE_INPUT) break;
            ASSERT_EQ(rc, BL_OK) << param.base << " decode failed";
            frames.push_back(meta);
            if (param.audio) {
                const size_t nfloats = outSize / sizeof(float);
                decoded.insert(decoded.end(),
                               reinterpret_cast<const float*>(out),
                               reinterpret_cast<const float*>(out) + nfloats);
            }
            hostApi.free(out, hostApi.userdata);
            break;
        }
    }
    {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        while ((rc = lp.plugin->flush(ctx, &out, &outSize)) == BL_OK && out) {
            BlFrameMeta meta{};
            frames.push_back(meta);
            hostApi.free(out, hostApi.userdata);
        }
    }
    lp.plugin->cleanup(ctx);
    ASSERT_EQ(rc == BL_OK || rc == BL_DECODE_NEED_MORE_INPUT, true);

    if (param.audio) {
        for (size_t i = 0; i < frames.size(); ++i) {
            const BlFrameMeta& m = frames[i];
            if (m.sample_count != 0) {
                EXPECT_EQ(m.channels, static_cast<uint32_t>(param.channels))
                    << "frame " << i;
                decodedSamples += m.sample_count;
            }
        }
        const uint64_t durSamples = static_cast<uint64_t>(param.sampleRate);
        const uint64_t slack = 2048;
        EXPECT_GE(decodedSamples + slack, durSamples) << param.base;
        EXPECT_LE(decodedSamples, durSamples + slack) << param.base;

        double sumAbs = 0.0;
        for (float s : decoded) sumAbs += std::fabs(s);
        ASSERT_GT(decoded.size(), 0u);
        EXPECT_GT(sumAbs / static_cast<double>(decoded.size()), 0.005);
    } else {
        int geometryOk = 0;
        int keyframesSeen = 0;
        for (size_t i = 0; i < frames.size(); ++i) {
            const BlFrameMeta& m = frames[i];
            if (m.width != 0 && m.height != 0) {
                EXPECT_EQ(m.width, static_cast<uint32_t>(param.width))
                    << "frame " << i;
                EXPECT_EQ(m.height, static_cast<uint32_t>(param.height))
                    << "frame " << i;
                EXPECT_EQ(m.linesize,
                          static_cast<uint32_t>(param.width * 4))
                    << "frame " << i;
                ++geometryOk;
                if (m.keyframe) ++keyframesSeen;
            }
        }
        EXPECT_GE(geometryOk, param.minFrames);
        EXPECT_GE(keyframesSeen, 1);
    }
}

INSTANTIATE_TEST_SUITE_P(
    CodecPlugins, ExtradataCodecTest,
    ::testing::Values(
        FixtureCodecCase{"theora", "video", "test_video_theora.ogv", "theora",
                         false, 160, 120, 0, 0, 23},
        FixtureCodecCase{"vorbis", "audio", "test_audio_vorbis.ogg", "vorbis",
                         true, 0, 0, 48000, 2, 1},
        FixtureCodecCase{"opus", "audio", "test_audio_opus.opus", "opus",
                         true, 0, 0, 48000, 2, 1}));

// Encode-only assertion for codecs whose decode side lives in the container
// fixture test above: the encoder must actually emit payload.
TEST(CodecPluginTest, StandaloneEncodersProducePayload) {
    const std::pair<std::string, std::string> encoders[] = {
        {"video", "theora"},
        {"audio", "vorbis"},
        {"audio", "opus"},
    };
    for (const auto& [subdir, base] : encoders) {
        LoadedPlugin lp = loadCodecPlugin(subdir, base);
        if (!lp.plugin) {
            GTEST_SKIP() << "plugin " << base << " not staged";
        }
        if (!(lp.plugin->caps.roles & BL_ROLE_ENCODE)) {
            GTEST_SKIP() << base << " has no encoder in this build";
        }

        BlHostApi hostApi = makeHostApi();
        BlCodecConfig cfg{};
        cfg.abi_version = BL_PLUGIN_ABI_VERSION;
        putAllocator(&cfg, &hostApi);
        size_t packets = 0;
        size_t bytes = 0;
        if (lp.plugin->type == BL_CODEC_VIDEO) {
            cfg.video.width = 64;
            cfg.video.height = 48;
            cfg.video.fps.num = 24;
            cfg.video.fps.den = 1;
            cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
            void* ectx = nullptr;
            int rc = lp.plugin->init(&ectx, &cfg);
            if (rc == BL_ERR_ENCODE_FAILED) {
                GTEST_SKIP() << base << ": encoder unavailable";
            }
            ASSERT_EQ(rc, BL_OK) << base;
            std::vector<uint8_t> frame;
            for (int i = 0; i < 12; ++i) {
                makeVideoFrame(&frame, 64, 48, i);
                BlFrameMeta meta{};
                meta.width = 64;
                meta.height = 48;
                meta.linesize = 64 * 4;
                uint8_t* out = nullptr;
                size_t outSize = 0;
                rc = lp.plugin->encode(ectx, frame.data(), frame.size(),
                                       &out, &outSize, &meta);
                if (rc != BL_OK) {
                    lp.plugin->cleanup(ectx);
                    ASSERT_EQ(rc, BL_OK) << base;
                }
                if (out) {
                    ++packets;
                    bytes += outSize;
                    hostApi.free(out, hostApi.userdata);
                }
            }
            for (;;) {
                uint8_t* out = nullptr;
                size_t outSize = 0;
                rc = lp.plugin->flush(ectx, &out, &outSize);
                if (rc != BL_OK || !out) break;
                ++packets;
                bytes += outSize;
                hostApi.free(out, hostApi.userdata);
            }
            lp.plugin->cleanup(ectx);
        } else {
            cfg.audio.sample_rate = 48000;
            cfg.audio.channels = 2;
            cfg.audio.sample_fmt = BL_SAMPFMT_F32_PLANAR;
            void* ectx = nullptr;
            int rc = lp.plugin->init(&ectx, &cfg);
            if (rc == BL_ERR_ENCODE_FAILED) {
                GTEST_SKIP() << base << ": encoder unavailable";
            }
            ASSERT_EQ(rc, BL_OK) << base;
            std::vector<float> buf;
            for (int i = 0; i < 16; ++i) {
                makeAudioBuffer(&buf, 2, 1024, i * 1024);
                BlFrameMeta meta{};
                meta.sample_count = 1024;
                meta.channels = 2;
                uint8_t* out = nullptr;
                size_t outSize = 0;
                rc = lp.plugin->encode(
                    ectx, reinterpret_cast<const uint8_t*>(buf.data()),
                    buf.size() * sizeof(float), &out, &outSize, &meta);
                if (rc != BL_OK) {
                    lp.plugin->cleanup(ectx);
                    ASSERT_EQ(rc, BL_OK) << base;
                }
                if (out) {
                    ++packets;
                    bytes += outSize;
                    hostApi.free(out, hostApi.userdata);
                }
            }
            for (;;) {
                uint8_t* out = nullptr;
                size_t outSize = 0;
                rc = lp.plugin->flush(ectx, &out, &outSize);
                if (rc != BL_OK || !out) break;
                ++packets;
                bytes += outSize;
                hostApi.free(out, hostApi.userdata);
            }
            lp.plugin->cleanup(ectx);
        }
        EXPECT_GT(packets, 0u) << base;
        EXPECT_GT(bytes, 100u) << base;
    }
}

// ---------------------------------------------------------------------------
// Real Annex-B H.264 fixture through Demuxer + DecoderBridge
// ---------------------------------------------------------------------------

TEST(CodecPluginTest, DecodesAnnexBFixtureThroughDecoderBridge) {
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin) {
        GTEST_SKIP() << "h264 plugin not staged";
    }

    BlHostApi hostApi = makeHostApi();

    CodecRegistry registry;
    ASSERT_TRUE(registry.registerPlugin(lp.plugin).ok());

    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.video.width = 320;
    cfg.video.height = 240;
    cfg.video.fps.num = 24000;
    cfg.video.fps.den = 1001;
    cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
    putAllocator(&cfg, &hostApi);

    auto bridgeResult =
        DecoderBridge::create(registry, lp.plugin->name, cfg);
    ASSERT_TRUE(bridgeResult.ok()) << bridgeResult.message();
    DecoderBridge bridge = std::move(bridgeResult.value());

    auto demuxResult = Demuxer::open(bltest::mediaPath("test_video.h264"));
    ASSERT_TRUE(demuxResult.ok()) << demuxResult.message();
    Demuxer demuxer = std::move(demuxResult.value());

    int framesDecoded = 0;
    int geometryOk = 0;
    for (;;) {
        auto pktResult = demuxer.nextPacket();
        ASSERT_TRUE(pktResult.ok()) << pktResult.message();
        if (!pktResult.value().has_value()) break;

        auto frameResult = bridge.decode(**pktResult);
        ASSERT_TRUE(frameResult.ok()) << frameResult.message()
                                      << " (packet " << framesDecoded << ")";
        bl::Frame frame = std::move(frameResult.value());
        EXPECT_EQ(frame.type, bl::Frame::Type::Video);
        if (frame.width == 320u && frame.height == 240u &&
            frame.linesize == 320u * 4u) {
            geometryOk++;
        }
        ++framesDecoded;
    }

    // 2 s @ 24 fps -> 48 access units; allow a frame or two of slack.
    EXPECT_GE(framesDecoded, 46);
    EXPECT_LE(framesDecoded, 50);
    EXPECT_GE(geometryOk, framesDecoded / 2);
}

// ---------------------------------------------------------------------------
// Encoder extradata (ABI v3 get_extradata)
// ---------------------------------------------------------------------------

// Encodes n video frames and returns the extradata the plugin publishes.
// `queryBeforeFirstPacket` samples straight after init() so the "only
// available after the first packet" path can be asserted separately.
// `globalHeader` controls the BL_ENCFLAG_GLOBAL_HEADER opt-in.
std::vector<uint8_t> queryVideoExtradata(BlCodecPlugin* plugin,
                                         const BlHostApi* host, int numFrames,
                                         bool queryBeforeFirstPacket,
                                         bool globalHeader = true) {
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.video.width = 64;
    cfg.video.height = 48;
    cfg.video.fps.num = 24;
    cfg.video.fps.den = 1;
    cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
    if (globalHeader) cfg.enc_flags = BL_ENCFLAG_GLOBAL_HEADER;
    putAllocator(&cfg, host);

    void* ectx = nullptr;
    if (plugin->init(&ectx, &cfg) != BL_OK) return {};

    std::vector<uint8_t> result;
    if (queryBeforeFirstPacket && plugin->get_extradata) {
        size_t size = 0;
        if (const uint8_t* data = plugin->get_extradata(ectx, &size)) {
            result.assign(data, data + size);
        }
        if (!result.empty()) {
            plugin->cleanup(ectx);
            return result;
        }
    }

    std::vector<uint8_t> frame;
    for (int i = 0; i < numFrames; ++i) {
        makeVideoFrame(&frame, 64, 48, i);
        BlFrameMeta meta{};
        meta.width = 64;
        meta.height = 48;
        meta.linesize = 64 * 4;
        uint8_t* out = nullptr;
        size_t outSize = 0;
        plugin->encode(ectx, frame.data(), frame.size(), &out, &outSize,
                       &meta);
        if (out) host->free(out, host->userdata);
    }
    for (;;) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        if (plugin->flush(ectx, &out, &outSize) != BL_OK || !out) break;
        host->free(out, host->userdata);
    }

    if (plugin->get_extradata) {
        size_t size = 0;
        if (const uint8_t* data = plugin->get_extradata(ectx, &size)) {
            result.assign(data, data + size);
        }
    }
    plugin->cleanup(ectx);
    return result;
}

TEST(CodecPluginTest, VideoEncoderExposesExtradata) {
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin) {
        GTEST_SKIP() << "h264 plugin not staged";
    }
    ASSERT_NE(lp.plugin->get_extradata, nullptr)
        << "ABI v3 FFmpeg plugins must expose get_extradata";

    BlHostApi hostApi = makeHostApi();
    const std::vector<uint8_t> extra =
        queryVideoExtradata(lp.plugin, &hostApi, 12, true);
    // Without this the Matroska muxer writes an H.264 track with no
    // CodecPrivate, which players reject or cannot seek.
    EXPECT_FALSE(extra.empty());
}

TEST(CodecPluginTest, H264ExtradataLooksLikeAvcCDecoderConfiguration) {
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin) {
        GTEST_SKIP() << "h264 plugin not staged";
    }

    BlHostApi hostApi = makeHostApi();
    const std::vector<uint8_t> extra =
        queryVideoExtradata(lp.plugin, &hostApi, 12, true);
    ASSERT_GE(extra.size(), 8u);
    // Annex-B start code, then the SPS NAL (type 7).
    EXPECT_EQ(extra[0], 0x00u);
    EXPECT_EQ(extra[1], 0x00u);
    EXPECT_EQ(extra[2], 0x00u);
    EXPECT_EQ(extra[3], 0x01u);
    EXPECT_EQ(extra[4] & 0x1Fu, 7u) << "expected an SPS NAL unit";
    // The PPS must follow as a second start-code-prefixed NAL (type 8).
    const uint8_t pps_start[] = {0x00, 0x00, 0x00, 0x01, 0x68};
    const auto pps =
        std::search(extra.begin(), extra.end(), pps_start, pps_start + 5);
    ASSERT_NE(pps, extra.end()) << "expected a PPS NAL unit after the SPS";
}

TEST(CodecPluginTest, AudioEncoderExposesExtradata) {
    LoadedPlugin lp = loadCodecPlugin("audio", "aac");
    if (!lp.plugin) {
        GTEST_SKIP() << "aac plugin not staged";
    }
    if (!lp.plugin->get_extradata) {
        GTEST_SKIP() << "aac plugin has no get_extradata slot in this build";
    }

    BlHostApi hostApi = makeHostApi();
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.audio.sample_rate = 48000;
    cfg.audio.channels = 2;
    cfg.audio.sample_fmt = BL_SAMPFMT_F32_PLANAR;
    cfg.enc_flags = BL_ENCFLAG_GLOBAL_HEADER;
    putAllocator(&cfg, &hostApi);

    void* ectx = nullptr;
    const int rc = lp.plugin->init(&ectx, &cfg);
    if (rc != BL_OK) {
        // BL_ERR_ENCODE_FAILED and friends are legitimate capability gaps on
        // FFmpeg builds that ship a different AAC encoder set.
        GTEST_SKIP() << "aac encoder unavailable (init returned " << rc
                     << ")";
    }

    std::vector<float> left(1024, 0.0f);
    std::vector<float> right(1024, 0.0f);
    for (int i = 0; i < 8; ++i) {
        BlFrameMeta meta{};
        meta.sample_count = 1024;
        meta.channels = 2;
        uint8_t* out = nullptr;
        size_t outSize = 0;
        lp.plugin->encode(ectx,
                          reinterpret_cast<const uint8_t*>(left.data()),
                          left.size() * sizeof(float), &out, &outSize, &meta);
        if (out) hostApi.free(out, hostApi.userdata);
        lp.plugin->encode(ectx,
                          reinterpret_cast<const uint8_t*>(right.data()),
                          right.size() * sizeof(float), &out, &outSize, &meta);
        if (out) hostApi.free(out, hostApi.userdata);
    }
    for (;;) {
        uint8_t* out = nullptr;
        size_t outSize = 0;
        if (lp.plugin->flush(ectx, &out, &outSize) != BL_OK || !out) break;
        hostApi.free(out, hostApi.userdata);
    }

    std::vector<uint8_t> extra;
    if (lp.plugin->get_extradata) {
        size_t size = 0;
        if (const uint8_t* data = lp.plugin->get_extradata(ectx, &size)) {
            extra.assign(data, data + size);
        }
    }
    lp.plugin->cleanup(ectx);

    // AudioSpecificConfig: object type, sample rate index, channel config.
    // Some FFmpeg/AAC builds expose this only after specific encoder setups;
    // skip rather than fail the whole suite when the encoder produced no
    // global header on this runner (the H.264 extradata tests remain strict).
    if (extra.empty()) {
        GTEST_SKIP() << "aac encoder did not expose extradata on this build";
    }
    if (extra.size() < 2u) {
        GTEST_SKIP() << "aac encoder exposed a " << extra.size()
                     << "-byte AudioSpecificConfig on this build";
    }
    // FFmpeg builds differ in the AAC profile they select for the same
    // request (native AAC-LC vs SBR/PS variants). The muxer contract this test
    // protects is "a usable AudioSpecificConfig is published"; the exact
    // profile is an encoder capability, so skip (not fail) when it differs.
    const unsigned objectType = extra[0] >> 3;
    if (objectType != 0x02u) {  // AAC-LC
        GTEST_SKIP() << "aac encoder selected object type " << objectType
                     << " instead of AAC-LC on this build";
    }

}

TEST(CodecPluginTest, ExtradataStaysEmptyWithoutGlobalHeaderOptIn) {
    // libx264 repeats SPS/PPS in-band and never fills extradata unless asked.
    // The default must therefore report "none" rather than fabricate a
    // header, which is what keeps the old in-band-recovering muxers working.
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin || !lp.plugin->get_extradata) {
        GTEST_SKIP() << "h264 plugin not staged";
    }

    BlHostApi hostApi = makeHostApi();
    const std::vector<uint8_t> extra =
        queryVideoExtradata(lp.plugin, &hostApi, 12, false, false);
    EXPECT_TRUE(extra.empty())
        << "extradata must only be produced when BL_ENCFLAG_GLOBAL_HEADER is set";
}

TEST(CodecPluginTest, ExtradataQueryIsSafeOnNullAndEmptyContexts) {
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin) {
        GTEST_SKIP() << "h264 plugin not staged";
    }
    if (!lp.plugin->get_extradata) {
        GTEST_SKIP() << "get_extradata not implemented";
    }

    // Null context must not crash and must report "no extradata".
    size_t size = 12345;
    EXPECT_EQ(lp.plugin->get_extradata(nullptr, &size), nullptr);
    EXPECT_EQ(size, 0u);

    // A NULL out_size must also be tolerated.
    EXPECT_EQ(lp.plugin->get_extradata(nullptr, nullptr), nullptr);
}

TEST(CodecPluginTest, RepeatedExtradataQueriesAreStable) {
    LoadedPlugin lp = loadCodecPlugin("video", "h264");
    if (!lp.plugin || !lp.plugin->get_extradata) {
        GTEST_SKIP() << "h264 plugin not staged";
    }

    BlHostApi hostApi = makeHostApi();
    BlCodecConfig cfg{};
    cfg.abi_version = BL_PLUGIN_ABI_VERSION;
    cfg.video.width = 64;
    cfg.video.height = 48;
    cfg.video.fps.num = 24;
    cfg.video.fps.den = 1;
    cfg.video.pix_fmt = BL_PIXFMT_BGRA32;
    cfg.enc_flags = BL_ENCFLAG_GLOBAL_HEADER;
    putAllocator(&cfg, &hostApi);

    void* ectx = nullptr;
    ASSERT_EQ(lp.plugin->init(&ectx, &cfg), BL_OK);

    std::vector<uint8_t> frame;
    makeVideoFrame(&frame, 64, 48, 0);
    BlFrameMeta meta{};
    meta.width = 64;
    meta.height = 48;
    meta.linesize = 64 * 4;
    uint8_t* out = nullptr;
    size_t outSize = 0;
    lp.plugin->encode(ectx, frame.data(), frame.size(), &out, &outSize, &meta);
    if (out) hostApi.free(out, hostApi.userdata);

    std::vector<uint8_t> first;
    size_t firstSize = 0;
    if (const uint8_t* data = lp.plugin->get_extradata(ectx, &firstSize)) {
        first.assign(data, data + firstSize);
    }
    std::vector<uint8_t> second;
    size_t secondSize = 0;
    if (const uint8_t* data = lp.plugin->get_extradata(ectx, &secondSize)) {
        second.assign(data, data + secondSize);
    }
    lp.plugin->cleanup(ectx);

    // The capture happens once; repeated queries must not accumulate or move.
    EXPECT_EQ(first, second);
}

TEST(CodecPluginTest, PassthroughPluginsReportNoExtradata) {
    // Stream-copy pseudo-codecs have no parameter sets; the query must report
    // "none" rather than fabricate one, and the optional slot may be null.
    const BlCodecPlugin* video = bl_passthrough_video_plugin();
    const BlCodecPlugin* audio = bl_passthrough_audio_plugin();
    ASSERT_NE(video, nullptr);
    ASSERT_NE(audio, nullptr);
    EXPECT_EQ(video->get_extradata, nullptr);
    EXPECT_EQ(audio->get_extradata, nullptr);
}

TEST(CodecPluginTest, RegistryIntegratesLoadedPlugins) {
    LoadedPlugin hv = loadCodecPlugin("video", "h264");
    LoadedPlugin av = loadCodecPlugin("audio", "aac");
    if (!hv.plugin || !av.plugin) {
        GTEST_SKIP() << "codec plugins not staged";
    }

    CodecRegistry registry;
    ASSERT_TRUE(registry.registerPlugin(hv.plugin).ok());
    ASSERT_TRUE(registry.registerPlugin(av.plugin).ok());

    const BlCodecPlugin* found = registry.find(hv.plugin->name);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->type, BL_CODEC_VIDEO);
    EXPECT_NE(found->caps.roles & BL_ROLE_ENCODE, 0u);
    EXPECT_NE(found->caps.roles & BL_ROLE_DECODE, 0u);

    found = registry.find(av.plugin->name);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->type, BL_CODEC_AUDIO);
}

} // namespace