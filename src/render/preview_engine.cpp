#include <bl_render/preview_engine.hpp>

#include <bl_core/logger.hpp>
#include <bl_render/nested_sequence_resolver.hpp>
#include <bl_timeline/nested_sequence.hpp>
#include <bl_timeline/timeline.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace bl {

namespace {

struct NestedResolver : public INestedSequenceResolver {
    std::vector<NestedSequence> registry;
    IDecodeProvider* provider{nullptr};

    const NestedSequence* find(const std::string& id) const {
        for (const auto& ns : registry)
            if (ns.id == id) return &ns;
        return nullptr;
    }

    Result<CompositorResult> renderNested(const std::string& sequenceId, Time t,
                                         uint32_t w, uint32_t h,
                                         int depth) override {
        if (depth > 4) {
            return Result<CompositorResult>::err(
                Err::InvalidArgument, "nested sequence depth limit exceeded");
        }
        if (!provider) {
            return Result<CompositorResult>::err(
                Err::InvalidArgument, "no decode provider");
        }
        const NestedSequence* ns = find(sequenceId);
        if (!ns) {
            return Result<CompositorResult>::err(
                Err::FileNotFound, "unknown nested sequence");
        }
        CompositorConfig cfg{w, h};
        auto comp = Compositor::create(cfg, nullptr, this);
        if (!comp.ok()) {
            return Result<CompositorResult>::err(comp.code(), comp.message());
        }
        TimelineSnapshot snap(ns->sequence);
        return comp.value().renderFrame(snap, t, *provider);
    }
};

struct RenderCacheKey {
    int64_t timeTicks{0};
    uint32_t width{0};
    uint32_t height{0};

    bool operator==(const RenderCacheKey& o) const noexcept {
        return timeTicks == o.timeTicks && width == o.width &&
               height == o.height;
    }
};

struct RenderCacheKeyHash {
    size_t operator()(const RenderCacheKey& k) const noexcept {
        size_t h = std::hash<int64_t>{}(k.timeTicks);
        h ^= std::hash<uint32_t>{}(k.width) + 0x9e3779b9 + (h << 6) +
             (h >> 2);
        h ^= std::hash<uint32_t>{}(k.height) + 0x9e3779b9 + (h << 6) +
             (h >> 2);
        return h;
    }
};

} // namespace

struct PreviewEngine::Impl {
    std::unique_ptr<NestedResolver> resolver;
    Compositor compositor;
    FrameCache cache;
    MediaDecodeSource decoder;

    // Render cache for composited timeline frames (pre-render / playback reuse).
    struct RenderCacheEntry {
        RenderCacheKey key;
        CompositorResult result;
        size_t bytes{0};
    };
    size_t renderCacheMaxBytes{0};
    size_t renderCacheBytesUsed_{0};
    std::list<RenderCacheEntry> renderLru_; // front = most recently used
    std::unordered_map<RenderCacheKey, std::list<RenderCacheEntry>::iterator,
                       RenderCacheKeyHash>
        renderMap_;

    void renderCacheClear() noexcept {
        renderLru_.clear();
        renderMap_.clear();
        renderCacheBytesUsed_ = 0;
    }

    std::optional<CompositorResult> renderCacheGet(const RenderCacheKey& key) {
        auto it = renderMap_.find(key);
        if (it == renderMap_.end()) return std::nullopt;
        // move to front
        renderLru_.splice(renderLru_.begin(), renderLru_, it->second);
        return it->second->result;
    }

    void renderCachePut(const RenderCacheKey& key, const CompositorResult& r) {
        if (renderCacheMaxBytes == 0) return;
        size_t bytes = r.data.size();
        if (bytes > renderCacheMaxBytes) return; // too big to cache
        auto existing = renderMap_.find(key);
        if (existing != renderMap_.end()) {
            renderCacheBytesUsed_ -= existing->second->bytes;
            existing->second->result = r;
            existing->second->bytes = bytes;
            renderCacheBytesUsed_ += bytes;
            renderLru_.splice(renderLru_.begin(), renderLru_, existing->second);
            return;
        }
        // evict
        while (!renderLru_.empty() &&
               renderCacheBytesUsed_ + bytes > renderCacheMaxBytes) {
            auto& back = renderLru_.back();
            renderCacheBytesUsed_ -= back.bytes;
            renderMap_.erase(back.key);
            renderLru_.pop_back();
        }
        RenderCacheEntry e;
        e.key = key;
        e.result = r;
        e.bytes = bytes;
        renderLru_.push_front(std::move(e));
        renderMap_[key] = renderLru_.begin();
        renderCacheBytesUsed_ += bytes;
    }

    Impl(std::unique_ptr<NestedResolver> res, Compositor comp, Config config,
         std::vector<MediaBinItem> mediaBin)
        : resolver(std::move(res)),
          compositor(std::move(comp)),
          cache(config.cacheBytes),
          decoder(std::move(mediaBin), cache, config.plugins),
          renderCacheMaxBytes(config.renderCacheBytes) {
        if (resolver) resolver->provider = &decoder;
    }
};

PreviewEngine::PreviewEngine(PreviewEngine&&) noexcept = default;
PreviewEngine& PreviewEngine::operator=(PreviewEngine&&) noexcept = default;
PreviewEngine::~PreviewEngine() = default;

Result<PreviewEngine> PreviewEngine::create(
    Config config, std::vector<MediaBinItem> mediaBin,
    std::unique_ptr<ICompositorBackend> backend,
    std::vector<NestedSequence> nestedSequences) {
    if (config.outputWidth == 0 || config.outputHeight == 0) {
        return Result<PreviewEngine>::err(Err::InvalidArgument,
                                          "preview size must be non-zero");
    }
    if (config.outputWidth > 4096 || config.outputHeight > 4096) {
        return Result<PreviewEngine>::err(Err::InvalidArgument,
                                          "preview exceeds 4096x4096");
    }

    auto resolver = std::make_unique<NestedResolver>();
    resolver->registry = std::move(nestedSequences);

    CompositorConfig compConfig{config.outputWidth, config.outputHeight};
    auto compositor = Compositor::create(compConfig, std::move(backend),
                                         resolver.get());
    if (!compositor.ok()) {
        return Result<PreviewEngine>::err(compositor.code(), compositor.message());
    }

    PreviewEngine engine;
    engine.impl_ = std::make_unique<Impl>(std::move(resolver),
                                          std::move(compositor.value()), config,
                                          std::move(mediaBin));
    return Result<PreviewEngine>::ok(std::move(engine));
}

Result<CompositorResult> PreviewEngine::runAt(const TimelineSnapshot& snapshot, Time t) {
    if (!impl_) {
        return Result<CompositorResult>::err(Err::InvalidArgument,
                                             "preview engine not initialized");
    }
    RenderCacheKey key;
    key.timeTicks = t.ticks;
    key.width = impl_->compositor.config().outputWidth;
    key.height = impl_->compositor.config().outputHeight;

    if (auto cached = impl_->renderCacheGet(key)) {
        return Result<CompositorResult>::ok(std::move(*cached));
    }
    auto result = impl_->compositor.renderFrame(snapshot, t, impl_->decoder);
    if (result.ok()) {
        impl_->renderCachePut(key, result.value());
    }
    return result;
}

TrackFrameSequence PreviewEngine::decodeSourceFrames(
    const std::string& mediaItemId, Time start, int count, Rational fps,
    uint32_t width, uint32_t height) {
    TrackFrameSequence out;
    out.width = static_cast<int>(width);
    out.height = static_cast<int>(height);
    if (!impl_ || count <= 0 || width == 0 || height == 0 ||
        fps.num <= 0 || fps.den <= 0) {
        return out;
    }

    const double fpsValue =
        static_cast<double>(fps.num) / static_cast<double>(fps.den);
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    out.frames.reserve(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i) {
        const Duration offset =
            Duration::fromSeconds(static_cast<double>(i) / fpsValue, fps);
        Result<Frame> frame =
            impl_->decoder.getFrame(mediaItemId, start + offset, width, height);
        if (!frame.ok() || frame->empty()) continue;

        // Pack to a tight width*4 stride: the tracker indexes rows without a
        // source linesize.
        std::vector<uint8_t> packed(rowBytes * height, 0);
        const Frame& src = frame.value();
        const uint32_t copyBytes =
            std::min<uint32_t>(static_cast<uint32_t>(rowBytes), src.linesize);
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(packed.data() + y * rowBytes,
                        src.data + static_cast<size_t>(y) * src.linesize,
                        copyBytes);
        }
        out.frames.push_back(std::move(packed));
    }
    return out;
}

void PreviewEngine::reset() {
    if (impl_) {
        impl_->decoder.reset();
        impl_->cache.clear();
        impl_->renderCacheClear();
    }
}

void PreviewEngine::invalidateRenderCache() noexcept {
    if (impl_) impl_->renderCacheClear();
}

size_t PreviewEngine::renderCacheCount() const noexcept {
    return impl_ ? impl_->renderMap_.size() : 0;
}

size_t PreviewEngine::renderCacheBytesUsed() const noexcept {
    return impl_ ? impl_->renderCacheBytesUsed_ : 0;
}

void PreviewEngine::setUseProxies(bool use) {
    if (impl_) {
        impl_->decoder.setUseProxies(use);
        // FrameCache has no per-source invalidation, so drop every cached
        // frame and reopen sources: frames decoded before the toggle would
        // otherwise keep showing the old resolution.
        impl_->cache.clear();
        impl_->decoder.reset();
        impl_->renderCacheClear();
    }
}

bool PreviewEngine::useProxies() const {
    if (impl_) {
        return impl_->decoder.useProxies();
    }
    return false;
}

void PreviewEngine::setMediaProxyOverride(const std::string& mediaItemId, std::optional<bool> useProxy) {
    if (impl_) {
        impl_->decoder.setMediaProxyOverride(mediaItemId, useProxy);
        // FrameCache is global rather than keyed per media item, so this
        // clears more than strictly necessary; correctness first.
        impl_->cache.clear();
        impl_->decoder.reset();
        impl_->renderCacheClear();
    }
}

std::optional<bool> PreviewEngine::mediaProxyOverride(const std::string& mediaItemId) const {
    if (impl_) {
        return impl_->decoder.mediaProxyOverride(mediaItemId);
    }
    return std::nullopt;
}

const CompositorConfig& PreviewEngine::config() const noexcept {
    static const CompositorConfig kEmpty;
    return impl_ ? impl_->compositor.config() : kEmpty;
}

std::string_view PreviewEngine::backendName() const noexcept {
    return impl_ ? impl_->compositor.backendName() : "none";
}

bool PreviewEngine::usingGpu() const noexcept {
    return impl_ && impl_->compositor.usingGpu();
}

} // namespace bl