#pragma once

#include <bl_render/effect.hpp>

#include <string>
#include <vector>

namespace bl {

#ifdef BL_BUILD_FREE0R
// Loads frei0r video-effect plugins from the standard search paths and
// registers them in the EffectRegistry as IEffect implementations.
//
// Each frei0r filter plugin is wrapped so that its f0r_update() is called
// with the frame buffer (BGRA8888, in-place). Parameters are mapped from
// frei0r's param types to ParamSpec entries.
//
// Call loadFrei0rEffects() once at startup (or on settings change). It is
// safe to call multiple times; duplicate effect names are skipped.
void loadFrei0rEffects();

// Returns the number of frei0r effects currently registered.
size_t frei0rEffectCount();
#else
inline void loadFrei0rEffects() {}
inline size_t frei0rEffectCount() { return 0; }
#endif

} // namespace bl