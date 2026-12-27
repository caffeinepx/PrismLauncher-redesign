// SPDX-License-Identifier: GPL-3.0-only
#include <QCoreApplication>
#include <QTimer>
#include <QtGlobal>
#include <iostream>

#include "ui_bridge/UiCallbacks.h"
#include "ui_gtk/GtkCompat.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/GtkThemeManager.h"

extern "C" GResource* prism_gtk_get_resource(void);

int main(int argc, char* argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication app(argc, argv);
    Q_INIT_RESOURCE(multimc);

    int failures = 0;
    auto expect = [&](bool cond, const char* msg) {
        if (!cond) {
            std::cerr << "[FAIL] " << msg << "\n";
            failures++;
        } else {
            std::cout << "[PASS] " << msg << "\n";
        }
    };

    // 1. Verify embedded GResources (CSS + Solar/Plumpy/MD3/Iconsax packs)
    GResource* res = prism_gtk_get_resource();
    g_resources_register(res);

    const char* cssResources[] = {
        "/org/prismlauncher/PrismLauncher/styles/prism-layout.css",
        "/org/prismlauncher/PrismLauncher/styles/prism-default.css",
    };
    for (const char* path : cssResources) {
        GError* err = nullptr;
        GBytes* bytes = g_resources_lookup_data(path, G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
        bool ok = (bytes != nullptr && g_bytes_get_size(bytes) > 0);
        if (bytes)
            g_bytes_unref(bytes);
        if (err)
            g_error_free(err);
        expect(ok, path);
    }

    const char* packs[] = { "solar", "plumpy", "md3", "iconsax" };
    const char* icons[] = { "reader", "help", "folder", "tune", "download", "plus", "more", "close", "share", "duplicate", "forward", "delete" };
    for (const char* pack : packs) {
        bool allOk = true;
        for (const char* ic : icons) {
            QString p = QStringLiteral("/org/prismlauncher/PrismLauncher/iconpacks/%1/%2.png").arg(pack, ic);
            GError* err = nullptr;
            GBytes* bytes = g_resources_lookup_data(p.toUtf8().constData(), G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
            if (!bytes || g_bytes_get_size(bytes) == 0) {
                allOk = false;
                std::cerr << "[MISS] " << p.toStdString() << "\n";
            }
            if (bytes)
                g_bytes_unref(bytes);
            if (err)
                g_error_free(err);
        }
        std::string msg = std::string("Icon pack embedded cleanly: ") + pack;
        expect(allOk, msg.c_str());
    }

    // 2. Verify GtkIconPackManager rendering (standard icons + cat SVG)
    auto& iconMgr = PrismGtk::GtkIconPackManager::instance();
    expect(iconMgr.availablePacks().size() >= 4, "At least 4 built-in icon packs listed");
    if (GdkTexture* tex = iconMgr.renderTexture(QStringLiteral("folder"), 22, PrismGtk::IconTint::Accent)) {
        expect(gdk_texture_get_width(tex) == 44 && gdk_texture_get_height(tex) == 44,
               "GtkIconPackManager renders 2x HiDPI tinted texture");
        g_object_unref(tex);
    } else {
        expect(false, "GtkIconPackManager renders 2x HiDPI tinted texture");
    }

    if (GdkTexture* catTex = iconMgr.renderTexture(QStringLiteral("cat"), 18, PrismGtk::IconTint::Normal)) {
        expect(gdk_texture_get_width(catTex) > 0 && gdk_texture_get_height(catTex) > 0,
               "GtkIconPackManager renders Prism cat icon texture");
        g_object_unref(catTex);
    } else {
        expect(false, "GtkIconPackManager renders Prism cat icon texture");
    }

    // 3. Verify built-in instance icons render distinct textures (not identical Prism fallback)
    GdkTexture* texDiamond = PrismGtk::textureForInstanceIcon(QStringLiteral("diamond"), 64, 12);
    GdkTexture* texCreeper = PrismGtk::textureForInstanceIcon(QStringLiteral("creeper"), 64, 12);
    expect(texDiamond != nullptr && texCreeper != nullptr, "Built-in instance icons (diamond & creeper) render non-null");
    if (texDiamond && texCreeper) {
        GBytes* b1 = gdk_texture_save_to_png_bytes(texDiamond);
        GBytes* b2 = gdk_texture_save_to_png_bytes(texCreeper);
        bool distinct = (b1 && b2 && !g_bytes_equal(b1, b2));
        expect(distinct, "Built-in instance icons render distinct images (not fallback logo)");
        if (b1)
            g_bytes_unref(b1);
        if (b2)
            g_bytes_unref(b2);
    }
    if (texDiamond)
        g_object_unref(texDiamond);
    if (texCreeper)
        g_object_unref(texCreeper);

    // 4. Verify 3D software skin bust renderer & QR code renderer
    GdkTexture* bust = PrismGtk::renderSkinBustTexture({}, false, 84);
    expect(bust != nullptr && gdk_texture_get_width(bust) == 84 && gdk_texture_get_height(bust) == 84,
           "3D software skin bust texture rendered at 84x84");
    if (bust)
        g_object_unref(bust);

    GdkTexture* qr = PrismGtk::renderQrCodeTexture(QStringLiteral("https://www.microsoft.com/link?otc=ABCD1234"), 196);
    expect(qr != nullptr && gdk_texture_get_width(qr) == 196, "QR code texture rendered at 196x196");
    if (qr)
        g_object_unref(qr);

    // 4. Verify GTK 4.24 backdrop-filter detection
    std::cout << "[INFO] GTK native backdrop-filter supported: "
              << (PrismGtk::GtkThemeManager::supportsNativeBackdropBlur() ? "yes" : "no") << "\n";

    // 5. Verify shared GMainContext + Qt6Core QTimer interoperability
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    bool qtTimerFiredInGlibLoop = false;
    QTimer::singleShot(25, [&]() {
        qtTimerFiredInGlibLoop = true;
        g_main_loop_quit(loop);
    });
    guint safetyTimeout = g_timeout_add(
        1500,
        +[](gpointer ud) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(ud));
            return G_SOURCE_REMOVE;
        },
        loop);

    g_main_loop_run(loop);
    g_source_remove(safetyTimeout);
    g_main_loop_unref(loop);
    expect(qtTimerFiredInGlibLoop, "Qt6Core QTimer fired natively inside GLib GMainLoop");

    return failures == 0 ? 0 : 1;
}
