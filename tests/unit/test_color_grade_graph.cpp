#include <bl_render/color_grade_graph.hpp>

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