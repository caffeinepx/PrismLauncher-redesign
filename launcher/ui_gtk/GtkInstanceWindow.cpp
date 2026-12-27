// SPDX-License-Identifier: GPL-3.0-only
#include "GtkInstanceWindow.h"

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "GZip.h"
#include "Version.h"
#include "launch/LaunchTask.h"
#include "launch/LogModel.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/ModLoaderType.h"
#include "minecraft/PackProfile.h"
#include "minecraft/WorldList.h"
#include "minecraft/launch/MinecraftTarget.h"
#include "minecraft/mod/DataPackFolderModel.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "minecraft/mod/ResourcePackFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "minecraft/mod/TexturePackFolderModel.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkResourceDownloadDialog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>
#include <cstdint>
#include <memory>
#include <vector>

namespace PrismGtk {

namespace {

GtkWidget* makeOverrideSwitch(SettingsObject* settings, const char* title, const char* key)
{
    GtkWidget* row = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    adw_switch_row_set_active(ADW_SWITCH_ROW(row), settings->get(key).toBool() ? TRUE : FALSE);
    struct Pl {
        SettingsObject* s;
        QString key;
    };
    auto* pl = new Pl{ settings, QString::fromUtf8(key) };
    g_signal_connect_data(
        row, "notify::active",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            auto* p = static_cast<Pl*>(ud);
            p->s->set(p->key, adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) == TRUE);
        }),
        pl, +[](gpointer d, GClosure*) { delete static_cast<Pl*>(d); }, static_cast<GConnectFlags>(0));
    return row;
}

GtkWidget* makeOverrideEntry(SettingsObject* settings, const char* title, const char* key)
{
    GtkWidget* row = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    gtk_editable_set_text(GTK_EDITABLE(row), settings->get(key).toString().toUtf8().constData());
    struct Pl {
        SettingsObject* s;
        QString key;
    };
    auto* pl = new Pl{ settings, QString::fromUtf8(key) };
    g_signal_connect_data(
        row, "changed",
        G_CALLBACK(+[](GtkEditable* ed, gpointer ud) {
            auto* p = static_cast<Pl*>(ud);
            const char* t = gtk_editable_get_text(ed);
            p->s->set(p->key, QString::fromUtf8(t ? t : ""));
        }),
        pl, +[](gpointer d, GClosure*) { delete static_cast<Pl*>(d); }, static_cast<GConnectFlags>(0));
    return row;
}

GtkWidget* makeOverrideSpin(SettingsObject* settings, const char* title, const char* key, double minV, double maxV, double step)
{
    GtkWidget* row = adw_spin_row_new_with_range(minV, maxV, step);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    adw_spin_row_set_value(ADW_SPIN_ROW(row), settings->get(key).toDouble());
    struct Pl {
        SettingsObject* s;
        QString key;
    };
    auto* pl = new Pl{ settings, QString::fromUtf8(key) };
    g_signal_connect_data(
        row, "notify::value",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            auto* p = static_cast<Pl*>(ud);
            p->s->set(p->key, static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(obj))));
        }),
        pl, +[](gpointer d, GClosure*) { delete static_cast<Pl*>(d); }, static_cast<GConnectFlags>(0));
    return row;
}

}  // namespace

GtkInstanceWindow::GtkInstanceWindow(AdwApplication* app, MinecraftInstance* instance, QObject* parent)
    : QObject(parent), m_instance(instance)
{
    m_window = adw_window_new();
    gtk_window_set_application(GTK_WINDOW(m_window), GTK_APPLICATION(app));
    QString winTitle = QStringLiteral("Edit Instance — %1").arg(m_instance->name());
    gtk_window_set_title(GTK_WINDOW(m_window), winTitle.toUtf8().constData());
    gtk_window_set_default_size(GTK_WINDOW(m_window), 1040, 680);
    gtk_widget_set_size_request(m_window, 760, 520);
    gtk_widget_add_css_class(m_window, "prism-window");

    GtkWidget* split = adw_navigation_split_view_new();
    adw_navigation_split_view_set_min_sidebar_width(ADW_NAVIGATION_SPLIT_VIEW(split), 228.0);
    adw_navigation_split_view_set_max_sidebar_width(ADW_NAVIGATION_SPLIT_VIEW(split), 268.0);

    // ---- Sidebar (Frosted glass sidebar + instance header + quick Launch/Kill bar) ----
    GtkWidget* sideTv = adw_toolbar_view_new();
    gtk_widget_add_css_class(sideTv, "prism-sidebar-pane");
    GtkWidget* sideHeader = adw_header_bar_new();
    GtkWidget* instHeaderBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    if (GdkTexture* ic = textureForInstanceIcon(m_instance->iconKey(), 24, 6)) {
        GtkWidget* pic = gtk_image_new_from_paintable(GDK_PAINTABLE(ic));
        gtk_image_set_pixel_size(GTK_IMAGE(pic), 24);
        gtk_box_append(GTK_BOX(instHeaderBox), pic);
        g_object_unref(ic);
    }
    GtkWidget* instTitle = gtk_label_new(m_instance->name().toUtf8().constData());
    gtk_widget_add_css_class(instTitle, "heading");
    gtk_label_set_ellipsize(GTK_LABEL(instTitle), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(instHeaderBox), instTitle);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(sideHeader), instHeaderBox);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(sideTv), sideHeader);

    GtkWidget* sideScroll = gtk_scrolled_window_new();
    m_navList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_navList), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(m_navList, "prism-nav-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sideScroll), m_navList);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(sideTv), sideScroll);

    // Bottom quick Launch / Restart / Kill bar inside sidebar
    GtkWidget* launchBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(launchBar, 12);
    gtk_widget_set_margin_end(launchBar, 12);
    gtk_widget_set_margin_top(launchBar, 8);
    gtk_widget_set_margin_bottom(launchBar, 12);

    m_launchBtn = gtk_button_new_with_label("Launch");
    gtk_widget_add_css_class(m_launchBtn, "suggested-action");
    gtk_widget_add_css_class(m_launchBtn, "pill");
    gtk_widget_set_hexpand(m_launchBtn, TRUE);
    g_signal_connect(m_launchBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* self = static_cast<GtkInstanceWindow*>(ud);
                         APPLICATION->launch(self->m_instance);
                     }),
                     this);

    m_restartBtn = gtk_button_new_with_label("Restart");
    gtk_widget_add_css_class(m_restartBtn, "pill");
    gtk_widget_set_hexpand(m_restartBtn, TRUE);
    gtk_widget_set_visible(m_restartBtn, FALSE);
    g_signal_connect(m_restartBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* self = static_cast<GtkInstanceWindow*>(ud);
                         if (self->m_instance->isRunning()) {
                             self->m_restartQueued = APPLICATION->kill(self->m_instance);
                             self->updateLaunchButtons();
                         }
                     }),
                     this);

    m_killBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(m_killBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("close"), 17));
    gtk_widget_add_css_class(m_killBtn, "circular");
    gtk_widget_set_tooltip_text(m_killBtn, "Kill Instance");
    g_signal_connect(m_killBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* self = static_cast<GtkInstanceWindow*>(ud);
                         APPLICATION->kill(self->m_instance);
                     }),
                     this);

    gtk_box_append(GTK_BOX(launchBar), m_launchBtn);
    gtk_box_append(GTK_BOX(launchBar), m_restartBtn);
    gtk_box_append(GTK_BOX(launchBar), m_killBtn);
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(sideTv), launchBar);

    AdwNavigationPage* sideNav = adw_navigation_page_new(sideTv, "Instance");
    adw_navigation_split_view_set_sidebar(ADW_NAVIGATION_SPLIT_VIEW(split), sideNav);

    // ---- Content Area ----
    GtkWidget* contentTv = adw_toolbar_view_new();
    gtk_widget_add_css_class(contentTv, "prism-main-canvas");
    GtkWidget* contentHeader = adw_header_bar_new();
    m_headerTitle = gtk_label_new("Minecraft Log");
    gtk_widget_add_css_class(m_headerTitle, "heading");
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(contentHeader), m_headerTitle);

    GtkWidget* openFolderBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(openFolderBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 17));
    gtk_widget_set_tooltip_text(openFolderBtn, "Open Instance Folder");
    g_signal_connect(openFolderBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* self = static_cast<GtkInstanceWindow*>(ud);
                         DesktopServices::openPath(self->m_instance->gameRoot());
                     }),
                     this);
    adw_header_bar_pack_end(ADW_HEADER_BAR(contentHeader), openFolderBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(contentTv), contentHeader);

    m_stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(m_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(m_stack), 120);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(contentTv), m_stack);

    AdwNavigationPage* contentNav = adw_navigation_page_new(contentTv, "Editor");
    adw_navigation_split_view_set_content(ADW_NAVIGATION_SPLIT_VIEW(split), contentNav);
    adw_window_set_content(ADW_WINDOW(m_window), split);

    // Register all instance pages
    struct PageDef {
        const char* id;
        const char* title;
        const char* icon;
        GtkWidget* widget;
    };
    const std::vector<PageDef> pages = {
        { "console", "Minecraft Log", "terminal", buildConsolePage() },
        { "version", "Version", "download", buildVersionPage() },
        { "mods", "Mods", "extensions",
          buildResourceFolderPage(m_instance->loaderModList(), QStringLiteral("Mods"), ModPlatform::ResourceType::Mod, true) },
        { "resourcepacks", "Resource Packs", "palette",
          buildResourceFolderPage(m_instance->resourcePackList(), QStringLiteral("Resource Packs"),
                                  ModPlatform::ResourceType::ResourcePack, true) },
        { "shaderpacks", "Shader Packs", "magic",
          buildResourceFolderPage(m_instance->shaderPackList(), QStringLiteral("Shader Packs"),
                                  ModPlatform::ResourceType::ShaderPack, true) },
        { "texturepacks", "Texture Packs", "brush",
          buildResourceFolderPage(m_instance->texturePackList(), QStringLiteral("Texture Packs"),
                                  ModPlatform::ResourceType::TexturePack, true) },
        { "notes", "Notes", "rename", buildNotesPage() },
        { "worlds", "Worlds", "globe", buildWorldsPage() },
        { "screenshots", "Screenshots", "screenshot", buildScreenshotsPage() },
        { "settings", "Settings", "settings", buildSettingsPage() },
        { "otherlogs", "Other Logs", "reader", buildOtherLogsPage() },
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
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            const char* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-id"));
            const char* title = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-title"));
            if (id) {
                gtk_stack_set_visible_child_name(GTK_STACK(self->m_stack), id);
                if (g_strcmp0(id, "screenshots") == 0)
                    self->refreshScreenshots();
                else if (g_strcmp0(id, "otherlogs") == 0)
                    self->refreshOtherLogs();
                else if (g_strcmp0(id, "worlds") == 0)
                    self->refreshWorldsList();
            }
            if (title)
                gtk_label_set_text(GTK_LABEL(self->m_headerTitle), title);
        }),
        this);

    if (GtkListBoxRow* first = gtk_list_box_get_row_at_index(GTK_LIST_BOX(m_navList), 1)) {
        gtk_list_box_select_row(GTK_LIST_BOX(m_navList), first);
    }

    // Track instance launch/running state
    attachLaunchTask(m_instance->getLaunchTask());
    connect(m_instance, &BaseInstance::launchTaskChanged, this, &GtkInstanceWindow::attachLaunchTask);
    connect(m_instance, &BaseInstance::runningStatusChanged, this, [this](bool running) {
        updateLaunchButtons();
        if (running) {
            present(QStringLiteral("console"));
        } else if (m_restartQueued) {
            m_restartQueued = false;
            QTimer::singleShot(0, this, [this] { APPLICATION->launch(m_instance); });
        }
    });
    connect(m_instance, &BaseInstance::statusChanged, this, [this](BaseInstance::Status, BaseInstance::Status st) {
        if (st == BaseInstance::Status::Gone) {
            closeWindow();
        }
    });

    g_signal_connect(
        m_window, "close-request",
        G_CALLBACK(+[](GtkWindow*, gpointer ud) -> gboolean {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            self->saveAll();
            emit self->closed(self->instanceId());
            return FALSE;
        }),
        this);

    updateLaunchButtons();
}

GtkInstanceWindow::~GtkInstanceWindow() = default;

QString GtkInstanceWindow::instanceId() const
{
    return m_instance ? m_instance->id() : QString();
}

void GtkInstanceWindow::present(const QString& pageId)
{
    if (!pageId.isEmpty()) {
        QString target = (pageId == "log") ? QStringLiteral("console") : pageId;
        int i = 0;
        while (GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(m_navList), i++)) {
            const char* id = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "page-id"));
            if (id && target == QString::fromUtf8(id)) {
                gtk_list_box_select_row(GTK_LIST_BOX(m_navList), row);
                break;
            }
        }
    }
    gtk_window_present(GTK_WINDOW(m_window));
}

bool GtkInstanceWindow::saveAll()
{
    if (m_notesView && m_instance) {
        GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(m_notesView));
        GtkTextIter s, e;
        gtk_text_buffer_get_bounds(buf, &s, &e);
        char* txt = gtk_text_buffer_get_text(buf, &s, &e, FALSE);
        m_instance->setNotes(QString::fromUtf8(txt ? txt : ""));
        g_free(txt);
    }
    if (m_instance) {
        m_instance->saveNow();
    }
    return true;
}

void GtkInstanceWindow::closeWindow()
{
    if (m_window) {
        gtk_window_close(GTK_WINDOW(m_window));
    }
}

void GtkInstanceWindow::updateLaunchButtons()
{
    const bool running = m_instance && m_instance->isRunning();
    gtk_widget_set_visible(m_launchBtn, running ? FALSE : TRUE);
    gtk_widget_set_visible(m_restartBtn, running ? TRUE : FALSE);
    gtk_widget_set_sensitive(m_launchBtn, (m_instance && m_instance->canLaunch()) ? TRUE : FALSE);
    gtk_widget_set_sensitive(m_restartBtn, (running && !m_restartQueued) ? TRUE : FALSE);
    gtk_widget_set_sensitive(m_killBtn, running ? TRUE : FALSE);
    if (running)
        gtk_widget_add_css_class(m_killBtn, "destructive-action");
    else
        gtk_widget_remove_css_class(m_killBtn, "destructive-action");
}

void GtkInstanceWindow::attachLaunchTask(LaunchTask* task)
{
    if (m_launchTask && m_launchTask->getLogModel()) {
        disconnect(m_launchTask->getLogModel().get(), nullptr, this, nullptr);
    }
    m_launchTask = task;
    if (m_launchTask && m_launchTask->getLogModel()) {
        auto* lm = m_launchTask->getLogModel().get();
        connect(lm, &QAbstractItemModel::rowsInserted, this, &GtkInstanceWindow::refreshConsoleText);
        connect(lm, &QAbstractItemModel::modelReset, this, &GtkInstanceWindow::refreshConsoleText);
    }
    refreshConsoleText();
}

GtkWidget* GtkInstanceWindow::buildConsolePage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 14);

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    m_consoleSearch = gtk_search_entry_new();
    gtk_widget_add_css_class(m_consoleSearch, "prism-search-entry");
    gtk_widget_set_hexpand(m_consoleSearch, TRUE);
    g_object_set(m_consoleSearch, "placeholder-text", "Search console output...", nullptr);
    g_signal_connect(
        m_consoleSearch, "search-changed",
        G_CALLBACK(+[](GtkSearchEntry* e, gpointer ud) {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            const char* t = gtk_editable_get_text(GTK_EDITABLE(e));
            self->m_consoleFilter = QString::fromUtf8(t ? t : "").trimmed();
            self->refreshConsoleText();
        }),
        this);
    gtk_box_append(GTK_BOX(bar), m_consoleSearch);

    GtkWidget* copyBtn = gtk_button_new_with_label("Copy");
    gtk_widget_add_css_class(copyBtn, "pill");
    auto onConsoleCopy = +[](GtkButton* b, gpointer ud) {
        auto* self = static_cast<GtkInstanceWindow*>(ud);
        GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(self->m_consoleView));
        GtkTextIter s;
        GtkTextIter e;
        gtk_text_buffer_get_bounds(buf, &s, &e);
        char* txt = gtk_text_buffer_get_text(buf, &s, &e, FALSE);
        gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)), txt ? txt : "");
        g_free(txt);
    };
    g_signal_connect(copyBtn, "clicked", G_CALLBACK(onConsoleCopy), this);
    gtk_box_append(GTK_BOX(bar), copyBtn);

    GtkWidget* clearBtn = gtk_button_new_with_label("Clear");
    gtk_widget_add_css_class(clearBtn, "pill");
    g_signal_connect(
        clearBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            if (self->m_launchTask && self->m_launchTask->getLogModel()) {
                self->m_launchTask->getLogModel()->clear();
            }
            self->refreshConsoleText();
        }),
        this);
    gtk_box_append(GTK_BOX(bar), clearBtn);
    gtk_box_append(GTK_BOX(box), bar);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_consoleView = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(m_consoleView), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(m_consoleView), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(m_consoleView), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(m_consoleView, "prism-log-view");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_consoleView);
    gtk_box_append(GTK_BOX(box), scroll);
    return box;
}

void GtkInstanceWindow::refreshConsoleText()
{
    if (!m_consoleView)
        return;
    GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(m_consoleView));
    if (!m_launchTask || !m_launchTask->getLogModel()) {
        gtk_text_buffer_set_text(buf, "Instance is not currently running. Press Launch to view live Minecraft output.", -1);
        return;
    }
    auto* lm = m_launchTask->getLogModel().get();
    QString text;
    const int rows = lm->rowCount();
    const int startRow = std::max(0, rows - 3000);
    for (int i = startRow; i < rows; ++i) {
        QString line = lm->data(lm->index(i, 0), Qt::DisplayRole).toString();
        if (!m_consoleFilter.isEmpty() && !line.contains(m_consoleFilter, Qt::CaseInsensitive))
            continue;
        text += line;
        text += '\n';
    }
    QByteArray utf8 = text.toUtf8();
    gtk_text_buffer_set_text(buf, utf8.constData(), utf8.size());
}

GtkWidget* GtkInstanceWindow::buildVersionPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(box, 18);
    gtk_widget_set_margin_end(box, 18);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 16);

    GtkWidget* actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* installLoaderBtn = gtk_button_new_with_label("Install Mod Loader");
    gtk_widget_add_css_class(installLoaderBtn, "suggested-action");
    gtk_widget_add_css_class(installLoaderBtn, "pill");
    g_signal_connect(installLoaderBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkInstanceWindow*>(ud)->openInstallLoaderDialog(); }), this);
    gtk_box_append(GTK_BOX(actions), installLoaderBtn);

    GtkWidget* changeMcBtn = gtk_button_new_with_label("Change Minecraft Version");
    gtk_widget_add_css_class(changeMcBtn, "pill");
    g_signal_connect(changeMcBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<GtkInstanceWindow*>(ud)->openChangeMcVersionDialog(); }),
                     this);
    gtk_box_append(GTK_BOX(actions), changeMcBtn);

    GtkWidget* addJarBtn = gtk_button_new_with_label("Add to Minecraft.jar");
    gtk_widget_add_css_class(addJarBtn, "pill");
    g_signal_connect(
        addJarBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            if (auto path = GtkDialogService::askOpenFile(self->window(), QStringLiteral("Add Jar Mod"),
                                                          QStringLiteral("Jar/Zip"), { "*.jar", "*.zip" })) {
                self->m_instance->getPackProfile()->installJarMods({ *path });
                self->refreshVersionList();
            }
        }),
        this);
    gtk_box_append(GTK_BOX(actions), addJarBtn);
    gtk_box_append(GTK_BOX(box), actions);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_versionList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_versionList), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(m_versionList, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_versionList);
    gtk_box_append(GTK_BOX(box), scroll);

    if (auto* profile = m_instance->getPackProfile()) {
        connect(profile, &QAbstractItemModel::modelReset, this, &GtkInstanceWindow::refreshVersionList);
        connect(profile, &QAbstractItemModel::rowsInserted, this, &GtkInstanceWindow::refreshVersionList);
        connect(profile, &QAbstractItemModel::rowsRemoved, this, &GtkInstanceWindow::refreshVersionList);
        connect(profile, &QAbstractItemModel::dataChanged, this, [this]() { refreshVersionList(); });
    }

    refreshVersionList();
    return box;
}

void GtkInstanceWindow::refreshVersionList()
{
    if (!m_versionList)
        return;
    while (GtkWidget* c = gtk_widget_get_first_child(m_versionList)) {
        gtk_list_box_remove(GTK_LIST_BOX(m_versionList), c);
    }
    auto profile = m_instance->getPackProfile();
    if (!profile)
        return;

    for (int i = 0; i < profile->rowCount(); ++i) {
        auto comp = profile->getComponent(static_cast<size_t>(i));
        if (!comp)
            continue;
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), comp->getName().toUtf8().constData());
        QString sub = QStringLiteral("Version %1  •  %2").arg(comp->getVersion(), comp->getID());
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), sub.toUtf8().constData());

        if (comp->isRemovable()) {
            GtkWidget* rmBtn = gtk_button_new();
            gtk_button_set_child(GTK_BUTTON(rmBtn),
                                 GtkIconPackManager::instance().createIcon(QStringLiteral("delete"), 16, IconTint::Destructive));
            gtk_widget_set_valign(rmBtn, GTK_ALIGN_CENTER);
            gtk_widget_add_css_class(rmBtn, "flat");
            gtk_widget_add_css_class(rmBtn, "destructive-action");
            g_object_set_data(G_OBJECT(rmBtn), "comp-idx", GINT_TO_POINTER(i));
            g_signal_connect(
                rmBtn, "clicked",
                G_CALLBACK(+[](GtkButton* b, gpointer ud) {
                    auto* self = static_cast<GtkInstanceWindow*>(ud);
                    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "comp-idx"));
                    self->m_instance->getPackProfile()->remove(idx);
                    self->refreshVersionList();
                }),
                this);
            adw_action_row_add_suffix(ADW_ACTION_ROW(row), rmBtn);
        }
        gtk_list_box_append(GTK_LIST_BOX(m_versionList), row);
    }
}

void GtkInstanceWindow::openInstallLoaderDialog()
{
    AdwDialog* dlg = adw_dialog_new();
    adw_dialog_set_title(dlg, "Install Mod Loader");
    adw_dialog_set_content_width(dlg, 480);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* hdr = adw_header_bar_new();
    GtkWidget* installBtn = gtk_button_new_with_label("Install");
    gtk_widget_add_css_class(installBtn, "suggested-action");
    gtk_widget_set_sensitive(installBtn, FALSE);
    adw_header_bar_pack_end(ADW_HEADER_BAR(hdr), installBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), hdr);

    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* grp = adw_preferences_group_new();

    std::vector<ModLoaderType> loaders;
    GtkStringList* ll = gtk_string_list_new(nullptr);
    for (const auto l : ModLoaderType::all()) {
        if (l.componentId().has_value()) {
            loaders.push_back(l);
            gtk_string_list_append(ll, l.displayName().toUtf8().constData());
        }
    }

    GtkWidget* loaderRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(loaderRow), "Loader");
    adw_combo_row_set_model(ADW_COMBO_ROW(loaderRow), G_LIST_MODEL(ll));
    g_object_unref(ll);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), loaderRow);

    GtkWidget* verRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(verRow), "Version");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(verRow), "Loading versions...");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), verRow);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(grp));
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), page);
    adw_dialog_set_child(dlg, tv);

    struct LoaderState {
        bool alive = true;
        GMainLoop* loop = nullptr;
        AdwDialog* dlg = nullptr;
        MinecraftInstance* inst = nullptr;
        GtkWidget* loaderRow = nullptr;
        GtkWidget* verRow = nullptr;
        GtkWidget* installBtn = nullptr;
        std::vector<ModLoaderType> loaders;
        QString selectedUid;
        QStringList versions;
        Task::Ptr activeTask;
        uint64_t gen = 0;
        QObject ctx;
    };

    auto st = std::make_shared<LoaderState>();
    st->loop = g_main_loop_new(nullptr, FALSE);
    st->dlg = dlg;
    st->inst = m_instance;
    st->loaderRow = loaderRow;
    st->verRow = verRow;
    st->installBtn = installBtn;
    st->loaders = std::move(loaders);

    auto populateVers = [weak = std::weak_ptr<LoaderState>(st)]() {
        auto s = weak.lock();
        if (!s || !s->alive || s->loaders.empty()) {
            return;
        }
        const uint64_t gen = ++s->gen;
        guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(s->loaderRow));
        if (idx >= s->loaders.size()) {
            idx = 0;
        }
        const ModLoaderType loader = s->loaders[idx];
        const auto compId = loader.componentId();
        if (!compId.has_value()) {
            return;
        }
        s->selectedUid = compId.value();

        const QString mcVer = s->inst->getPackProfile()->getComponentVersion(QStringLiteral("net.minecraft"));
        if (const auto minVer = loader.minGameVersion(); minVer.has_value() && !mcVer.isEmpty() && Version(mcVer) < minVer.value()) {
            s->versions.clear();
            adw_combo_row_set_model(ADW_COMBO_ROW(s->verRow), nullptr);
            QString msg = QStringLiteral("%1 requires Minecraft %2+").arg(loader.displayName(), minVer->toString());
            adw_action_row_set_subtitle(ADW_ACTION_ROW(s->verRow), msg.toUtf8().constData());
            gtk_widget_set_sensitive(s->installBtn, FALSE);
            return;
        }

        auto vlist = APPLICATION->metadataIndex()->get(s->selectedUid);
        auto fill = [weak, gen, vlist, loader, mcVer]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->gen != gen || !vlist) {
                return;
            }
            stLock->versions.clear();
            GtkStringList* sl = gtk_string_list_new(nullptr);
            guint recIdx = 0;
            bool foundRec = false;

            for (int i = 0; i < vlist->count(); ++i) {
                QModelIndex mi = vlist->index(i, 0);
                const QString parentVer = vlist->data(mi, BaseVersionList::ParentVersionRole).toString();
                if (!mcVer.isEmpty() && !parentVer.isEmpty() && parentVer != mcVer) {
                    continue;
                }
                auto v = vlist->at(i);
                if (!v) {
                    continue;
                }
                const bool rec = vlist->data(mi, BaseVersionList::RecommendedRole).toBool();
                QString lbl = v->descriptor();
                if (rec) {
                    lbl += QStringLiteral("  ★ Recommended");
                    if (!foundRec) {
                        recIdx = static_cast<guint>(stLock->versions.size());
                        foundRec = true;
                    }
                }
                stLock->versions << v->descriptor();
                gtk_string_list_append(sl, lbl.toUtf8().constData());
                if (stLock->versions.size() >= 100) {
                    break;
                }
            }

            adw_combo_row_set_model(ADW_COMBO_ROW(stLock->verRow), G_LIST_MODEL(sl));
            g_object_unref(sl);

            if (stLock->versions.isEmpty()) {
                QString msg = QStringLiteral("No %1 versions available for Minecraft %2").arg(loader.displayName(), mcVer);
                adw_action_row_set_subtitle(ADW_ACTION_ROW(stLock->verRow), msg.toUtf8().constData());
                gtk_widget_set_sensitive(stLock->installBtn, FALSE);
            } else {
                adw_combo_row_set_selected(ADW_COMBO_ROW(stLock->verRow), recIdx);
                QString msg = QStringLiteral("%1 compatible version(s) found").arg(stLock->versions.size());
                adw_action_row_set_subtitle(ADW_ACTION_ROW(stLock->verRow), msg.toUtf8().constData());
                gtk_widget_set_sensitive(stLock->installBtn, TRUE);
            }
        };

        if (vlist->isLoaded() && vlist->count() > 0) {
            fill();
            return;
        }

        adw_combo_row_set_model(ADW_COMBO_ROW(s->verRow), nullptr);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(s->verRow), "Fetching versions...");
        gtk_widget_set_sensitive(s->installBtn, FALSE);

        // Keep activeTask alive on LoaderState so SequentialTask completes!
        s->activeTask = vlist->getLoadTask();
        if (s->activeTask) {
            QObject::connect(s->activeTask.get(), &Task::succeeded, &s->ctx, [weak, gen, fill]() {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive || stLock->gen != gen) {
                    return;
                }
                stLock->activeTask.reset();
                fill();
            });
            QObject::connect(s->activeTask.get(), &Task::failed, &s->ctx, [weak, gen](const QString& err) {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive || stLock->gen != gen) {
                    return;
                }
                stLock->activeTask.reset();
                QString msg = QStringLiteral("Failed: %1").arg(err);
                adw_action_row_set_subtitle(ADW_ACTION_ROW(stLock->verRow), msg.toUtf8().constData());
            });
            if (!s->activeTask->isRunning()) {
                s->activeTask->start();
            }
        }
    };

    struct Wrap {
        std::shared_ptr<LoaderState> st;
        std::function<void()> fn;
    };
    Wrap w{ st, populateVers };

    g_signal_connect(loaderRow, "notify::selected", G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) {
                         static_cast<Wrap*>(ud)->fn();
                     }),
                     &w);
    g_signal_connect(installBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* wr = static_cast<Wrap*>(ud);
                         auto s = wr->st;
                         guint vidx = adw_combo_row_get_selected(ADW_COMBO_ROW(s->verRow));
                         if (vidx < static_cast<guint>(s->versions.size())) {
                             s->inst->getPackProfile()->setComponentVersion(s->selectedUid, s->versions[static_cast<int>(vidx)], true);
                             s->inst->getPackProfile()->resolve(Net::Mode::Online);
                         }
                         adw_dialog_force_close(s->dlg);
                     }),
                     &w);
    g_signal_connect(dlg, "closed",
                     G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         auto* wr = static_cast<Wrap*>(ud);
                         wr->st->alive = false;
                         if (wr->st->activeTask && wr->st->activeTask->isRunning()) {
                             wr->st->activeTask->abort();
                         }
                         g_main_loop_quit(wr->st->loop);
                     }),
                     &w);

    populateVers();
    adw_dialog_present(dlg, GTK_WIDGET(m_window));
    g_main_loop_run(st->loop);
    g_main_loop_unref(st->loop);
    refreshVersionList();
}

void GtkInstanceWindow::openChangeMcVersionDialog()
{
    auto vlist = APPLICATION->metadataIndex()->get(QStringLiteral("net.minecraft"));
    if (!vlist->isLoaded()) {
        if (auto t = vlist->getLoadTask()) {
            GtkDialogService::runTaskWithProgress(window(), t.get(), QStringLiteral("Loading Minecraft Versions"));
        }
    }
    QStringList vers;
    for (int i = 0; i < vlist->count() && vers.size() < 80; ++i) {
        auto v = vlist->at(i);
        if (v && v->typeString() == "release") {
            vers << v->descriptor();
        }
    }
    if (vers.isEmpty())
        return;

    AdwDialog* dlg = adw_dialog_new();
    adw_dialog_set_title(dlg, "Change Minecraft Version");
    adw_dialog_set_content_width(dlg, 400);
    adw_dialog_set_content_height(dlg, 460);

    GtkWidget* tv = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), adw_header_bar_new());
    GtkWidget* scroll = gtk_scrolled_window_new();
    GtkWidget* lb = gtk_list_box_new();
    gtk_widget_add_css_class(lb, "boxed-list");
    gtk_widget_set_margin_start(lb, 16);
    gtk_widget_set_margin_end(lb, 16);
    gtk_widget_set_margin_top(lb, 10);
    gtk_widget_set_margin_bottom(lb, 16);

    for (const QString& v : vers) {
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), v.toUtf8().constData());
        GtkWidget* pick = gtk_button_new_with_label("Select");
        gtk_widget_set_valign(pick, GTK_ALIGN_CENTER);
        gtk_widget_add_css_class(pick, "pill");
        struct PickPl {
            GtkInstanceWindow* win;
            AdwDialog* dlg;
            QString ver;
        };
        auto* pl = new PickPl{ this, dlg, v };
        g_signal_connect_data(
            pick, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer ud) {
                auto* p = static_cast<PickPl*>(ud);
                p->win->m_instance->getPackProfile()->setComponentVersion(QStringLiteral("net.minecraft"), p->ver, true);
                p->win->m_instance->getPackProfile()->resolve(Net::Mode::Online);
                p->win->refreshVersionList();
                adw_dialog_force_close(p->dlg);
            }),
            pl, +[](gpointer d, GClosure*) { delete static_cast<PickPl*>(d); }, static_cast<GConnectFlags>(0));
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), pick);
        gtk_list_box_append(GTK_LIST_BOX(lb), row);
    }
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), lb);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), scroll);
    adw_dialog_set_child(dlg, tv);
    adw_dialog_present(dlg, GTK_WIDGET(m_window));
}

GtkWidget* GtkInstanceWindow::buildResourceFolderPage(ResourceFolderModel* model,
                                                      const QString& title,
                                                      ModPlatform::ResourceType downloadType,
                                                      bool allowDownload)
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 14);

    if (!model) {
        GtkWidget* status = adw_status_page_new();
        adw_status_page_set_title(ADW_STATUS_PAGE(status), "Unavailable");
        gtk_box_append(GTK_BOX(box), status);
        return box;
    }

    model->startWatching();
    model->update();

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* search = gtk_search_entry_new();
    gtk_widget_add_css_class(search, "prism-search-entry");
    gtk_widget_set_hexpand(search, TRUE);
    QString ph = QStringLiteral("Filter %1...").arg(title.toLower());
    g_object_set(search, "placeholder-text", ph.toUtf8().constData(), nullptr);
    gtk_box_append(GTK_BOX(bar), search);

    if (allowDownload) {
        GtkWidget* dlBtn = gtk_button_new_with_label("Download");
        gtk_widget_add_css_class(dlBtn, "suggested-action");
        gtk_widget_add_css_class(dlBtn, "pill");
        struct DlPl {
            GtkInstanceWindow* win;
            ResourceFolderModel* model;
            ModPlatform::ResourceType type;
        };
        auto* pl = new DlPl{ this, model, downloadType };
        g_signal_connect_data(
            dlBtn, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer ud) {
                auto* p = static_cast<DlPl*>(ud);
                GtkResourceDownloadDialog dlg(p->win->window(), p->win->m_instance, p->model, p->type);
                dlg.run();
            }),
            pl, +[](gpointer d, GClosure*) { delete static_cast<DlPl*>(d); }, static_cast<GConnectFlags>(0));
        gtk_box_append(GTK_BOX(bar), dlBtn);
    }

    GtkWidget* addBtn = gtk_button_new_with_label("Add File");
    gtk_widget_add_css_class(addBtn, "pill");
    struct AddPl {
        GtkInstanceWindow* win;
        ResourceFolderModel* model;
    };
    auto* apl = new AddPl{ this, model };
    g_signal_connect_data(
        addBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* p = static_cast<AddPl*>(ud);
            if (auto path = GtkDialogService::askOpenFile(p->win->window(), QStringLiteral("Add File"))) {
                p->model->installResource(*path);
                p->model->update();
            }
        }),
        apl, +[](gpointer d, GClosure*) { delete static_cast<AddPl*>(d); }, static_cast<GConnectFlags>(0));
    gtk_box_append(GTK_BOX(bar), addBtn);

    GtkWidget* folderBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(folderBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 17));
    gtk_widget_set_tooltip_text(folderBtn, "Open Folder");
    g_signal_connect(
        folderBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* m = static_cast<ResourceFolderModel*>(ud);
            FS::ensureFolderPathExists(m->dir().absolutePath());
            DesktopServices::openPath(m->dir().absolutePath());
        }),
        model);
    gtk_box_append(GTK_BOX(bar), folderBtn);
    gtk_box_append(GTK_BOX(box), bar);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget* listBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(listBox), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(listBox, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), listBox);
    gtk_box_append(GTK_BOX(box), scroll);

    struct FolderState {
        ResourceFolderModel* model;
        GtkWidget* listBox;
        GtkWidget* search;
    };
    auto* fst = new FolderState{ model, listBox, search };
    g_object_set_data_full(G_OBJECT(box), "folder-state", fst, +[](gpointer d) { delete static_cast<FolderState*>(d); });

    auto rebuildList = [fst]() {
        while (GtkWidget* c = gtk_widget_get_first_child(fst->listBox)) {
            gtk_list_box_remove(GTK_LIST_BOX(fst->listBox), c);
        }
        const char* ftxt = gtk_editable_get_text(GTK_EDITABLE(fst->search));
        QString filter = QString::fromUtf8(ftxt ? ftxt : "").trimmed();

        int shown = 0;
        for (int i = 0; i < fst->model->rowCount(); ++i) {
            const Resource& res = fst->model->at(i);
            QString name = res.name().isEmpty() ? res.fileinfo().fileName() : res.name();
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive) &&
                !res.fileinfo().fileName().contains(filter, Qt::CaseInsensitive)) {
                continue;
            }
            shown++;
            GtkWidget* row = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), name.toUtf8().constData());
            adw_action_row_set_subtitle(ADW_ACTION_ROW(row), res.fileinfo().fileName().toUtf8().constData());

            GtkWidget* sw = gtk_switch_new();
            gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
            gtk_switch_set_active(GTK_SWITCH(sw), res.enabled() ? TRUE : FALSE);
            struct TogglePl {
                ResourceFolderModel* m;
                int rowIdx;
            };
            auto* tpl = new TogglePl{ fst->model, i };
            g_signal_connect_data(
                sw, "state-set",
                G_CALLBACK(+[](GtkSwitch*, gboolean active, gpointer ud) -> gboolean {
                    auto* p = static_cast<TogglePl*>(ud);
                    if (p->rowIdx >= 0 && p->rowIdx < p->m->rowCount()) {
                        p->m->setResourceEnabled({ p->m->index(p->rowIdx, 0) },
                                                 active ? EnableAction::ENABLE : EnableAction::DISABLE);
                    }
                    return FALSE;
                }),
                tpl, +[](gpointer d, GClosure*) { delete static_cast<TogglePl*>(d); }, static_cast<GConnectFlags>(0));
            adw_action_row_add_prefix(ADW_ACTION_ROW(row), sw);

            GtkWidget* delBtn = gtk_button_new();
            gtk_button_set_child(GTK_BUTTON(delBtn),
                                 GtkIconPackManager::instance().createIcon(QStringLiteral("delete"), 16, IconTint::Destructive));
            gtk_widget_set_valign(delBtn, GTK_ALIGN_CENTER);
            gtk_widget_add_css_class(delBtn, "flat");
            gtk_widget_add_css_class(delBtn, "destructive-action");
            auto* dpl = new TogglePl{ fst->model, i };
            g_signal_connect_data(
                delBtn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer ud) {
                    auto* p = static_cast<TogglePl*>(ud);
                    if (p->rowIdx >= 0 && p->rowIdx < p->m->rowCount()) {
                        p->m->deleteResources({ p->m->index(p->rowIdx, 0) });
                    }
                }),
                dpl, +[](gpointer d, GClosure*) { delete static_cast<TogglePl*>(d); }, static_cast<GConnectFlags>(0));
            adw_action_row_add_suffix(ADW_ACTION_ROW(row), delBtn);

            gtk_list_box_append(GTK_LIST_BOX(fst->listBox), row);
        }

        if (shown == 0) {
            GtkWidget* emptyRow = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(emptyRow), "Nothing installed yet");
            gtk_list_box_append(GTK_LIST_BOX(fst->listBox), emptyRow);
        }
    };

    connect(model, &QAbstractItemModel::modelReset, this, rebuildList);
    connect(model, &QAbstractItemModel::rowsInserted, this, rebuildList);
    connect(model, &QAbstractItemModel::rowsRemoved, this, rebuildList);
    connect(model, &QAbstractItemModel::dataChanged, this, [rebuildList]() { rebuildList(); });

    auto* searchCb = new std::function<void()>(rebuildList);
    g_signal_connect_data(
        search, "search-changed",
        G_CALLBACK(+[](GtkSearchEntry*, gpointer ud) {
            auto* f = static_cast<std::function<void()>*>(ud);
            if (f && *f)
                (*f)();
        }),
        searchCb, +[](gpointer d, GClosure*) { delete static_cast<std::function<void()>*>(d); }, static_cast<GConnectFlags>(0));

    rebuildList();
    return box;
}

GtkWidget* GtkInstanceWindow::buildNotesPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 16);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_notesView = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(m_notesView), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(m_notesView, "prism-card-box");
    QByteArray notes = m_instance->notes().toUtf8();
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(m_notesView)), notes.constData(), notes.size());
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_notesView);
    gtk_box_append(GTK_BOX(box), scroll);
    return box;
}

GtkWidget* GtkInstanceWindow::buildWorldsPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 16);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_worldsList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_worldsList), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(m_worldsList, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_worldsList);
    gtk_box_append(GTK_BOX(box), scroll);

    if (auto* wl = m_instance->worldList()) {
        wl->startWatching();
        wl->update();
        connect(wl, &WorldList::changed, this, &GtkInstanceWindow::refreshWorldsList);
        connect(wl, &QAbstractItemModel::modelReset, this, &GtkInstanceWindow::refreshWorldsList);
    }
    refreshWorldsList();
    return box;
}

void GtkInstanceWindow::refreshWorldsList()
{
    if (!m_worldsList)
        return;
    while (GtkWidget* c = gtk_widget_get_first_child(m_worldsList)) {
        gtk_list_box_remove(GTK_LIST_BOX(m_worldsList), c);
    }
    auto wl = m_instance->worldList();
    if (!wl || wl->empty()) {
        GtkWidget* r = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(r), "No Worlds Found");
        gtk_list_box_append(GTK_LIST_BOX(m_worldsList), r);
        return;
    }

    for (int i = 0; i < wl->rowCount(); ++i) {
        const World& w = (*wl)[i];
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), w.name().toUtf8().constData());
        QString sub = QStringLiteral("%1  •  Last played: %2")
                          .arg(w.gameType().toTranslatedString(), w.lastPlayed().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), sub.toUtf8().constData());

        GtkWidget* playBtn = gtk_button_new_with_label("Play");
        gtk_widget_set_valign(playBtn, GTK_ALIGN_CENTER);
        gtk_widget_add_css_class(playBtn, "suggested-action");
        gtk_widget_add_css_class(playBtn, "pill");
        struct WorldPl {
            MinecraftInstance* inst;
            QString folderName;
        };
        auto* pl = new WorldPl{ m_instance, w.folderName() };
        g_signal_connect_data(
            playBtn, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer ud) {
                auto* p = static_cast<WorldPl*>(ud);
                auto target = std::make_shared<MinecraftTarget>(MinecraftTarget::parse(p->folderName, true));
                APPLICATION->launch(p->inst, LaunchMode::Normal, target);
            }),
            pl, +[](gpointer d, GClosure*) { delete static_cast<WorldPl*>(d); }, static_cast<GConnectFlags>(0));
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), playBtn);

        gtk_list_box_append(GTK_LIST_BOX(m_worldsList), row);
    }
}

GtkWidget* GtkInstanceWindow::buildScreenshotsPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(box, 16);
    gtk_widget_set_margin_end(box, 16);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 16);

    GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* openBtn = gtk_button_new_with_label("Open Screenshots Folder");
    gtk_widget_add_css_class(openBtn, "pill");
    g_signal_connect(
        openBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            QString p = FS::PathCombine(self->m_instance->gameRoot(), "screenshots");
            FS::ensureFolderPathExists(p);
            DesktopServices::openPath(p);
        }),
        this);
    gtk_box_append(GTK_BOX(top), openBtn);
    gtk_box_append(GTK_BOX(box), top);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_screenshotsFlow = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(m_screenshotsFlow), GTK_SELECTION_NONE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(m_screenshotsFlow), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(m_screenshotsFlow), 10);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_screenshotsFlow);
    gtk_box_append(GTK_BOX(box), scroll);
    return box;
}

void GtkInstanceWindow::refreshScreenshots()
{
    if (!m_screenshotsFlow)
        return;
    while (GtkWidget* c = gtk_widget_get_first_child(m_screenshotsFlow)) {
        gtk_flow_box_remove(GTK_FLOW_BOX(m_screenshotsFlow), c);
    }
    QDir dir(FS::PathCombine(m_instance->gameRoot(), "screenshots"));
    QFileInfoList files = dir.entryInfoList({ "*.png", "*.jpg", "*.jpeg" }, QDir::Files, QDir::Time);
    if (files.isEmpty()) {
        GtkWidget* lbl = gtk_label_new("No screenshots in this instance yet.");
        gtk_widget_add_css_class(lbl, "dim-label");
        gtk_flow_box_append(GTK_FLOW_BOX(m_screenshotsFlow), lbl);
        return;
    }

    int count = 0;
    for (const auto& fi : files) {
        if (++count > 48)
            break;
        GtkWidget* card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
        gtk_widget_add_css_class(card, "prism-card-box");

        GtkWidget* pic = gtk_picture_new_for_filename(fi.absoluteFilePath().toUtf8().constData());
        gtk_widget_set_size_request(pic, 180, 110);
        gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
        gtk_box_append(GTK_BOX(card), pic);

        GtkWidget* lbl = gtk_label_new(fi.fileName().toUtf8().constData());
        gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(lbl), 20);
        gtk_widget_add_css_class(lbl, "caption");
        gtk_box_append(GTK_BOX(card), lbl);

        gtk_flow_box_append(GTK_FLOW_BOX(m_screenshotsFlow), card);
    }
}

GtkWidget* GtkInstanceWindow::buildSettingsPage()
{
    GtkWidget* page = adw_preferences_page_new();
    auto* s = m_instance->settings();

    // Java & Memory Override
    GtkWidget* javaGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(javaGrp), "Java & Memory Overrides");
    GtkWidget* javaExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(javaExp), "Override Java Installation");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(javaExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(javaExp), s->get("OverrideJavaLocation").toBool() ? TRUE : FALSE);
    g_signal_connect(
        javaExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverrideJavaLocation",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(javaExp), makeOverrideEntry(s, "Java Executable Path", "JavaPath"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(javaGrp), javaExp);

    GtkWidget* memExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(memExp), "Override Memory Allocation");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(memExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(memExp), s->get("OverrideMemory").toBool() ? TRUE : FALSE);
    g_signal_connect(
        memExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverrideMemory",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(memExp), makeOverrideSpin(s, "Min Memory (MiB)", "MinMemAlloc", 128, 65536, 128));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(memExp), makeOverrideSpin(s, "Max Memory (MiB)", "MaxMemAlloc", 256, 65536, 256));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(javaGrp), memExp);

    GtkWidget* argsExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(argsExp), "Override JVM Arguments");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(argsExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(argsExp), s->get("OverrideJavaArgs").toBool() ? TRUE : FALSE);
    g_signal_connect(
        argsExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverrideJavaArgs",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(argsExp), makeOverrideEntry(s, "JVM Arguments", "JvmArgs"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(javaGrp), argsExp);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(javaGrp));

    // Window & Tweaks
    GtkWidget* winGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(winGrp), "Window & Performance Overrides");

    GtkWidget* winExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(winExp), "Override Game Window");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(winExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(winExp), s->get("OverrideWindow").toBool() ? TRUE : FALSE);
    g_signal_connect(
        winExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverrideWindow",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(winExp), makeOverrideSwitch(s, "Start Maximized", "LaunchMaximized"));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(winExp), makeOverrideSpin(s, "Width", "MinecraftWinWidth", 320, 7680, 10));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(winExp), makeOverrideSpin(s, "Height", "MinecraftWinHeight", 240, 4320, 10));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp), winExp);

    GtkWidget* perfExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(perfExp), "Override Linux Performance Tweaks");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(perfExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(perfExp), s->get("OverridePerformance").toBool() ? TRUE : FALSE);
    g_signal_connect(
        perfExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverridePerformance",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(perfExp), makeOverrideSwitch(s, "Enable Feral GameMode", "EnableFeralGamemode"));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(perfExp), makeOverrideSwitch(s, "Enable MangoHud", "EnableMangoHud"));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(perfExp), makeOverrideSwitch(s, "Use Discrete GPU", "UseDiscreteGpu"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp), perfExp);

    GtkWidget* cmdExp = adw_expander_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(cmdExp), "Override Custom Commands");
    adw_expander_row_set_show_enable_switch(ADW_EXPANDER_ROW(cmdExp), TRUE);
    adw_expander_row_set_enable_expansion(ADW_EXPANDER_ROW(cmdExp), s->get("OverrideCommands").toBool() ? TRUE : FALSE);
    g_signal_connect(
        cmdExp, "notify::enable-expansion",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer ud) {
            static_cast<SettingsObject*>(ud)->set("OverrideCommands",
                                                  adw_expander_row_get_enable_expansion(ADW_EXPANDER_ROW(obj)) == TRUE);
        }),
        s);
    adw_expander_row_add_row(ADW_EXPANDER_ROW(cmdExp), makeOverrideEntry(s, "Pre-Launch Command", "PreLaunchCommand"));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(cmdExp), makeOverrideEntry(s, "Wrapper Command", "WrapperCommand"));
    adw_expander_row_add_row(ADW_EXPANDER_ROW(cmdExp), makeOverrideEntry(s, "Post-Exit Command", "PostExitCommand"));
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(winGrp), cmdExp);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(winGrp));
    return page;
}

GtkWidget* GtkInstanceWindow::buildOtherLogsPage()
{
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 14);
    gtk_widget_set_margin_end(box, 14);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 14);

    m_otherLogDrop = gtk_drop_down_new_from_strings(nullptr);
    g_signal_connect(
        m_otherLogDrop, "notify::selected",
        G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) {
            auto* self = static_cast<GtkInstanceWindow*>(ud);
            guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(self->m_otherLogDrop));
            GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(self->m_otherLogView));
            if (idx >= static_cast<guint>(self->m_otherLogPaths.size())) {
                gtk_text_buffer_set_text(buf, "", -1);
                return;
            }
            const QString path = self->m_otherLogPaths[static_cast<int>(idx)];
            QByteArray raw;
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                raw = f.readAll();
            }
            if (path.endsWith(".gz")) {
                QByteArray unzipped;
                if (GZip::unzip(raw, unzipped)) {
                    raw = unzipped;
                }
            }
            gtk_text_buffer_set_text(buf, raw.constData(), static_cast<int>(raw.size()));
        }),
        this);
    gtk_box_append(GTK_BOX(box), m_otherLogDrop);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    m_otherLogView = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(m_otherLogView), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(m_otherLogView), TRUE);
    gtk_widget_add_css_class(m_otherLogView, "prism-log-view");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_otherLogView);
    gtk_box_append(GTK_BOX(box), scroll);
    return box;
}

void GtkInstanceWindow::refreshOtherLogs()
{
    if (!m_otherLogDrop)
        return;
    m_otherLogPaths.clear();
    GtkStringList* sl = gtk_string_list_new(nullptr);

    const QStringList searchDirs = { FS::PathCombine(m_instance->gameRoot(), "logs"),
                                     FS::PathCombine(m_instance->gameRoot(), "crash-reports") };
    for (const QString& d : searchDirs) {
        QDir dir(d);
        if (!dir.exists())
            continue;
        for (const auto& fi : dir.entryInfoList({ "*.log", "*.log.gz", "*.txt" }, QDir::Files, QDir::Time)) {
            m_otherLogPaths << fi.absoluteFilePath();
            gtk_string_list_append(sl, fi.fileName().toUtf8().constData());
        }
    }
    gtk_drop_down_set_model(GTK_DROP_DOWN(m_otherLogDrop), G_LIST_MODEL(sl));
    g_object_unref(sl);
}

}  // namespace PrismGtk
