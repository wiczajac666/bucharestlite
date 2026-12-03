#include <bl_plugins/frei0r_adapter.hpp>
#include <bl_render/effect.hpp>

#include <bl_core/logger.hpp>

#include <dlfcn.h>
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <memory>
#include <mutex>

// frei0r API types (minimal subset needed for filter plugins).
extern "C" {
typedef struct f0r_plugin_info {
    const char* name;
    const char* author;
    int plugin_type;
    int color_model;
    int frei0r_version;
    int major_version;
    int minor_version;
    int num_params;
    const char* explanation;
} f0r_plugin_info_t;

typedef struct f0r_param_info {
    const char* name;
    int type;
    const char* explanation;
} f0r_param_info_t;

typedef void* f0r_instance_t;

#define F0R_PLUGIN_TYPE_FILTER 0
#define F0R_COLOR_MODEL_BGRA8888 0
#define F0R_COLOR_MODEL_RGBA8888 1
#define F0R_PARAM_BOOL 0
#define F0R_PARAM_DOUBLE 1
#define F0R_PARAM_COLOR 2
#define F0R_PARAM_POSITION 3
#define F0R_PARAM_STRING 4

typedef double f0r_param_bool;
typedef double f0r_param_double;
typedef struct { float r, g, b; } f0r_param_color_t;
typedef struct { double x, y; } f0r_param_position_t;
typedef char* f0r_param_string;

typedef int (*f0r_init_fn)(void);
typedef void (*f0r_deinit_fn)(void);
typedef void (*f0r_get_plugin_info_fn)(f0r_plugin_info_t*);
typedef void (*f0r_get_param_info_fn)(f0r_param_info_t*, int);
typedef f0r_instance_t (*f0r_construct_fn)(unsigned int, unsigned int);
typedef void (*f0r_destruct_fn)(f0r_instance_t);
typedef void (*f0r_set_param_value_fn)(f0r_instance_t, void*, int);
typedef void (*f0r_get_param_value_fn)(f0r_instance_t, void*, int);
typedef void (*f0r_update_fn)(f0r_instance_t, double, const void*, void*);
typedef void (*f0r_update2_fn)(f0r_instance_t, double, const void*, const void*, void*);
}

namespace bl {

namespace {

std::mutex& frei0rMutex() {
    static std::mutex m;
    return m;
}

// All effects registered by this adapter are namespaced to keep them from
// colliding with built-ins, and the prefix makes them easy to count.
constexpr const char* kFrei0rPrefix = "frei0r.";

// A single loaded frei0r plugin, wrapping its C API.
struct Frei0rPlugin {
    void* handle{nullptr};
    std::string path;
    std::string name;

    f0r_init_fn init{nullptr};
    f0r_deinit_fn deinit{nullptr};
    f0r_get_plugin_info_fn getPluginInfo{nullptr};
    f0r_get_param_info_fn getParamInfo{nullptr};
    f0r_construct_fn construct{nullptr};
    f0r_destruct_fn destruct{nullptr};
    f0r_set_param_value_fn setParam{nullptr};
    f0r_get_param_value_fn getParam{nullptr};
    f0r_update_fn update{nullptr};

    f0r_plugin_info_t info{};
    std::vector<f0r_param_info_t> paramInfos;
};

// IEffect implementation wrapping a frei0r plugin.
class Frei0rEffect : public IEffect {
public:
    Frei0rEffect(std::shared_ptr<Frei0rPlugin> plugin, const std::string& name)
        : plugin_(std::move(plugin)), nameStr_(name) {}

    std::string_view name() const override {
        return nameStr_;
    }

    std::string_view displayName() const override {
        return (plugin_->info.name && *plugin_->info.name)
                   ? plugin_->info.name
                   : plugin_->name.c_str();
    }

    std::vector<ParamSpec> paramSpecs() const override {
        std::vector<ParamSpec> specs;
        for (size_t i = 0; i < plugin_->paramInfos.size(); ++i) {
            const auto& pi = plugin_->paramInfos[i];
            ParamSpec spec;
            spec.key = "param_" + std::to_string(i);
            spec.label = pi.name ? pi.name : spec.key;
            switch (pi.type) {
                case F0R_PARAM_BOOL:
                    spec.min = 0.0; spec.max = 1.0; spec.def = 0.0;
                    break;
                case F0R_PARAM_DOUBLE:
                    spec.min = 0.0; spec.max = 1.0; spec.def = 0.5;
                    break;
                case F0R_PARAM_COLOR:
                    spec.min = 0.0; spec.max = 1.0; spec.def = 0.5;
                    break;
                case F0R_PARAM_POSITION:
                    spec.min = 0.0; spec.max = 1.0; spec.def = 0.5;
                    break;
                default:
                    spec.min = 0.0; spec.max = 1.0; spec.def = 0.0;
                    break;
            }
            specs.push_back(spec);
        }
        return specs;
    }

    void apply(std::vector<uint8_t>& data, uint32_t width, uint32_t height,
               uint32_t linesize, const nlohmann::json& params) override {
        if (!plugin_ || !plugin_->construct || !plugin_->update) return;
        if (width == 0 || height == 0) return;
        // frei0r requires dimensions that are multiples of 8.
        if (width < 8 || height < 8) return;

        // Pad dimensions up to multiple of 8 (frei0r requirement).
        unsigned int w = (width + 7) & ~7u;
        unsigned int h = (height + 7) & ~7u;

        f0r_instance_t instance = plugin_->construct(w, h);
        if (!instance) return;

        // Set parameters from JSON.
        for (size_t i = 0; i < plugin_->paramInfos.size(); ++i) {
            if (!plugin_->setParam) break;
            std::string key = "param_" + std::to_string(i);
            double val = 0.5;
            if (params.is_object() && params.contains(key)) {
                if (params[key].is_number()) val = params[key].get<double>();
            }
            // For color/position params, pass the appropriate struct.
            switch (plugin_->paramInfos[i].type) {
                case F0R_PARAM_BOOL: {
                    f0r_param_bool b = val;
                    plugin_->setParam(instance, &b, static_cast<int>(i));
                    break;
                }
                case F0R_PARAM_DOUBLE: {
                    f0r_param_double d = val;
                    plugin_->setParam(instance, &d, static_cast<int>(i));
                    break;
                }
                default: {
                    f0r_param_double d = val;
                    plugin_->setParam(instance, &d, static_cast<int>(i));
                    break;
                }
            }
        }

        // frei0r wants a contiguous, 16-byte aligned frame whose width and
        // height are multiples of 8. Our source buffer may have row padding
        // (linesize != width*4) or non-conforming dimensions, so only process
        // in place when the layout already matches; otherwise stage through a
        // padded copy. Processing a short buffer directly would read/write
        // past its end.
        const bool layoutMatches = linesize == width * 4 && w == width && h == height;
        if (layoutMatches) {
            plugin_->update(instance, 0.0, data.data(), data.data());
        } else {
            std::vector<uint8_t> contiguous(static_cast<size_t>(w) * h * 4, 0);
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(contiguous.data() + static_cast<size_t>(y) * w * 4,
                            data.data() + static_cast<size_t>(y) * linesize,
                            width * 4);
            }
            plugin_->update(instance, 0.0, contiguous.data(), contiguous.data());
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(data.data() + static_cast<size_t>(y) * linesize,
                            contiguous.data() + static_cast<size_t>(y) * w * 4,
                            width * 4);
            }
        }

        plugin_->destruct(instance);
    }

private:
    std::shared_ptr<Frei0rPlugin> plugin_;
    std::string nameStr_{};
};

// Collect .so files from a directory.
std::vector<std::string> collectSoFiles(const std::string& dir) {
    std::vector<std::string> files;
    DIR* d = opendir(dir.c_str());
    if (!d) return files;
    struct dirent* entry;
    while ((entry = readdir(d)) != nullptr) {
        std::string name = entry->d_name;
        if (name.size() > 3 && name.compare(name.size() - 3, 3, ".so") == 0) {
            files.push_back(dir + "/" + name);
        }
        // Also check subdirectories (vendor dirs).
        if (entry->d_type == DT_DIR && name != "." && name != "..") {
            auto sub = collectSoFiles(dir + "/" + name);
            files.insert(files.end(), sub.begin(), sub.end());
        }
    }
    closedir(d);
    return files;
}

// Splits a colon-separated environment variable into search directories.
std::vector<std::string> splitSearchPath(const char* value) {
    std::vector<std::string> paths;
    if (!value || !*value) return paths;
#ifndef _WIN32
    const char separator = ':';
#else
    const char separator = ';';
#endif
    std::string s = value;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t next = s.find(separator, pos);
        std::string part = (next == std::string::npos)
                               ? s.substr(pos)
                               : s.substr(pos, next - pos);
        if (!part.empty()) paths.push_back(std::move(part));
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    return paths;
}

// Standard frei0r search paths. BL_FREI0R_PATH is a Bucharest-Lite extension
// that takes precedence over the upstream FREI0R_PATH.
std::vector<std::string> frei0rSearchPaths() {
    if (const char* env = getenv("BL_FREI0R_PATH")) {
        if (*env) return splitSearchPath(env);
    }
    if (const char* env = getenv("FREI0R_PATH")) {
        if (*env) return splitSearchPath(env);
    }

    std::vector<std::string> paths;
    const char* home = getenv("HOME");
    if (home) {
        paths.push_back(std::string(home) + "/.frei0r-1/lib");
    }
    paths.push_back("/usr/local/lib/frei0r-1");
    paths.push_back("/usr/lib/frei0r-1");
    return paths;
}

// Caller must hold frei0rMutex().
void loadFromDirectoryLocked(const std::string& dir) {
    auto& reg = EffectRegistry::instance();

    auto soFiles = collectSoFiles(dir);
    std::sort(soFiles.begin(), soFiles.end());

    for (const auto& soPath : soFiles) {
        void* handle = dlopen(soPath.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) continue;

        auto* init = reinterpret_cast<f0r_init_fn>(dlsym(handle, "f0r_init"));
        auto* deinit = reinterpret_cast<f0r_deinit_fn>(dlsym(handle, "f0r_deinit"));
        auto* getPluginInfo = reinterpret_cast<f0r_get_plugin_info_fn>(dlsym(handle, "f0r_get_plugin_info"));
        auto* getParamInfo = reinterpret_cast<f0r_get_param_info_fn>(dlsym(handle, "f0r_get_param_info"));
        auto* construct = reinterpret_cast<f0r_construct_fn>(dlsym(handle, "f0r_construct"));
        auto* destruct = reinterpret_cast<f0r_destruct_fn>(dlsym(handle, "f0r_destruct"));
        auto* setParam = reinterpret_cast<f0r_set_param_value_fn>(dlsym(handle, "f0r_set_param_value"));
        auto* update = reinterpret_cast<f0r_update_fn>(dlsym(handle, "f0r_update"));

        if (!getPluginInfo || !construct || !destruct || !update) {
            dlclose(handle);
            continue;
        }

        if (init && !init()) {
            dlclose(handle);
            continue;
        }

        f0r_plugin_info_t info{};
        getPluginInfo(&info);

        // Only filter plugins with BGRA8888/RGBA8888 color models.
        if (info.plugin_type != F0R_PLUGIN_TYPE_FILTER) {
            if (deinit) deinit();
            dlclose(handle);
            continue;
        }
        if (info.color_model != F0R_COLOR_MODEL_BGRA8888 &&
            info.color_model != F0R_COLOR_MODEL_RGBA8888) {
            if (deinit) deinit();
            dlclose(handle);
            continue;
        }

        // Skip effects already registered by an earlier load (idempotency).
        std::string effectName = (info.name && *info.name) ? info.name : soPath;
        std::string registeredName = std::string(kFrei0rPrefix) + effectName;
        if (reg.find(registeredName)) {
            if (deinit) deinit();
            dlclose(handle);
            continue;
        }

        // Collect param info.
        const int numParams = std::max(info.num_params, 0);
        std::vector<f0r_param_info_t> paramInfos(static_cast<size_t>(numParams));
        for (int i = 0; i < numParams; ++i) {
            if (getParamInfo) getParamInfo(&paramInfos[static_cast<size_t>(i)], i);
        }

        auto plugin = std::make_shared<Frei0rPlugin>();
        plugin->handle = handle;
        plugin->path = soPath;
        plugin->name = effectName;
        plugin->init = init;
        plugin->deinit = deinit;
        plugin->getPluginInfo = getPluginInfo;
        plugin->getParamInfo = getParamInfo;
        plugin->construct = construct;
        plugin->destruct = destruct;
        plugin->setParam = setParam;
        plugin->update = update;
        plugin->info = info;
        plugin->paramInfos = paramInfos;

        auto effect = std::make_unique<Frei0rEffect>(plugin, registeredName);
        reg.registerEffect(std::move(effect));
    }
}

} // namespace

void loadFrei0rEffects() {
    std::lock_guard<std::mutex> lock(frei0rMutex());
    for (const auto& dir : frei0rSearchPaths()) {
        loadFromDirectoryLocked(dir);
    }
}

void loadFrei0rEffectsFromDirectory(const std::string& dir) {
    std::lock_guard<std::mutex> lock(frei0rMutex());
    loadFromDirectoryLocked(dir);
}

size_t frei0rEffectCount() {
    std::lock_guard<std::mutex> lock(frei0rMutex());
    size_t count = 0;
    for (const std::string& name : EffectRegistry::instance().catalog()) {
        if (name.rfind(kFrei0rPrefix, 0) == 0) ++count;
    }
    return count;
}

} // namespace bl