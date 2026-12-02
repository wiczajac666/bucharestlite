#include <bl_timeline/title_template.hpp>

#include <algorithm>

namespace bl {

const std::vector<TitleTemplate>& titleTemplates() {
    static const std::vector<TitleTemplate> templates = {
        // --- Lower Thirds ---
        {
            "lower_third_classic",
            "Classic Lower Third",
            "Lower Thirds",
            [] {
                TitleSpec s;
                s.text = "Name\nSubtitle";
                s.fontFamily = "Sans";
                s.fontSizePx = 48.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.08;
                s.anchorY = 0.82;
                s.backgroundEnabled = true;
                s.backgroundColor = {0, 0, 0, 160};
                s.paddingPx = 12.0;
                s.outlinePx = 1.0;
                s.outlineColor = {0, 0, 0, 255};
                s.animation = "slide_left";
                return s;
            }()
        },
        {
            "lower_third_minimal",
            "Minimal Lower Third",
            "Lower Thirds",
            [] {
                TitleSpec s;
                s.text = "Title";
                s.fontFamily = "Sans";
                s.fontSizePx = 56.0;
                s.bold = false;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.08;
                s.anchorY = 0.85;
                s.backgroundEnabled = false;
                s.outlinePx = 2.0;
                s.outlineColor = {0, 0, 0, 200};
                return s;
            }()
        },
        {
            "lower_third_box",
            "Boxed Lower Third",
            "Lower Thirds",
            [] {
                TitleSpec s;
                s.text = "Name\nRole";
                s.fontFamily = "Sans";
                s.fontSizePx = 44.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.06;
                s.anchorY = 0.80;
                s.backgroundEnabled = true;
                s.backgroundColor = {20, 20, 20, 220};
                s.paddingPx = 18.0;
                s.outlinePx = 0.0;
                return s;
            }()
        },
        {
            "lower_third_news",
            "News Lower Third",
            "Lower Thirds",
            [] {
                TitleSpec s;
                s.text = "BREAKING NEWS\nHeadline text";
                s.fontFamily = "Sans";
                s.fontSizePx = 40.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.05;
                s.anchorY = 0.88;
                s.backgroundEnabled = true;
                s.backgroundColor = {180, 0, 0, 230};
                s.paddingPx = 14.0;
                s.outlinePx = 1.0;
                s.outlineColor = {0, 0, 0, 255};
                return s;
            }()
        },
        // --- Titles / Headings ---
        {
            "title_centered",
            "Centered Title",
            "Titles",
            [] {
                TitleSpec s;
                s.text = "Title";
                s.fontFamily = "Sans";
                s.fontSizePx = 96.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = false;
                s.outlinePx = 2.0;
                s.outlineColor = {0, 0, 0, 255};
                s.animation = "fade_in";
                return s;
            }()
        },
        {
            "title_with_background",
            "Title with Background",
            "Titles",
            [] {
                TitleSpec s;
                s.text = "Title";
                s.fontFamily = "Sans";
                s.fontSizePx = 80.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = true;
                s.backgroundColor = {20, 20, 20, 200};
                s.paddingPx = 24.0;
                return s;
            }()
        },
        {
            "title_large",
            "Large Title",
            "Titles",
            [] {
                TitleSpec s;
                s.text = "BIG TITLE";
                s.fontFamily = "Sans";
                s.fontSizePx = 140.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.45;
                s.backgroundEnabled = false;
                s.outlinePx = 3.0;
                s.outlineColor = {0, 0, 0, 255};
                return s;
            }()
        },
        {
            "title_subtitle",
            "Title with Subtitle",
            "Titles",
            [] {
                TitleSpec s;
                s.text = "Main Title\nSubtitle line";
                s.fontFamily = "Sans";
                s.fontSizePx = 72.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = false;
                s.outlinePx = 2.0;
                s.outlineColor = {0, 0, 0, 255};
                s.lineSpacing = 1.4;
                return s;
            }()
        },
        // --- Scrolling Credits ---
        {
            "scrolling_credits",
            "Scrolling Credits",
            "Credits",
            [] {
                TitleSpec s;
                s.text = "Directed by\n\nProduced by\n\nWritten by\n\nMusic by";
                s.fontFamily = "Sans";
                s.fontSizePx = 48.0;
                s.bold = false;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.9;
                s.backgroundEnabled = false;
                s.lineSpacing = 1.5;
                return s;
            }()
        },
        {
            "end_credits",
            "End Credits",
            "Credits",
            [] {
                TitleSpec s;
                s.text = "Cast\n\nCrew\n\nSpecial Thanks";
                s.fontFamily = "Sans";
                s.fontSizePx = 40.0;
                s.bold = false;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.95;
                s.backgroundEnabled = false;
                s.lineSpacing = 1.6;
                return s;
            }()
        },
        {
            "rolling_credits",
            "Rolling Credits",
            "Credits",
            [] {
                TitleSpec s;
                s.text = "A Film By\n\nDirector Name\n\nProducer Name";
                s.fontFamily = "Serif";
                s.fontSizePx = 52.0;
                s.bold = false;
                s.italic = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 1.0;
                s.backgroundEnabled = false;
                s.lineSpacing = 1.8;
                return s;
            }()
        },
        // --- Callouts ---
        {
            "callout_box",
            "Callout Box",
            "Callouts",
            [] {
                TitleSpec s;
                s.text = "Note";
                s.fontFamily = "Sans";
                s.fontSizePx = 36.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.3;
                s.backgroundEnabled = true;
                s.backgroundColor = {40, 100, 200, 200};
                s.paddingPx = 16.0;
                s.outlinePx = 1.0;
                s.outlineColor = {255, 255, 255, 255};
                return s;
            }()
        },
        {
            "callout_pill",
            "Callout Pill",
            "Callouts",
            [] {
                TitleSpec s;
                s.text = "Info";
                s.fontFamily = "Sans";
                s.fontSizePx = 32.0;
                s.bold = true;
                s.textColor = {0, 0, 0, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.2;
                s.backgroundEnabled = true;
                s.backgroundColor = {255, 220, 0, 230};
                s.paddingPx = 20.0;
                s.outlinePx = 0.0;
                return s;
            }()
        },
        {
            "callout_arrow",
            "Callout Arrow",
            "Callouts",
            [] {
                TitleSpec s;
                s.text = "Look here";
                s.fontFamily = "Sans";
                s.fontSizePx = 34.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.25;
                s.anchorY = 0.4;
                s.backgroundEnabled = true;
                s.backgroundColor = {0, 0, 0, 180};
                s.paddingPx = 12.0;
                s.outlinePx = 1.0;
                s.outlineColor = {255, 255, 255, 255};
                return s;
            }()
        },
        // --- Title Cards ---
        {
            "title_card_simple",
            "Simple Title Card",
            "Title Cards",
            [] {
                TitleSpec s;
                s.text = "Title Card";
                s.fontFamily = "Sans";
                s.fontSizePx = 100.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = true;
                s.backgroundColor = {0, 0, 0, 255};
                s.paddingPx = 40.0;
                s.animation = "fade_in";
                return s;
            }()
        },
        {
            "title_card_cinematic",
            "Cinematic Title Card",
            "Title Cards",
            [] {
                TitleSpec s;
                s.text = "A FILM";
                s.fontFamily = "Serif";
                s.fontSizePx = 120.0;
                s.bold = false;
                s.italic = true;
                s.textColor = {255, 215, 0, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = false;
                s.outlinePx = 1.0;
                s.outlineColor = {0, 0, 0, 255};
                s.animation = "fade_in";
                return s;
            }()
        },
        {
            "chapter_card",
            "Chapter Card",
            "Title Cards",
            [] {
                TitleSpec s;
                s.text = "Chapter 1\nThe Beginning";
                s.fontFamily = "Sans";
                s.fontSizePx = 64.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = true;
                s.backgroundColor = {10, 10, 30, 230};
                s.paddingPx = 32.0;
                s.lineSpacing = 1.5;
                return s;
            }()
        },
        {
            "intro_card",
            "Intro Card",
            "Title Cards",
            [] {
                TitleSpec s;
                s.text = "Welcome";
                s.fontFamily = "Sans";
                s.fontSizePx = 110.0;
                s.bold = true;
                s.textColor = {0, 0, 0, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = true;
                s.backgroundColor = {255, 255, 255, 255};
                s.paddingPx = 30.0;
                s.animation = "typewriter";
                return s;
            }()
        },
        // --- Aliases / shorthand ids ---
        {
            "lower_third",
            "Lower Third",
            "Lower Thirds",
            [] {
                TitleSpec s;
                s.text = "Name\nSubtitle";
                s.fontFamily = "Sans";
                s.fontSizePx = 48.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Left;
                s.anchorX = 0.08;
                s.anchorY = 0.82;
                s.backgroundEnabled = true;
                s.backgroundColor = {0, 0, 0, 160};
                s.paddingPx = 12.0;
                s.outlinePx = 1.0;
                s.outlineColor = {0, 0, 0, 255};
                return s;
            }()
        },
        {
            "callout",
            "Callout",
            "Callouts",
            [] {
                TitleSpec s;
                s.text = "Note";
                s.fontFamily = "Sans";
                s.fontSizePx = 36.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.3;
                s.backgroundEnabled = true;
                s.backgroundColor = {40, 100, 200, 200};
                s.paddingPx = 16.0;
                s.outlinePx = 1.0;
                s.outlineColor = {255, 255, 255, 255};
                return s;
            }()
        },
        {
            "title_card",
            "Title Card",
            "Title Cards",
            [] {
                TitleSpec s;
                s.text = "Title Card";
                s.fontFamily = "Sans";
                s.fontSizePx = 100.0;
                s.bold = true;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.5;
                s.backgroundEnabled = true;
                s.backgroundColor = {0, 0, 0, 255};
                s.paddingPx = 40.0;
                return s;
            }()
        },
        {
            "credits",
            "Credits",
            "Credits",
            [] {
                TitleSpec s;
                s.text = "Directed by\n\nProduced by\n\nWritten by\n\nMusic by";
                s.fontFamily = "Sans";
                s.fontSizePx = 48.0;
                s.bold = false;
                s.textColor = {255, 255, 255, 255};
                s.align = TitleAlign::Center;
                s.anchorX = 0.5;
                s.anchorY = 0.9;
                s.backgroundEnabled = false;
                s.lineSpacing = 1.5;
                return s;
            }()
        },
    };
    return templates;
}

const TitleTemplate* findTitleTemplate(const std::string& id) {
    for (const auto& t : titleTemplates()) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

nlohmann::json titleAnimationToJson(TitleAnimation anim) {
    switch (anim) {
        case TitleAnimation::FadeIn: return "fade_in";
        case TitleAnimation::FadeOut: return "fade_out";
        case TitleAnimation::SlideLeft: return "slide_left";
        case TitleAnimation::SlideRight: return "slide_right";
        case TitleAnimation::Typewriter: return "typewriter";
        default: return "none";
    }
}

TitleAnimation titleAnimationFromJson(const nlohmann::json& j) {
    if (!j.is_string()) return TitleAnimation::None;
    const std::string s = j.get<std::string>();
    if (s == "fade_in") return TitleAnimation::FadeIn;
    if (s == "fade_out") return TitleAnimation::FadeOut;
    if (s == "slide_left") return TitleAnimation::SlideLeft;
    if (s == "slide_right") return TitleAnimation::SlideRight;
    if (s == "typewriter") return TitleAnimation::Typewriter;
    return TitleAnimation::None;
}

} // namespace bl