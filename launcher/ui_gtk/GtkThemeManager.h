// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkThemeManager {
   public:
    static GtkThemeManager& instance();

    void initialize();
    void applyFromSettings();

    // Preset: "gtk" (Native GTK4/Libadwaita, default) or "classicprism" (Dark Glass + Prism Lime)
    QString themePreset() const;
    void setThemePreset(const QString& preset);

    bool blurEnabled() const;
    void setBlurEnabled(bool enabled);

    int blurRadius() const;
    void setBlurRadius(int px);

    int inspectorOpacity() const;
    void setInspectorOpacity(int percent);

    int windowOpacity() const;
    void setWindowOpacity(int percent);

    int instanceIconSize() const;
    void setInstanceIconSize(int px);

    static bool supportsNativeBackdropBlur();

    bool isClassicPrismTheme() const { return themePreset() == QStringLiteral("classicprism"); }
    bool isDefaultTheme() const { return isClassicPrismTheme(); }

   private:
    GtkThemeManager() = default;
    void updateProviders();
    QString buildDynamicGlassCss() const;

    bool m_initialized = false;
    GtkCssProvider* m_layoutProvider = nullptr;
    GtkCssProvider* m_classicProvider = nullptr;
    GtkCssProvider* m_glassProvider = nullptr;
    bool m_classicAttached = false;
    bool m_glassAttached = false;
};

}  // namespace PrismGtk
