// SPDX-License-Identifier: GPL-3.0-only
#include "GtkMainWindow.h"

#include "Application.h"
#include "BuildConfig.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "InstanceCopyTask.h"
#include "InstanceDirUpdate.h"
#include "InstanceList.h"
#include "InstanceTask.h"
#include "LaunchMode.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/auth/AccountList.h"
#include "news/NewsChecker.h"
#include "settings/SettingsObject.h"
#include "ui/themes/ThemeManager.h"
#include "ui_bridge/UiCallbacks.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkAboutDialog.h"
#include "ui_gtk/dialogs/GtkCopyInstanceDialog.h"
#include "ui_gtk/dialogs/GtkCreateShortcutDialog.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkExportDialog.h"
#include "ui_gtk/dialogs/GtkIconPickerDialog.h"
#include "ui_gtk/dialogs/GtkMSALoginDialog.h"
#include "ui_gtk/dialogs/GtkNewInstanceDialog.h"
#include "ui_gtk/dialogs/GtkNewsDialog.h"
#include "ui_gtk/dialogs/GtkSkinManageDialog.h"
#include "ui_gtk/widgets/GtkAccountOverlay.h"
#include "ui_gtk/widgets/GtkInstanceGrid.h"
#include "ui_gtk/widgets/GtkInstanceInspector.h"
#include "updater/ExternalUpdater.h"

#include <QDir>
#include <QFileInfo>
#include <QUrlQuery>

namespace PrismGtk {

namespace {

GtkWidget* makePopoverAction(const char* iconName, const char* text, GtkWidget* popover, std::function<void()> cb)
{
    GtkWidget* btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(iconName), 16, IconTint::Normal);
    GtkWidget* lbl = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_box_append(GTK_BOX(row), ic);
    gtk_box_append(GTK_BOX(row), lbl);
    gtk_button_set_child(GTK_BUTTON(btn), row);

    struct Payload {
        GtkWidget* pop;
        std::function<void()> fn;
    };
    auto* pl = new Payload{ popover, std::move(cb) };
    g_signal_connect_data(
        btn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* p = static_cast<Payload*>(userData);
            if (p->pop) {
                gtk_popover_popdown(GTK_POPOVER(p->pop));
            }
            if (p->fn) {
                p->fn();
            }
        }),
        pl, +[](gpointer data, GClosure*) { delete static_cast<Payload*>(data); }, static_cast<GConnectFlags>(0));
    return btn;
}

}  // namespace

GtkMainWindow::GtkMainWindow(AdwApplication* app, QObject* parent) : QObject(parent), m_app(app)
{
    m_window = adw_application_window_new(GTK_APPLICATION(app));
    gtk_widget_add_css_class(m_window, "prism-window");
    gtk_window_set_title(GTK_WINDOW(m_window), BuildConfig.LAUNCHER_DISPLAYNAME.toUtf8().constData());
    gtk_window_set_default_size(GTK_WINDOW(m_window), 1080, 700);
    gtk_widget_set_size_request(m_window, 760, 500);

    m_toastOverlay = adw_toast_overlay_new();
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(m_window), m_toastOverlay);

    // Split layout matching the reference design: ~72% Left Instance Pane | ~28% Right Frosted Glass Inspector
    m_splitView = adw_overlay_split_view_new();
    adw_overlay_split_view_set_sidebar_position(ADW_OVERLAY_SPLIT_VIEW(m_splitView), GTK_PACK_END);
    adw_overlay_split_view_set_min_sidebar_width(ADW_OVERLAY_SPLIT_VIEW(m_splitView), 278.0);
    adw_overlay_split_view_set_max_sidebar_width(ADW_OVERLAY_SPLIT_VIEW(m_splitView), 320.0);
    adw_overlay_split_view_set_sidebar_width_fraction(ADW_OVERLAY_SPLIT_VIEW(m_splitView), 0.275);
    adw_overlay_split_view_set_show_sidebar(ADW_OVERLAY_SPLIT_VIEW(m_splitView), TRUE);

    m_grid = std::make_unique<GtkInstanceGrid>(this);
    m_inspector = std::make_unique<GtkInstanceInspector>(this);
    m_accountOverlay = std::make_unique<GtkAccountOverlay>(this);

    adw_overlay_split_view_set_content(ADW_OVERLAY_SPLIT_VIEW(m_splitView), buildLeftPane());
    adw_overlay_split_view_set_sidebar(ADW_OVERLAY_SPLIT_VIEW(m_splitView), m_inspector->widget());
    adw_toast_overlay_set_child(ADW_TOAST_OVERLAY(m_toastOverlay), m_splitView);

    // Wire grid <-> inspector callbacks
    m_grid->setSelectionChangedCallback([this](MinecraftInstance* inst) { m_inspector->setInstance(inst); });
    m_grid->setActivateCallback([this](MinecraftInstance* inst) { actionLaunch(inst); });
    m_grid->setLaunchOfflineCallback([this](MinecraftInstance* inst) { actionLaunch(inst, true); });
    m_grid->setEditCallback([this](MinecraftInstance* inst) { actionEdit(inst); });
    m_grid->setChangeGroupCallback([this](MinecraftInstance* inst) { actionChangeGroup(inst); });
    m_grid->setRenameCallback([this](MinecraftInstance* inst) {
        if (inst) {
            m_inspector->setInstance(inst);
            m_inspector->startInlineRename();
        }
    });
    m_grid->setChangeIconCallback([this](MinecraftInstance* inst) { actionChangeIcon(inst); });
    m_grid->setOpenFolderCallback([this](MinecraftInstance* inst) { actionOpenFolder(inst, QStringLiteral("minecraft")); });
    m_grid->setExportCallback([this](MinecraftInstance* inst, const QString& fmt) { actionExport(inst, fmt); });
    m_grid->setDuplicateCallback([this](MinecraftInstance* inst) { actionDuplicate(inst); });
    m_grid->setShortcutCallback([this](MinecraftInstance* inst) { actionCreateShortcut(inst); });
    m_grid->setDeleteCallback([this](MinecraftInstance* inst) { actionDelete(inst); });
    m_grid->setRenameGroupCallback([this](const QString& grp) { actionRenameGroup(grp); });
    m_grid->setDeleteGroupCallback([this](const QString& grp) { actionDeleteGroup(grp); });
    m_grid->setDropUrlsCallback([this](const QList<QUrl>& urls) { processUrls(urls); });
    m_grid->setAddInstanceCallback([this]() { actionAddInstance(); });

    m_inspector->setLaunchCallback([this](MinecraftInstance* inst) { actionLaunch(inst); });
    m_inspector->setLaunchOfflineCallback([this](MinecraftInstance* inst) { actionLaunch(inst, true); });
    m_inspector->setLaunchDemoCallback([this](MinecraftInstance* inst) { actionLaunch(inst, false, true); });
    m_inspector->setLaunchCustomAccountCallback([this](MinecraftInstance* inst) { actionLaunch(inst, false, false, true); });
    m_inspector->setKillCallback([this](MinecraftInstance* inst) { actionKill(inst); });
    m_inspector->setEditCallback([this](MinecraftInstance* inst) { actionEdit(inst); });
    m_inspector->setOpenFolderCallback([this](MinecraftInstance* inst, const QString& sub) { actionOpenFolder(inst, sub); });
    m_inspector->setExportCallback([this](MinecraftInstance* inst, const QString& fmt) { actionExport(inst, fmt); });
    m_inspector->setDuplicateCallback([this](MinecraftInstance* inst) { actionDuplicate(inst); });
    m_inspector->setShortcutCallback([this](MinecraftInstance* inst) { actionCreateShortcut(inst); });
    m_inspector->setDeleteCallback([this](MinecraftInstance* inst) { actionDelete(inst); });
    m_inspector->setChangeIconCallback([this](MinecraftInstance* inst) { actionChangeIcon(inst); });
    m_inspector->setRenameCallback([this](MinecraftInstance* inst, const QString& name) { actionRename(inst, name); });
    m_inspector->setAddInstanceCallback([this]() { actionAddInstance(); });

    m_accountOverlay->setManageAccountsCallback([] {
        if (auto* ui = PrismUi::UiCallbacks::instance()) {
            ui->showGlobalSettings(QStringLiteral("accounts"));
        }
    });
    m_accountOverlay->setManageSkinsCallback([this] { actionManageSkins(); });
    m_accountOverlay->setAddMicrosoftCallback([this] { actionAddMicrosoftAccount(); });
    m_accountOverlay->setAddOfflineCallback([this] { actionAddOfflineAccount(); });

    // News checker
    if (APPLICATION_DYN && APPLICATION->network() && !BuildConfig.NEWS_RSS_URL.isEmpty()) {
        m_newsChecker.reset(new NewsChecker(APPLICATION->network(), BuildConfig.NEWS_RSS_URL));
        connect(m_newsChecker.get(), &NewsChecker::newsLoaded, this, &GtkMainWindow::updateNewsIndicator);
        m_newsChecker->reloadNews();
    }

    // Keyboard shortcuts
    GtkEventController* keyCtrl = gtk_event_controller_key_new();
    g_signal_connect(
        keyCtrl, "key-pressed",
        G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, gpointer userData) -> gboolean {
            auto* self = static_cast<GtkMainWindow*>(userData);
            const bool ctrl = (state & GDK_CONTROL_MASK) != 0;
            if (ctrl && (keyval == GDK_KEY_f || keyval == GDK_KEY_F)) {
                self->toggleSearchBar();
                return TRUE;
            }
            if (ctrl && (keyval == GDK_KEY_n || keyval == GDK_KEY_N)) {
                self->actionAddInstance();
                return TRUE;
            }
            if (ctrl && keyval == GDK_KEY_comma) {
                if (auto* ui = PrismUi::UiCallbacks::instance()) {
                    ui->showGlobalSettings();
                }
                return TRUE;
            }
            if (ctrl && (keyval == GDK_KEY_z || keyval == GDK_KEY_Z)) {
                self->actionUndoTrash();
                return TRUE;
            }
            if (keyval == GDK_KEY_F2) {
                self->m_inspector->startInlineRename();
                return TRUE;
            }
            if (keyval == GDK_KEY_F5) {
                if (APPLICATION_DYN && APPLICATION->instances()) {
                    APPLICATION->instances()->loadList();
                    self->showToast(QStringLiteral("Instances refreshed"));
                }
                return TRUE;
            }
            if (keyval == GDK_KEY_Escape && gtk_revealer_get_reveal_child(GTK_REVEALER(self->m_searchRevealer))) {
                self->toggleSearchBar();
                return TRUE;
            }
            return FALSE;
        }),
        this);
    gtk_widget_add_controller(m_window, keyCtrl);

    // Sync initial selection to inspector
    m_inspector->setInstance(m_grid->selectedInstance());
    updateCatBackground();
}

GtkMainWindow::~GtkMainWindow() = default;

GtkWidget* GtkMainWindow::buildLeftPane()
{
    GtkWidget* leftBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(leftBox, "prism-main-canvas");
    gtk_widget_set_hexpand(leftBox, TRUE);
    gtk_widget_set_vexpand(leftBox, TRUE);

    gtk_box_append(GTK_BOX(leftBox), buildHeaderBar());

    // Collapsible inline search bar (triggered via Ctrl+F)
    m_searchRevealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(m_searchRevealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    GtkWidget* searchBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(searchBox, 18);
    gtk_widget_set_margin_end(searchBox, 18);
    gtk_widget_set_margin_bottom(searchBox, 6);

    m_searchEntry = gtk_search_entry_new();
    gtk_widget_add_css_class(m_searchEntry, "prism-search-entry");
    gtk_widget_set_hexpand(m_searchEntry, TRUE);
    g_object_set(m_searchEntry, "placeholder-text", "Filter instances...", nullptr);
    g_signal_connect(
        m_searchEntry, "search-changed",
        G_CALLBACK(+[](GtkSearchEntry* entry, gpointer userData) {
            auto* self = static_cast<GtkMainWindow*>(userData);
            const char* txt = gtk_editable_get_text(GTK_EDITABLE(entry));
            self->m_grid->setFilterText(QString::fromUtf8(txt ? txt : ""));
        }),
        this);
    gtk_box_append(GTK_BOX(searchBox), m_searchEntry);
    gtk_revealer_set_child(GTK_REVEALER(m_searchRevealer), searchBox);
    gtk_box_append(GTK_BOX(leftBox), m_searchRevealer);

    // Main canvas overlay: Cat background (optional) + Instance Grid + Floating Bottom-Left Account Bust Pill
    GtkWidget* canvasOverlay = gtk_overlay_new();
    gtk_widget_set_hexpand(canvasOverlay, TRUE);
    gtk_widget_set_vexpand(canvasOverlay, TRUE);

    GtkWidget* gridAndCat = gtk_overlay_new();
    gtk_widget_set_hexpand(gridAndCat, TRUE);
    gtk_widget_set_vexpand(gridAndCat, TRUE);

    // Subtle Cat Easter-egg background picture pinned bottom-right of left canvas
    m_catPicture = gtk_picture_new();
    gtk_widget_set_halign(m_catPicture, GTK_ALIGN_END);
    gtk_widget_set_valign(m_catPicture, GTK_ALIGN_END);
    gtk_widget_set_size_request(m_catPicture, 220, 220);
    gtk_widget_set_opacity(m_catPicture, 0.22);
    gtk_widget_set_can_target(m_catPicture, FALSE);
    gtk_widget_set_visible(m_catPicture, FALSE);

    gtk_overlay_set_child(GTK_OVERLAY(gridAndCat), m_grid->widget());
    gtk_overlay_add_overlay(GTK_OVERLAY(gridAndCat), m_catPicture);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(gridAndCat), m_catPicture, FALSE);

    gtk_overlay_set_child(GTK_OVERLAY(canvasOverlay), gridAndCat);
    gtk_overlay_add_overlay(GTK_OVERLAY(canvasOverlay), m_accountOverlay->widget());

    gtk_box_append(GTK_BOX(leftBox), canvasOverlay);
    return leftBox;
}

GtkWidget* GtkMainWindow::buildHeaderBar()
{
    GtkWidget* handle = gtk_window_handle_new();
    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(bar, "prism-main-header");
    gtk_widget_set_valign(bar, GTK_ALIGN_CENTER);

    // Native Linux start window controls (hidden automatically on GNOME right-handed layout)
    GtkWidget* startControls = gtk_window_controls_new(GTK_PACK_START);
    gtk_widget_set_valign(startControls, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(bar), startControls);

    // Left: Circular frosted News button with unread dot overlay
    GtkWidget* newsOverlay = gtk_overlay_new();
    gtk_widget_set_valign(newsOverlay, GTK_ALIGN_CENTER);
    GtkWidget* newsBtn = gtk_button_new();
    gtk_widget_add_css_class(newsBtn, "prism-pill-btn");
    gtk_widget_add_css_class(newsBtn, "circular");
    gtk_widget_set_valign(newsBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(newsBtn, "Launcher News");
    gtk_widget_set_cursor_from_name(newsBtn, "pointer");
    GtkWidget* newsIc = GtkIconPackManager::instance().createIcon(QStringLiteral("reader"), 18);
    gtk_button_set_child(GTK_BUTTON(newsBtn), newsIc);
    g_signal_connect(newsBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkMainWindow*>(ud)->actionOpenNews(); }),
                     this);
    gtk_overlay_set_child(GTK_OVERLAY(newsOverlay), newsBtn);

    m_newsDot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(m_newsDot, "prism-news-dot");
    gtk_widget_set_halign(m_newsDot, GTK_ALIGN_END);
    gtk_widget_set_valign(m_newsDot, GTK_ALIGN_START);
    gtk_widget_set_can_target(m_newsDot, FALSE);
    gtk_widget_set_visible(m_newsDot, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(newsOverlay), m_newsDot);
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(newsOverlay), m_newsDot, FALSE);
    gtk_box_append(GTK_BOX(bar), newsOverlay);

    // Center draggable spacer
    GtkWidget* spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(bar), spacer);

    // Pill 1: Help menu (? v)
    GtkWidget* helpBtn = gtk_menu_button_new();
    gtk_widget_add_css_class(helpBtn, "prism-pill-menu");
    gtk_widget_set_valign(helpBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(helpBtn, "Help & Community");
    GtkWidget* helpInner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(helpInner, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(helpInner, GTK_ALIGN_CENTER);
    GtkWidget* helpIc = GtkIconPackManager::instance().createIcon(QStringLiteral("help"), 18);
    GtkWidget* helpArr = GtkIconPackManager::instance().createIcon(QStringLiteral("chevron-down"), 12, IconTint::Muted);
    gtk_box_append(GTK_BOX(helpInner), helpIc);
    gtk_box_append(GTK_BOX(helpInner), helpArr);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(helpBtn), helpInner);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(helpBtn), buildHelpPopover());
    gtk_box_append(GTK_BOX(bar), helpBtn);

    // Pill 2: Folders menu ([folder] v)
    GtkWidget* foldersBtn = gtk_menu_button_new();
    gtk_widget_add_css_class(foldersBtn, "prism-pill-menu");
    gtk_widget_set_valign(foldersBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(foldersBtn, "Open Folders");
    GtkWidget* foldersInner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_widget_set_halign(foldersInner, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(foldersInner, GTK_ALIGN_CENTER);
    GtkWidget* foldersIc = GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 18);
    GtkWidget* foldersArr = GtkIconPackManager::instance().createIcon(QStringLiteral("chevron-down"), 12, IconTint::Muted);
    gtk_box_append(GTK_BOX(foldersInner), foldersIc);
    gtk_box_append(GTK_BOX(foldersInner), foldersArr);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(foldersBtn), foldersInner);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(foldersBtn), buildFoldersPopover());
    gtk_box_append(GTK_BOX(bar), foldersBtn);

    // Pill 3: Unified triple-icon glass capsule (Settings | Updates/Refresh | Cat toggle)
    GtkWidget* capsule = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(capsule, "prism-pill-capsule");
    gtk_widget_set_valign(capsule, GTK_ALIGN_CENTER);

    GtkWidget* settingsBtn = gtk_button_new();
    gtk_widget_set_valign(settingsBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(settingsBtn, "Settings (Ctrl+,)");
    gtk_widget_set_cursor_from_name(settingsBtn, "pointer");
    GtkWidget* setIc = GtkIconPackManager::instance().createIcon(QStringLiteral("tune"), 18);
    gtk_button_set_child(GTK_BUTTON(settingsBtn), setIc);
    g_signal_connect(
        settingsBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer) {
            if (auto* ui = PrismUi::UiCallbacks::instance()) {
                ui->showGlobalSettings();
            }
        }),
        nullptr);
    gtk_box_append(GTK_BOX(capsule), settingsBtn);

    GtkWidget* updatesBtn = gtk_button_new();
    gtk_widget_set_valign(updatesBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(updatesBtn, "Check for Updates & Refresh");
    gtk_widget_set_cursor_from_name(updatesBtn, "pointer");
    GtkWidget* updIc = GtkIconPackManager::instance().createIcon(QStringLiteral("download"), 18);
    gtk_button_set_child(GTK_BUTTON(updatesBtn), updIc);
    g_signal_connect(
        updatesBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkMainWindow*>(ud)->actionCheckUpdatesOrRefresh(); }), this);
    gtk_box_append(GTK_BOX(capsule), updatesBtn);

    m_catToggleBtn = gtk_toggle_button_new();
    gtk_widget_set_valign(m_catToggleBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(m_catToggleBtn, "Toggle Cat");
    gtk_widget_set_cursor_from_name(m_catToggleBtn, "pointer");
    GtkWidget* catIc = GtkIconPackManager::instance().createIcon(QStringLiteral("cat"), 18);
    gtk_button_set_child(GTK_BUTTON(m_catToggleBtn), catIc);
    bool catOn = APPLICATION_DYN && APPLICATION->settings() && APPLICATION->settings()->get("TheCat").toBool();
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(m_catToggleBtn), catOn ? TRUE : FALSE);
    g_signal_connect(
        m_catToggleBtn, "toggled",
        G_CALLBACK(+[](GtkToggleButton* btn, gpointer ud) {
            auto* self = static_cast<GtkMainWindow*>(ud);
            bool active = gtk_toggle_button_get_active(btn) == TRUE;
            if (APPLICATION_DYN && APPLICATION->settings()) {
                APPLICATION->settings()->set("TheCat", active);
            }
            self->updateCatBackground();
        }),
        this);
    gtk_box_append(GTK_BOX(capsule), m_catToggleBtn);
    gtk_box_append(GTK_BOX(bar), capsule);

    // Pill 4: Primary Lime Circular Add Instance button
    GtkWidget* addBtn = gtk_button_new();
    gtk_widget_add_css_class(addBtn, "prism-add-btn");
    gtk_widget_set_valign(addBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(addBtn, "Add Instance (Ctrl+N)");
    gtk_widget_set_cursor_from_name(addBtn, "pointer");
    GtkWidget* addIc = GtkIconPackManager::instance().createIcon(QStringLiteral("plus"), 18, IconTint::OnAccent);
    gtk_button_set_child(GTK_BUTTON(addBtn), addIc);
    g_signal_connect(addBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkMainWindow*>(ud)->actionAddInstance(); }), this);
    gtk_box_append(GTK_BOX(bar), addBtn);

    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), bar);
    return handle;
}

GtkWidget* GtkMainWindow::buildHelpPopover()
{
    GtkWidget* pop = gtk_popover_new();
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);

    gtk_box_append(GTK_BOX(box), makePopoverAction("search", "Search Instances (Ctrl+F)", pop, [this] { toggleSearchBar(); }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("terminal", "View Launcher Logs", pop, [] {
                       if (auto* ui = PrismUi::UiCallbacks::instance())
                           ui->showLogWindow();
                   }));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    if (!BuildConfig.WIKI_URL.isEmpty()) {
        gtk_box_append(GTK_BOX(box), makePopoverAction("help", "Prism Launcher Wiki", pop,
                                                       [] { DesktopServices::openUrl(QUrl(BuildConfig.WIKI_URL)); }));
    }
    if (!BuildConfig.BUG_TRACKER_URL.isEmpty()) {
        gtk_box_append(GTK_BOX(box), makePopoverAction("warning", "Report a Bug", pop,
                                                       [] { DesktopServices::openUrl(QUrl(BuildConfig.BUG_TRACKER_URL)); }));
    }
    if (!BuildConfig.DISCORD_URL.isEmpty()) {
        gtk_box_append(GTK_BOX(box), makePopoverAction("chat", "Discord", pop,
                                                       [] { DesktopServices::openUrl(QUrl(BuildConfig.DISCORD_URL)); }));
    }
    if (!BuildConfig.MATRIX_URL.isEmpty()) {
        gtk_box_append(GTK_BOX(box), makePopoverAction("email", "Matrix Space", pop,
                                                       [] { DesktopServices::openUrl(QUrl(BuildConfig.MATRIX_URL)); }));
    }
    if (!BuildConfig.SUBREDDIT_URL.isEmpty()) {
        gtk_box_append(GTK_BOX(box), makePopoverAction("globe", "Reddit", pop,
                                                       [] { DesktopServices::openUrl(QUrl(BuildConfig.SUBREDDIT_URL)); }));
    }
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), makePopoverAction("info", "About Prism Launcher", pop, [this] { actionAbout(); }));

    gtk_popover_set_child(GTK_POPOVER(pop), box);
    return pop;
}

GtkWidget* GtkMainWindow::buildFoldersPopover()
{
    GtkWidget* pop = gtk_popover_new();
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);

    auto openPath = [](const QString& path) {
        FS::ensureFolderPathExists(path);
        DesktopServices::openPath(path);
    };

    gtk_box_append(GTK_BOX(box), makePopoverAction("folder", "Launcher Root Folder", pop, [openPath] {
                       if (APPLICATION_DYN)
                           openPath(APPLICATION->dataRoot());
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("folder", "Instances Folder", pop, [openPath] {
                       if (APPLICATION_DYN && APPLICATION->settings())
                           openPath(APPLICATION->settings()->get("InstanceDir").toString());
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("extensions", "Central Mods Folder", pop, [openPath] {
                       if (APPLICATION_DYN && APPLICATION->settings())
                           openPath(APPLICATION->settings()->get("CentralModsDir").toString());
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("palette", "Icons Folder", pop, [openPath] {
                       if (APPLICATION_DYN && APPLICATION->settings())
                           openPath(APPLICATION->settings()->get("IconsDir").toString());
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("user", "Skins Folder", pop, [openPath] {
                       if (APPLICATION_DYN && APPLICATION->settings())
                           openPath(APPLICATION->settings()->get("SkinsDir").toString());
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("terminal", "Logs Folder", pop, [openPath] {
                       if (APPLICATION_DYN)
                           openPath(FS::PathCombine(APPLICATION->dataRoot(), "logs"));
                   }));
    gtk_box_append(GTK_BOX(box), makePopoverAction("copy", "Templates Folder", pop, [openPath] {
                       if (APPLICATION_DYN && APPLICATION->settings())
                           openPath(APPLICATION->settings()->get("TemplateDir").toString());
                   }));

    gtk_popover_set_child(GTK_POPOVER(pop), box);
    return pop;
}

void GtkMainWindow::present(bool minimized)
{
    gtk_window_present(GTK_WINDOW(m_window));
    if (minimized) {
        gtk_window_minimize(GTK_WINDOW(m_window));
    }
}

void GtkMainWindow::showToast(const QString& message, const QString& actionLabel, std::function<void()> onAction)
{
    AdwToast* toast = adw_toast_new(message.toUtf8().constData());
    adw_toast_set_timeout(toast, 4);
    if (!actionLabel.isEmpty() && onAction) {
        adw_toast_set_button_label(toast, actionLabel.toUtf8().constData());
        auto* fn = new std::function<void()>(std::move(onAction));
        g_signal_connect_data(
            toast, "button-clicked",
            G_CALLBACK(+[](AdwToast*, gpointer ud) {
                auto* f = static_cast<std::function<void()>*>(ud);
                if (f && *f)
                    (*f)();
            }),
            fn, +[](gpointer data, GClosure*) { delete static_cast<std::function<void()>*>(data); }, static_cast<GConnectFlags>(0));
    }
    adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(m_toastOverlay), toast);
}

void GtkMainWindow::refreshThemeDependentUi()
{
    m_grid->rebuild();
    m_inspector->refresh();
    updateCatBackground();
}

void GtkMainWindow::updateCatBackground()
{
    const bool enabled = APPLICATION_DYN && APPLICATION->settings() && APPLICATION->settings()->get("TheCat").toBool();
    if (m_catToggleBtn) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(m_catToggleBtn), enabled ? TRUE : FALSE);
    }
    if (!enabled) {
        gtk_widget_set_visible(m_catPicture, FALSE);
        return;
    }

    QString catPath;
    if (APPLICATION_DYN && APPLICATION->themeManager()) {
        catPath = APPLICATION->themeManager()->getCatPack();
    }
    if (!catPath.isEmpty()) {
        QImage img(catPath);
        if (!img.isNull()) {
            if (GdkTexture* tex = textureFromQImage(img)) {
                gtk_picture_set_paintable(GTK_PICTURE(m_catPicture), GDK_PAINTABLE(tex));
                g_object_unref(tex);
                gtk_widget_set_visible(m_catPicture, TRUE);
                return;
            }
        }
    }
    gtk_widget_set_visible(m_catPicture, FALSE);
}

void GtkMainWindow::updateNewsIndicator()
{
    if (!m_newsChecker || !m_newsDot) {
        return;
    }
    gtk_widget_set_visible(m_newsDot, !m_newsChecker->getNewsEntries().isEmpty() ? TRUE : FALSE);
}

void GtkMainWindow::toggleSearchBar()
{
    bool revealed = gtk_revealer_get_reveal_child(GTK_REVEALER(m_searchRevealer)) == TRUE;
    gtk_revealer_set_reveal_child(GTK_REVEALER(m_searchRevealer), revealed ? FALSE : TRUE);
    if (!revealed) {
        gtk_widget_grab_focus(m_searchEntry);
    } else {
        gtk_editable_set_text(GTK_EDITABLE(m_searchEntry), "");
        m_grid->setFilterText({});
    }
}

void GtkMainWindow::processUrls(const QList<QUrl>& urls)
{
    for (const QUrl& url : urls) {
        if (!url.isValid()) {
            continue;
        }
        if (url.scheme() == BuildConfig.LAUNCHER_APP_BINARY_NAME) {
            QUrlQuery query(url);
            QVariantMap map;
            for (const auto& item : query.queryItems(QUrl::FullyDecoded)) {
                map.insert(item.first, item.second);
            }
            emit APPLICATION->oauthReplyRecieved(map);
            continue;
        }
        actionAddInstance(url.isLocalFile() ? url.toLocalFile() : url.toString());
    }
}

void GtkMainWindow::actionAddInstance(const QString& url, const QMap<QString, QString>& extraInfo)
{
    QString initialGroup;
    if (auto* sel = m_grid->selectedInstance()) {
        initialGroup = APPLICATION->instances()->getInstanceGroup(sel->id());
    }
    GtkNewInstanceDialog dlg(window(), initialGroup, url, extraInfo);
    if (InstanceTask* task = dlg.runAndExtractTask()) {
        runInstanceCreationTask(task);
    }
}

void GtkMainWindow::runInstanceCreationTask(InstanceTask* task)
{
    if (!task) {
        return;
    }
    Task* wrapped = APPLICATION->instances()->wrapInstanceTask(task);
    if (!wrapped) {
        delete task;
        return;
    }
    bool ok = GtkDialogService::runTaskWithProgress(window(), wrapped, QStringLiteral("Creating Instance"));
    if (ok) {
        showToast(QStringLiteral("Instance created"));
    } else if (!wrapped->failReason().isEmpty() && wrapped->getState() != Task::State::AbortedByUser) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Critical;
        req.title = QStringLiteral("Instance Creation Failed");
        req.text = wrapped->failReason();
        GtkDialogService::showMessage(window(), req);
    }
    wrapped->deleteLater();
}

void GtkMainWindow::actionLaunch(MinecraftInstance* inst, bool offline, bool demo, bool customAccount)
{
    if (!inst) {
        return;
    }
    if (inst->isRunning()) {
        if (auto* ui = PrismUi::UiCallbacks::instance()) {
            ui->showInstanceWindow(inst, QStringLiteral("console"));
        }
        return;
    }
    MinecraftAccountPtr acc;
    if (customAccount) {
        auto sel = GtkDialogService::selectAccount(window(), QStringLiteral("Choose which account to launch with:"), false);
        if (!sel.account) {
            return;
        }
        acc = sel.account;
    }
    LaunchMode mode = demo ? LaunchMode::Demo : (offline ? LaunchMode::Offline : LaunchMode::Normal);
    APPLICATION->launch(inst, mode, nullptr, acc);
}

void GtkMainWindow::actionKill(MinecraftInstance* inst)
{
    if (inst && inst->isRunning()) {
        APPLICATION->kill(inst);
    }
}

void GtkMainWindow::actionEdit(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    if (auto* ui = PrismUi::UiCallbacks::instance()) {
        ui->showInstanceWindow(inst);
    }
}

void GtkMainWindow::actionOpenFolder(MinecraftInstance* inst, const QString& sub)
{
    if (!inst) {
        return;
    }
    QString path = inst->gameRoot();
    if (sub == QStringLiteral("root")) {
        path = inst->instanceRoot();
    } else if (sub == QStringLiteral("mods")) {
        path = inst->modsRoot();
    } else if (sub == QStringLiteral("config")) {
        path = inst->instanceConfigFolder();
    } else if (sub == QStringLiteral("screenshots")) {
        path = FS::PathCombine(inst->gameRoot(), "screenshots");
    }
    FS::ensureFolderPathExists(path);
    DesktopServices::openPath(path);
}

void GtkMainWindow::actionExport(MinecraftInstance* inst, const QString& format)
{
    if (!inst) {
        return;
    }
    GtkExportDialog dlg(window(), inst, format);
    if (dlg.run()) {
        showToast(QStringLiteral("Export complete"));
    }
}

void GtkMainWindow::actionDuplicate(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    GtkCopyInstanceDialog dlg(window(), inst);
    if (InstanceTask* task = dlg.runAndExtractTask()) {
        runInstanceCreationTask(task);
    }
}

void GtkMainWindow::actionCreateShortcut(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    GtkCreateShortcutDialog dlg(window(), inst);
    if (dlg.run()) {
        showToast(QStringLiteral("Shortcut created"));
    }
}

void GtkMainWindow::actionDelete(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    PrismUi::MessageRequest req;
    req.severity = PrismUi::MessageSeverity::Critical;
    req.title = QStringLiteral("Delete \"%1\"?").arg(inst->name());
    req.text = QStringLiteral("This instance and its worlds, mods, and configs will be moved to Trash.");
    req.buttons = static_cast<int>(PrismUi::DialogButton::Yes) | static_cast<int>(PrismUi::DialogButton::Cancel);
    req.yesLabel = QStringLiteral("Delete");
    req.defaultButton = PrismUi::DialogButton::Cancel;

    if (GtkDialogService::showMessage(window(), req).button != PrismUi::DialogButton::Yes) {
        return;
    }

    if (!checkLinkedInstances(inst->id(), nullptr, tr("Deleting"))) {
        return;
    }

    const QString name = inst->name();
    if (APPLICATION->instances()->trashInstance(inst->id())) {
        showToast(QStringLiteral("Deleted \"%1\"").arg(name), QStringLiteral("Undo"), [this] { actionUndoTrash(); });
    } else {
        APPLICATION->instances()->deleteInstance(inst->id());
        showToast(QStringLiteral("Deleted \"%1\"").arg(name));
    }
}

void GtkMainWindow::actionUndoTrash()
{
    if (APPLICATION_DYN && APPLICATION->instances() && APPLICATION->instances()->trashedSomething()) {
        if (APPLICATION->instances()->undoTrashInstance()) {
            showToast(QStringLiteral("Restored deleted instance"));
        }
    }
}

void GtkMainWindow::actionChangeIcon(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    GtkIconPickerDialog dlg(window(), inst->iconKey());
    if (auto key = dlg.run()) {
        inst->setIconKey(*key);
        m_inspector->refresh();
        m_grid->rebuild();
    }
}

void GtkMainWindow::actionRename(MinecraftInstance* inst, const QString& newName)
{
    if (!inst || newName.isEmpty() || newName == inst->name()) {
        return;
    }
    const QString oldName = inst->name();
    inst->setName(newName);
    askToUpdateInstanceDirName(inst, oldName, newName, nullptr);
    m_inspector->refresh();
    m_grid->rebuild();
}

void GtkMainWindow::actionChangeGroup(MinecraftInstance* inst)
{
    if (!inst) {
        return;
    }
    const QString current = APPLICATION->instances()->getInstanceGroup(inst->id());
    if (auto grp = GtkDialogService::askTextInput(
            window(), QStringLiteral("Change Group"),
            QStringLiteral("Enter a group name for \"%1\" (leave empty for Ungrouped):").arg(inst->name()), current,
            QStringLiteral("e.g. Modpacks"), QStringLiteral("Move"))) {
        APPLICATION->instances()->setInstanceGroup(inst->id(), *grp);
        m_grid->rebuild();
    }
}

void GtkMainWindow::actionRenameGroup(const QString& group)
{
    if (auto newName = GtkDialogService::askTextInput(
            window(), QStringLiteral("Rename Group"),
            QStringLiteral("Enter a new name for group \"%1\":").arg(group), group, QStringLiteral("Group name"),
            QStringLiteral("Rename"))) {
        if (!newName->isEmpty() && *newName != group) {
            APPLICATION->instances()->renameGroup(group, *newName);
            m_grid->rebuild();
        }
    }
}

void GtkMainWindow::actionDeleteGroup(const QString& group)
{
    PrismUi::MessageRequest req;
    req.severity = PrismUi::MessageSeverity::Warning;
    req.title = QStringLiteral("Delete group \"%1\"?").arg(group);
    req.text = QStringLiteral("Instances in this group will not be deleted; they will move to Ungrouped.");
    req.buttons = static_cast<int>(PrismUi::DialogButton::Yes) | static_cast<int>(PrismUi::DialogButton::Cancel);
    req.yesLabel = QStringLiteral("Delete Group");
    if (GtkDialogService::showMessage(window(), req).button == PrismUi::DialogButton::Yes) {
        APPLICATION->instances()->deleteGroup(group);
        m_grid->rebuild();
    }
}

void GtkMainWindow::actionOpenNews()
{
    if (m_newsDot) {
        gtk_widget_set_visible(m_newsDot, FALSE);
    }
    GtkNewsDialog dlg(window(), m_newsChecker.get());
    dlg.run();
}

void GtkMainWindow::actionManageSkins()
{
    auto acc = APPLICATION->accounts()->defaultAccount();
    if (!acc || acc->accountType() == AccountType::Offline) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Info;
        req.title = QStringLiteral("Microsoft Account Required");
        req.text = QStringLiteral("Skin management requires a signed-in Microsoft account.");
        GtkDialogService::showMessage(window(), req);
        return;
    }
    GtkSkinManageDialog dlg(window(), acc);
    dlg.run();
    m_accountOverlay->refresh();
}

void GtkMainWindow::actionAddMicrosoftAccount()
{
    if (auto acc = GtkMSALoginDialog::runLogin(window())) {
        APPLICATION->accounts()->addAccount(acc);
        APPLICATION->accounts()->setDefaultAccount(acc);
        showToast(QStringLiteral("Signed in as %1").arg(acc->profileName()));
    }
}

void GtkMainWindow::actionAddOfflineAccount()
{
    if (!APPLICATION->accounts()->anyAccountIsValid()) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Info;
        req.title = QStringLiteral("Offline Account Notice");
        req.text = QStringLiteral("Add an offline profile name for local play.");
        GtkDialogService::showMessage(window(), req);
    }
    if (auto name = GtkDialogService::askOfflineName(window(), QStringLiteral("Add Offline Account"),
                                                     QStringLiteral("Choose an offline Minecraft username:"), QString())) {
        auto acc = MinecraftAccount::createOffline(*name);
        APPLICATION->accounts()->addAccount(acc);
        if (!APPLICATION->accounts()->defaultAccount()) {
            APPLICATION->accounts()->setDefaultAccount(acc);
        }
        showToast(QStringLiteral("Added offline account %1").arg(*name));
    }
}

void GtkMainWindow::actionCheckUpdatesOrRefresh()
{
    if (APPLICATION_DYN && APPLICATION->updaterEnabled() && APPLICATION->updater()) {
        APPLICATION->triggerUpdateCheck();
        showToast(QStringLiteral("Checking for updates..."));
    } else if (APPLICATION_DYN && APPLICATION->instances()) {
        APPLICATION->instances()->loadList();
        showToast(QStringLiteral("Refreshed instances"));
    }
}

void GtkMainWindow::actionAbout()
{
    showGtkAboutDialog(window());
}

}  // namespace PrismGtk
