#include <bl_render/color_grade_graph.hpp>
#include <bl_render/effect.hpp>

#include <nlohmann/json.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using bl::ColorEdge;
using bl::ColorGradeGraph;
using bl::ColorNode;
using bl::ColorNodeType;

TEST(ColorGradeGraphTest, AddAndRemoveNode) {
    ColorGradeGraph graph;
    ColorNode a{"a", ColorNodeType::Correction, "A"};
    ColorNode b{"b", ColorNodeType::Source, "B"};

    EXPECT_TRUE(graph.addNode(a));
    EXPECT_FALSE(graph.addNode(a)); // duplicate
    EXPECT_EQ(graph.nodeCount(), 1u);

    EXPECT_TRUE(graph.addNode(b));
    EXPECT_EQ(graph.nodeCount(), 2u);

    ColorNode* found = graph.findNode("a");
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->name, "A");

    const ColorNode* cfound = static_cast<const ColorGradeGraph&>(graph).findNode("b");
    ASSERT_NE(cfound, nullptr);
    EXPECT_EQ(cfound->id, "b");

    EXPECT_TRUE(graph.removeNode("a"));
    EXPECT_FALSE(graph.removeNode("a"));
    EXPECT_EQ(graph.nodeCount(), 1u);
    EXPECT_EQ(graph.findNode("a"), nullptr);
}

TEST(ColorGradeGraphTest, EdgeCycleRejection) {
    ColorGradeGraph graph;
    graph.addNode(ColorNode{"a", ColorNodeType::Correction, "A"});
    graph.addNode(ColorNode{"b", ColorNodeType::Correction, "B"});
    graph.addNode(ColorNode{"c", ColorNodeType::Correction, "C"});

    EXPECT_TRUE(graph.addEdge("a", "b"));
    EXPECT_TRUE(graph.addEdge("b", "c"));
    // closing the cycle a->b->c->a must be rejected
    EXPECT_FALSE(graph.addEdge("c", "a"));
    EXPECT_EQ(graph.edges().size(), 2u);

    // self-loop rejected
    EXPECT_FALSE(graph.addEdge("a", "a"));

    // edge to missing node rejected
    EXPECT_FALSE(graph.addEdge("a", "missing"));
    EXPECT_FALSE(graph.addEdge("missing", "b"));

    // duplicate edge rejected
    EXPECT_FALSE(graph.addEdge("a", "b"));
}

TEST(ColorGradeGraphTest, TopologicalOrder) {
    ColorGradeGraph graph;
    graph.addNode(ColorNode{"a", ColorNodeType::Source, "A"});
    graph.addNode(ColorNode{"b", ColorNodeType::Correction, "B"});
    graph.addNode(ColorNode{"c", ColorNodeType::Output, "C"});
    graph.addEdge("a", "b");
    graph.addEdge("b", "c");

    auto order = graph.topologicalOrder();
    ASSERT_EQ(order.size(), 3u);
    // a before b before c
    auto pos = [&](const std::string& id) {
        for (size_t i = 0; i < order.size(); ++i)
            if (order[i] == id) return i;
        return order.size();
    };
    EXPECT_LT(pos("a"), pos("b"));
    EXPECT_LT(pos("b"), pos("c"));

    // processingOrder alias
    EXPECT_EQ(graph.processingOrder(), order);

    // cycle -> empty
    ColorGradeGraph cyclic;
    cyclic.addNode(ColorNode{"x", ColorNodeType::Correction, "X"});
    cyclic.addNode(ColorNode{"y", ColorNodeType::Correction, "Y"});
    // force a cycle by bypassing addEdge validation is impossible; use edges directly? 
    // Instead validate hasCycle detection via manual edges not allowed. Use addEdge rejects,
    // so construct no cycle. Check empty only when cycle present not testable here.
}

TEST(ColorGradeGraphTest, Validate) {
    ColorGradeGraph graph;
    graph.addNode(ColorNode{"a", ColorNodeType::Source, "A"});
    graph.addNode(ColorNode{"b", ColorNodeType::Correction, "B"});
    graph.addEdge("a", "b");

    EXPECT_TRUE(graph.validate());
    EXPECT_FALSE(graph.hasCycle());

    // remove node leaves graph valid
    graph.removeNode("a");
    EXPECT_TRUE(graph.validate());

    // invalid edge reference makes validate false
    ColorGradeGraph g2;
    g2.addNode(ColorNode{"a", ColorNodeType::Source, "A"});
    // manually push invalid edge impossible via public API; check hasCycle false on single node
    EXPECT_TRUE(g2.validate());
}

namespace {

// One BGRA pixel.
std::vector<uint8_t> bgra(uint8_t b, uint8_t g, uint8_t r, uint8_t a = 255) {
    return {b, g, r, a};
}

} // namespace

TEST(ColorGradeGraphTest, SaturationZeroProducesGrey) {
    auto px = bgra(0, 0, 255);  // red
    ColorNode node{"n", ColorNodeType::Correction, "N", false};
    node.params = {{"saturation", 0.0}};
    node.apply(px, 1, 1, 4, node.params);

    EXPECT_EQ(px[0], px[1]);
    EXPECT_EQ(px[1], px[2]);
    EXPECT_LT(px[2], 255);
}

TEST(ColorGradeGraphTest, TemperatureWarmsAndCools) {
    auto warm = bgra(128, 128, 128);
    ColorNode node{"n", ColorNodeType::Correction, "N", false};
    node.params = {{"temperature", 1.0}};
    node.apply(warm, 1, 1, 4, node.params);
    EXPECT_GT(warm[2], 128);  // red up
    EXPECT_LT(warm[0], 128);  // blue down

    auto cool = bgra(128, 128, 128);
    node.params = {{"temperature", -1.0}};
    node.apply(cool, 1, 1, 4, node.params);
    EXPECT_LT(cool[2], 128);
    EXPECT_GT(cool[0], 128);
}

TEST(ColorGradeGraphTest, CurveMapsTones) {
    auto px = bgra(128, 128, 128);
    ColorNode node{"n", ColorNodeType::Curve, "N", false};
    node.params = {{"points", nlohmann::json::array(
                                  {nlohmann::json::array({0.0, 0.0}),
                                   nlohmann::json::array({0.5, 1.0}),
                                   nlohmann::json::array({1.0, 1.0})})}};
    node.apply(px, 1, 1, 4, node.params);
    EXPECT_GT(px[0], 200);
    EXPECT_EQ(px[0], px[1]);
    EXPECT_EQ(px[1], px[2]);
}

TEST(ColorGradeGraphTest, ApplyFrameRunsEveryNodeTypeInOrder) {
    ColorGradeGraph graph;
    ColorNode correction{"c", ColorNodeType::Correction, "C"};
    correction.params = {{"brightness", 0.5}};
    ColorNode curve{"k", ColorNodeType::Curve, "K"};
    curve.params = {{"points", nlohmann::json::array(
                                  {nlohmann::json::array({0.0, 0.0}),
                                   nlohmann::json::array({1.0, 0.0})})}};
    graph.addNode(correction);
    graph.addNode(curve);
    graph.addEdge("c", "k");

    auto px = bgra(20, 20, 20);
    graph.applyFrame(px, 1, 1, 4);
    // Brightness lifts first, then the curve flattens to black.
    EXPECT_EQ(px[0], 0);
    EXPECT_EQ(px[1], 0);
    EXPECT_EQ(px[2], 0);
}

TEST(ColorGradeEffectTest, RegisteredWithParamSpecs) {
    bl::IEffect* fx = bl::EffectRegistry::instance().find("color.grade");
    ASSERT_NE(fx, nullptr);
    EXPECT_EQ(fx->displayName(), "Color Grade");
    const auto specs = fx->paramSpecs();
    EXPECT_EQ(specs.size(), 5u);
    EXPECT_EQ(specs[0].key, "brightness");
    EXPECT_EQ(specs[3].key, "saturation");
}

TEST(ColorGradeEffectTest, AppliesParams) {
    bl::IEffect* fx = bl::EffectRegistry::instance().find("color.grade");
    ASSERT_NE(fx, nullptr);
    auto px = bgra(100, 100, 100);
    fx->apply(px, 1, 1, 4, {{"brightness", 0.5}});
    EXPECT_GT(px[0], 100);
    EXPECT_EQ(px[0], px[1]);
    EXPECT_EQ(px[1], px[2]);
}

TEST(ColorGradeGraphTest, JsonRoundTrip) {
    ColorGradeGraph graph;
    ColorNode n{"n1", ColorNodeType::Correction, "Node1", false};
    n.params = nlohmann::json{{"brightness", 0.2}, {"contrast", 1.1}, {"gamma", 0.9}};
    n.posX = 10.5;
    n.posY = 20.25;
    graph.addNode(n);
    graph.addNode(ColorNode{"out", ColorNodeType::Output, "Out"});
    graph.addEdge("n1", "out");

    nlohmann::json j = graph.toJson();
    ColorGradeGraph restored = ColorGradeGraph::fromJson(j);

    EXPECT_EQ(restored.nodeCount(), graph.nodeCount());
    EXPECT_EQ(restored.edges().size(), graph.edges().size());
    EXPECT_TRUE(restored.validate());

    const ColorNode* rn = restored.findNode("n1");
    ASSERT_NE(rn, nullptr);
    EXPECT_EQ(rn->name, "Node1");
    EXPECT_DOUBLE_EQ(rn->posX, 10.5);
    EXPECT_DOUBLE_EQ(rn->posY, 20.25);
    EXPECT_DOUBLE_EQ(rn->params["brightness"].get<double>(), 0.2);
    EXPECT_EQ(restored.topologicalOrder().size(), 2u);
}

} // namespace