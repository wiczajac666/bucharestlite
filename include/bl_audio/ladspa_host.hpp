#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bl {

// One control (non-audio) input port of a LADSPA plugin, described for the UI.
// Bounds are evaluated at a reference rate of 48 kHz; sample-rate-dependent
// hints (LADSPA_HINT_SAMPLE_RATE) are scaled when an instance is created.
struct LadspaControlSpec {
    uint32_t port{0};
    std::string label;
    double min{0.0};
    double max{1.0};
    double def{0.0};
    bool integer{false};
    bool toggled{false};
};

struct LadspaPluginInfo {
    std::string id;        // "ladspa.<UniqueID>"
    std::string label;     // descriptor Name, or Label when Name is empty
    std::string maker;     // descriptor Maker (may be empty)
    unsigned long uniqueId{0};
    uint32_t audioIn{0};
    uint32_t audioOut{0};
    std::vector<LadspaControlSpec> controls;
};

#ifdef BL_BUILD_LADSPA

// Loads LADSPA plugins and registers their metadata for the UI. Loading a
// plugin never instantiates it; instances are created per clip on demand.
//
// Search order: BL_LADSPA_PATH, then LADSPA_PATH (both colon-separated), then
// $HOME/.ladspa, /usr/local/lib/ladspa, /usr/lib/ladspa, /usr/lib64/ladspa.
// Idempotent: plugins whose id is already registered are skipped.
void loadLadspaEffects();

// Loads every LADSPA plugin from an explicit directory (recurses into
// subdirectories). Intended for tests and tooling; the environment is not
// consulted.
void loadLadspaEffectsFromDirectory(const std::string& dir);

// Number of LADSPA plugins currently registered.
size_t ladspaEffectCount();

// Registered plugins, sorted by label (stable order for menus and tests).
std::vector<LadspaPluginInfo> ladspaCatalog();

// Metadata for a registered plugin id, or nullptr when unknown.
const LadspaPluginInfo* findLadspaPlugin(std::string_view id);

// Internal: opaque LADSPA_Descriptor pointer for a registered id (nullptr when
// unknown). Used by AudioEffectChain; the registry keeps the descriptor and
// its library alive for the process lifetime.
const void* ladspaDescriptorHandle(std::string_view id);

#else

inline void loadLadspaEffects() {}
inline void loadLadspaEffectsFromDirectory(const std::string&) {}
inline size_t ladspaEffectCount() { return 0; }
inline std::vector<LadspaPluginInfo> ladspaCatalog() { return {}; }
inline const LadspaPluginInfo* findLadspaPlugin(std::string_view) {
    return nullptr;
}
inline const void* ladspaDescriptorHandle(std::string_view) { return nullptr; }

#endif // BL_BUILD_LADSPA

} // namespace bl
