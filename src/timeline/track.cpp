#include <bl_timeline/track.hpp>

#include <utility>

namespace bl {

void to_json(nlohmann::json& j, const VideoTrack& t) {
    j = {
        {"name", t.name()},
        {"kind", "video"},
        {"muted", t.muted()},
        {"soloed", t.soloed()},
        {"locked", t.locked()},
        {"hidden", t.hidden()},
        {"compositingEnabled", t.compositingEnabled()},
        {"effectsEnabled", t.effectsEnabled()},
        {"gain", t.gain()},
        {"pan", t.pan()},
        {"height", t.height()},
        {"heightCustom", t.hasCustomHeight()},
        {"clips", t.clips()},
        {"effects", t.effects()}
    };
}

void from_json(const nlohmann::json& j, VideoTrack& t) {
    t.setName(j.value("name", ""));
    t.setMuted(j.value("muted", false));
    t.setSoloed(j.value("soloed", false));
    t.setLocked(j.value("locked", false));
    t.setHidden(j.value("hidden", false));
    t.setCompositingEnabled(j.value("compositingEnabled", true));
    t.setEffectsEnabled(j.value("effectsEnabled", true));
    t.setGain(j.value("gain", 1.0));
    t.setPan(j.value("pan", 0.0));
    t.setHeight(j.value("height", 60));
    if (!j.value("heightCustom", false)) {
        // Pre-height-feature projects store the old generic default; treat it
        // as unset so the UI applies its per-kind lane heights.
        t.clearCustomHeight();
    }
    if (j.contains("clips")) {
        const auto& arr = j.at("clips");
        for (const auto& item : arr) {
            Clip c;
            from_json(item, c);
            t.addClip(c);
        }
    }
    if (j.contains("effects")) {
        for (const auto& item : j.at("effects")) {
            EffectInstance effect;
            from_json(item, effect);
            t.addEffect(std::move(effect));
        }
    }
}

void to_json(nlohmann::json& j, const Marker& m) {
    j = {{"position",
          {{"ticks", m.position.ticks},
           {"rate", {{"num", m.position.rate.num},
                     {"den", m.position.rate.den}}}}},
         {"label", m.label},
         {"color", m.color},
         {"comment", m.comment}};
}

void from_json(const nlohmann::json& j, Marker& m) {
    m.position.ticks = j.at("position").at("ticks").get<int64_t>();
    m.position.rate.num =
        j.at("position").at("rate").at("num").get<int64_t>();
    m.position.rate.den =
        j.at("position").at("rate").at("den").get<int64_t>();
    m.label = j.value("label", "");
    m.color = j.value("color", 0u);
    // Older projects predate marker comments.
    m.comment = j.value("comment", "");
}

} // namespace bl
