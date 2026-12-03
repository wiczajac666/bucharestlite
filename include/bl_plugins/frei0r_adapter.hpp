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
//
// Search order: BL_FREI0R_PATH, then FREI0R_PATH (both colon-separated), then
// $HOME/.frei0r-1/lib, /usr/local/lib/frei0r-1 and /usr/lib/frei0r-1.
//
// Loading plugins dlopen()s arbitrary shared objects, so it is opt-in: builds
// must set BL_BUILD_FREE0R=ON and the user controls the directories above.
void loadFrei0rEffects();

// Loads every frei0r filter from an explicit directory (recursing into vendor
// subdirectories). Intended for tests and tooling; the directory is used as-is
// and the environment is not consulted. Idempotent: already-registered effect
// names are skipped.
void loadFrei0rEffectsFromDirectory(const std::string& dir);

// Returns the number of frei0r effects currently registered.
size_t frei0rEffectCount();
#else
inline void loadFrei0rEffects() {}
inline void loadFrei0rEffectsFromDirectory(const std::string&) {}
inline size_t frei0rEffectCount() { return 0; }
#endif

} // namespace bl