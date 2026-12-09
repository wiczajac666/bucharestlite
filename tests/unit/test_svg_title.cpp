#include <bl_timeline/svg_title.hpp>
#include <bl_timeline/title.hpp>

#include <gtest/gtest.h>

#include <fstream>
#include <string>
#include <system_error>

namespace bl {
namespace {

std::string tempPath(const std::string& name) {
    // testing::TempDir() honours TMPDIR / %TEMP%; a hardcoded /tmp/opencode
    // only ever existed on the machine the test was written on.
    return ::testing::TempDir() + name;
}

void writeFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << content;
    out.close();
}

TEST(SvgTitle, LoadReadsFileAndParsesDimensions) {
    const std::string path = tempPath("svg_title_test_1.svg");
    writeFile(path, "<svg width=\"100\" height=\"50\" viewBox=\"0 0 100 50\"><rect/></svg>");

    const SvgTitle svg = loadSvgTitle(path);
    EXPECT_NE(svg.svgContent.find("<svg"), std::string::npos);
    EXPECT_DOUBLE_EQ(svg.width, 100.0);
    EXPECT_DOUBLE_EQ(svg.height, 50.0);
}

TEST(SvgTitle, LoadParsesViewBoxWhenNoDimensions) {
    const std::string path = tempPath("svg_title_test_2.svg");
    writeFile(path, "<svg viewBox=\"0 0 64 32\"></svg>");

    const SvgTitle svg = loadSvgTitle(path);
    EXPECT_DOUBLE_EQ(svg.width, 64.0);
    EXPECT_DOUBLE_EQ(svg.height, 32.0);
}

TEST(SvgTitle, LoadThrowsOnMissingFile) {
    EXPECT_THROW(loadSvgTitle(tempPath("does_not_exist_xyz.svg")),
                 std::exception);
}

TEST(SvgTitle, LoadThrowsOnInvalidContent) {
    const std::string path = tempPath("svg_title_test_3.txt");
    writeFile(path, "not an svg");
    EXPECT_THROW(loadSvgTitle(path), std::exception);
}

TEST(SvgTitle, SvgToTitleSpecIsTextEmptyCentered) {
    SvgTitle svg;
    svg.svgContent = "<svg width=\"10\" height=\"10\"></svg>";
    svg.width = 10;
    svg.height = 10;

    const TitleSpec spec = svgToTitleSpec(svg, 1920.0, 1080.0);
    EXPECT_TRUE(spec.text.empty());
    EXPECT_FALSE(spec.backgroundEnabled);
    EXPECT_DOUBLE_EQ(spec.anchorX, 0.5);
    EXPECT_DOUBLE_EQ(spec.anchorY, 0.5);
}

TEST(SvgTitle, SvgToTitleSpecRecordsPath) {
    SvgTitle svg;
    svg.svgContent = "<svg width=\"10\" height=\"10\"></svg>";
    svg.width = 10;
    svg.height = 10;

    const TitleSpec spec =
        svgToTitleSpec(svg, "/tmp/logo.svg", 1920.0, 1080.0);
    EXPECT_EQ(spec.svgPath, "/tmp/logo.svg");
    EXPECT_TRUE(spec.text.empty());
    EXPECT_TRUE(spec.animation.empty());
}

TEST(TitleSpec, SvgPathFieldRoundTrips) {
    TitleSpec spec;
    spec.svgPath = "/tmp/foo.svg";
    const nlohmann::json j = spec;
    const TitleSpec back = j.get<TitleSpec>();
    EXPECT_EQ(back.svgPath, spec.svgPath);

    TitleSpec a, b;
    a.svgPath = "x";
    b.svgPath = "y";
    EXPECT_NE(a, b);
}

} // namespace
} // namespace bl