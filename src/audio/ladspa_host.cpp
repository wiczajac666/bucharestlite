#include <bl_audio/ladspa_host.hpp>

#include <bl_core/logger.hpp>

#ifdef BL_BUILD_LADSPA

#include <ladspa.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <sys/stat.h>
#include <unordered_set>

namespace bl {

namespace {

constexpr const char* kLadspaPrefix = "ladspa.";
constexpr double kReferenceRate = 48000.0;

struct Entry {
    void* dl{nullptr};
    const LADSPA_Descriptor* descriptor{nullptr};
    LadspaPluginInfo info;
};

std::mutex g_mutex;
std::vector<std::unique_ptr<Entry>> g_entries;

double scaleBound(double value, const LADSPA_PortRangeHint& hint,
                  double sampleRate) {
    if (LADSPA_IS_HINT_SAMPLE_RATE(hint.HintDescriptor)) {
        return value * sampleRate;
    }
    return value;
}

// Resolves the LADSPA range hints into the {min, max, default} triple used by
// the UI. Mirrors the host recommendation in ladspa.h (logarithmic defaults
// interpolate in the log domain).
LadspaControlSpec describeControl(uint32_t port, const LADSPA_Descriptor* desc,
                                  double sampleRate) {
    LadspaControlSpec spec;
    spec.port = port;
    const char* name = desc->PortNames ? desc->PortNames[port] : nullptr;
    spec.label = name && *name ? name : ("Port " + std::to_string(port));

    const LADSPA_PortRangeHint& hint = desc->PortRangeHints[port];
    const int hd = hint.HintDescriptor;
    const bool below = LADSPA_IS_HINT_BOUNDED_BELOW(hd);
    const bool above = LADSPA_IS_HINT_BOUNDED_ABOVE(hd);
    const bool logarithmic = LADSPA_IS_HINT_LOGARITHMIC(hd);

    spec.min = below ? scaleBound(hint.LowerBound, hint, sampleRate) : 0.0;
    spec.max = above ? scaleBound(hint.UpperBound, hint, sampleRate) : 1.0;
    if (spec.max <= spec.min) spec.max = spec.min + 1.0;

    spec.integer = LADSPA_IS_HINT_INTEGER(hd);
    spec.toggled = LADSPA_IS_HINT_TOGGLED(hd);

    double lower = spec.min;
    double upper = spec.max;
    if (logarithmic && lower > 0.0 && upper > lower) {
        lower = std::log(lower);
        upper = std::log(upper);
    }
    const auto interpolate = [&](double t) {
        double v = lower + (upper - lower) * t;
        if (logarithmic && spec.min > 0.0) v = std::exp(v);
        return v;
    };

    switch (hd & LADSPA_HINT_DEFAULT_MASK) {
        case LADSPA_HINT_DEFAULT_MINIMUM: spec.def = spec.min; break;
        case LADSPA_HINT_DEFAULT_LOW: spec.def = interpolate(0.75); break;
        case LADSPA_HINT_DEFAULT_MIDDLE: spec.def = interpolate(0.5); break;
        case LADSPA_HINT_DEFAULT_HIGH: spec.def = interpolate(0.25); break;
        case LADSPA_HINT_DEFAULT_MAXIMUM: spec.def = spec.max; break;
        case LADSPA_HINT_DEFAULT_0: spec.def = 0.0; break;
        case LADSPA_HINT_DEFAULT_1: spec.def = 1.0; break;
        case LADSPA_HINT_DEFAULT_100: spec.def = 100.0; break;
        case LADSPA_HINT_DEFAULT_440: spec.def = 440.0; break;
        default:
            // No default hint: LADSPA recommends 0 when in range, else the
            // lower bound.
            spec.def = (spec.min <= 0.0 && spec.max >= 0.0) ? 0.0 : spec.min;
            break;
    }
    if (spec.def < spec.min) spec.def = spec.min;
    if (spec.def > spec.max) spec.def = spec.max;
    if (spec.integer) spec.def = std::round(spec.def);
    return spec;
}

LadspaPluginInfo describePlugin(const LADSPA_Descriptor* desc) {
    LadspaPluginInfo info;
    info.uniqueId = desc->UniqueID;
    info.id = std::string(kLadspaPrefix) + std::to_string(desc->UniqueID);
    info.label = desc->Name && *desc->Name ? desc->Name
                                           : (desc->Label ? desc->Label : "");
    info.maker = desc->Maker ? desc->Maker : "";

    for (unsigned long p = 0; p < desc->PortCount; ++p) {
        const LADSPA_PortDescriptor pd = desc->PortDescriptors[p];
        if (LADSPA_IS_PORT_AUDIO(pd)) {
            if (LADSPA_IS_PORT_INPUT(pd)) ++info.audioIn;
            if (LADSPA_IS_PORT_OUTPUT(pd)) ++info.audioOut;
        } else if (LADSPA_IS_PORT_CONTROL(pd) && LADSPA_IS_PORT_INPUT(pd)) {
            info.controls.push_back(
                describeControl(static_cast<uint32_t>(p), desc, kReferenceRate));
        }
    }
    return info;
}

std::vector<std::string> defaultSearchPaths() {
    std::vector<std::string> dirs;
    const auto splitEnv = [&dirs](const char* env) {
        if (!env || !*env) return;
        const std::string value(env);
        size_t start = 0;
        while (start <= value.size()) {
            size_t end = value.find(':', start);
            if (end == std::string::npos) end = value.size();
            if (end > start) dirs.push_back(value.substr(start, end - start));
            start = end + 1;
        }
    };
    splitEnv(std::getenv("BL_LADSPA_PATH"));
    splitEnv(std::getenv("LADSPA_PATH"));

    const char* home = std::getenv("HOME");
    if (home && *home) dirs.push_back(std::string(home) + "/.ladspa");
    dirs.push_back("/usr/local/lib/ladspa");
    dirs.push_back("/usr/lib/ladspa");
    dirs.push_back("/usr/lib64/ladspa");
    return dirs;
}

bool isDirectory(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool isRegularFile(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

void collectCandidates(const std::string& dir, std::vector<std::string>& out,
                       int depth) {
    if (depth > 3) return;
    DIR* d = ::opendir(dir.c_str());
    if (!d) return;
    struct dirent* entry = nullptr;
    while ((entry = ::readdir(d)) != nullptr) {
        const std::string name = entry->d_name;
        if (name == "." || name == "..") continue;
        const std::string full = dir + "/" + name;
        if (isDirectory(full)) {
            collectCandidates(full, out, depth + 1);
        } else if (name.size() > 3 &&
                   name.compare(name.size() - 3, 3, ".so") == 0 &&
                   isRegularFile(full)) {
            out.push_back(full);
        }
    }
    ::closedir(d);
}

using DescriptorFn = const LADSPA_Descriptor* (*)(unsigned long);

void loadBinary(const std::string& path) {
    void* dl = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!dl) {
        BL_LOG_DEBUG("plugins", "ladspa: cannot load '" + path + "': " +
                                    (::dlerror() ? ::dlerror() : "unknown"));
        return;
    }
    auto descriptorFn =
        reinterpret_cast<DescriptorFn>(::dlsym(dl, "ladspa_descriptor"));
    if (!descriptorFn) {
        ::dlclose(dl);
        return;
    }

    bool anyRegistered = false;
    for (unsigned long index = 0;; ++index) {
        const LADSPA_Descriptor* desc = descriptorFn(index);
        if (!desc) break;
        if (!desc->Label || !desc->instantiate || !desc->connect_port ||
            !desc->run) {
            continue;
        }

        LadspaPluginInfo info = describePlugin(desc);
        if (info.audioIn == 0 || info.audioOut == 0) continue;
        // Only mono and stereo inserts are hosted; surround layouts would need
        // channel mapping the pipeline does not have.
        if (info.audioIn > 2 || info.audioOut > 2) continue;

        bool duplicate = false;
        for (const auto& existing : g_entries) {
            if (existing->info.id == info.id) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        auto entry = std::make_unique<Entry>();
        entry->dl = dl;
        entry->descriptor = desc;
        entry->info = std::move(info);
        BL_LOG_DEBUG("plugins", "ladspa: registered " + entry->info.id + " (" +
                                    entry->info.label + ")");
        g_entries.push_back(std::move(entry));
        anyRegistered = true;
    }

    if (!anyRegistered) {
        // Nothing references the library, so do not keep the handle open.
        ::dlclose(dl);
    }
}

} // namespace

void loadLadspaEffectsFromDirectory(const std::string& dir) {
    if (dir.empty()) return;
    std::vector<std::string> candidates;
    collectCandidates(dir, candidates, 0);
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const std::string& path : candidates) {
        loadBinary(path);
    }
}

void loadLadspaEffects() {
    for (const std::string& dir : defaultSearchPaths()) {
        loadLadspaEffectsFromDirectory(dir);
    }
}

size_t ladspaEffectCount() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_entries.size();
}

std::vector<LadspaPluginInfo> ladspaCatalog() {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<LadspaPluginInfo> out;
    out.reserve(g_entries.size());
    for (const auto& entry : g_entries) out.push_back(entry->info);
    std::sort(out.begin(), out.end(),
              [](const LadspaPluginInfo& a, const LadspaPluginInfo& b) {
                  if (a.label != b.label) return a.label < b.label;
                  return a.id < b.id;
              });
    return out;
}

const LadspaPluginInfo* findLadspaPlugin(std::string_view id) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const auto& entry : g_entries) {
        if (entry->info.id == id) return &entry->info;
    }
    return nullptr;
}

const void* ladspaDescriptorHandle(std::string_view id) {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (const auto& entry : g_entries) {
        if (entry->info.id == id) return entry->descriptor;
    }
    return nullptr;
}

} // namespace bl

#else // !BL_BUILD_LADSPA

// Nothing to define: the header supplies inline no-ops.

#endif // BL_BUILD_LADSPA
