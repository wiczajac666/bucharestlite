#include <bl_render/color_grade_graph.hpp>

#include <bl_render/effect.hpp>

#include <algorithm>
#include <cmath>
#include <queue>
#include <set>
#include <utility>
#include <vector>

namespace bl {

namespace {

// Applies brightness/contrast/gamma (through a LUT), then temperature and
// saturation per pixel. The order is deliberate: the tone curve shapes
// luminance first, then white balance and saturation act on the result.
void applyCorrection(std::vector<uint8_t>& data, uint32_t width,
                     uint32_t height, uint32_t linesize,
                     const nlohmann::json& params) {
    const bool hasParams = params.is_object();
    double brightness = hasParams ? params.value("brightness", 0.0) : 0.0;
    double contrast = hasParams ? params.value("contrast", 1.0) : 1.0;
    double gamma = hasParams ? params.value("gamma", 1.0) : 1.0;
    double saturation = hasParams ? params.value("saturation", 1.0) : 1.0;
    double temperature =
        hasParams ? params.value("temperature", 0.0) : 0.0;

    brightness = std::clamp(brightness, -1.0, 1.0);
    contrast = std::clamp(contrast, 0.0, 3.0);
    gamma = std::clamp(gamma, 0.1, 5.0);
    saturation = std::clamp(saturation, 0.0, 3.0);
    temperature = std::clamp(temperature, -1.0, 1.0);

    const double invGamma = 1.0 / gamma;
    const double contrastFactor = (contrast - 1.0);

    uint8_t lut[256];
    for (int i = 0; i < 256; ++i) {
        double v = i / 255.0;
        v += brightness;
        v = (v - 0.5) * (1.0 + contrastFactor) + 0.5;
        v = std::clamp(v, 0.0, 1.0);
        v = std::pow(v, invGamma);
        lut[i] = static_cast<uint8_t>(std::clamp(v * 255.0, 0.0, 255.0));
    }

    // Warm (+) lifts red and drops blue; cool (-) does the opposite.
    const double warm = 1.0 + 0.25 * temperature;
    const double cool = 1.0 - 0.25 * temperature;

    const bool adjustSaturation = std::abs(saturation - 1.0) > 1e-9;
    const bool adjustTemperature = std::abs(temperature) > 1e-9;

    for (uint32_t y = 0; y < height; ++y) {
        uint8_t* row = data.data() + y * linesize;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t* px = row + x * 4;
            // Buffers are BGRA; keep the channel names honest so temperature
            // and saturation act on red/blue, not blue/red.
            double b = lut[px[0]];
            double g = lut[px[1]];
            double r = lut[px[2]];

            if (adjustTemperature) {
                r *= warm;
                b *= cool;
            }
            if (adjustSaturation) {
                const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
                r = luma + (r - luma) * saturation;
                g = luma + (g - luma) * saturation;
                b = luma + (b - luma) * saturation;
            }

            px[0] = static_cast<uint8_t>(std::clamp(b, 0.0, 255.0));
            px[1] = static_cast<uint8_t>(std::clamp(g, 0.0, 255.0));
            px[2] = static_cast<uint8_t>(std::clamp(r, 0.0, 255.0));
        }
    }
}

// A tone curve from `points` ([[x,y], ...], both in 0..1). Points are sorted
// by x and joined with straight segments; x values outside the supplied range
// clamp to the nearest endpoint. Missing/one-point curves are identity.
void applyCurve(std::vector<uint8_t>& data, uint32_t width, uint32_t height,
                uint32_t linesize, const nlohmann::json& params) {
    std::vector<std::pair<double, double>> points;
    if (params.is_object() && params.contains("points") &&
        params.at("points").is_array()) {
        for (const auto& p : params.at("points")) {
            if (!p.is_array() || p.size() < 2) continue;
            if (!p[0].is_number() || !p[1].is_number()) continue;
            points.emplace_back(std::clamp(p[0].get<double>(), 0.0, 1.0),
                                std::clamp(p[1].get<double>(), 0.0, 1.0));
        }
    }
    std::sort(points.begin(), points.end());
    if (points.size() < 2) return;

    uint8_t lut[256];
    for (int i = 0; i < 256; ++i) {
        const double x = i / 255.0;
        double y = points.front().second;
        if (x <= points.front().first) {
            y = points.front().second;
        } else if (x >= points.back().first) {
            y = points.back().second;
        } else {
            for (size_t k = 1; k < points.size(); ++k) {
                if (x > points[k].first) continue;
                const double x0 = points[k - 1].first;
                const double y0 = points[k - 1].second;
                const double x1 = points[k].first;
                const double y1 = points[k].second;
                const double d = x1 - x0;
                y = d <= 1e-12 ? y1 : y0 + (y1 - y0) * (x - x0) / d;
                break;
            }
        }
        lut[i] = static_cast<uint8_t>(std::clamp(y * 255.0, 0.0, 255.0));
    }

    for (uint32_t y = 0; y < height; ++y) {
        uint8_t* row = data.data() + y * linesize;
        for (uint32_t x = 0; x < width; ++x) {
            uint8_t* px = row + x * 4;
            px[0] = lut[px[0]];
            px[1] = lut[px[1]];
            px[2] = lut[px[2]];
        }
    }
}

// Custom nodes name a registered IEffect; `params["params"]` is passed through.
// `color.grade` is rejected to avoid a node recursing into itself.
void applyCustom(std::vector<uint8_t>& data, uint32_t width, uint32_t height,
                 uint32_t linesize, const nlohmann::json& params) {
    if (!params.is_object()) return;
    if (!params.contains("effectId") || !params.at("effectId").is_string()) {
        return;
    }
    const std::string effectId = params.at("effectId").get<std::string>();
    if (effectId.empty() || effectId == "color.grade") return;
    IEffect* effect = EffectRegistry::instance().find(effectId);
    if (!effect) return;
    const nlohmann::json inner =
        params.contains("params") && params.at("params").is_object()
            ? params.at("params")
            : nlohmann::json::object();
    effect->apply(data, width, height, linesize, inner);
}

} // namespace
int ColorGradeGraph::nodeIndex(const std::string& id) const {
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (nodes_[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool ColorGradeGraph::addNode(const ColorNode& node) {
    if (node.id.empty()) return false;
    if (nodeIndex(node.id) >= 0) return false; // duplicate
    nodes_.push_back(node);
    return true;
}

bool ColorGradeGraph::removeNode(const std::string& id) {
    int idx = nodeIndex(id);
    if (idx < 0) return false;
    // Remove all edges connected to this node.
    edges_.erase(
        std::remove_if(edges_.begin(), edges_.end(),
                       [&id](const ColorEdge& e) {
                           return e.fromNodeId == id || e.toNodeId == id;
                       }),
        edges_.end());
    nodes_.erase(nodes_.begin() + idx);
    return true;
}

ColorNode* ColorGradeGraph::findNode(const std::string& id) {
    int idx = nodeIndex(id);
    if (idx < 0) return nullptr;
    return &nodes_[idx];
}

const ColorNode* ColorGradeGraph::findNode(const std::string& id) const {
    int idx = nodeIndex(id);
    if (idx < 0) return nullptr;
    return &nodes_[idx];
}

bool ColorGradeGraph::addEdge(const std::string& fromId, const std::string& toId) {
    if (fromId == toId) return false;
    if (nodeIndex(fromId) < 0 || nodeIndex(toId) < 0) return false;
    // Check for duplicate edge.
    for (const auto& e : edges_) {
        if (e.fromNodeId == fromId && e.toNodeId == toId) return false;
    }
    // Check if adding this edge would create a cycle.
    ColorEdge candidate{fromId, toId};
    edges_.push_back(candidate);
    if (hasCycle()) {
        edges_.pop_back();
        return false;
    }
    return true;
}

bool ColorGradeGraph::removeEdge(const std::string& fromId, const std::string& toId) {
    auto it = std::remove_if(edges_.begin(), edges_.end(),
                             [&fromId, &toId](const ColorEdge& e) {
                                 return e.fromNodeId == fromId && e.toNodeId == toId;
                             });
    if (it == edges_.end()) return false;
    edges_.erase(it, edges_.end());
    return true;
}

bool ColorGradeGraph::hasCycle() const {
    // Kahn's algorithm: if we can't process all nodes, there's a cycle.
    std::vector<int> inDegree(nodes_.size(), 0);
    for (const auto& e : edges_) {
        int toIdx = nodeIndex(e.toNodeId);
        if (toIdx >= 0) inDegree[toIdx]++;
    }

    std::queue<int> q;
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (inDegree[i] == 0) q.push(static_cast<int>(i));
    }

    size_t processed = 0;
    while (!q.empty()) {
        int u = q.front();
        q.pop();
        processed++;
        for (const auto& e : edges_) {
            if (e.fromNodeId == nodes_[u].id) {
                int v = nodeIndex(e.toNodeId);
                if (v >= 0 && --inDegree[v] == 0) {
                    q.push(v);
                }
            }
        }
    }
    return processed != nodes_.size();
}

bool ColorGradeGraph::validate() const {
    // All edges must reference existing nodes.
    for (const auto& e : edges_) {
        if (nodeIndex(e.fromNodeId) < 0) return false;
        if (nodeIndex(e.toNodeId) < 0) return false;
        if (e.fromNodeId == e.toNodeId) return false;
    }
    // No duplicate edges.
    for (size_t i = 0; i < edges_.size(); ++i) {
        for (size_t j = i + 1; j < edges_.size(); ++j) {
            if (edges_[i].fromNodeId == edges_[j].fromNodeId &&
                edges_[i].toNodeId == edges_[j].toNodeId) {
                return false;
            }
        }
    }
    return !hasCycle();
}

std::vector<std::string> ColorGradeGraph::topologicalOrder() const {
    if (hasCycle()) return {};

    std::vector<int> inDegree(nodes_.size(), 0);
    for (const auto& e : edges_) {
        int toIdx = nodeIndex(e.toNodeId);
        if (toIdx >= 0) inDegree[toIdx]++;
    }

    std::queue<int> q;
    for (size_t i = 0; i < nodes_.size(); ++i) {
        if (inDegree[i] == 0) q.push(static_cast<int>(i));
    }

    std::vector<std::string> order;
    while (!q.empty()) {
        int u = q.front();
        q.pop();
        order.push_back(nodes_[u].id);
        for (const auto& e : edges_) {
            if (e.fromNodeId == nodes_[u].id) {
                int v = nodeIndex(e.toNodeId);
                if (v >= 0 && --inDegree[v] == 0) {
                    q.push(v);
                }
            }
        }
    }
    return order;
}

bool ColorGradeGraph::setBypassed(const std::string& id, bool bypassed) {
    ColorNode* node = findNode(id);
    if (!node) return false;
    node->bypassed = bypassed;
    return true;
}

void ColorGradeGraph::apply(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                           uint32_t linesize, const nlohmann::json& nodeParams) const {
    applyCorrection(data, w, h, linesize, nodeParams);
}

void ColorGradeGraph::applyFrame(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                                uint32_t linesize) const {
    if (!validate()) return;
    const auto order = topologicalOrder();
    for (const auto& id : order) {
        const ColorNode* node = findNode(id);
        if (!node || node->bypassed) continue;
        node->apply(data, w, h, linesize);
    }
}

void ColorGradeGraph::applyFrame(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                                uint32_t linesize, const nlohmann::json& nodeParams) const {
    // If caller supplies params, treat as a single correction pass; otherwise
    // run the graph.
    if (nodeParams.is_object() && !nodeParams.empty()) {
        apply(data, w, h, linesize, nodeParams);
    } else {
        applyFrame(data, w, h, linesize);
    }
}

void ColorNode::apply(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                      uint32_t linesize, const nlohmann::json& nodeParams) const {
    // Named "effective" rather than "params": an inner declaration called
    // "params" hides the ColorNode member of the same name (MSVC C4458, an
    // error under /WX).
    nlohmann::json effective = nodeParams;
    if (!effective.is_object() || effective.empty()) {
        effective = this->params;
    }
    switch (type) {
        case ColorNodeType::Correction:
            applyCorrection(data, w, h, linesize, effective);
            break;
        case ColorNodeType::Curve:
            applyCurve(data, w, h, linesize, effective);
            break;
        case ColorNodeType::Custom:
            applyCustom(data, w, h, linesize, effective);
            break;
        case ColorNodeType::Source:
        case ColorNodeType::Output:
            break;
    }
}
nlohmann::json ColorGradeGraph::toJson() const {
    nlohmann::json j;
    nlohmann::json nodesArr = nlohmann::json::array();
    for (const auto& n : nodes_) {
        nodesArr.push_back(n);
    }
    nlohmann::json edgesArr = nlohmann::json::array();
    for (const auto& e : edges_) {
        edgesArr.push_back(e);
    }
    j["nodes"] = nodesArr;
    j["edges"] = edgesArr;
    return j;
}

ColorGradeGraph ColorGradeGraph::fromJson(const nlohmann::json& j) {
    ColorGradeGraph graph;
    if (j.contains("nodes")) {
        for (const auto& n : j.at("nodes")) {
            ColorNode node;
            from_json(n, node);
            graph.addNode(node);
        }
    }
    if (j.contains("edges")) {
        for (const auto& e : j.at("edges")) {
            ColorEdge edge;
            from_json(e, edge);
            graph.addEdge(edge.fromNodeId, edge.toNodeId);
        }
    }
    return graph;
}

// --- Free functions ---

void to_json(nlohmann::json& j, const ColorNode& n) {
    j = nlohmann::json{
        {"id", n.id},
        {"type", static_cast<int>(n.type)},
        {"name", n.name},
        {"bypassed", n.bypassed},
        {"params", n.params},
        {"posX", n.posX},
        {"posY", n.posY}
    };
}

void from_json(const nlohmann::json& j, ColorNode& n) {
    n.id = j.value("id", std::string());
    n.type = static_cast<ColorNodeType>(j.value("type", 0));
    n.name = j.value("name", std::string());
    n.bypassed = j.value("bypassed", false);
    n.params = j.value("params", nlohmann::json::object());
    n.posX = j.value("posX", 0.0);
    n.posY = j.value("posY", 0.0);
}

void to_json(nlohmann::json& j, const ColorEdge& e) {
    j = nlohmann::json{
        {"from", e.fromNodeId},
        {"to", e.toNodeId}
    };
}

void from_json(const nlohmann::json& j, ColorEdge& e) {
    e.fromNodeId = j.value("from", std::string());
    e.toNodeId = j.value("to", std::string());
}

} // namespace bl