// SPDX-License-Identifier: GPL-3.0-only
#include "GtkThemeManager.h"

#include "Application.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkIconPackManager.h"

#include <algorithm>
#include <cmath>

extern "C" GResource* prism_gtk_get_resource(void);

namespace PrismGtk {

GtkThemeManager& GtkThemeManager::instance()
{
    static GtkThemeManager mgr;
    return mgr;
}

bool GtkThemeManager::supportsNativeBackdropBlur()
{
    return gtk_check_version(4, 24, 0) == nullptr;
}

void GtkThemeManager::initialize()
{
    if (m_initialized) {
        return;
    }
    m_initialized = true;

    // Force-register embedded GResources (prevents static archive linker dead-stripping)
    static bool s_resourcesRegistered = false;
    if (!s_resourcesRegistered) {
        g_resources_register(prism_gtk_get_resource());
        s_resourcesRegistered = true;
    }

    GdkDisplay* display = gdk_display_get_default();
    if (!display) {
        return;
    }

    m_layoutProvider = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(m_layoutProvider, "/org/prismlauncher/PrismLauncher/styles/prism-layout.css");
    gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(m_layoutProvider),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    m_classicProvider = gtk_css_provider_new();
    gtk_css_provider_load_from_resource(m_classicProvider, "/org/prismlauncher/PrismLauncher/styles/prism-default.css");

    m_glassProvider = gtk_css_provider_new();

    applyFromSettings();
}

void GtkThemeManager::applyFromSettings()
{
    updateProviders();
}

QString GtkThemeManager::themePreset() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return QStringLiteral("gtk");
    }
    const QString preset = APPLICATION->settings()->get("GtkThemePreset").toString().toLower();
    if (preset == QStringLiteral("classicprism") || preset == QStringLiteral("default")) {
        return QStringLiteral("classicprism");
    }
    return QStringLiteral("gtk");
}

void GtkThemeManager::setThemePreset(const QString& preset)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        const QString p = preset.toLower();
        APPLICATION->settings()->set("GtkThemePreset",
                                     (p == QStringLiteral("classicprism") || p == QStringLiteral("default"))
                                         ? QStringLiteral("classicprism")
                                         : QStringLiteral("gtk"));
    }
    updateProviders();
}

bool GtkThemeManager::blurEnabled() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return true;
    }
    return APPLICATION->settings()->get("GtkEnableBlur").toBool();
}

void GtkThemeManager::setBlurEnabled(bool enabled)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkEnableBlur", enabled);
    }
    updateProviders();
}

int GtkThemeManager::blurRadius() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return 20;
    }
    return std::clamp(APPLICATION->settings()->get("GtkBlurRadius").toInt(), 0, 40);
}

void GtkThemeManager::setBlurRadius(int px)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkBlurRadius", std::clamp(px, 0, 40));
    }
    updateProviders();
}

int GtkThemeManager::inspectorOpacity() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return 74;
    }
    return std::clamp(APPLICATION->settings()->get("GtkInspectorOpacity").toInt(), 35, 100);
}

void GtkThemeManager::setInspectorOpacity(int percent)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkInspectorOpacity", std::clamp(percent, 35, 100));
    }
    updateProviders();
}

int GtkThemeManager::windowOpacity() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return 96;
    }
    return std::clamp(APPLICATION->settings()->get("GtkWindowOpacity").toInt(), 65, 100);
}

void GtkThemeManager::setWindowOpacity(int percent)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkWindowOpacity", std::clamp(percent, 65, 100));
    }
    updateProviders();
}

int GtkThemeManager::instanceIconSize() const
{
    if (!APPLICATION_DYN || !APPLICATION->settings()) {
        return 56;
    }
    return std::clamp(APPLICATION->settings()->get("GtkInstanceIconSize").toInt(), 36, 96);
}

void GtkThemeManager::setInstanceIconSize(int px)
{
    if (APPLICATION_DYN && APPLICATION->settings()) {
        APPLICATION->settings()->set("GtkInstanceIconSize", std::clamp(px, 36, 96));
    }
}

QString GtkThemeManager::buildDynamicGlassCss() const
{
    const double winAlpha = windowOpacity() / 100.0;
    const double inspAlpha = inspectorOpacity() / 100.0;
    const double pillAlpha = std::min(0.92, inspAlpha + 0.08);
    const bool useBlur = blurEnabled() && supportsNativeBackdropBlur() && blurRadius() > 0;
    const int radius = blurRadius();
    const int pillBlur = std::max(8, radius / 2);

    QString css;
    css += QStringLiteral(
               ".prism-main-canvas {\n"
               "  background-color: rgba(30, 30, 32, %1);\n"
               "%2"
               "}\n"
               ".prism-inspector-pane {\n"
               "  background-color: rgba(14, 17, 24, %3);\n"
               "  background-image: radial-gradient(circle at 50% 18%, rgba(80, 110, 155, 0.14), rgba(14, 17, 24, 0.0) 68%);\n"
               "%4"
               "}\n"
               ".prism-sidebar-pane {\n"
               "  background-color: rgba(15, 18, 24, %5);\n"
               "%4"
               "}\n"
               "menubutton.prism-account-pill > button {\n"
               "  background-color: rgba(54, 56, 63, %6);\n"
               "%7"
               "}\n")
               .arg(winAlpha, 0, 'f', 3)
               .arg(useBlur && winAlpha < 0.99 ? QStringLiteral("  backdrop-filter: blur(%1px);\n").arg(radius) : QString())
               .arg(inspAlpha, 0, 'f', 3)
               .arg(useBlur ? QStringLiteral("  backdrop-filter: blur(%1px);\n").arg(radius) : QString())
               .arg(std::min(1.0, inspAlpha + 0.06), 0, 'f', 3)
               .arg(pillAlpha, 0, 'f', 3)
               .arg(useBlur ? QStringLiteral("  backdrop-filter: blur(%1px);\n").arg(pillBlur) : QString());

    return css;
}

void GtkThemeManager::updateProviders()
{
    if (!m_initialized) {
        return;
    }

    GdkDisplay* display = gdk_display_get_default();
    if (!display) {
        return;
    }

    AdwStyleManager* styleMgr = adw_style_manager_get_default();
    const bool useClassic = isClassicPrismTheme();

    if (useClassic) {
        adw_style_manager_set_color_scheme(styleMgr, ADW_COLOR_SCHEME_FORCE_DARK);

        if (!m_classicAttached) {
            gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(m_classicProvider),
                                                       GTK_STYLE_PROVIDER_PRIORITY_USER + 10);
            m_classicAttached = true;
        }

        const QByteArray glassCss = buildDynamicGlassCss().toUtf8();
        gtk_css_provider_load_from_string(m_glassProvider, glassCss.constData());
        if (!m_glassAttached) {
            gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(m_glassProvider),
                                                       GTK_STYLE_PROVIDER_PRIORITY_USER + 11);
            m_glassAttached = true;
        }
    } else {
        // Pure Native GTK4 / Libadwaita mode: leave user GTK4 theme colors & blur 100% untouched!
        adw_style_manager_set_color_scheme(styleMgr, ADW_COLOR_SCHEME_DEFAULT);

        if (m_classicAttached) {
            gtk_style_context_remove_provider_for_display(display, GTK_STYLE_PROVIDER(m_classicProvider));
            m_classicAttached = false;
        }
        if (m_glassAttached) {
            gtk_style_context_remove_provider_for_display(display, GTK_STYLE_PROVIDER(m_glassProvider));
            m_glassAttached = false;
        }
    }

    GtkIconPackManager::instance().reloadAllIcons();
}

}  // namespace PrismGtk
