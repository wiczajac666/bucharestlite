#include <bl_audio/audio_effect_chain.hpp>

#include <bl_audio/ladspa_host.hpp>
#include <bl_core/logger.hpp>

#ifdef BL_BUILD_LADSPA

#include <ladspa.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace bl {

namespace {

constexpr const char* kLadspaPrefix = "ladspa.";

bool isLadspaEffect(const EffectInstance& fx) {
    return fx.enabled && fx.effectId.rfind(kLadspaPrefix, 0) == 0;
}

double controlValue(const nlohmann::json& params, const std::string& key,
                    double fallback) {
    if (!params.is_object() || !params.contains(key)) return fallback;
    const auto& value = params[key];
    if (value.is_number()) return value.get<double>();
    if (value.is_boolean()) return value.get<bool>() ? 1.0 : 0.0;
    return fallback;
}

struct PortBinding {
    bool audioIn{false};
    bool audioOut{false};
    bool controlIn{false};
    bool controlOut{false};
    uint32_t index{0};        // global port index
    uint32_t audioOrdinal{0}; // 0 = first audio in/out port, 1 = second
    double def{0.0};
    std::string key;
};

struct Instance {
    const LADSPA_Descriptor* desc{nullptr};
    LADSPA_Handle handle{nullptr};
    std::vector<PortBinding> ports;
    std::vector<LADSPA_Data> control;
    std::vector<LADSPA_Data> controlOut;
    std::vector<LADSPA_Data> inL, inR, outL, outR;

    Instance() = default;
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;
    Instance(Instance&& other) noexcept { moveFrom(other); }
    Instance& operator=(Instance&& other) noexcept {
        if (this != &other) {
            release();
            moveFrom(other);
        }
        return *this;
    }

    ~Instance() { release(); }

    void release() {
        if (!handle || !desc) return;
        if (desc->deactivate) desc->deactivate(handle);
        if (desc->cleanup) desc->cleanup(handle);
        handle = nullptr;
        desc = nullptr;
    }

    void moveFrom(Instance& other) noexcept {
        desc = other.desc;
        handle = other.handle;
        ports = std::move(other.ports);
        control = std::move(other.control);
        controlOut = std::move(other.controlOut);
        inL = std::move(other.inL);
        inR = std::move(other.inR);
        outL = std::move(other.outL);
        outR = std::move(other.outR);
        other.desc = nullptr;
        other.handle = nullptr;
    }

    void activate() {
        if (handle && desc && desc->activate) desc->activate(handle);
    }
};

struct Group {
    std::string id;
    uint32_t audioIn{0};
    uint32_t audioOut{0};
    // One instance per host channel for mono plugins, one for stereo.
    std::vector<Instance> instances;
};

void ensure(std::vector<LADSPA_Data>& buffer, uint32_t frames) {
    if (buffer.size() < frames) buffer.resize(frames, 0.0f);
}

void connectPorts(Instance& inst, uint32_t frames) {
    ensure(inst.inL, frames);
    ensure(inst.inR, frames);
    ensure(inst.outL, frames);
    ensure(inst.outR, frames);
    for (const PortBinding& port : inst.ports) {
        LADSPA_Data* target = nullptr;
        if (port.audioIn) {
            target = port.audioOrdinal == 0 ? inst.inL.data() : inst.inR.data();
        } else if (port.audioOut) {
            target = port.audioOrdinal == 0 ? inst.outL.data() : inst.outR.data();
        } else if (port.controlIn) {
            target = &inst.control[port.index];
        } else if (port.controlOut) {
            target = &inst.controlOut[port.index];
        }
        if (target) inst.desc->connect_port(inst.handle, port.index, target);
    }
}

void applyControls(Instance& inst, const nlohmann::json& params) {
    for (const PortBinding& port : inst.ports) {
        if (!port.controlIn) continue;
        inst.control[port.index] =
            static_cast<LADSPA_Data>(controlValue(params, port.key, port.def));
    }
}

// Runs one plugin instance. `stereoHost` describes the caller's buffers.
void runInstance(Instance& inst, const nlohmann::json& params, float* left,
                 float* right, uint32_t frames, bool stereoHost,
                 bool rightChannelOfMonoPlugin) {
    applyControls(inst, params);
    connectPorts(inst, frames);

    // Fill the plugin's input ports from the host buffers.
    const float* source = rightChannelOfMonoPlugin ? right : left;
    for (const PortBinding& port : inst.ports) {
        if (!port.audioIn) continue;
        if (port.audioOrdinal == 0) {
            std::copy(source, source + frames, inst.inL.begin());
        } else if (port.audioOrdinal == 1) {
            if (stereoHost && right && left) {
                std::copy(right, right + frames, inst.inR.begin());
            } else {
                std::copy(inst.inL.begin(), inst.inL.begin() + frames,
                          inst.inR.begin());
            }
        }
    }

    inst.desc->run(inst.handle, frames);

    // Copy the plugin's outputs back.
    uint32_t audioOuts = 0;
    for (const PortBinding& port : inst.ports) {
        if (port.audioOut) ++audioOuts;
    }
    if (audioOuts == 0) return;
    if (audioOuts == 1) {
        if (rightChannelOfMonoPlugin) {
            std::copy(inst.outL.begin(), inst.outL.begin() + frames, right);
        } else if (stereoHost && right && left) {
            // Stereo-in / mono-out: the plugin's single output drives both
            // channels of the stereo bus.
            std::copy(inst.outL.begin(), inst.outL.begin() + frames, left);
            std::copy(inst.outL.begin(), inst.outL.begin() + frames, right);
        } else {
            std::copy(inst.outL.begin(), inst.outL.begin() + frames, left);
        }
    } else if (right && left) {
        std::copy(inst.outL.begin(), inst.outL.begin() + frames, left);
        std::copy(inst.outR.begin(), inst.outR.begin() + frames, right);
    } else {
        // Stereo plugin on a mono bus: fold the two outputs down.
        for (uint32_t i = 0; i < frames; ++i) {
            left[i] = 0.5f * (inst.outL[i] + inst.outR[i]);
        }
    }
}

} // namespace

struct AudioEffectChain::Impl {
    uint32_t sampleRate{48000};
    uint32_t channels{2};
    std::vector<Group> groups;
    std::vector<std::string> signature;

    Impl(uint32_t rate, uint32_t ch) : sampleRate(rate), channels(ch) {}

    ~Impl() = default;

    std::vector<std::string> idsOf(const std::vector<EffectInstance>& effects) {
        std::vector<std::string> ids;
        for (const EffectInstance& fx : effects) {
            if (isLadspaEffect(fx)) ids.push_back(fx.effectId);
        }
        return ids;
    }

    bool buildGroup(const std::string& id, Group& group) {
        auto* desc = static_cast<const LADSPA_Descriptor*>(
            ladspaDescriptorHandle(id));
        if (!desc) return false;

        group.id = id;
        group.audioIn = 0;
        group.audioOut = 0;
        uint32_t audioInOrdinal = 0;
        uint32_t audioOutOrdinal = 0;
        std::vector<PortBinding> ports;
        for (unsigned long p = 0; p < desc->PortCount; ++p) {
            const LADSPA_PortDescriptor pd = desc->PortDescriptors[p];
            PortBinding binding;
            binding.index = static_cast<uint32_t>(p);
            if (LADSPA_IS_PORT_AUDIO(pd)) {
                binding.audioIn = LADSPA_IS_PORT_INPUT(pd) != 0;
                binding.audioOut = LADSPA_IS_PORT_OUTPUT(pd) != 0;
                if (binding.audioIn) {
                    binding.audioOrdinal = audioInOrdinal++;
                    ++group.audioIn;
                }
                if (binding.audioOut) {
                    binding.audioOrdinal = audioOutOrdinal++;
                    ++group.audioOut;
                }
            } else if (LADSPA_IS_PORT_CONTROL(pd)) {
                binding.controlIn = LADSPA_IS_PORT_INPUT(pd) != 0;
                binding.controlOut = LADSPA_IS_PORT_OUTPUT(pd) != 0;
                binding.key = "port_" + std::to_string(p);
                if (binding.controlIn) {
                    if (const LadspaPluginInfo* info = findLadspaPlugin(id)) {
                        for (const LadspaControlSpec& spec : info->controls) {
                            if (spec.port == binding.index) {
                                binding.def = spec.def;
                                break;
                            }
                        }
                    }
                }
            }
            ports.push_back(std::move(binding));
        }
        if (group.audioIn == 0 || group.audioOut == 0) return false;

        // Unsupported layouts: more than two channels in or out, or a plugin
        // that splits mono into two outputs while the host is mono.
        if (group.audioIn > 2 || group.audioOut > 2) return false;
        if (channels == 1 && group.audioOut == 2) return false;

        const bool monoPlugin = group.audioIn == 1 && group.audioOut == 1;
        const uint32_t instanceCount = monoPlugin ? channels : 1;
        group.instances.clear();
        group.instances.reserve(instanceCount);
        for (uint32_t i = 0; i < instanceCount; ++i) {
            Instance inst;
            inst.desc = desc;
            inst.ports = ports;
            inst.control.assign(desc->PortCount, 0.0f);
            inst.controlOut.assign(desc->PortCount, 0.0f);
            inst.handle = desc->instantiate(desc, sampleRate);
            if (!inst.handle) {
                group.instances.clear();
                return false;
            }
            inst.activate();
            group.instances.push_back(std::move(inst));
        }
        return true;
    }

    void rebuild(const std::vector<std::string>& ids) {
        groups.clear();
        for (const std::string& id : ids) {
            Group group;
            if (!buildGroup(id, group)) {
                BL_LOG_WARN("plugins", "ladspa: cannot instantiate '" + id +
                                           "', effect skipped");
                continue;
            }
            groups.push_back(std::move(group));
        }
        signature = ids;
    }
};

AudioEffectChain::AudioEffectChain(uint32_t sampleRate, uint32_t channels)
    : impl_(std::make_unique<Impl>(sampleRate, channels)) {}

AudioEffectChain::~AudioEffectChain() = default;
AudioEffectChain::AudioEffectChain(AudioEffectChain&&) noexcept = default;
AudioEffectChain& AudioEffectChain::operator=(AudioEffectChain&&) noexcept =
    default;

void AudioEffectChain::sync(const std::vector<EffectInstance>& effects) {
    if (!impl_) return;
    std::vector<std::string> ids = impl_->idsOf(effects);
    if (ids == impl_->signature) return;
    impl_->rebuild(ids);
}

void AudioEffectChain::reset() {
    if (!impl_) return;
    for (Group& group : impl_->groups) {
        for (Instance& inst : group.instances) {
            if (inst.desc && inst.desc->deactivate) {
                inst.desc->deactivate(inst.handle);
            }
            inst.activate();
        }
    }
}

bool AudioEffectChain::empty() const {
    return !impl_ || impl_->groups.empty();
}

void AudioEffectChain::process(float* left, float* right, uint32_t frames,
                               const std::vector<EffectInstance>& effects) {
    if (!impl_ || !left || frames == 0) return;
    sync(effects);

    size_t groupIndex = 0;
    for (const EffectInstance& fx : effects) {
        if (!isLadspaEffect(fx)) continue;
        if (groupIndex >= impl_->groups.size()) break;
        Group& group = impl_->groups[groupIndex++];
        if (group.id != fx.effectId) continue;

        const bool stereoHost = right != nullptr && impl_->channels >= 2;
        if (group.instances.size() == 1 &&
            !(group.audioIn == 1 && group.audioOut == 1)) {
            runInstance(group.instances[0], fx.params, left, right, frames,
                        stereoHost, false);
        } else {
            // Mono plugin: one instance per host channel.
            if (!group.instances.empty()) {
                runInstance(group.instances[0], fx.params, left, nullptr,
                            frames, false, false);
            }
            if (stereoHost && group.instances.size() > 1) {
                runInstance(group.instances[1], fx.params, nullptr, right,
                            frames, true, true);
            }
        }
    }
}

} // namespace bl

#else // !BL_BUILD_LADSPA

namespace bl {

struct AudioEffectChain::Impl {};

AudioEffectChain::AudioEffectChain(uint32_t, uint32_t)
    : impl_(std::make_unique<Impl>()) {}
AudioEffectChain::~AudioEffectChain() = default;
AudioEffectChain::AudioEffectChain(AudioEffectChain&&) noexcept = default;
AudioEffectChain& AudioEffectChain::operator=(AudioEffectChain&&) noexcept =
    default;

void AudioEffectChain::sync(const std::vector<EffectInstance>&) {}
void AudioEffectChain::reset() {}
bool AudioEffectChain::empty() const { return true; }
void AudioEffectChain::process(float*, float*, uint32_t,
                               const std::vector<EffectInstance>&) {}

} // namespace bl

#endif // BL_BUILD_LADSPA
