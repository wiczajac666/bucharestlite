#include <bl_render/color_management.hpp>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace bl {

namespace {

// sRGB transfer function.
double srgbToLinear(double v) {
    if (v <= 0.04045) return v / 12.92;
    return std::pow((v + 0.055) / 1.055, 2.4);
}

double linearToSrgb(double v) {
    if (v <= 0.0031308) return v * 12.92;
    return 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
}

// Rec.709 transfer function (same as sRGB for practical purposes).
double rec709ToLinear(double v) { return srgbToLinear(v); }
double linearToRec709(double v) { return linearToSrgb(v); }

// Rec.2020 transfer function.
double rec2020ToLinear(double v) {
    if (v < 0.0) return -rec2020ToLinear(-v);
    if (v <= 0.08145) return v / 4.5;
    return std::pow((v + 0.0993) / 1.0993, 1.0 / 0.45);
}

double linearToRec2020(double v) {
    if (v < 0.0) return -linearToRec2020(-v);
    if (v <= 0.0181) return v * 4.5;
    return 1.0993 * std::pow(v, 0.45) - 0.0993;
}

// DCI-P3 transfer function (gamma 2.6).
double dciP3ToLinear(double v) { return std::pow(std::max(v, 0.0), 2.6); }
double linearToDciP3(double v) { return std::pow(std::max(v, 0.0), 1.0 / 2.6); }

// Identity matrix.
void identityMatrix(double m[3][3]) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m[i][j] = (i == j) ? 1.0 : 0.0;
}

// Trim whitespace.
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Lowercase.
std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

} // namespace

double ColorSpaceManager::toLinear(double v, ColorSpace space) {
    switch (space) {
        case ColorSpace::sRGB:
        case ColorSpace::Linear_sRGB:
            return (space == ColorSpace::Linear_sRGB) ? v : srgbToLinear(v);
        case ColorSpace::Rec709:
        case ColorSpace::Linear_Rec709:
            return (space == ColorSpace::Linear_Rec709) ? v : rec709ToLinear(v);
        case ColorSpace::Rec2020:
            return rec2020ToLinear(v);
        case ColorSpace::DCI_P3:
            return dciP3ToLinear(v);
        default:
            return v;
    }
}

double ColorSpaceManager::fromLinear(double v, ColorSpace space) {
    switch (space) {
        case ColorSpace::sRGB:
        case ColorSpace::Linear_sRGB:
            return (space == ColorSpace::Linear_sRGB) ? v : linearToSrgb(v);
        case ColorSpace::Rec709:
        case ColorSpace::Linear_Rec709:
            return (space == ColorSpace::Linear_Rec709) ? v : linearToRec709(v);
        case ColorSpace::Rec2020:
            return linearToRec2020(v);
        case ColorSpace::DCI_P3:
            return linearToDciP3(v);
        default:
            return v;
    }
}

void ColorSpaceManager::getRGBMatrix(ColorSpace /*src*/, ColorSpace /*dst*/,
                                    double m[3][3]) {
    identityMatrix(m);
}

void ColorSpaceManager::convertRGB(double& r, double& g, double& b,
                                  ColorSpace src, ColorSpace dst) const {
    if (src == dst) return;

    double lr = toLinear(r, src);
    double lg = toLinear(g, src);
    double lb = toLinear(b, src);

    double m[3][3];
    getRGBMatrix(src, dst, m);
    double nr = m[0][0] * lr + m[0][1] * lg + m[0][2] * lb;
    double ng = m[1][0] * lr + m[1][1] * lg + m[1][2] * lb;
    double nb = m[2][0] * lr + m[2][1] * lg + m[2][2] * lb;

    r = fromLinear(nr, dst);
    g = fromLinear(ng, dst);
    b = fromLinear(nb, dst);
}

void ColorSpaceManager::convertFrame(std::vector<uint8_t>& data, uint32_t width,
                                    uint32_t height, uint32_t linesize,
                                    ColorSpace src, ColorSpace dst) const {
    if (src == dst) return;
    for (uint32_t y = 0; y < height; ++y) {
        uint8_t* row = data.data() + y * linesize;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t* px = row + x * 4;
            double b = px[0] / 255.0;
            double g = px[1] / 255.0;
            double r = px[2] / 255.0;
            convertRGB(r, g, b, src, dst);
            px[0] = static_cast<uint8_t>(std::clamp(b, 0.0, 1.0) * 255.0 + 0.5);
            px[1] = static_cast<uint8_t>(std::clamp(g, 0.0, 1.0) * 255.0 + 0.5);
            px[2] = static_cast<uint8_t>(std::clamp(r, 0.0, 1.0) * 255.0 + 0.5);
        }
    }
}

std::string ColorSpaceManager::colorSpaceName(ColorSpace space) {
    switch (space) {
        case ColorSpace::sRGB: return "sRGB";
        case ColorSpace::Rec709: return "Rec.709";
        case ColorSpace::Rec2020: return "Rec.2020";
        case ColorSpace::DCI_P3: return "DCI-P3";
        case ColorSpace::Linear_sRGB: return "Linear sRGB";
        case ColorSpace::Linear_Rec709: return "Linear Rec.709";
        default: return "Unknown";
    }
}

std::optional<ColorSpace> ColorSpaceManager::colorSpaceFromName(const std::string& name) {
    std::string n = toLower(trim(name));
    // Normalize: drop dots and collapse whitespace.
    std::string norm;
    for (char c : n) {
        if (c == '.' ) continue;
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!norm.empty() && norm.back() != ' ') norm.push_back(' ');
        } else {
            norm.push_back(c);
        }
    }
    // Remove trailing space.
    while (!norm.empty() && norm.back() == ' ') norm.pop_back();
    n = norm;
    if (n == "srgb" || n == "s rgb" || n == "s_rgb") return ColorSpace::sRGB;
    if (n == "rec709" || n == "rec 709" || n == "bt709") return ColorSpace::Rec709;
    if (n == "rec2020" || n == "rec 2020" || n == "bt2020") return ColorSpace::Rec2020;
    if (n == "dci p3" || n == "dcip3" || n == "p3" || n == "dci-p3") return ColorSpace::DCI_P3;
    if (n == "linear srgb" || n == "linear_srgb") return ColorSpace::Linear_sRGB;
    if (n == "linear rec709" || n == "linear_rec709") return ColorSpace::Linear_Rec709;
    return std::nullopt;
}

std::vector<ColorSpace> ColorSpaceManager::supportedSpaces() {
    return {ColorSpace::sRGB, ColorSpace::Rec709, ColorSpace::Rec2020,
            ColorSpace::DCI_P3, ColorSpace::Linear_sRGB,
            ColorSpace::Linear_Rec709};
}

bool ColorSpaceManager::loadConfig(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) return false;

    std::ostringstream ss;
    ss << f.rdbuf();
    std::string contents = ss.str();
    if (contents.empty()) return false;

    // Basic validation: must look like an OCIO config.
    if (contents.find("ocio_profile_version") == std::string::npos &&
        contents.find("colorspaces") == std::string::npos &&
        contents.find("roles") == std::string::npos) {
        // Not a recognized config; reject.
        return false;
    }

    if (!parseConfig(path, contents)) return false;

    configLoaded_ = true;
    configPath_ = path;
    // Derive a friendly name from the file name.
    std::filesystem::path p(path);
    configName_ = p.stem().string();
    if (configName_.empty()) configName_ = "OCIO Config";
    return true;
}

bool ColorSpaceManager::parseConfig(const std::string& /*path*/, const std::string& contents) {
    configRoles_.clear();
    configSpaces_.clear();
    roleToSpace_.clear();

    std::istringstream in(contents);
    std::string line;
    // We track whether we are inside a "roles:" or "colorspaces:" block.
    enum Section { None, Roles, Colorspaces };
    Section section = None;

    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;

        // Detect top-level section headers (no leading whitespace).
        if (!line.empty() && (line[0] != ' ' && line[0] != '\t')) {
            std::string key = t;
            if (!key.empty() && key.back() == ':') key.pop_back();
            if (key == "roles") { section = Roles; continue; }
            if (key == "colorspaces") { section = Colorspaces; continue; }
            section = None;
            continue;
        }

        if (section == Roles) {
            // role: colorspace
            size_t colon = t.find(':');
            if (colon != std::string::npos) {
                std::string role = trim(t.substr(0, colon));
                std::string spaceName = trim(t.substr(colon + 1));
                if (!role.empty() && !spaceName.empty()) {
                    configRoles_.push_back(role);
                    auto cs = colorSpaceFromName(spaceName);
                    if (cs) roleToSpace_[role] = *cs;
                }
            }
        } else if (section == Colorspaces) {
            // - !<ColorSpace> ... or name: ...
            // Collect any token that looks like a colorspace name.
            // Simpler: look for "name:" entries.
            if (t.find("name:") == 0) {
                std::string spaceName = trim(t.substr(5));
                if (!spaceName.empty()) configSpaces_.push_back(spaceName);
            } else if (t.rfind("- ", 0) == 0) {
                // "- colorspace_name" shorthand
                std::string spaceName = trim(t.substr(2));
                if (!spaceName.empty() && spaceName.find(':') == std::string::npos) {
                    configSpaces_.push_back(spaceName);
                }
            }
        }
    }

    // If no roles were found, provide sensible defaults so the manager is
    // still usable.
    if (configRoles_.empty()) {
        configRoles_ = {"scene_linear", "rendering", "compositing_log", "display"};
    }
    if (configSpaces_.empty()) {
        configSpaces_ = {"sRGB", "Rec.709", "Rec.2020", "DCI-P3"};
    }
    return true;
}

std::optional<ColorSpace> ColorSpaceManager::roleColorSpace(const std::string& role) const {
    if (!configLoaded_) return std::nullopt;
    auto it = roleToSpace_.find(role);
    if (it == roleToSpace_.end()) return std::nullopt;
    return it->second;
}

std::vector<std::string> ColorSpaceManager::availableRoles() const {
    return configRoles_;
}

std::vector<std::string> ColorSpaceManager::configColorSpaces() const {
    return configSpaces_;
}

nlohmann::json ColorSpaceManager::toJson() const {
    nlohmann::json j = {
        {"workingSpace", static_cast<int>(workingSpace_)},
        {"displaySpace", static_cast<int>(displaySpace_)},
        {"configLoaded", configLoaded_},
        {"configPath", configPath_},
        {"configName", configName_}
    };
    return j;
}

void ColorSpaceManager::fromJson(const nlohmann::json& j) {
    workingSpace_ = static_cast<ColorSpace>(j.value("workingSpace", 1));
    displaySpace_ = static_cast<ColorSpace>(j.value("displaySpace", 0));
    std::string path = j.value("configPath", std::string());
    if (!path.empty()) {
        loadConfig(path);
    }
}

} // namespace bl
