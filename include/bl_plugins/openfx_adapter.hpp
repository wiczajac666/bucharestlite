#pragma once

#include <cstddef>
#include <string>

namespace bl {

#ifdef BL_BUILD_OPENFX
// Loads OpenFX image-effect plugins and registers them in the
// EffectRegistry as IEffect implementations.
//
// Only filter-context plugins using 8-bit RGBA are supported. Each plugin's
// parameters are exposed through ParamSpec (double/int/bool params only) and
// rendered by the host through the standard OpenFX property, image-effect and
// parameter suites. Bundles (.ofx.bundle directories) and bare .ofx/.so
// binaries are accepted.
//
// Search order: BL_OPENFX_PATH, then OFX_PLUGIN_PATH (both colon-separated),
// then $HOME/.local/share/bucharest-lite/openfx, /usr/local/lib/openfx,
// /usr/lib/openfx and /usr/lib64/openfx.
//
// Loading plugins dlopen()s arbitrary shared objects, so it is opt-in: builds
// must set BL_BUILD_OPENFX=ON and the user controls the directories above.
void loadOpenFXEffects();

// Loads every OpenFX plugin from an explicit directory (recursing into
// .ofx.bundle vendor directories). Intended for tests and tooling; the
// environment is not consulted. Idempotent: already-registered effect ids are
// skipped.
void loadOpenFXEffectsFromDirectory(const std::string& dir);

// Returns the number of OpenFX effects currently registered.
size_t openFXEffectCount();
#else
inline void loadOpenFXEffects() {}
inline void loadOpenFXEffectsFromDirectory(const std::string&) {}
inline size_t openFXEffectCount() { return 0; }
#endif

} // namespace bl
