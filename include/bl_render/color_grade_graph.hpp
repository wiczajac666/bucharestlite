#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bl {

// Node types in the color grading graph.
enum class ColorNodeType {
    Source,      // input frame
    Correction,  // basic lift/gamma/gain
    Curve,       // tone curve
    Custom,      // arbitrary effect
    Output       // final output
};

// A node in the color grade graph.
struct ColorNode {
    std::string id;
    ColorNodeType type{ColorNodeType::Correction};
    std::string name;            // display name
    bool bypassed{false};        // skip this node when true
    nlohmann::json params;       // node-specific parameters
    // Position in the visual editor (for UI serialization).
    double posX{0.0};
    double posY{0.0};

    bool operator==(const ColorNode& o) const {
        return id == o.id && type == o.type && name == o.name &&
               bypassed == o.bypassed && params == o.params &&
               posX == o.posX && posY == o.posY;
    }

    void apply(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
              uint32_t linesize,
              const nlohmann::json& nodeParams = nlohmann::json::object()) const;
};

// A directed edge from one node's output to another's input.
struct ColorEdge {
    std::string fromNodeId;
    std::string toNodeId;

    bool operator==(const ColorEdge& o) const {
        return fromNodeId == o.fromNodeId && toNodeId == o.toNodeId;
    }
};

// A directed acyclic graph of color correction nodes.
class ColorGradeGraph {
public:
    ColorGradeGraph() = default;

    // Node management.
    bool addNode(const ColorNode& node);
    bool removeNode(const std::string& id);
    ColorNode* findNode(const std::string& id);
    const ColorNode* findNode(const std::string& id) const;
    size_t nodeCount() const noexcept { return nodes_.size(); }
    const std::vector<ColorNode>& nodes() const noexcept { return nodes_; }

    // Edge management.
    bool addEdge(const std::string& fromId, const std::string& toId);
    bool removeEdge(const std::string& fromId, const std::string& toId);
    const std::vector<ColorEdge>& edges() const noexcept { return edges_; }

    // Validation.
    bool hasCycle() const;
    // Returns true if the graph has no cycles and all edges reference
    // existing nodes.
    bool validate() const;
    // Returns nodes in topological order (inputs before outputs).
    // Returns empty if the graph has a cycle.
    std::vector<std::string> topologicalOrder() const;
    // Alias for topologicalOrder().
    std::vector<std::string> processingOrder() const { return topologicalOrder(); }

    // Bypass a node (skip during processing).
    bool setBypassed(const std::string& id, bool bypassed);

    // Apply a brightness/contrast/gamma correction described by nodeParams
    // to a frame buffer.
    void apply(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
              uint32_t linesize,
              const nlohmann::json& nodeParams = nlohmann::json::object()) const;

    // Run all (non-bypassed) Correction nodes in topological order, applying
    // their brightness/contrast/gamma adjustments to the frame buffer.
    void applyFrame(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                    uint32_t linesize) const;
    void applyFrame(std::vector<uint8_t>& data, uint32_t w, uint32_t h,
                    uint32_t linesize, const nlohmann::json& nodeParams) const;

    // Serialization.
    nlohmann::json toJson() const;
    static ColorGradeGraph fromJson(const nlohmann::json& j);

private:
    std::vector<ColorNode> nodes_;
    std::vector<ColorEdge> edges_;

    int nodeIndex(const std::string& id) const;
};

void to_json(nlohmann::json& j, const ColorNode& n);
void from_json(const nlohmann::json& j, ColorNode& n);
void to_json(nlohmann::json& j, const ColorEdge& e);
void from_json(const nlohmann::json& j, ColorEdge& e);

} // namespace bl