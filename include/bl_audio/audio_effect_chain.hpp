#pragma once

#include <bl_timeline/clip.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace bl {

// Applies the LADSPA effects in a clip's effect stack to its audio.
//
// The chain is built lazily from the `ladspa.*` entries of the effect list and
// is a no-op for every other effect id (video effects live in the same list).
// One chain instance belongs to one clip and one rendering context (preview or
// export); it is not thread-safe and must not be shared.
//
// Only mono and stereo inserts are hosted. Parameters are read from the effect
// instance JSON under `port_<index>` keys, falling back to the LADSPA default
// when absent, so projects stay readable and old sessions keep working.
class AudioEffectChain {
public:
    AudioEffectChain(uint32_t sampleRate, uint32_t channels);
    ~AudioEffectChain();

    AudioEffectChain(AudioEffectChain&&) noexcept;
    AudioEffectChain& operator=(AudioEffectChain&&) noexcept;
    AudioEffectChain(const AudioEffectChain&) = delete;
    AudioEffectChain& operator=(const AudioEffectChain&) = delete;

    // Rebuilds plugin instances when the enabled `ladspa.*` ids change.
    // Cheap (an id comparison) when nothing changed.
    void sync(const std::vector<EffectInstance>& effects);

    // Re-activates every instance, discarding internal state. Call after a
    // seek so delay/reverb tails do not leak across positions.
    void reset();

    bool empty() const;

    // Processes `frames` samples in place. `right` may be null for mono
    // material; stereo plugins then receive the mono signal on both inputs.
    void process(float* left, float* right, uint32_t frames,
                 const std::vector<EffectInstance>& effects);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bl
