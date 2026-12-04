#include <bl_plugins/openfx_adapter.hpp>
#include <bl_render/effect.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#ifndef BL_TEST_OPENFX_DIR
#define BL_TEST_OPENFX_DIR "."
#endif

namespace {

constexpr const char* kFixtureId = "openfx.bl.test.ofx.gain";

struct OpenFXAdapterTest : ::testing::Test {
    void SetUp() override {
        bl::EffectRegistry::instance().clear();
        bl::registerBuiltinEffects();
        bl::loadOpenFXEffectsFromDirectory(BL_TEST_OPENFX_DIR);
    }

    void TearDown() override {
        bl::EffectRegistry::instance().clear();
        bl::registerBuiltinEffects();
    }
};

TEST_F(OpenFXAdapterTest, LoadsFixtureIntoRegistryAndCatalog) {
    ASSERT_GT(bl::openFXEffectCount(), 0u);

    auto& reg = bl::EffectRegistry::instance();
    const std::vector<std::string> catalog = reg.catalog();
    EXPECT_NE(std::find(catalog.begin(), catalog.end(), kFixtureId),
              catalog.end());

    bl::IEffect* effect = reg.find(kFixtureId);
    ASSERT_NE(effect, nullptr);
    EXPECT_EQ(effect->displayName(), "BL OFX Test Gain");

    const std::vector<bl::ParamSpec> specs = effect->paramSpecs();
    ASSERT_EQ(specs.size(), 3u);

    EXPECT_EQ(specs[0].key, "gain");
    EXPECT_EQ(specs[0].label, "Gain");
    EXPECT_DOUBLE_EQ(specs[0].min, 0.0);
    EXPECT_DOUBLE_EQ(specs[0].max, 2.0);
    EXPECT_DOUBLE_EQ(specs[0].def, 0.5);

    EXPECT_EQ(specs[1].key, "offset");
    EXPECT_EQ(specs[1].label, "Offset");
    EXPECT_DOUBLE_EQ(specs[1].min, -128.0);
    EXPECT_DOUBLE_EQ(specs[1].max, 128.0);
    EXPECT_DOUBLE_EQ(specs[1].def, 0.0);

    EXPECT_EQ(specs[2].key, "enabled");
    EXPECT_EQ(specs[2].label, "Enabled");
    EXPECT_DOUBLE_EQ(specs[2].min, 0.0);
    EXPECT_DOUBLE_EQ(specs[2].max, 1.0);
    EXPECT_DOUBLE_EQ(specs[2].def, 1.0);
}

TEST_F(OpenFXAdapterTest, RepeatedLoadIsIdempotent) {
    const size_t firstCount = bl::openFXEffectCount();
    ASSERT_GT(firstCount, 0u);

    bl::loadOpenFXEffectsFromDirectory(BL_TEST_OPENFX_DIR);
    bl::loadOpenFXEffectsFromDirectory(BL_TEST_OPENFX_DIR);

    EXPECT_EQ(bl::openFXEffectCount(), firstCount);
    const std::vector<std::string> catalog =
        bl::EffectRegistry::instance().catalog();
    EXPECT_EQ(std::count(catalog.begin(), catalog.end(), kFixtureId), 1);
}

TEST_F(OpenFXAdapterTest, ProcessesBgraFrameWithNonIdentityParam) {
    bl::IEffect* effect = bl::EffectRegistry::instance().find(kFixtureId);
    ASSERT_NE(effect, nullptr);

    constexpr uint32_t kWidth = 16;
    constexpr uint32_t kHeight = 16;
    constexpr uint32_t kLinesize = kWidth * 4;
    std::vector<uint8_t> base(static_cast<size_t>(kLinesize) * kHeight);
    for (size_t i = 0; i < base.size(); i += 4) {
        base[i + 0] = 20;  // B
        base[i + 1] = 40;  // G
        base[i + 2] = 60;  // R
        base[i + 3] = 255; // A
    }

    // The fixture maps gain 0.5 to factor 1.0 (identity).
    nlohmann::json identity;
    identity["gain"] = 0.5;
    std::vector<uint8_t> unchanged = base;
    effect->apply(unchanged, kWidth, kHeight, kLinesize, identity);
    EXPECT_EQ(unchanged, base);

    // gain 1.0 doubles R/G/B, leaving alpha alone.
    nlohmann::json doubled;
    doubled["gain"] = 1.0;
    std::vector<uint8_t> scaled = base;
    effect->apply(scaled, kWidth, kHeight, kLinesize, doubled);
    EXPECT_EQ(scaled[0], 40);
    EXPECT_EQ(scaled[1], 80);
    EXPECT_EQ(scaled[2], 120);
    EXPECT_EQ(scaled[3], 255);
    const size_t last = scaled.size() - 4;
    EXPECT_EQ(scaled[last + 0], 40);
    EXPECT_EQ(scaled[last + 1], 80);
    EXPECT_EQ(scaled[last + 2], 120);
    EXPECT_EQ(scaled[last + 3], 255);

    // Integer parameter: gain 0.5 is identity, offset adds a flat 10.
    nlohmann::json offset;
    offset["gain"] = 0.5;
    offset["offset"] = 10;
    std::vector<uint8_t> shifted = base;
    effect->apply(shifted, kWidth, kHeight, kLinesize, offset);
    EXPECT_EQ(shifted[0], 30);
    EXPECT_EQ(shifted[1], 50);
    EXPECT_EQ(shifted[2], 70);
    EXPECT_EQ(shifted[3], 255);

    // Boolean parameter: disabled copies the source through untouched.
    nlohmann::json disabled;
    disabled["gain"] = 1.0;
    disabled["offset"] = 0;
    disabled["enabled"] = false;
    std::vector<uint8_t> bypass = base;
    effect->apply(bypass, kWidth, kHeight, kLinesize, disabled);
    EXPECT_EQ(bypass, base);
}

} // namespace
