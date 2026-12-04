#include "app/main_window.hpp"

#include <bl_core/logger.hpp>
#include <bl_plugins/frei0r_adapter.hpp>
#include <bl_plugins/openfx_adapter.hpp>

#include <QApplication>

#include <string>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("bl_lite"));
    QApplication::setOrganizationName(QStringLiteral("BucharestLite"));

    // Opt-in third-party effects must be registered before MainWindow builds
    // the Inspector's Add Effect menu. In a default (BL_BUILD_FREE0R=OFF)
    // build these are inline no-ops; a missing plugin directory is harmless.
    bl::loadFrei0rEffects();
    const size_t frei0rCount = bl::frei0rEffectCount();
    if (frei0rCount > 0) {
        BL_LOG_INFO("plugins", "frei0r: registered " +
                                   std::to_string(frei0rCount) + " effect(s)");
    } else {
        BL_LOG_DEBUG("plugins", "frei0r: no effects registered");
    }

    bl::loadOpenFXEffects();
    const size_t openfxCount = bl::openFXEffectCount();
    if (openfxCount > 0) {
        BL_LOG_INFO("plugins", "openfx: registered " +
                                   std::to_string(openfxCount) + " effect(s)");
    } else {
        BL_LOG_DEBUG("plugins", "openfx: no effects registered");
    }

    bl::ui::MainWindow window;
    window.show();
    return app.exec();
}