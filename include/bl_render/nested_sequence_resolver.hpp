#pragma once

#include <bl_core/result.hpp>
#include <bl_core/time.hpp>
#include <bl_render/compositor.hpp>

#include <cstdint>
#include <string>

namespace bl {

// Resolver used by the compositor to render a clip that references a
// sub-sequence (`Clip::nestedSequenceId`) instead of a media item.
class INestedSequenceResolver {
public:
    virtual ~INestedSequenceResolver() = default;

    // Render sub-sequence `sequenceId` at source time `t` into a
    // CompositorResult of size (w, h). `depth` is the current recursion depth;
    // implementations must refuse (return an error) when depth exceeds the
    // configured limit (4) to avoid infinite recursion.
    virtual Result<CompositorResult> renderNested(
        const std::string& sequenceId, Time t, uint32_t w, uint32_t h,
        int depth) = 0;
};

} // namespace bl