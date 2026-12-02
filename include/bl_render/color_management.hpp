#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bl {

// Supported color spaces.
enum class ColorSpace {
    sRGB,
    Rec709,
    Rec2020,
    DCI_P3,
    Linear_sRGB,
    Linear_Rec709,
};

// Color space manager: handles conversions between color spaces.
// Uses matrix-based transforms for RGB↔RGB conversions and
// gamma/transfer functions for linear↔encoded conversions.
//
// Optionally loads an OpenColorIO (.ocio) config file to discover the
// colorspaces and roles defined for a project. When no config is loaded (or
// OCIO is unavailable), the manager falls back to its built-in set of
// standard spaces, so conversions always work.
class ColorSpaceManager {
public:
    ColorSpaceManager() = default;

    // Set the working color space for the timeline.
    void setWorkingSpace(ColorSpace space) { workingSpace_ = space; }
    ColorSpace workingSpace() const noexcept { return workingSpace_; }

    // Set the display color space.
    void setDisplaySpace(ColorSpace space) { displaySpace_ = space; }
    ColorSpace displaySpace() const noexcept { return displaySpace_; }

    // Convert a single RGB triplet (0-1 range) from src to dst space.
    void convertRGB(double& r, double& g, double& b,
                    ColorSpace src, ColorSpace dst) const;

    // Convert an entire frame buffer (BGRA, 8-bit) in place.
    void convertFrame(std::vector<uint8_t>& data, uint32_t width,
                      uint32_t height, uint32_t linesize,
                      ColorSpace src, ColorSpace dst) const;

    // Returns the name of a color space.
    static std::string colorSpaceName(ColorSpace space);

    // Parses a color-space name (case-insensitive, accepts common aliases
    // such as "srgb", "rec709", "rec2020", "dci-p3", "linear_srgb").
    // Returns nullopt if unknown.
    static std::optional<ColorSpace> colorSpaceFromName(const std::string& name);

    // List all supported color spaces.
    static std::vector<ColorSpace> supportedSpaces();

    // --- OCIO config handling ---

    // Loads an OpenColorIO config file. Returns true on success. On failure
    // the manager keeps its previous state and returns false. Parsing is
    // best-effort and tolerant: a missing/invalid file leaves the manager in
    // its built-in mode.
    bool loadConfig(const std::string& path);

    // True if a config has been successfully loaded.
    bool isConfigLoaded() const noexcept { return configLoaded_; }

    // Path of the currently loaded config (empty if none).
    std::string configPath() const { return configPath_; }

    // Human-readable name of the loaded config (falls back to the file name).
    std::string configName() const { return configName_; }

    // Colorspace associated with a named role in the loaded config (e.g.
    // "scene_linear", "rendering", "compositing_log"). Returns nullopt if the
    // role is unknown or no config is loaded.
    std::optional<ColorSpace> roleColorSpace(const std::string& role) const;

    // List of roles discovered in the loaded config.
    std::vector<std::string> availableRoles() const;

    // List of colorspace names discovered in the loaded config.
    std::vector<std::string> configColorSpaces() const;

    // Serialization.
    nlohmann::json toJson() const;
    void fromJson(const nlohmann::json& j);

private:
    ColorSpace workingSpace_{ColorSpace::Rec709};
    ColorSpace displaySpace_{ColorSpace::sRGB};

    bool configLoaded_{false};
    std::string configPath_;
    std::string configName_;
    std::vector<std::string> configRoles_;
    std::vector<std::string> configSpaces_;
    std::unordered_map<std::string, ColorSpace> roleToSpace_;

    // Transfer functions.
    static double toLinear(double v, ColorSpace space);
    static double fromLinear(double v, ColorSpace space);

    // RGB matrix (3x3) for chromaticity conversion.
    static void getRGBMatrix(ColorSpace src, ColorSpace dst,
                             double m[3][3]);

    // Parses an .ocio file into role/space lists. Returns true on success.
    bool parseConfig(const std::string& path, const std::string& contents);
};

} // namespace bl
