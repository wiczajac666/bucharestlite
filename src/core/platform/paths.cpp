#include <bl_core/platform/paths.hpp>

#include <algorithm>
#include <cstdlib>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace bl::platform {

std::string dynamicLibrarySuffix() noexcept {
#if defined(_WIN32)
    return ".dll";
#elif defined(__APPLE__)
    return ".dylib";
#else
    return ".so";
#endif
}

std::string userDataRoot() {
#if defined(_WIN32)
    const char* appdata = std::getenv("APPDATA");
    if (appdata && *appdata) {
        return std::string(appdata) + "\\BucharestLite";
    }
    return "BucharestLite";
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return std::string(home) + "/Library/Application Support/BucharestLite";
    }
    return "BucharestLite";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && *xdg) {
        return std::string(xdg) + "/bucharest-lite";
    }
    const char* home = std::getenv("HOME");
    if (home && *home) {
        return std::string(home) + "/.local/share/bucharest-lite";
    }
    return "bucharest-lite";
#endif
}

std::string executableDirectory() {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return {};
    }
    std::wstring dir(buf, len);
    const std::wstring::size_type slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    dir.erase(slash);
    // Convert to UTF-8 rather than narrowing each wchar_t to a char: the old
    // std::string(dir.begin(), dir.end()) mangled any non-ASCII install path
    // (and MSVC reports the narrowing as C4244, an error under /WX).
    const int size = static_cast<int>(dir.size());
    const int need = WideCharToMultiByte(CP_UTF8, 0, dir.data(), size, nullptr,
                                         0, nullptr, nullptr);
    if (need <= 0) {
        return {};
    }
    std::string out(static_cast<std::string::size_type>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, dir.data(), size, out.data(), need, nullptr,
                        nullptr);
    return out;
#else
    return {};
#endif
}

std::vector<std::string> pluginRootDirectories() {
    std::vector<std::string> roots;
#if defined(_WIN32)
    const std::string exeDir = executableDirectory();
    if (!exeDir.empty()) {
        roots.push_back(exeDir + "\\plugins");
    }
    const char* appdata = std::getenv("APPDATA");
    if (appdata && *appdata) {
        roots.push_back(std::string(appdata) + "\\BucharestLite\\plugins");
    }
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (home && *home) {
        roots.push_back(std::string(home) +
                        "/Library/Application Support/BucharestLite/plugins");
    }
#else
    // Distro-packaged plugins. The path is injected by CMake from the same
    // variable the install() rules use, so it tracks CMAKE_INSTALL_LIBDIR
    // (multiarch triplet on Debian/Ubuntu) and the Flatpak /app prefix. Do
    // not hardcode it: /usr/share is both a Debian policy violation for
    // arch-dependent files and simply wrong under /app.
#ifdef BL_SYSTEM_PLUGIN_DIR
    roots.push_back(BL_SYSTEM_PLUGIN_DIR);
    // AppImages mount their AppDir at a runtime path exported as APPDIR.
    // Mirror the compile-time layout inside the bundle so the codec plugins
    // shipped with the AppImage are discovered.
    const char* appdir = std::getenv("APPDIR");
    if (appdir && *appdir) {
        roots.push_back(std::string(appdir) + BL_SYSTEM_PLUGIN_DIR);
    }
#else
    // Only reachable in a build that bypassed the top-level CMakeLists.txt.
    roots.push_back("/usr/lib/bucharest-lite/plugins");
#endif
    const char* xdg = std::getenv("XDG_DATA_HOME");
    if (xdg && *xdg) {
        roots.push_back(std::string(xdg) + "/bucharest-lite/plugins");
    } else {
        const char* home = std::getenv("HOME");
        if (home && *home) {
            roots.push_back(std::string(home) +
                            "/.local/share/bucharest-lite/plugins");
        }
    }
#endif
    return roots;
}

std::vector<std::string> pluginScanSubdirectories() noexcept {
    return {"video", "audio"};
}

} // namespace bl::platform
