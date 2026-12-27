// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPair>
#include <QString>
#include <vector>

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

enum class IconTint {
    Normal,
    Accent,
    OnAccent,
    Destructive,
    Muted,
};

struct IconPackInfo {
    QString id;           // e.g. "solar", "plumpy", "md3", "iconsax", or custom folder name
    QString displayName;  // e.g. "Solar", "Plumpy", "Material Symbols (MD3)", "Iconsax"
    bool builtin = true;
    QString customDir;    // non-empty for user packs in <dataRoot>/iconpacks/<id>
};

class GtkIconPackManager {
   public:
    static GtkIconPackManager& instance();

    QList<IconPackInfo> availablePacks() const;
    QString currentPackId() const;
    void setCurrentPackId(const QString& packId);
    QString userIconPacksDir() const;
    void ensureUserIconPacksDirWithReadme() const;

    // Creates a GtkImage* backed by the active icon pack's tinted PNG mask.
    // Automatically updates live whenever the icon pack or theme preset changes.
    GtkWidget* createIcon(const QString& iconName, int pixelSize, IconTint tint = IconTint::Normal);

    // Updates an existing GtkImage* created by createIcon() to a new icon name / tint.
    void updateIconWidget(GtkWidget* imageWidget, const QString& iconName, int pixelSize, IconTint tint);

    // Renders a tinted GdkTexture* for iconName at pixelSize (caller must g_object_unref).
    GdkTexture* renderTexture(const QString& iconName, int pixelSize, IconTint tint = IconTint::Normal);

    // Re-renders all tracked live icon widgets (call after changing pack or theme).
    void reloadAllIcons();

   private:
    GtkIconPackManager() = default;

    struct TrackedIcon {
        GtkWidget* widget = nullptr;
        QString name;
        int pixelSize = 18;
        IconTint tint = IconTint::Normal;
    };

    QColor resolveTintColor(IconTint tint) const;
    QImage loadRawMask(const QString& packId, const QString& iconName, int pixelSize) const;
    void untrackWidget(GtkWidget* widget);

    std::vector<TrackedIcon> m_tracked;
};

}  // namespace PrismGtk
