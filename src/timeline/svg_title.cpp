#include <bl_timeline/svg_title.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace bl {

namespace {

std::string findAttr(const std::string& content, const std::string& name) {
    size_t pos = 0;
    while (true) {
        pos = content.find(name, pos);
        if (pos == std::string::npos) return {};
        // word boundary check
        if (pos > 0) {
            char prev = content[pos - 1];
            if (std::isalnum(static_cast<unsigned char>(prev)) || prev == '_' ||
                prev == '-') {
                ++pos;
                continue;
            }
        }
        size_t eq = content.find('=', pos + name.size());
        if (eq == std::string::npos) {
            ++pos;
            continue;
        }
        size_t q = eq + 1;
        while (q < content.size() &&
               std::isspace(static_cast<unsigned char>(content[q]))) {
            ++q;
        }
        if (q >= content.size()) return {};
        char quote = content[q];
        if (quote == '"' || quote == '\'') {
            size_t end = content.find(quote, q + 1);
            if (end == std::string::npos) return {};
            return content.substr(q + 1, end - q - 1);
        }
        size_t end = q;
        while (end < content.size() &&
               !std::isspace(static_cast<unsigned char>(content[end])) &&
               content[end] != '>') {
            ++end;
        }
        return content.substr(q, end - q);
    }
}

double parseNumber(const std::string& s) {
    size_t i = 0;
    while (i < s.size() &&
           std::isspace(static_cast<unsigned char>(s[i]))) {
        ++i;
    }
    size_t start = i;
    while (i < s.size()) {
        char c = s[i];
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.' ||
            c == 'e' || c == 'E' || c == '+' || c == '-') {
            ++i;
        } else {
            break;
        }
    }
    if (i == start) return 0.0;
    try {
        return std::stod(s.substr(start, i - start));
    } catch (...) {
        return 0.0;
    }
}

} // namespace

SvgTitle loadSvgTitle(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open SVG file: " + path);
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    std::string content = buf.str();

    if (content.find("<svg") == std::string::npos) {
        throw std::runtime_error("Invalid SVG: missing <svg in " + path);
    }

    SvgTitle out;
    out.svgContent = content;

    double w = parseNumber(findAttr(content, "width"));
    double h = parseNumber(findAttr(content, "height"));

    if (w <= 0.0 || h <= 0.0) {
        std::string vb = findAttr(content, "viewBox");
        if (!vb.empty()) {
            std::istringstream vis(vb);
            double x = 0, y = 0, ww = 0, hh = 0;
            if (vis >> x >> y >> ww >> hh) {
                if (w <= 0.0) w = ww;
                if (h <= 0.0) h = hh;
            }
        }
    }

    out.width = w;
    out.height = h;
    return out;
}

TitleSpec svgToTitleSpec(const SvgTitle& svg, double canvasW, double canvasH) {
    (void)svg;
    (void)canvasW;
    (void)canvasH;

    TitleSpec spec;
    spec.text.clear();
    spec.backgroundEnabled = false;
    spec.anchorX = 0.5;
    spec.anchorY = 0.5;
    return spec;
}

TitleSpec svgToTitleSpec(const SvgTitle& svg, const std::string& path,
                         double canvasW, double canvasH) {
    TitleSpec spec = svgToTitleSpec(svg, canvasW, canvasH);
    spec.svgPath = path;
    return spec;
}

} // namespace bl