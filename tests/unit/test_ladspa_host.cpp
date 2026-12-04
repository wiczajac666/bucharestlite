#include <bl_audio/audio_effect_chain.hpp>
#include <bl_audio/ladspa_host.hpp>
#include <bl_timeline/clip.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#ifndef BL_TEST_LADSPA_DIR
#define BL_TEST_LADSPA_DIR "."
#endif

namespace {

constexpr const char* kStereoId = "ladspa.91001";
constexpr const char* kMonoId = "ladspa.91002";

bl::EffectInstance makeEffect(const char* id, double gain, bool enabled = true) {
    bl::EffectInstance fx;
    fx.effectId = id;
    fx.enabled = enabled;
    fx.params["port_4"] = gain; // stereo fixture: gain is port 4
    return fx;
}

bl::EffectInstance makeMonoEffect(const char* id, double gain) {
    bl::EffectInstance fx;
    fx.effectId = id;
    fx.enabled = true;
    fx.params["port_2"] = gain; // mono fixture: gain is port 2
    return fx;
}

struct LadspaHostTest : ::testing::Test {
    void SetUp() override {
        bl::loadLadspaEffectsFromDirectory(BL_TEST_LADSPA_DIR);
    }
};

TEST_F(LadspaHostTest, LoadsFixtureIntoCatalog) {
    EXPECT_GE(bl::ladspaEffectCount(), 2u);

    const bl::LadspaPluginInfo* stereo = bl::findLadspaPlugin(kStereoId);
    ASSERT_NE(stereo, nullptr);
    EXPECT_EQ(stereo->label, "Bucharest Lite Stereo Gain");
    EXPECT_EQ(stereo->maker, "Bucharest Lite test suite");
    EXPECT_EQ(stereo->uniqueId, 91001u);
    EXPECT_EQ(stereo->audioIn, 2u);
    EXPECT_EQ(stereo->audioOut, 2u);
    ASSERT_EQ(stereo->controls.size(), 1u);
    EXPECT_EQ(stereo->controls[0].port, 4u);
    EXPECT_EQ(stereo->controls[0].label, "Gain");
    EXPECT_DOUBLE_EQ(stereo->controls[0].min, 0.0);
    EXPECT_DOUBLE_EQ(stereo->controls[0].max, 2.0);
    EXPECT_DOUBLE_EQ(stereo->controls[0].def, 1.0);

    const bl::LadspaPluginInfo* mono = bl::findLadspaPlugin(kMonoId);
    ASSERT_NE(mono, nullptr);
    EXPECT_EQ(mono->audioIn, 1u);
    EXPECT_EQ(mono->audioOut, 1u);
    ASSERT_EQ(mono->controls.size(), 1u);
    EXPECT_EQ(mono->controls[0].port, 2u);
}

TEST_F(LadspaHostTest, RepeatedLoadIsIdempotent) {
    const size_t firstCount = bl::ladspaEffectCount();
    ASSERT_GE(firstCount, 2u);

    bl::loadLadspaEffectsFromDirectory(BL_TEST_LADSPA_DIR);
    bl::loadLadspaEffectsFromDirectory(BL_TEST_LADSPA_DIR);

    EXPECT_EQ(bl::ladspaEffectCount(), firstCount);
    size_t matches = 0;
    for (const bl::LadspaPluginInfo& info : bl::ladspaCatalog()) {
        if (info.id == kStereoId) ++matches;
    }
    EXPECT_EQ(matches, 1u);
}

TEST_F(LadspaHostTest, StereoChainAppliesGainInPlace) {
    bl::AudioEffectChain chain(48000, 2);
    std::vector<bl::EffectInstance> effects = {makeEffect(kStereoId, 2.0)};

    float left[4] = {0.25f, 0.5f, -0.25f, 0.0f};
    float right[4] = {1.0f, -1.0f, 0.5f, 0.125f};
    chain.process(left, right, 4, effects);

    EXPECT_FLOAT_EQ(left[0], 0.5f);
    EXPECT_FLOAT_EQ(left[1], 1.0f);
    EXPECT_FLOAT_EQ(left[2], -0.5f);
    EXPECT_FLOAT_EQ(left[3], 0.0f);
    EXPECT_FLOAT_EQ(right[0], 2.0f);
    EXPECT_FLOAT_EQ(right[1], -2.0f);
    EXPECT_FLOAT_EQ(right[2], 1.0f);
    EXPECT_FLOAT_EQ(right[3], 0.25f);
}

TEST_F(LadspaHostTest, DefaultControlLeavesSignalUnchanged) {
    bl::AudioEffectChain chain(48000, 2);
    std::vector<bl::EffectInstance> effects;
    bl::EffectInstance fx;
    fx.effectId = kStereoId;
    effects.push_back(fx); // no params: LADSPA default (1.0) applies

    float left[3] = {0.1f, -0.2f, 0.3f};
    float right[3] = {0.4f, -0.5f, 0.6f};
    chain.process(left, right, 3, effects);

    EXPECT_FLOAT_EQ(left[0], 0.1f);
    EXPECT_FLOAT_EQ(left[1], -0.2f);
    EXPECT_FLOAT_EQ(left[2], 0.3f);
    EXPECT_FLOAT_EQ(right[0], 0.4f);
    EXPECT_FLOAT_EQ(right[1], -0.5f);
    EXPECT_FLOAT_EQ(right[2], 0.6f);
}

TEST_F(LadspaHostTest, MonoPluginRunsOncePerHostChannel) {
    bl::AudioEffectChain chain(48000, 2);
    std::vector<bl::EffectInstance> effects = {makeMonoEffect(kMonoId, 2.0)};

    float left[3] = {1.0f, 0.5f, -0.5f};
    float right[3] = {0.0f, -0.25f, 0.75f};
    chain.process(left, right, 3, effects);

    // Each channel goes through its own mono instance.
    EXPECT_FLOAT_EQ(left[0], 2.0f);
    EXPECT_FLOAT_EQ(left[1], 1.0f);
    EXPECT_FLOAT_EQ(left[2], -1.0f);
    EXPECT_FLOAT_EQ(right[0], 0.0f);
    EXPECT_FLOAT_EQ(right[1], -0.5f);
    EXPECT_FLOAT_EQ(right[2], 1.5f);
}

TEST_F(LadspaHostTest, DisabledEffectIsBypassed) {
    bl::AudioEffectChain chain(48000, 2);
    std::vector<bl::EffectInstance> effects = {
        makeEffect(kStereoId, 2.0, false)};

    float left[2] = {0.5f, 0.25f};
    float right[2] = {-0.5f, 0.125f};
    chain.process(left, right, 2, effects);

    EXPECT_FLOAT_EQ(left[0], 0.5f);
    EXPECT_FLOAT_EQ(left[1], 0.25f);
    EXPECT_FLOAT_EQ(right[0], -0.5f);
    EXPECT_FLOAT_EQ(right[1], 0.125f);
}

TEST_F(LadspaHostTest, ResetAndUnknownIdsAreSafe) {
    bl::AudioEffectChain chain(48000, 2);
    std::vector<bl::EffectInstance> effects = {makeEffect(kStereoId, 1.5)};
    chain.sync(effects);
    chain.reset();

    std::vector<bl::EffectInstance> unknown;
    bl::EffectInstance missing;
    missing.effectId = "ladspa.999999";
    unknown.push_back(missing);

    float left[2] = {1.0f, 1.0f};
    float right[2] = {1.0f, 1.0f};
    chain.process(left, right, 2, unknown);
    EXPECT_FLOAT_EQ(left[0], 1.0f);
    EXPECT_FLOAT_EQ(right[1], 1.0f);
}

} // namespace
