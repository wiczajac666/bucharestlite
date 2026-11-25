#include <bl_render/preview_engine.hpp>

#include <bl_core/logger.hpp>

#include <algorithm>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace bl {

namespace {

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

    Impl(Compositor comp, Config config, std::vector<MediaBinItem> mediaBin)
        : compositor(std::move(comp)),
          cache(config.cacheBytes),
          decoder(std::move(mediaBin), cache, config.plugins),
          renderCacheMaxBytes(config.renderCacheBytes) {}
};

PreviewEngine::PreviewEngine(PreviewEngine&&) noexcept = default;
PreviewEngine& PreviewEngine::operator=(PreviewEngine&&) noexcept = default;
PreviewEngine::~PreviewEngine() = default;

Result<PreviewEngine> PreviewEngine::create(
    Config config, std::vector<MediaBinItem> mediaBin,
    std::unique_ptr<ICompositorBackend> backend) {
    if (config.outputWidth == 0 || config.outputHeight == 0) {
        return Result<PreviewEngine>::err(Err::InvalidArgument,
                                          "preview size must be non-zero");
    }
    if (config.outputWidth > 4096 || config.outputHeight > 4096) {
        return Result<PreviewEngine>::err(Err::InvalidArgument,
                                          "preview exceeds 4096x4096");
    }

    CompositorConfig compConfig{config.outputWidth, config.outputHeight};
    auto compositor = Compositor::create(compConfig, std::move(backend));
    if (!compositor.ok()) {
        return Result<PreviewEngine>::err(compositor.code(), compositor.message());
    }

    PreviewEngine engine;
    engine.impl_ = std::make_unique<Impl>(std::move(compositor.value()), config,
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