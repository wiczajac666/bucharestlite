#include <bl_render/color_grade_graph.hpp>

#include <algorithm>
#include <cmath>
#include <queue>
#include <set>

namespace bl {

namespace {
void applyBcgCorrection(std::vector<uint8_t>& data, uint32_t width, uint32_t height,
                        uint32_t linesize, const nlohmann::json& params) {
    const bool hasParams = params.is_object();
    double brightness = hasParams ? params.value("brightness", 0.0) : 0.0;
    double contrast = hasParams ? params.value("contrast", 1.0) : 1.0;
    double gamma = hasParams ? params.value("gamma", 1.0) : 1.0;

    brightness = std::clamp(brightness, -1.0, 1.0);
    contrast = std::clamp(contrast, 0.0, 3.0);
    gamma = std::clamp(gamma, 0.1, 5.0);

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

    for (uint32_t y = 0; y < height; ++y) {
        uint8_t* row = data.data() + y * linesize;
        for (uint32_t x = 0; x < width; ++x) {
            row[x * 4 + 0] = lut[row[x * 4 + 0]];
            row[x * 4 + 1] = lut[row[x * 4 + 1]];
            row[x * 4 + 2] = lut[row[x * 4 + 2]];
        }
    }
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
    applyBcgCorrection(data, w, h, linesize, nodeParams);
}

void ColorGradeGraph::applyFrame(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                                uint32_t linesize) const {
    if (!validate()) return;
    const auto order = topologicalOrder();
    for (const auto& id : order) {
        const ColorNode* node = findNode(id);
        if (!node || node->bypassed) continue;
        if (node->type != ColorNodeType::Correction) continue;
        applyBcgCorrection(data, w, h, linesize, node->params);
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
    nlohmann::json params = nodeParams;
    if (!params.is_object() || params.empty()) {
        params = this->params;
    }
    applyBcgCorrection(data, w, h, linesize, params);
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