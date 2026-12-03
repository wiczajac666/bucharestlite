#include <bl_plugins/frei0r_adapter.hpp>
#include <bl_render/effect.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#ifndef BL_TEST_FREI0R_DIR
#define BL_TEST_FREI0R_DIR "."
#endif

namespace {

constexpr const char* kFixtureId = "frei0r.bl.test.tint";

struct Frei0rAdapterTest : ::testing::Test {
    void SetUp() override {
        bl::EffectRegistry::instance().clear();
        bl::registerBuiltinEffects();
        bl::loadFrei0rEffectsFromDirectory(BL_TEST_FREI0R_DIR);
    }

    void TearDown() override {
        bl::EffectRegistry::instance().clear();
        bl::registerBuiltinEffects();
    }
};

TEST_F(Frei0rAdapterTest, LoadsFixtureIntoRegistryAndCatalog) {
    EXPECT_GT(bl::frei0rEffectCount(), 0u);

    auto& reg = bl::EffectRegistry::instance();
    const std::vector<std::string> catalog = reg.catalog();
    EXPECT_NE(std::find(catalog.begin(), catalog.end(), kFixtureId),
              catalog.end());

    bl::IEffect* effect = reg.find(kFixtureId);
    ASSERT_NE(effect, nullptr);
    EXPECT_EQ(effect->displayName(), "bl.test.tint");

    const std::vector<bl::ParamSpec> specs = effect->paramSpecs();
    ASSERT_EQ(specs.size(), 1u);
    EXPECT_EQ(specs[0].key, "param_0");
    EXPECT_EQ(specs[0].label, "Gain");
    EXPECT_DOUBLE_EQ(specs[0].min, 0.0);
    EXPECT_DOUBLE_EQ(specs[0].max, 1.0);
    EXPECT_DOUBLE_EQ(specs[0].def, 0.5);
}

TEST_F(Frei0rAdapterTest, RepeatedLoadIsIdempotent) {
    const size_t firstCount = bl::frei0rEffectCount();
    ASSERT_GT(firstCount, 0u);

    bl::loadFrei0rEffectsFromDirectory(BL_TEST_FREI0R_DIR);
    bl::loadFrei0rEffectsFromDirectory(BL_TEST_FREI0R_DIR);

    EXPECT_EQ(bl::frei0rEffectCount(), firstCount);
    const std::vector<std::string> catalog =
        bl::EffectRegistry::instance().catalog();
    EXPECT_EQ(std::count(catalog.begin(), catalog.end(), kFixtureId), 1);
}

TEST_F(Frei0rAdapterTest, ProcessesBgraFrameWithNonIdentityParam) {
    bl::IEffect* effect = bl::EffectRegistry::instance().find(kFixtureId);
    ASSERT_NE(effect, nullptr);

    constexpr uint32_t kWidth = 16;
    constexpr uint32_t kHeight = 16;
    constexpr uint32_t kLinesize = kWidth * 4;
    std::vector<uint8_t> frame(static_cast<size_t>(kLinesize) * kHeight);
    for (size_t i = 0; i < frame.size(); i += 4) {
        frame[i + 0] = 20;  // B
        frame[i + 1] = 40;  // G
        frame[i + 2] = 60;  // R
        frame[i + 3] = 255; // A
    }

    // The fixture's default gain (0.5) is identity; 1.0 doubles the channels.
    nlohmann::json identity;
    identity["param_0"] = 0.5;
    std::vector<uint8_t> unchanged = frame;
    effect->apply(unchanged, kWidth, kHeight, kLinesize, identity);
    EXPECT_EQ(unchanged, frame);

    nlohmann::json params;
    params["param_0"] = 1.0;
    effect->apply(frame, kWidth, kHeight, kLinesize, params);

    EXPECT_EQ(frame[0], 40);
    EXPECT_EQ(frame[1], 80);
    EXPECT_EQ(frame[2], 120);
    EXPECT_EQ(frame[3], 255);
    const size_t last = frame.size() - 4;
    EXPECT_EQ(frame[last + 0], 40);
    EXPECT_EQ(frame[last + 1], 80);
    EXPECT_EQ(frame[last + 2], 120);
    EXPECT_EQ(frame[last + 3], 255);
}

} // namespace
