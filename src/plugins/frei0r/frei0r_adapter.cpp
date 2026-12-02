#include <bl_plugins/frei0r_adapter.hpp>
#include <bl_render/effect.hpp>

#include <bl_core/logger.hpp>

#include <dlfcn.h>
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <unordered_set>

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

std::unordered_set<std::string>& registeredFrei0rNames() {
    static std::unordered_set<std::string> s;
    return s;
}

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
        return plugin_->info.name ? plugin_->info.name : plugin_->name.c_str();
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

        // Call update (in-place: inframe == outframe).
        // frei0r expects 16-byte aligned, contiguous BGRA data.
        // Our buffer may have padding (linesize != width*4), so we need
        // to handle that. For simplicity, if linesize == width*4, do in-place.
        if (linesize == width * 4) {
            plugin_->update(instance, 0.0, data.data(), data.data());
        } else {
            // Copy to contiguous buffer, process, copy back.
            std::vector<uint8_t> contiguous(w * h * 4);
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(contiguous.data() + y * w * 4,
                            data.data() + y * linesize,
                            width * 4);
            }
            plugin_->update(instance, 0.0, contiguous.data(), contiguous.data());
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(data.data() + y * linesize,
                            contiguous.data() + y * w * 4,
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

// Standard frei0r search paths.
std::vector<std::string> frei0rSearchPaths() {
    std::vector<std::string> paths;
    const char* env = getenv("FREI0R_PATH");
    if (env) {
        std::string s = env;
        size_t pos = 0;
        while (true) {
            size_t next = s.find(':', pos);
            if (next == std::string::npos) {
                paths.push_back(s.substr(pos));
                break;
            }
            paths.push_back(s.substr(pos, next - pos));
            pos = next + 1;
        }
    } else {
        // Default paths.
        const char* home = getenv("HOME");
        if (home) {
            paths.push_back(std::string(home) + "/.frei0r-1/lib");
        }
        paths.push_back("/usr/local/lib/frei0r-1");
        paths.push_back("/usr/lib/frei0r-1");
    }
    return paths;
}

} // namespace

void loadFrei0rEffects() {
    std::lock_guard<std::mutex> lock(frei0rMutex());
    auto& reg = EffectRegistry::instance();
    auto& registered = registeredFrei0rNames();

    auto paths = frei0rSearchPaths();
    for (const auto& dir : paths) {
        auto soFiles = collectSoFiles(dir);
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

            if (init) init();

            f0r_plugin_info_t info{};
            getPluginInfo(&info);

            // Only filter plugins with BGRA8888 color model.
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

            // Skip duplicates.
            std::string effectName = info.name ? info.name : soPath;
            std::string registeredName = "frei0r." + effectName;
            if (registered.count(registeredName)) {
                if (deinit) deinit();
                dlclose(handle);
                continue;
            }

            // Collect param info.
            std::vector<f0r_param_info_t> paramInfos(info.num_params);
            for (int i = 0; i < info.num_params; ++i) {
                if (getParamInfo) getParamInfo(&paramInfos[i], i);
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
            registered.insert(registeredName);
        }
    }
}

size_t frei0rEffectCount() {
    std::lock_guard<std::mutex> lock(frei0rMutex());
    return registeredFrei0rNames().size();
}

} // namespace bl