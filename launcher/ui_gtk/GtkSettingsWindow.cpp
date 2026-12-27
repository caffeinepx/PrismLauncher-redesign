// SPDX-License-Identifier: GPL-3.0-only
#include "GtkSettingsWindow.h"

#include "Application.h"
#include "DesktopServices.h"
#include "InstanceList.h"
#include "JavaCommon.h"
#include "java/JavaInstall.h"
#include "java/JavaInstallList.h"
#include "minecraft/auth/AccountList.h"
#include "net/PasteUpload.h"
#include "settings/SettingsObject.h"
#include "translations/TranslationsModel.h"
#include "ui/themes/ThemeManager.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/GtkThemeManager.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkMSALoginDialog.h"
#include "ui_gtk/dialogs/GtkSkinManageDialog.h"

#include <QDir>

namespace PrismGtk {

namespace {

GtkWidget* bindBoolSwitch(const char* title, const char* subtitle, const char* settingKey)
{
    GtkWidget* row = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle && subtitle[0]) {
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    }
    bool val = APPLICATION->settings()->get(settingKey).toBool();
    adw_switch_row_set_active(ADW_SWITCH_ROW(row), val ? TRUE : FALSE);
    g_object_set_data_full(G_OBJECT(row), "setting-key", g_strdup(settingKey), g_free);
    g_signal_connect(
        row, "notify::active",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            const char* k = static_cast<const char*>(g_object_get_data(obj, "setting-key"));
            if (k && APPLICATION_DYN && APPLICATION->settings()) {
                APPLICATION->settings()->set(k, adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) == TRUE);
            }
        }),
        nullptr);
    return row;
}

GtkWidget* bindStringEntry(const char* title, const char* settingKey, bool password = false)
{
    GtkWidget* row = password ? adw_password_entry_row_new() : adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    QString val = APPLICATION->settings()->get(settingKey).toString();
    gtk_editable_set_text(GTK_EDITABLE(row), val.toUtf8().constData());
    g_object_set_data_full(G_OBJECT(row), "setting-key", g_strdup(settingKey), g_free);
    g_signal_connect(
        row, "changed",
        G_CALLBACK(+[](GtkEditable* ed, gpointer) {
            const char* k = static_cast<const char*>(g_object_get_data(G_OBJECT(ed), "setting-key"));
            if (k && APPLICATION_DYN && APPLICATION->settings()) {
                const char* t = gtk_editable_get_text(ed);
                APPLICATION->settings()->set(k, QString::fromUtf8(t ? t : ""));
            }
        }),
        nullptr);
    return row;
}

GtkWidget* bindFolderRow(GtkWindow* parent, const char* title, const char* settingKey)
{
    GtkWidget* row = bindStringEntry(title, settingKey);
    GtkWidget* btn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(btn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 16));
    gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(btn, "flat");
    gtk_widget_set_tooltip_text(btn, "Browse folder");
    struct BrowsePl {
        GtkWindow* win;
        GtkWidget* row;
        QString key;
    };
    auto* pl = new BrowsePl{ parent, row, QString::fromUtf8(settingKey) };
    g_signal_connect_data(
        btn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* p = static_cast<BrowsePl*>(ud);
            QString cur = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(p->row)));
            if (auto chosen = GtkDialogService::askSelectFolder(p->win, QStringLiteral("Select Folder"), cur)) {
                gtk_editable_set_text(GTK_EDITABLE(p->row), chosen->toUtf8().constData());
                APPLICATION->settings()->set(p->key, *chosen);
            }
        }),
        pl, +[](gpointer data, GClosure*) { delete static_cast<BrowsePl*>(data); }, static_cast<GConnectFlags>(0));
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(row), btn);
    return row;
}

GtkWidget* bindIntSpin(const char* title, const char* subtitle, const char* settingKey, double minV, double maxV, double step)
{
    GtkWidget* row = adw_spin_row_new_with_range(minV, maxV, step);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle && subtitle[0]) {
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    }
    adw_spin_row_set_value(ADW_SPIN_ROW(row), APPLICATION->settings()->get(settingKey).toDouble());
    g_object_set_data_full(G_OBJECT(row), "setting-key", g_strdup(settingKey), g_free);
    g_signal_connect(
        row, "notify::value",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            const char* k = static_cast<const char*>(g_object_get_data(obj, "setting-key"));
            if (k && APPLICATION_DYN && APPLICATION->settings()) {
                APPLICATION->settings()->set(k, static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
            }
        }),
        nullptr);
    return row;
}

}  // namespace

GtkSettingsWindow::GtkSettingsWindow(AdwApplication* app, QObject* parent) : QObject(parent)
{
    m_window = adw_window_new();
    gtk_window_set_application(GTK_WINDOW(m_window), GTK_APPLICATION(app));
    gtk_window_set_title(GTK_WINDOW(m_window), "Settings");
    gtk_window_set_default_size(GTK_WINDOW(m_window), 940, 650);
    gtk_widget_set_size_request(m_window, 720, 500);
    gtk_widget_add_css_class(m_window, "prism-window");

    m_splitView = adw_navigation_split_view_new();
    adw_navigation_split_view_set_min_sidebar_width(ADW_NAVIGATION_SPLIT_VIEW(m_splitView), 220.0);
    adw_navigation_split_view_set_max_sidebar_width(ADW_NAVIGATION_SPLIT_VIEW(m_splitView), 260.0);

    // Sidebar page (Frosted glass sidebar in Default mode)
    GtkWidget* sideToolbar = adw_toolbar_view_new();
    gtk_widget_add_css_class(sideToolbar, "prism-sidebar-pane");
    GtkWidget* sideHeader = adw_header_bar_new();
    GtkWidget* sideTitle = gtk_label_new("Settings");
    gtk_widget_add_css_class(sideTitle, "heading");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(sideHeader), sideTitle);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(sideToolbar), sideHeader);

    GtkWidget* sideScroll = gtk_scrolled_window_new();
    m_navList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_navList), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(m_navList, "prism-nav-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sideScroll), m_navList);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(sideToolbar), sideScroll);

    AdwNavigationPage* sideNavPage = adw_navigation_page_new(sideToolbar, "Settings");
    adw_navigation_split_view_set_sidebar(ADW_NAVIGATION_SPLIT_VIEW(m_splitView), sideNavPage);

    // Content page
    GtkWidget* contentToolbar = adw_toolbar_view_new();
    gtk_widget_add_css_class(contentToolbar, "prism-main-canvas");
    GtkWidget* contentHeader = adw_header_bar_new();
    m_contentHeaderTitle = gtk_label_new("Launcher");
    gtk_widget_add_css_class(m_contentHeaderTitle, "heading");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(contentHeader), m_contentHeaderTitle);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(contentToolbar), contentHeader);

    m_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(m_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(m_stack), 130);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(contentToolbar), m_stack);

    AdwNavigationPage* contentNavPage = adw_navigation_page_new(contentToolbar, "Settings");
    adw_navigation_split_view_set_content(ADW_NAVIGATION_SPLIT_VIEW(m_splitView), contentNavPage);

    adw_window_set_content(ADW_WINDOW(m_window), m_splitView);

    struct NavItem {
        const char* id;
        const char* title;
        const char* icon;
        GtkWidget* widget;
    };
    const std::vector<NavItem> pages = {
        { "launcher", "Launcher", "settings", buildLauncherPage() },
        { "appearance", "Appearance", "palette", buildAppearancePage() },
        { "language", "Language", "translate", buildLanguagePage() },
        { "minecraft", "Minecraft", "dice", buildMinecraftPage() },
        { "java", "Java", "code", buildJavaPage() },
        { "accounts", "Accounts", "user", buildAccountsPage() },
        { "apis", "APIs", "globe", buildApisPage() },
        { "tools", "External Tools", "wrench", buildToolsPage() },
        { "proxy", "Proxy", "route", buildProxyPage() },
    };

    for (const auto& p : pages) {
        gtk_stack_add_named(GTK_STACK(m_stack), p.widget, p.id);

        GtkWidget* row = gtk_list_box_row_new();
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(p.icon), 17);
        GtkWidget* lbl = gtk_label_new(p.title);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_box_append(GTK_BOX(box), ic);
        gtk_box_append(GTK_BOX(box), lbl);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);

        g_object_set_data_full(G_OBJECT(row), "page-id", g_strdup(p.id), g_free);
        g_object_set_data_full(G_OBJECT(row), "page-title", g_strdup(p.title), g_free);
        gtk_list_box_append(GTK_LIST_BOX(m_navList), row);
    }

    g_signal_connect(
        m_navList, "row-selected",
        G_CALLBACK(+[](GtkListBox*, GtkListBoxRow* row, gpointer ud) {
            if (!row)
                return;
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            const char* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-id"));
            const char* title = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-title"));
            if (id)
                gtk_stack_set_visible_child_name(GTK_STACK(self->m_stack), id);
            if (title)
                gtk_label_set_text(GTK_LABEL(self->m_contentHeaderTitle), title);
        }),
        this);

    if (GtkListBoxRow* first = gtk_list_box_get_row_at_index(GTK_LIST_BOX(m_navList), 0)) {
        gtk_list_box_select_row(GTK_LIST_BOX(m_navList), first);
    }

    g_signal_connect(
        m_window, "close-request",
        G_CALLBACK(+[](GtkWindow*, gpointer ud) -> gboolean {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            if (APPLICATION_DYN) {
                emit APPLICATION->globalSettingsApplied();
            }
            emit self->closed();
            return FALSE;
        }),
        this);

    if (APPLICATION_DYN && APPLICATION->accounts()) {
        connect(APPLICATION->accounts(), &AccountList::listChanged, this, &GtkSettingsWindow::rebuildAccountsGroup);
        connect(APPLICATION->accounts(), &AccountList::defaultAccountChanged, this, &GtkSettingsWindow::rebuildAccountsGroup);
    }
}

void GtkSettingsWindow::present(const QString& openPage)
{
    if (!openPage.isEmpty()) {
        QString target = openPage;
        if (target == "appearance-settings")
            target = "appearance";
        else if (target == "minecraft-settings")
            target = "minecraft";
        else if (target == "java-settings")
            target = "java";

        int idx = 0;
        while (GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(m_navList), idx++)) {
            const char* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-id"));
            if (id && target == QString::fromUtf8(id)) {
                gtk_list_box_select_row(GTK_LIST_BOX(m_navList), row);
                break;
            }
        }
    }
    rebuildAccountsGroup();
    gtk_window_present(GTK_WINDOW(m_window));
}

GtkWidget* GtkSettingsWindow::buildLauncherPage()
{
    GtkWidget* page = adw_preferences_page_new();

    // General & Sorting
    GtkWidget* genGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(genGrp), "Behavior");

    GtkWidget* sortRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(sortRow), "Instance Sorting");
    const char* sortModes[] = { "Alphabetical (Name)", "Last Launched", nullptr };
    GtkStringList* sl = gtk_string_list_new(sortModes);
    adw_combo_row_set_model(ADW_COMBO_ROW(sortRow), G_LIST_MODEL(sl));
    g_object_unref(sl);
    QString curSort = APPLICATION->settings()->get("InstSortMode").toString();
    adw_combo_row_set_selected(ADW_COMBO_ROW(sortRow), curSort == "LastLaunch" ? 1 : 0);
    g_signal_connect(
        sortRow, "notify::selected",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
            APPLICATION->settings()->set("InstSortMode", idx == 1 ? "LastLaunch" : "Name");
            emit APPLICATION->instances()->instancesChanged();
        }),
        nullptr);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(genGrp), sortRow);

    adw_preferences_group_add(ADW_PREFERENCES_GROUP(genGrp), bindBoolSwitch("Record Playtime", "", "RecordGameTime"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(genGrp),
                              bindBoolSwitch("Download Game Files on Creation", "", "DownloadGameFilesDuringInstanceCreation"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(genGrp));

    // Console behavior
    GtkWidget* conGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(conGrp), "Console");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(conGrp),
                              bindBoolSwitch("Show Console While Game Runs", "", "ShowConsole"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(conGrp),
                              bindBoolSwitch("Auto-Close Console on Clean Exit", "", "AutoCloseConsole"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(conGrp),
                              bindBoolSwitch("Show Console on Crash / Error", "", "ShowConsoleOnError"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(conGrp),
                              bindIntSpin("Maximum Log Lines", "", "ConsoleMaxLines", 1000, 1000000, 5000));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(conGrp));

    // Folders
    GtkWidget* dirGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(dirGrp), "Folders");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(dirGrp), bindFolderRow(window(), "Instances Folder", "InstanceDir"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(dirGrp), bindFolderRow(window(), "Central Mods Folder", "CentralModsDir"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(dirGrp), bindFolderRow(window(), "Icons Folder", "IconsDir"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(dirGrp), bindFolderRow(window(), "Skins Folder", "SkinsDir"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(dirGrp), bindFolderRow(window(), "Downloads Folder", "DownloadsDir"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(dirGrp));

    // Network concurrency
    GtkWidget* netGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(netGrp), "Downloads & Network");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(netGrp),
                              bindIntSpin("Concurrent Downloads", "", "NumberOfConcurrentDownloads", 1, 32, 1));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(netGrp),
                              bindIntSpin("Concurrent Tasks", "", "NumberOfConcurrentTasks", 1, 32, 1));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(netGrp),
                              bindIntSpin("Network Retry Limit", "", "NetworkRetryLimit", 0, 10, 1));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(netGrp),
                              bindIntSpin("Request Timeout (seconds)", "", "RequestTimeout", 5, 120, 5));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(netGrp));

    return page;
}

GtkWidget* GtkSettingsWindow::buildAppearancePage()
{
    GtkWidget* page = adw_preferences_page_new();

    // Theme preset dropdown: GTK (default) vs ClassicPrism (Lime Green + Dark Glass)
    GtkWidget* themeGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(themeGrp), "Theme");

    GtkWidget* presetRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(presetRow), "Appearance");
    const char* presets[] = { "GTK", "ClassicPrism", nullptr };
    GtkStringList* presetModel = gtk_string_list_new(presets);
    adw_combo_row_set_model(ADW_COMBO_ROW(presetRow), G_LIST_MODEL(presetModel));
    g_object_unref(presetModel);
    adw_combo_row_set_selected(ADW_COMBO_ROW(presetRow), GtkThemeManager::instance().isClassicPrismTheme() ? 1 : 0);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(themeGrp), presetRow);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(themeGrp));

    // Glass & Opacity (ClassicPrism theme)
    m_glassGroup = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(m_glassGroup), "Glass & Opacity");

    auto addSliderRow = [&](GtkWidget* group, const char* title, double minV, double maxV, double step, double curV,
                            std::function<void(int)> onChange) {
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);

        GtkWidget* scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, minV, maxV, step);
        gtk_widget_set_size_request(scale, 180, -1);
        gtk_widget_set_valign(scale, GTK_ALIGN_CENTER);
        gtk_scale_set_draw_value(GTK_SCALE(scale), TRUE);
        gtk_scale_set_digits(GTK_SCALE(scale), 0);
        gtk_range_set_value(GTK_RANGE(scale), curV);

        auto* fn = new std::function<void(int)>(std::move(onChange));
        g_signal_connect_data(
            scale, "value-changed",
            G_CALLBACK(+[](GtkRange* r, gpointer ud) {
                auto* f = static_cast<std::function<void(int)>*>(ud);
                if (f && *f)
                    (*f)(static_cast<int>(gtk_range_get_value(r)));
            }),
            fn, +[](gpointer d, GClosure*) { delete static_cast<std::function<void(int)>*>(d); }, static_cast<GConnectFlags>(0));
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), scale);
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
        return row;
    };

    GtkWidget* glassRow = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(glassRow), "Background Blur");
    adw_switch_row_set_active(ADW_SWITCH_ROW(glassRow), GtkThemeManager::instance().blurEnabled() ? TRUE : FALSE);
    gtk_widget_set_sensitive(glassRow, GtkThemeManager::supportsNativeBackdropBlur() ? TRUE : FALSE);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(m_glassGroup), glassRow);

    GtkWidget* blurRadiusRow = addSliderRow(m_glassGroup, "Blur Radius", 0, 40, 1, GtkThemeManager::instance().blurRadius(),
                                            [](int v) { GtkThemeManager::instance().setBlurRadius(v); });
    gtk_widget_set_sensitive(blurRadiusRow,
                             (GtkThemeManager::supportsNativeBackdropBlur() && GtkThemeManager::instance().blurEnabled()) ? TRUE : FALSE);

    g_object_set_data(G_OBJECT(glassRow), "radius-row", blurRadiusRow);
    g_signal_connect(
        glassRow, "notify::active",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            bool on = adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) == TRUE;
            GtkThemeManager::instance().setBlurEnabled(on);
            if (auto* rr = GTK_WIDGET(g_object_get_data(obj, "radius-row"))) {
                gtk_widget_set_sensitive(rr, (on && GtkThemeManager::supportsNativeBackdropBlur()) ? TRUE : FALSE);
            }
        }),
        nullptr);

    addSliderRow(m_glassGroup, "Inspector Opacity", 35, 100, 1, GtkThemeManager::instance().inspectorOpacity(),
                 [](int v) { GtkThemeManager::instance().setInspectorOpacity(v); });

    addSliderRow(m_glassGroup, "Main Canvas Opacity", 65, 100, 1, GtkThemeManager::instance().windowOpacity(),
                 [](int v) { GtkThemeManager::instance().setWindowOpacity(v); });

    gtk_widget_set_sensitive(m_glassGroup, GtkThemeManager::instance().isClassicPrismTheme() ? TRUE : FALSE);
    g_signal_connect(
        presetRow, "notify::selected",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            bool isClassic = adw_combo_row_get_selected(ADW_COMBO_ROW(obj)) == 1;
            GtkThemeManager::instance().setThemePreset(isClassic ? QStringLiteral("classicprism") : QStringLiteral("gtk"));
            gtk_widget_set_sensitive(self->m_glassGroup, isClassic ? TRUE : FALSE);
            emit APPLICATION->globalSettingsApplied();
        }),
        this);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(m_glassGroup));

    // Icons (Icon Pack + Custom Packs + Instance Logo Size)
    GtkWidget* iconGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(iconGrp), "Icons");

    m_iconPackRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(m_iconPackRow), "Icon Pack");
    rebuildIconPackCombo();
    g_signal_connect(
        m_iconPackRow, "notify::selected",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            if (self->m_updatingIconPackCombo) {
                return;
            }
            guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
            if (idx < static_cast<guint>(self->m_iconPackIds.size())) {
                GtkIconPackManager::instance().setCurrentPackId(self->m_iconPackIds[static_cast<int>(idx)]);
            }
        }),
        this);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(iconGrp), m_iconPackRow);

    GtkWidget* customPackRow = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(customPackRow), "Custom Icon Packs");

    GtkWidget* packBtns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(packBtns, GTK_ALIGN_CENTER);

    GtkWidget* openPacksBtn = gtk_button_new_with_label("Open Folder");
    gtk_widget_add_css_class(openPacksBtn, "pill");
    g_signal_connect(
        openPacksBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer) {
            GtkIconPackManager::instance().ensureUserIconPacksDirWithReadme();
            DesktopServices::openPath(GtkIconPackManager::instance().userIconPacksDir());
        }),
        nullptr);
    gtk_box_append(GTK_BOX(packBtns), openPacksBtn);

    GtkWidget* refreshPacksBtn = gtk_button_new_with_label("Refresh");
    gtk_widget_add_css_class(refreshPacksBtn, "pill");
    g_signal_connect(
        refreshPacksBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            static_cast<GtkSettingsWindow*>(ud)->rebuildIconPackCombo();
            GtkIconPackManager::instance().reloadAllIcons();
        }),
        this);
    gtk_box_append(GTK_BOX(packBtns), refreshPacksBtn);

    adw_action_row_add_suffix(ADW_ACTION_ROW(customPackRow), packBtns);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(iconGrp), customPackRow);

    addSliderRow(iconGrp, "Instance Icon Size", 36, 96, 2, GtkThemeManager::instance().instanceIconSize(), [](int v) {
        GtkThemeManager::instance().setInstanceIconSize(v);
        if (APPLICATION_DYN) {
            emit APPLICATION->globalSettingsApplied();
        }
    });

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(iconGrp));

    // Cat
    GtkWidget* catGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(catGrp), "Cat");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(catGrp), bindBoolSwitch("Show Cat", "", "TheCat"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(catGrp));

    return page;
}

void GtkSettingsWindow::rebuildIconPackCombo()
{
    if (!m_iconPackRow) {
        return;
    }
    m_updatingIconPackCombo = true;
    m_iconPackIds.clear();
    const auto packs = GtkIconPackManager::instance().availablePacks();
    const QString curId = GtkIconPackManager::instance().currentPackId();

    GtkStringList* sl = gtk_string_list_new(nullptr);
    guint selIdx = 0;
    for (int i = 0; i < packs.size(); ++i) {
        m_iconPackIds << packs[i].id;
        gtk_string_list_append(sl, packs[i].displayName.toUtf8().constData());
        if (packs[i].id == curId) {
            selIdx = static_cast<guint>(i);
        }
    }
    adw_combo_row_set_model(ADW_COMBO_ROW(m_iconPackRow), G_LIST_MODEL(sl));
    g_object_unref(sl);
    if (!m_iconPackIds.isEmpty()) {
        adw_combo_row_set_selected(ADW_COMBO_ROW(m_iconPackRow), selIdx);
    }
    m_updatingIconPackCombo = false;
}

GtkWidget* GtkSettingsWindow::buildLanguagePage()
{
    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* grp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp), "Language & Locale");

    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), bindBoolSwitch("Use System Locale", "", "UseSystemLocale"));

    if (auto* trModel = APPLICATION->translations()) {
        GtkWidget* langRow = adw_combo_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(langRow), "Interface Language");
        GtkStringList* names = gtk_string_list_new(nullptr);
        QStringList keys;
        int selIdx = 0;
        const QString curLang = trModel->selectedLanguage();
        for (int i = 0; i < trModel->rowCount(); ++i) {
            QString key = trModel->data(trModel->index(i, 0), Qt::UserRole).toString();
            QString label = trModel->data(trModel->index(i, 0), Qt::DisplayRole).toString();
            keys << key;
            gtk_string_list_append(names, label.toUtf8().constData());
            if (key == curLang) {
                selIdx = i;
            }
        }
        adw_combo_row_set_model(ADW_COMBO_ROW(langRow), G_LIST_MODEL(names));
        if (!keys.isEmpty()) {
            adw_combo_row_set_selected(ADW_COMBO_ROW(langRow), static_cast<guint>(selIdx));
        }
        g_object_unref(names);

        auto* keyCopy = new QStringList(keys);
        g_signal_connect_data(
            langRow, "notify::selected",
            G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
                auto* ks = static_cast<QStringList*>(ud);
                guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
                if (idx < static_cast<guint>(ks->size()) && APPLICATION_DYN && APPLICATION->translations()) {
                    APPLICATION->translations()->selectLanguage((*ks)[static_cast<int>(idx)]);
                    APPLICATION->settings()->set("Language", (*ks)[static_cast<int>(idx)]);
                }
            }),
            keyCopy, +[](gpointer d, GClosure*) { delete static_cast<QStringList*>(d); }, static_cast<GConnectFlags>(0));
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), langRow);
    }

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(grp));
    return page;
}

GtkWidget* GtkSettingsWindow::buildMinecraftPage()
{
    GtkWidget* page = adw_preferences_page_new();

    GtkWidget* winGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(winGrp), "Game Window");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp),
                              bindBoolSwitch("Start Minecraft Maximized", "", "LaunchMaximized"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp),
                              bindIntSpin("Window Width", "", "MinecraftWinWidth", 320, 7680, 10));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp),
                              bindIntSpin("Window Height", "", "MinecraftWinHeight", 240, 4320, 10));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp),
                              bindBoolSwitch("Close Launcher After Game Starts", "", "CloseAfterLaunch"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp),
                              bindBoolSwitch("Quit Launcher After Game Exits", "", "QuitAfterGameStop"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(winGrp));

    GtkWidget* perfGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(perfGrp), "Linux Performance & Native Libraries");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(perfGrp), bindBoolSwitch("Enable Feral GameMode", "", "EnableFeralGamemode"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(perfGrp), bindBoolSwitch("Enable MangoHud", "", "EnableMangoHud"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(perfGrp), bindBoolSwitch("Use Discrete GPU (DRI_PRIME)", "", "UseDiscreteGpu"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(perfGrp), bindBoolSwitch("Use System OpenAL", "", "UseNativeOpenAL"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(perfGrp), bindBoolSwitch("Use System GLFW", "", "UseNativeGLFW"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(perfGrp));

    GtkWidget* cmdGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(cmdGrp), "Custom Commands");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(cmdGrp), bindStringEntry("Pre-Launch Command", "PreLaunchCommand"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(cmdGrp), bindStringEntry("Wrapper Command", "WrapperCommand"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(cmdGrp), bindStringEntry("Post-Exit Command", "PostExitCommand"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(cmdGrp));

    return page;
}

GtkWidget* GtkSettingsWindow::buildJavaPage()
{
    GtkWidget* page = adw_preferences_page_new();

    GtkWidget* rtGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(rtGrp), "Java Runtime");

    GtkWidget* pathRow = bindStringEntry("Java Executable Path", "JavaPath");
    GtkWidget* browseBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(browseBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 16));
    gtk_widget_set_valign(browseBtn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(browseBtn, "flat");
    g_object_set_data(G_OBJECT(browseBtn), "path-row", pathRow);
    g_signal_connect(
        browseBtn, "clicked",
        G_CALLBACK(+[](GtkButton* b, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            GtkWidget* pr = GTK_WIDGET(g_object_get_data(G_OBJECT(b), "path-row"));
            if (auto chosen = GtkDialogService::askOpenFile(self->window(), QStringLiteral("Select Java Executable"))) {
                gtk_editable_set_text(GTK_EDITABLE(pr), chosen->toUtf8().constData());
            }
        }),
        this);
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(pathRow), browseBtn);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(rtGrp), pathRow);

    // Action row: Auto-Detect & Test
    GtkWidget* actionRow = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(actionRow), "Java Utilities");

    GtkWidget* btnBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(btnBox, GTK_ALIGN_CENTER);

    GtkWidget* detectBtn = gtk_button_new_with_label("Auto-Detect");
    gtk_widget_add_css_class(detectBtn, "pill");
    g_object_set_data(G_OBJECT(detectBtn), "path-row", pathRow);
    g_signal_connect(
        detectBtn, "clicked",
        G_CALLBACK(+[](GtkButton* b, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            GtkWidget* pr = GTK_WIDGET(g_object_get_data(G_OBJECT(b), "path-row"));
            self->runJavaDetectDialog(pr);
        }),
        this);
    gtk_box_append(GTK_BOX(btnBox), detectBtn);

    GtkWidget* testBtn = gtk_button_new_with_label("Test");
    gtk_widget_add_css_class(testBtn, "pill");
    g_signal_connect(
        testBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer) {
            auto* s = APPLICATION->settings();
            auto* check = new JavaCommon::TestCheck(nullptr, s->get("JavaPath").toString(), s->get("JvmArgs").toString(),
                                                    s->get("MinMemAlloc").toInt(), s->get("MaxMemAlloc").toInt());
            QObject::connect(check, &JavaCommon::TestCheck::finished, check, &QObject::deleteLater);
            check->run();
        }),
        nullptr);
    gtk_box_append(GTK_BOX(btnBox), testBtn);

    adw_action_row_add_suffix(ADW_ACTION_ROW(actionRow), btnBox);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(rtGrp), actionRow);

    adw_preferences_group_add(ADW_PREFERENCES_GROUP(rtGrp),
                              bindBoolSwitch("Auto-Detect Compatible Java Version", "", "AutomaticJavaSwitch"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(rtGrp),
                              bindBoolSwitch("Skip Java Compatibility Checks", "", "IgnoreJavaCompatibility"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(rtGrp));

    // Memory & Arguments
    GtkWidget* memGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(memGrp), "Memory & JVM Arguments");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(memGrp),
                              bindIntSpin("Minimum Memory Allocation (MiB)", "", "MinMemAlloc", 128, 65536, 128));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(memGrp),
                              bindIntSpin("Maximum Memory Allocation (MiB)", "", "MaxMemAlloc", 256, 65536, 256));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(memGrp),
                              bindBoolSwitch("Warn on Low Available RAM", "", "LowMemWarning"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(memGrp), bindStringEntry("JVM Arguments", "JvmArgs"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(memGrp));

    return page;
}

void GtkSettingsWindow::runJavaDetectDialog(GtkWidget* javaPathRow)
{
    auto* jlist = APPLICATION->javalist();
    if (!jlist) {
        return;
    }
    auto task = jlist->getLoadTask(true);
    if (task) {
        GtkDialogService::runTaskWithProgress(window(), task.get(), QStringLiteral("Detecting Java Installations"));
    }

    AdwDialog* dlg = adw_dialog_new();
    adw_dialog_set_title(dlg, "Detected Java Installations");
    adw_dialog_set_content_width(dlg, 560);
    adw_dialog_set_content_height(dlg, 400);

    GtkWidget* tv = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), adw_header_bar_new());

    GtkWidget* scroll = gtk_scrolled_window_new();
    GtkWidget* lb = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(lb), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(lb, "boxed-list");
    gtk_widget_set_margin_start(lb, 16);
    gtk_widget_set_margin_end(lb, 16);
    gtk_widget_set_margin_top(lb, 12);
    gtk_widget_set_margin_bottom(lb, 16);

    for (int i = 0; i < jlist->count(); ++i) {
        auto ji = std::dynamic_pointer_cast<JavaInstall>(jlist->at(i));
        if (!ji)
            continue;
        GtkWidget* row = adw_action_row_new();
        QString title = QStringLiteral("Java %1 (%2)").arg(ji->id.toString(), ji->arch);
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title.toUtf8().constData());
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), ji->path.toUtf8().constData());

        GtkWidget* useBtn = gtk_button_new_with_label("Use");
        gtk_widget_set_valign(useBtn, GTK_ALIGN_CENTER);
        gtk_widget_add_css_class(useBtn, "suggested-action");
        gtk_widget_add_css_class(useBtn, "pill");

        struct UsePl {
            GtkWidget* row;
            AdwDialog* dlg;
            QString path;
        };
        auto* pl = new UsePl{ javaPathRow, dlg, ji->path };
        g_signal_connect_data(
            useBtn, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer ud) {
                auto* p = static_cast<UsePl*>(ud);
                gtk_editable_set_text(GTK_EDITABLE(p->row), p->path.toUtf8().constData());
                APPLICATION->settings()->set("JavaPath", p->path);
                adw_dialog_force_close(p->dlg);
            }),
            pl, +[](gpointer d, GClosure*) { delete static_cast<UsePl*>(d); }, static_cast<GConnectFlags>(0));
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), useBtn);
        gtk_list_box_append(GTK_LIST_BOX(lb), row);
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), lb);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), scroll);
    adw_dialog_set_child(dlg, tv);
    adw_dialog_present(dlg, GTK_WIDGET(m_window));
}

GtkWidget* GtkSettingsWindow::buildAccountsPage()
{
    GtkWidget* page = adw_preferences_page_new();

    GtkWidget* addGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(addGrp), "Add Account");

    GtkWidget* addRow = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(addRow), "Minecraft Accounts");

    GtkWidget* btnBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(btnBox, GTK_ALIGN_CENTER);

    GtkWidget* msBtn = gtk_button_new_with_label("Add Microsoft");
    gtk_widget_add_css_class(msBtn, "suggested-action");
    gtk_widget_add_css_class(msBtn, "pill");
    g_signal_connect(
        msBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            if (auto acc = GtkMSALoginDialog::runLogin(self->window())) {
                APPLICATION->accounts()->addAccount(acc);
                if (!APPLICATION->accounts()->defaultAccount()) {
                    APPLICATION->accounts()->setDefaultAccount(acc);
                }
            }
        }),
        this);
    gtk_box_append(GTK_BOX(btnBox), msBtn);

    GtkWidget* offBtn = gtk_button_new_with_label("Add Offline");
    gtk_widget_add_css_class(offBtn, "pill");
    g_signal_connect(
        offBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* self = static_cast<GtkSettingsWindow*>(ud);
            if (auto name = GtkDialogService::askOfflineName(self->window(), QStringLiteral("Add Offline Account"),
                                                             QStringLiteral("Choose an offline Minecraft username:"), QString())) {
                auto acc = MinecraftAccount::createOffline(*name);
                APPLICATION->accounts()->addAccount(acc);
                if (!APPLICATION->accounts()->defaultAccount()) {
                    APPLICATION->accounts()->setDefaultAccount(acc);
                }
            }
        }),
        this);
    gtk_box_append(GTK_BOX(btnBox), offBtn);

    adw_action_row_add_suffix(ADW_ACTION_ROW(addRow), btnBox);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(addGrp), addRow);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(addGrp));

    m_accountsGroup = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(m_accountsGroup), "Configured Accounts");
    m_accountsListBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_accountsListBox), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(m_accountsListBox, "boxed-list");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(m_accountsGroup), m_accountsListBox);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(m_accountsGroup));

    rebuildAccountsGroup();
    return page;
}

void GtkSettingsWindow::rebuildAccountsGroup()
{
    if (!m_accountsListBox) {
        return;
    }
    while (GtkWidget* child = gtk_widget_get_first_child(m_accountsListBox)) {
        gtk_list_box_remove(GTK_LIST_BOX(m_accountsListBox), child);
    }

    auto* accounts = APPLICATION->accounts();
    if (!accounts || accounts->count() == 0) {
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "No Accounts Configured");
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), "Use the buttons above to sign in.");
        gtk_list_box_append(GTK_LIST_BOX(m_accountsListBox), row);
        return;
    }

    auto defAcc = accounts->defaultAccount();
    for (int i = 0; i < accounts->count(); ++i) {
        auto acc = accounts->at(i);
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), acc->profileName().toUtf8().constData());
        QString sub = (acc->accountType() == AccountType::Offline ? QStringLiteral("Offline") : QStringLiteral("Microsoft"));
        if (defAcc == acc) {
            sub += QStringLiteral(" • Active Default");
        }
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), sub.toUtf8().constData());

        if (GdkTexture* face = textureForAccountFace(acc, 36)) {
            GtkWidget* img = gtk_image_new_from_paintable(GDK_PAINTABLE(face));
            gtk_image_set_pixel_size(GTK_IMAGE(img), 36);
            adw_action_row_add_prefix(ADW_ACTION_ROW(row), img);
            g_object_unref(face);
        }

        GtkWidget* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_set_valign(actions, GTK_ALIGN_CENTER);

        if (defAcc != acc) {
            GtkWidget* defBtn = gtk_button_new_with_label("Set Default");
            gtk_widget_add_css_class(defBtn, "flat");
            g_object_set_data(G_OBJECT(defBtn), "idx", GINT_TO_POINTER(i));
            g_signal_connect(
                defBtn, "clicked",
                G_CALLBACK(+[](GtkButton* b, gpointer) {
                    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "idx"));
                    if (idx >= 0 && idx < APPLICATION->accounts()->count()) {
                        APPLICATION->accounts()->setDefaultAccount(APPLICATION->accounts()->at(idx));
                    }
                }),
                nullptr);
            gtk_box_append(GTK_BOX(actions), defBtn);
        }

        if (acc->accountType() != AccountType::Offline) {
            GtkWidget* skinBtn = gtk_button_new_with_label("Skins");
            gtk_widget_add_css_class(skinBtn, "flat");
            g_object_set_data(G_OBJECT(skinBtn), "idx", GINT_TO_POINTER(i));
            g_signal_connect(
                skinBtn, "clicked",
                G_CALLBACK(+[](GtkButton* b, gpointer ud) {
                    auto* self = static_cast<GtkSettingsWindow*>(ud);
                    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "idx"));
                    if (idx >= 0 && idx < APPLICATION->accounts()->count()) {
                        GtkSkinManageDialog dlg(self->window(), APPLICATION->accounts()->at(idx));
                        dlg.run();
                    }
                }),
                this);
            gtk_box_append(GTK_BOX(actions), skinBtn);
        }

        GtkWidget* rmBtn = gtk_button_new();
        gtk_button_set_child(GTK_BUTTON(rmBtn),
                             GtkIconPackManager::instance().createIcon(QStringLiteral("delete"), 16, IconTint::Destructive));
        gtk_widget_add_css_class(rmBtn, "flat");
        gtk_widget_add_css_class(rmBtn, "destructive-action");
        gtk_widget_set_tooltip_text(rmBtn, "Remove Account");
        g_object_set_data(G_OBJECT(rmBtn), "idx", GINT_TO_POINTER(i));
        g_signal_connect(
            rmBtn, "clicked",
            G_CALLBACK(+[](GtkButton* b, gpointer) {
                int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "idx"));
                if (idx >= 0 && idx < APPLICATION->accounts()->count()) {
                    APPLICATION->accounts()->removeAccount(APPLICATION->accounts()->index(idx));
                }
            }),
            nullptr);
        gtk_box_append(GTK_BOX(actions), rmBtn);

        adw_action_row_add_suffix(ADW_ACTION_ROW(row), actions);
        gtk_list_box_append(GTK_LIST_BOX(m_accountsListBox), row);
    }
}

GtkWidget* GtkSettingsWindow::buildApisPage()
{
    GtkWidget* page = adw_preferences_page_new();

    GtkWidget* apiGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(apiGrp), "API Keys & Overrides");
    adw_preferences_group_set_description(ADW_PREFERENCES_GROUP(apiGrp), "Leave blank to use Prism Launcher defaults.");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(apiGrp), bindStringEntry("Meta Server URL Override", "MetaURLOverride"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(apiGrp), bindStringEntry("Microsoft Client ID Override", "MSAClientIDOverride"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(apiGrp), bindStringEntry("CurseForge API Key Override", "FlameKeyOverride", true));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(apiGrp), bindStringEntry("Modrinth API Token", "ModrinthToken", true));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(apiGrp), bindStringEntry("Custom User-Agent", "UserAgentOverride"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(apiGrp));

    GtkWidget* pasteGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(pasteGrp), "Log Paste Service");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(pasteGrp), bindStringEntry("Custom Paste API Base URL", "PastebinCustomAPIBase"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(pasteGrp));

    return page;
}

GtkWidget* GtkSettingsWindow::buildToolsPage()
{
    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* grp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp), "External Editors");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp),
                              bindStringEntry("JSON / Text Editor Executable (blank = system default)", "JsonEditor"));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(grp));
    return page;
}

GtkWidget* GtkSettingsWindow::buildProxyPage()
{
    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* grp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp), "Network Proxy");

    m_proxyTypeRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(m_proxyTypeRow), "Proxy Type");
    const char* types[] = { "None", "Default (System)", "SOCKS5", "HTTP", nullptr };
    GtkStringList* tl = gtk_string_list_new(types);
    adw_combo_row_set_model(ADW_COMBO_ROW(m_proxyTypeRow), G_LIST_MODEL(tl));
    g_object_unref(tl);
    QString curType = APPLICATION->settings()->get("ProxyType").toString();
    guint sel = 0;
    if (curType == "Default")
        sel = 1;
    else if (curType == "SOCKS5")
        sel = 2;
    else if (curType == "HTTP")
        sel = 3;
    adw_combo_row_set_selected(ADW_COMBO_ROW(m_proxyTypeRow), sel);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), m_proxyTypeRow);

    m_proxyAddrRow = bindStringEntry("Host / Address", "ProxyAddr");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), m_proxyAddrRow);

    m_proxyPortRow = bindIntSpin("Port", "", "ProxyPort", 1, 65535, 1);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), m_proxyPortRow);

    m_proxyUserRow = bindStringEntry("Username", "ProxyUser");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), m_proxyUserRow);

    m_proxyPassRow = bindStringEntry("Password", "ProxyPass", true);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), m_proxyPassRow);

    GtkWidget* applyRow = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(applyRow), "Apply Proxy Configuration");
    GtkWidget* applyBtn = gtk_button_new_with_label("Apply");
    gtk_widget_set_valign(applyBtn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(applyBtn, "suggested-action");
    gtk_widget_add_css_class(applyBtn, "pill");
    g_signal_connect(applyBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkSettingsWindow*>(ud)->applyProxyFromWidgets(); }), this);
    adw_action_row_add_suffix(ADW_ACTION_ROW(applyRow), applyBtn);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), applyRow);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(grp));
    return page;
}

void GtkSettingsWindow::applyProxyFromWidgets()
{
    const char* keys[] = { "None", "Default", "SOCKS5", "HTTP" };
    guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(m_proxyTypeRow));
    QString type = QString::fromLatin1(keys[idx < 4 ? idx : 0]);
    QString addr = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(m_proxyAddrRow)));
    int port = static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(m_proxyPortRow)));
    QString user = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(m_proxyUserRow)));
    QString pass = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(m_proxyPassRow)));

    APPLICATION->settings()->set("ProxyType", type);
    APPLICATION->updateProxySettings(type, addr, port, user, pass);
}

}  // namespace PrismGtk
