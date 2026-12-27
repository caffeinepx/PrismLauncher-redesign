// SPDX-License-Identifier: GPL-3.0-only
#include "GtkIconPackManager.h"

#include "Application.h"
#include "FileSystem.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/GtkThemeManager.h"

#include <QDir>
#include <QFile>
#include <QIcon>
#include <QPainter>
#include <QTextStream>
#include <algorithm>
#include <cstring>

namespace PrismGtk {

GtkIconPackManager& GtkIconPackManager::instance()
{
    static GtkIconPackManager mgr;
    return mgr;
}

QString GtkIconPackManager::userIconPacksDir() const
{
    if (APPLICATION_DYN) {
        return FS::PathCombine(APPLICATION->dataRoot(), QStringLiteral("iconpacks"));
    }
    return QStringLiteral("iconpacks");
}

void GtkIconPackManager::ensureUserIconPacksDirWithReadme() const
{
    const QString dir = userIconPacksDir();
    FS::ensureFolderPathExists(dir);
    const QString readmePath = FS::PathCombine(dir, QStringLiteral("README.txt"));
    if (!QFile::exists(readmePath)) {
        QFile f(readmePath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "Custom Icon Packs for Prism Launcher (GTK4)\n"
               << "===========================================\n\n"
               << "Built-in icon packs (Solar, Plumpy, MD3, Iconsax) follow the zen-material\n"
               << "white-alpha PNG format (https://icon-sets.iconify.design/ and Icons8).\n\n"
               << "To add a custom icon pack:\n"
               << "1. Create a subfolder here (for example: my-pack/).\n"
               << "2. Place white-on-transparent PNG icons (48x48 or 64x64) inside that subfolder.\n"
               << "   Any missing icon falls back to the built-in Solar pack automatically.\n"
               << "3. Return to Settings -> Appearance -> Icon Pack and click Refresh.\n\n"
               << "Common icon filenames:\n"
               << "  reader.png, help.png, folder.png, tune.png, settings.png, download.png,\n"
               << "  cat.png, plus.png, more.png, close.png, share.png, duplicate.png,\n"
               << "  forward.png, delete.png, chevron-down.png, chevron-right.png, search.png,\n"
               << "  user.png, palette.png, terminal.png, extensions.png, globe.png, reload.png\n";
        }
    }
}

QList<IconPackInfo> GtkIconPackManager::availablePacks() const
{
    QList<IconPackInfo> packs = {
        { QStringLiteral("solar"), QStringLiteral("Solar"), true, {} },
        { QStringLiteral("plumpy"), QStringLiteral("Plumpy"), true, {} },
        { QStringLiteral("md3"), QStringLiteral("MD3 (Material Rounded)"), true, {} },
        { QStringLiteral("iconsax"), QStringLiteral("Iconsax"), true, {} },
    };

    QDir userDir(userIconPacksDir());
    if (userDir.exists()) {
        for (const QString& sub : userDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QDir subDir(userDir.filePath(sub));
            if (!subDir.entryList({ QStringLiteral("*.png") }, QDir::Files).isEmpty()) {
                QString display = sub;
                if (!display.isEmpty()) {
                    display[0] = display[0].toUpper();
                }
                packs.append({ sub, QStringLiteral("%1 (Custom)").arg(display), false, subDir.absolutePath() });
            }
        }
    }
    return packs;
}

QString GtkIconPackManager::currentPackId() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return QStringLiteral("solar");
    }
    QString id = APPLICATION->settings()->get("GtkIconPack").toString().trimmed();
    return id.isEmpty() ? QStringLiteral("solar") : id;
}

void GtkIconPackManager::setCurrentPackId(const QString& packId)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkIconPack", packId.isEmpty() ? QStringLiteral("solar") : packId);
    }
    reloadAllIcons();
}

QColor GtkIconPackManager::resolveTintColor(IconTint tint) const
{
    const bool isDefault = GtkThemeManager::instance().isDefaultTheme();
    if (isDefault) {
        switch (tint) {
            case IconTint::Normal:
                return QColor(0xEB, 0xED, 0xF0, 240);
            case IconTint::Accent:
                return QColor(0x9B, 0xE8, 0x45, 255);
            case IconTint::OnAccent:
                return QColor(0x13, 0x1C, 0x08, 255);
            case IconTint::Destructive:
                return QColor(0xE5, 0x53, 0x53, 255);
            case IconTint::Muted:
                return QColor(0xEB, 0xEE, 0xF5, 148);
        }
    }

    // Native GTK / Libadwaita mode: adapt to dark/light scheme & system accent
    AdwStyleManager* sm = gtk_is_initialized() ? adw_style_manager_get_default() : nullptr;
    const bool dark = sm ? (adw_style_manager_get_dark(sm) == TRUE) : true;
    QColor accent(0x35, 0x84, 0xE4, 255);
#if ADW_CHECK_VERSION(1, 6, 0)
    if (sm) {
        if (GdkRGBA* rgba = adw_style_manager_get_accent_color_rgba(sm)) {
            accent = QColor::fromRgbF(rgba->red, rgba->green, rgba->blue, rgba->alpha);
            gdk_rgba_free(rgba);
        }
    }
#endif

    switch (tint) {
        case IconTint::Normal:
            return dark ? QColor(0xF2, 0xF4, 0xF7, 235) : QColor(0x22, 0x24, 0x28, 235);
        case IconTint::Accent:
            return accent;
        case IconTint::OnAccent: {
            double lum = 0.2126 * accent.redF() + 0.7152 * accent.greenF() + 0.0722 * accent.blueF();
            return lum < 0.48 ? QColor(255, 255, 255, 255) : QColor(20, 24, 18, 255);
        }
        case IconTint::Destructive:
            return QColor(0xE5, 0x53, 0x53, 255);
        case IconTint::Muted:
            return dark ? QColor(0xEB, 0xEE, 0xF5, 145) : QColor(0x22, 0x24, 0x28, 145);
    }
    return QColor(255, 255, 255, 255);
}

QImage GtkIconPackManager::loadRawMask(const QString& packId, const QString& iconName, int pixelSize) const
{
    // 1. Check user custom pack directory first
    QString userFile = FS::PathCombine(userIconPacksDir(), packId, iconName + QStringLiteral(".png"));
    if (QFile::exists(userFile)) {
        QImage img(userFile);
        if (!img.isNull()) {
            return img;
        }
    }

    // 2. Check embedded GResource for active built-in pack
    auto loadFromGResource = [](const QString& pack, const QString& name) -> QImage {
        QString resPath = QStringLiteral("/org/prismlauncher/PrismLauncher/iconpacks/%1/%2.png").arg(pack, name);
        GError* err = nullptr;
        GBytes* bytes = g_resources_lookup_data(resPath.toUtf8().constData(), G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
        if (err) {
            g_error_free(err);
        }
        if (!bytes) {
            return {};
        }
        gsize sz = 0;
        const auto* data = static_cast<const uchar*>(g_bytes_get_data(bytes, &sz));
        QImage img;
        img.loadFromData(data, static_cast<int>(sz), "PNG");
        g_bytes_unref(bytes);
        return img;
    };

    if (QImage img = loadFromGResource(packId, iconName); !img.isNull()) {
        return img;
    }

    // 3. Shared embedded icons (e.g. Prism's signature cat icon rendered from flat_white/cat.svg)
    {
        QString sharedRes = QStringLiteral("/org/prismlauncher/PrismLauncher/iconpacks/%1.png").arg(iconName);
        GError* err = nullptr;
        GBytes* bytes = g_resources_lookup_data(sharedRes.toUtf8().constData(), G_RESOURCE_LOOKUP_FLAGS_NONE, &err);
        if (err) {
            g_error_free(err);
        }
        if (bytes) {
            gsize sz = 0;
            const auto* data = static_cast<const uchar*>(g_bytes_get_data(bytes, &sz));
            QImage img;
            img.loadFromData(data, static_cast<int>(sz), "PNG");
            g_bytes_unref(bytes);
            if (!img.isNull()) {
                return img;
            }
        }
    }

    // 4. Fallback to solar built-in pack if a custom pack is missing an icon
    if (packId != QStringLiteral("solar")) {
        if (QImage img = loadFromGResource(QStringLiteral("solar"), iconName); !img.isNull()) {
            return img;
        }
    }

    return {};
}

GdkTexture* GtkIconPackManager::renderTexture(const QString& iconName, int pixelSize, IconTint tint)
{
    const int renderSize = std::max(16, pixelSize * 2);  // 2x HiDPI crispness
    QImage mask = loadRawMask(currentPackId(), iconName, renderSize);
    if (mask.isNull()) {
        return nullptr;
    }

    QImage scaled = mask.convertToFormat(QImage::Format_RGBA8888)
                        .scaled(renderSize, renderSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    const QColor col = resolveTintColor(tint);
    const uchar tr = static_cast<uchar>(col.red());
    const uchar tg = static_cast<uchar>(col.green());
    const uchar tb = static_cast<uchar>(col.blue());
    const double alphaScale = col.alpha() / 255.0;

    for (int y = 0; y < scaled.height(); ++y) {
        uchar* row = scaled.scanLine(y);
        for (int x = 0; x < scaled.width(); ++x) {
            uchar a = row[x * 4 + 3];
            row[x * 4 + 0] = tr;
            row[x * 4 + 1] = tg;
            row[x * 4 + 2] = tb;
            row[x * 4 + 3] = static_cast<uchar>(std::clamp(static_cast<int>(a * alphaScale + 0.5), 0, 255));
        }
    }

    return textureFromQImage(scaled);
}

void GtkIconPackManager::untrackWidget(GtkWidget* widget)
{
    std::erase_if(m_tracked, [widget](const TrackedIcon& t) { return t.widget == widget; });
}

GtkWidget* GtkIconPackManager::createIcon(const QString& iconName, int pixelSize, IconTint tint)
{
    GtkWidget* img = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(img), pixelSize);
    gtk_widget_set_halign(img, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(img, GTK_ALIGN_CENTER);

    if (GdkTexture* tex = renderTexture(iconName, pixelSize, tint)) {
        gtk_image_set_from_paintable(GTK_IMAGE(img), GDK_PAINTABLE(tex));
        g_object_unref(tex);
    }

    m_tracked.push_back({ img, iconName, pixelSize, tint });
    g_object_weak_ref(
        G_OBJECT(img),
        +[](gpointer data, GObject* deadObj) {
            static_cast<GtkIconPackManager*>(data)->untrackWidget(reinterpret_cast<GtkWidget*>(deadObj));
        },
        this);
    return img;
}

void GtkIconPackManager::updateIconWidget(GtkWidget* imageWidget, const QString& iconName, int pixelSize, IconTint tint)
{
    if (!imageWidget || !GTK_IS_IMAGE(imageWidget)) {
        return;
    }
    gtk_image_set_pixel_size(GTK_IMAGE(imageWidget), pixelSize);
    if (GdkTexture* tex = renderTexture(iconName, pixelSize, tint)) {
        gtk_image_set_from_paintable(GTK_IMAGE(imageWidget), GDK_PAINTABLE(tex));
        g_object_unref(tex);
    }
    for (auto& t : m_tracked) {
        if (t.widget == imageWidget) {
            t.name = iconName;
            t.pixelSize = pixelSize;
            t.tint = tint;
            return;
        }
    }
}

void GtkIconPackManager::reloadAllIcons()
{
    for (auto& t : m_tracked) {
        if (!t.widget || !GTK_IS_IMAGE(t.widget)) {
            continue;
        }
        if (GdkTexture* tex = renderTexture(t.name, t.pixelSize, t.tint)) {
            gtk_image_set_from_paintable(GTK_IMAGE(t.widget), GDK_PAINTABLE(tex));
            g_object_unref(tex);
        }
    }
}

}  // namespace PrismGtk
