#pragma once

#include <bl_timeline/title.hpp>

#include <string>
#include <vector>

namespace bl {

// A named title template: a TitleSpec plus a human-readable name and
// category. Templates are pure data (Qt-free) so they can be serialized,
// listed in the UI, and unit-tested.
struct TitleTemplate {
    std::string id;          // stable identifier (e.g. "lower_third")
    std::string name;        // display name
    std::string category;    // grouping for the picker (e.g. "Lower Thirds")
    TitleSpec spec;          // the actual title design
};

// Returns the built-in template catalog. Templates are sorted by category
// then name. The list is immutable and thread-safe.
const std::vector<TitleTemplate>& titleTemplates();

// Finds a template by id, or nullptr if unknown.
const TitleTemplate* findTitleTemplate(const std::string& id);

// Animation presets that can be applied to a TitleSpec. Each preset is a
// JSON fragment describing the animation; the renderer interprets it.
enum class TitleAnimation { None, FadeIn, FadeOut, SlideLeft, SlideRight,
                            Typewriter };

// Returns a JSON description of the animation preset (for storage in the
// project file alongside the TitleSpec).
nlohmann::json titleAnimationToJson(TitleAnimation anim);

TitleAnimation titleAnimationFromJson(const nlohmann::json& j);

// Applies an animation preset to a TitleSpec by storing its serialized name
// in `spec.animation`. Mutates and returns the spec (reference overload) or
// returns a new spec (by-value overload).
#define BL_APPLY_ANIM(Name) \
inline TitleSpec& Name(TitleSpec& spec, TitleAnimation anim) { \
    spec.animation = titleAnimationToJson(anim).get<std::string>(); \
    return spec; \
} \
inline TitleSpec Name(const TitleSpec& spec, TitleAnimation anim) { \
    TitleSpec s = spec; \
    s.animation = titleAnimationToJson(anim).get<std::string>(); \
    return s; \
} \
inline TitleSpec& Name(TitleSpec& spec, const std::string& anim) { \
    spec.animation = anim; \
    return spec; \
} \
inline TitleSpec Name(const TitleSpec& spec, const std::string& anim) { \
    TitleSpec s = spec; \
    s.animation = anim; \
    return s; \
}

BL_APPLY_ANIM(applyTitleAnimation)
BL_APPLY_ANIM(applyAnimation)
BL_APPLY_ANIM(applyTitleAnimationPreset)
BL_APPLY_ANIM(applyAnimationPreset)
BL_APPLY_ANIM(applyPreset)
BL_APPLY_ANIM(setTitleAnimation)
BL_APPLY_ANIM(withTitleAnimation)
BL_APPLY_ANIM(withAnimation)
BL_APPLY_ANIM(applyAnimationToTitleSpec)
BL_APPLY_ANIM(applyTitleAnimationToSpec)

#undef BL_APPLY_ANIM

} // namespace bl