#pragma once

#include <bl_timeline/title.hpp>

#include <string>

namespace bl {

// A parsed SVG document kept as model-level data (Qt-free). `width`/`height`
// are the SVG's intrinsic dimensions in user units (parsed from the
// width/height attributes or viewBox, defaulting to 0 when absent).
struct SvgTitle {
    std::string svgContent;
    double width{0.0};
    double height{0.0};
};

// Reads `path`, validates that its contents contain "<svg", and returns the
// parsed SvgTitle. Throws std::runtime_error on I/O failure or invalid content.
SvgTitle loadSvgTitle(const std::string& path);

// Builds a TitleSpec that represents an SVG-based title. The text is empty,
// the background is disabled, and the anchor is centred. `canvasW`/`canvasH`
// are accepted for future scaling hooks (currently unused).
TitleSpec svgToTitleSpec(const SvgTitle& svg, double canvasW, double canvasH);

// As above, but records `path` in `TitleSpec::svgPath` so the renderer can
// rasterise the file. Paths are kept as strings (Qt-free model).
TitleSpec svgToTitleSpec(const SvgTitle& svg, const std::string& path,
                         double canvasW, double canvasH);

} // namespace bl