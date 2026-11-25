#pragma once

#include <bl_core/time.hpp>
#include <bl_timeline/keyframes.hpp>
#include <bl_timeline/mask.hpp>
#include <bl_timeline/subtitle.hpp>
#include <bl_timeline/transition.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bl {

using ClipId = std::string;

struct SourceRef {
    std::string mediaItemId;
    Time sourceIn{};
    Time sourceOut{};
};

inline bool operator==(const SourceRef& a, const SourceRef& b) {
    return a.mediaItemId == b.mediaItemId &&
           a.sourceIn == b.sourceIn && a.sourceOut == b.sourceOut;
}

struct SpeedRemap {
    int32_t rateNum{1};
    int32_t rateDen{1};
    bool reversed{false};

    bool isIdentity() const noexcept {
        return rateNum == 1 && rateDen == 1 && !reversed;
    }
};

inline bool operator==(const SpeedRemap& a, const SpeedRemap& b) {
    return a.rateNum == b.rateNum && a.rateDen == b.rateDen &&
           a.reversed == b.reversed;
}

struct EffectInstance {
    std::string effectId;
    bool enabled{true};
    nlohmann::json params = nlohmann::json::object();
};

inline bool operator==(const EffectInstance& a, const EffectInstance& b) {
    return a.effectId == b.effectId && a.enabled == b.enabled && a.params == b.params;
}

// A clip-local marker (Phase 3 item 3). `offset` is measured from the clip's
// timeline start, so markers travel with the clip when it moves or is copied.
// Unlike sequence markers these carry a free-form comment; identity is the
// vector index, with uniqueness of offsets enforced by the edit controller.
struct ClipMarker {
    Duration offset{};
    std::string label;
    std::string comment;
    uint32_t color{0};

    ClipMarker() = default;
    ClipMarker(Duration pos, std::string lbl, std::string cmt = {},
               uint32_t col = 0)
        : offset(pos), label(std::move(lbl)), comment(std::move(cmt)),
          color(col) {}
};

inline bool operator==(const ClipMarker& a, const ClipMarker& b) {
    return a.offset == b.offset && a.label == b.label &&
           a.comment == b.comment && a.color == b.color;
}

struct AudioClipProps {
    double gain{1.0};
    double pan{0.0};
};

inline bool operator==(const AudioClipProps& a, const AudioClipProps& b) {
    return a.gain == b.gain && a.pan == b.pan;
}

struct Clip {
    ClipId id;
    std::string name;
    uint32_t colorLabel{0};

    SourceRef source;
    Time timelineStart{};
    Duration timelineDuration{};

    SpeedRemap speed;

    // Kdenlive stream/state flags: an A/V clip split across a video track and
    // a linked audio track carries hasVideo/hasAudio on each half; enabled
    // mirrors Kdenlive's "disable clip" (keeps timeline space, renders
    // nothing). Defaults preserve the pre-split model: every clip has both
    // streams and is enabled.
    bool hasVideo{true};
    bool hasAudio{true};
    bool enabled{true};

    std::vector<EffectInstance> effects;
    std::vector<Mask> masks;
    AudioClipProps audio;
    std::optional<KeyframeTrackSet> keyframes;
    std::optional<TransitionSpec> transitionOut;
    std::optional<std::string> subtitleText;
    std::optional<SubtitleStyle> subtitleStyle;
    std::vector<ClipMarker> markers;

    // Nested sequence support (Phase 5b): when set, this clip renders the
    // named sub-sequence instead of a media item. Empty by default (media clip).
    std::optional<std::string> nestedSequenceId;

    Duration effectiveDuration() const noexcept;
    /// Index of the first marker at `offset`, if any.
    std::optional<size_t> findMarkerAt(const Duration& offset) const;
    /// Maps a timeline-relative offset to a source time, honoring both the
    /// speed ratio and reverse playback. Forward clips travel from sourceIn up;
    /// reversed clips travel from sourceOut down toward sourceIn.
    Time sourceTimeAt(Duration timelineOffset) const;
};

inline bool operator==(const Clip& a, const Clip& b) {
    return a.id == b.id && a.name == b.name &&
           a.colorLabel == b.colorLabel && a.source == b.source &&
           a.timelineStart == b.timelineStart &&
           a.timelineDuration == b.timelineDuration &&
           a.speed == b.speed &&
           a.hasVideo == b.hasVideo && a.hasAudio == b.hasAudio &&
           a.enabled == b.enabled && a.effects == b.effects &&
           a.masks == b.masks && a.audio == b.audio &&
           a.keyframes == b.keyframes &&
           a.transitionOut == b.transitionOut &&
           a.subtitleText == b.subtitleText &&
           a.subtitleStyle == b.subtitleStyle && a.markers == b.markers &&
           a.nestedSequenceId == b.nestedSequenceId;
}

void to_json(nlohmann::json& j, const Clip& c);
void from_json(const nlohmann::json& j, Clip& c);
void to_json(nlohmann::json& j, const ClipMarker& m);
void from_json(const nlohmann::json& j, ClipMarker& m);
void to_json(nlohmann::json& j, const SourceRef& s);
void from_json(const nlohmann::json& j, SourceRef& s);
void to_json(nlohmann::json& j, const SpeedRemap& s);
void from_json(const nlohmann::json& j, SpeedRemap& s);
void to_json(nlohmann::json& j, const EffectInstance& e);
void from_json(const nlohmann::json& j, EffectInstance& e);
void to_json(nlohmann::json& j, const AudioClipProps& a);
void from_json(const nlohmann::json& j, AudioClipProps& a);

Time advanceSourceTime(Time sourcePos, Duration timelineDelta,
                       SpeedRemap speed);

std::optional<Clip> makeThreePointClip(const SourceRef& source,
                                       SpeedRemap speed,
                                       std::string name = "");

Duration retimedTimelineDuration(Duration timelineDuration, SpeedRemap from,
                                 SpeedRemap to);

} // namespace bl
