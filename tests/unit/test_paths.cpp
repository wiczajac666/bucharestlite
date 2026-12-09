#include <bl_core/platform/paths.hpp>

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace {

#ifndef _WIN32

class ScopedEnv {
public:
    ScopedEnv(const char* name, const char* value) : name_(name) {
        const char* old = std::getenv(name_.c_str());
        if (old) {
            old_ = old;
            had_ = true;
        }
        setenv(name_.c_str(), value, 1);
    }

    ~ScopedEnv() {
        if (had_) {
            setenv(name_.c_str(), old_.c_str(), 1);
        } else {
            unsetenv(name_.c_str());
        }
    }

    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    std::string name_;
    std::string old_;
    bool had_ = false;
};

TEST(Paths, AppDirContributesPluginRoot) {
    const ScopedEnv appdir("APPDIR", "/tmp/BucharestLiteAppDir");

    const std::vector<std::string> roots = bl::platform::pluginRootDirectories();
    bool found = false;
    for (const std::string& root : roots) {
        if (root.rfind("/tmp/BucharestLiteAppDir/", 0) == 0) {
            found = true;
            break;
        }
    }
    EXPECT_TRUE(found);
}

TEST(Paths, NoAppDirNoBundledRoot) {
    unsetenv("APPDIR");

    const std::vector<std::string> roots = bl::platform::pluginRootDirectories();
    for (const std::string& root : roots) {
        EXPECT_NE(root.rfind("/tmp/BucharestLiteAppDir/", 0), 0u);
    }
}

#endif // _WIN32

} // namespace
