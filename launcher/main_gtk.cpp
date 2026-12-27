// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QFileInfo>
#include <QPixmapCache>
#include <QtGlobal>
#include <limits.h>
#include <unistd.h>

#include "Application.h"
#include "ui_gtk/GtkLauncherApp.h"

namespace {
void configureHeadlessQtEnvironment()
{
    // Keep Qt strictly headless/offscreen while sharing GLib's GMainContext natively.
    // GTK4/Libadwaita exclusively owns Wayland/X11 surfaces, CSD, blur, and portals.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("QT_STYLE_OVERRIDE");

    if (qEnvironmentVariableIsEmpty("QT_PLUGIN_PATH")) {
        char exeBuf[PATH_MAX] = {};
        ssize_t len = ::readlink("/proc/self/exe", exeBuf, sizeof(exeBuf) - 1);
        if (len > 0) {
            exeBuf[len] = '\0';
            QDir binDir = QFileInfo(QString::fromUtf8(exeBuf)).dir();
            QString siblingPlugins = QDir::cleanPath(binDir.filePath(QStringLiteral("../plugins")));
            if (QDir(siblingPlugins).exists()) {
                qputenv("QT_PLUGIN_PATH", siblingPlugins.toUtf8());
            }
        }
    }
}
}  // namespace

int main(int argc, char* argv[])
{
    configureHeadlessQtEnvironment();

    QPixmapCache::setCacheLimit(1024 * 20);

    // Register GTK4/Libadwaita UI callbacks BEFORE Application initializes
    PrismGtk::GtkLauncherApp gtkApp;

    Application app(argc, argv);
    switch (app.status()) {
        case Application::StartingUp:
        case Application::Initialized: {
            Q_INIT_RESOURCE(multimc);
            Q_INIT_RESOURCE(backgrounds);
            Q_INIT_RESOURCE(documents);
            Q_INIT_RESOURCE(prismlauncher);

            Q_INIT_RESOURCE(pe_dark);
            Q_INIT_RESOURCE(pe_light);
            Q_INIT_RESOURCE(pe_blue);
            Q_INIT_RESOURCE(pe_colored);
            Q_INIT_RESOURCE(breeze_dark);
            Q_INIT_RESOURCE(breeze_light);
            Q_INIT_RESOURCE(flat);
            Q_INIT_RESOURCE(flat_white);

            Q_INIT_RESOURCE(shaders);

            // Run unified GLib/GTK4 + Qt6Core event loop
            return gtkApp.run(argc, argv);
        }
        case Application::Failed:
            return 1;
        case Application::Succeeded:
            return 0;
        default:
            return -1;
    }
}
