#include <bl_timeline/title_template.hpp>
#include <bl_timeline/title.hpp>

#include <gtest/gtest.h>

#include <set>
#include <string>

namespace bl {
namespace {

TEST(TitleTemplate, BuiltinsNonEmptyUniqueIds) {
    const std::vector<TitleTemplate>& templates = titleTemplates();
    ASSERT_FALSE(templates.empty());

    std::set<std::string> ids;
    for (const TitleTemplate& tmpl : templates) {
        EXPECT_FALSE(tmpl.id.empty());
        EXPECT_FALSE(tmpl.name.empty());
        EXPECT_FALSE(tmpl.category.empty());
        EXPECT_TRUE(ids.insert(tmpl.id).second)
            << "duplicate template id: " << tmpl.id;

        // Every template must render to a valid, clamped TitleSpec.
        const TitleSpec clamped = clampTitleSpec(tmpl.spec);
        EXPECT_EQ(nlohmann::json(tmpl.spec), nlohmann::json(clamped));
        EXPECT_FALSE(tmpl.spec.text.empty());
        EXPECT_GT(tmpl.spec.fontSizePx, 0.0);
    }
}

TEST(TitleTemplate, FindTitleTemplateResolvesAndMissing) {
    ASSERT_NE(findTitleTemplate("lower_third_classic"), nullptr);
    ASSERT_NE(findTitleTemplate("title_centered"), nullptr);
    ASSERT_NE(findTitleTemplate("scrolling_credits"), nullptr);
    ASSERT_NE(findTitleTemplate("callout_box"), nullptr);
    ASSERT_NE(findTitleTemplate("title_card_simple"), nullptr);
    EXPECT_EQ(findTitleTemplate("does-not-exist"), nullptr);

    const TitleTemplate* tmpl = findTitleTemplate("lower_third_classic");
    ASSERT_NE(tmpl, nullptr);
    EXPECT_EQ(tmpl->id, "lower_third_classic");
}

TEST(TitleTemplate, AnimationRoundTrip) {
    for (TitleAnimation anim : {TitleAnimation::None, TitleAnimation::FadeIn,
                                TitleAnimation::FadeOut, TitleAnimation::SlideLeft,
                                TitleAnimation::SlideRight,
                                TitleAnimation::Typewriter}) {
        const nlohmann::json j = titleAnimationToJson(anim);
        ASSERT_TRUE(j.is_string());
        EXPECT_EQ(titleAnimationFromJson(j), anim);
    }
    // Unknown string maps to None.
    EXPECT_EQ(titleAnimationFromJson(nlohmann::json("nope")),
              TitleAnimation::None);
    EXPECT_EQ(titleAnimationFromJson(nlohmann::json(42)),
              TitleAnimation::None);
}

TEST(TitleTemplate, AnimationStoredInTitleSpecRoundTrips) {
    TitleSpec spec;
    spec.text = "Hi";
    applyTitleAnimation(spec, TitleAnimation::FadeIn);
    EXPECT_EQ(spec.animation, "fade_in");

    const nlohmann::json j = spec;
    const TitleSpec back = j.get<TitleSpec>();
    EXPECT_EQ(back.animation, spec.animation);
    EXPECT_EQ(back, spec);
}

TEST(TitleTemplate, ApplyAnimationHelpers) {
    TitleSpec spec;
    applyAnimation(spec, "slide_right");
    EXPECT_EQ(spec.animation, "slide_right");

    const TitleSpec cspec = spec;
    TitleSpec spec2 = withTitleAnimation(cspec, TitleAnimation::Typewriter);
    EXPECT_EQ(spec2.animation, "typewriter");
    // original unchanged
    EXPECT_EQ(spec.animation, "slide_right");
}

} // namespace
} // namespace bl