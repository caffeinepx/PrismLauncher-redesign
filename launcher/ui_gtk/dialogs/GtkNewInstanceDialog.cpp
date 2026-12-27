// SPDX-License-Identifier: GPL-3.0-only
#include "GtkNewInstanceDialog.h"

#include "Application.h"
#include "DesktopServices.h"
#include "InstanceImportTask.h"
#include "InstanceList.h"
#include "Version.h"
#include "icons/IconList.h"
#include "meta/Index.h"
#include "meta/Version.h"
#include "meta/VersionList.h"
#include "minecraft/ModLoaderType.h"
#include "minecraft/VanillaInstanceCreationTask.h"
#include "modplatform/flame/FlameAPI.h"
#include "modplatform/modrinth/ModrinthAPI.h"
#include "net/ApiRequest.h"
#include "net/HttpMetaCache.h"
#include "net/NetJob.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkIconPickerDialog.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <cstdint>
#include <memory>
#include <vector>

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

namespace {

QString cleanPackDescription(const QString& raw)
{
    if (raw.isEmpty()) {
        return {};
    }
    QString text = raw;
    // Strip HTML tags (CurseForge body is HTML) while keeping paragraph breaks readable
    static const QRegularExpression brRe(QStringLiteral("<\\s*(br|/p|/div|/li|/h[1-6])[^>]*>"),
                                         QRegularExpression::CaseInsensitiveOption);
    text.replace(brRe, QStringLiteral("\n"));
    static const QRegularExpression tagRe(QStringLiteral("<[^>]*>"));
    text.remove(tagRe);
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    static const QRegularExpression multiBlank(QStringLiteral("\\n{3,}"));
    text.replace(multiBlank, QStringLiteral("\n\n"));
    return text.trimmed();
}

QString formatAuthors(const QList<ModPlatform::ModpackAuthor>& authors)
{
    QStringList names;
    for (const auto& a : authors) {
        if (!a.name.trimmed().isEmpty()) {
            names << a.name.trimmed();
        }
    }
    return names.isEmpty() ? QString() : QStringLiteral("by %1").arg(names.join(QStringLiteral(", ")));
}

QString versionLabelForPack(const ModPlatform::IndexedVersion& v)
{
    QString s = v.getVersionDisplayString().trimmed();
    if (s.endsWith(QStringLiteral("—"))) {
        s.chop(1);
        s = s.trimmed();
    }
    if (!s.isEmpty() && s != QStringLiteral("—")) {
        return s;
    }
    if (!v.version.isEmpty()) {
        return v.version;
    }
    return v.fileName;
}

}  // namespace

GtkNewInstanceDialog::GtkNewInstanceDialog(GtkWindow* parent,
                                           const QString& initialGroup,
                                           const QString& importUrl,
                                           const QMap<QString, QString>& extraInfo)
    : m_parent(parent), m_initialGroup(initialGroup), m_importUrl(importUrl), m_extraInfo(extraInfo)
{
}

InstanceTask* GtkNewInstanceDialog::runAndExtractTask()
{
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "New Instance");
    adw_dialog_set_content_width(dialog, 960);
    adw_dialog_set_content_height(dialog, 660);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    GtkWidget* cancelBtn = gtk_button_new_with_label("Cancel");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), cancelBtn);

    GtkWidget* createBtn = gtk_button_new_with_label("Create Instance");
    gtk_widget_add_css_class(createBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), createBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    // Top Identity Strip: Icon button + Name Entry + Group Entry
    GtkWidget* idStrip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(idStrip, 18);
    gtk_widget_set_margin_end(idStrip, 18);
    gtk_widget_set_margin_top(idStrip, 8);
    gtk_widget_set_margin_bottom(idStrip, 10);

    GtkWidget* iconBtn = gtk_button_new();
    gtk_widget_add_css_class(iconBtn, "prism-inspector-hero-btn");
    gtk_widget_set_tooltip_text(iconBtn, "Choose icon");
    GtkWidget* iconPic = gtk_picture_new();
    gtk_widget_set_size_request(iconPic, 48, 48);
    gtk_picture_set_content_fit(GTK_PICTURE(iconPic), GTK_CONTENT_FIT_CONTAIN);
    if (GdkTexture* tex = textureForInstanceIcon(QStringLiteral("default"), 52, 10)) {
        gtk_picture_set_paintable(GTK_PICTURE(iconPic), GDK_PAINTABLE(tex));
        g_object_unref(tex);
    }
    gtk_button_set_child(GTK_BUTTON(iconBtn), iconPic);
    gtk_box_append(GTK_BOX(idStrip), iconBtn);

    GtkWidget* nameEntry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(nameEntry), "Instance Name");
    gtk_widget_set_hexpand(nameEntry, TRUE);
    gtk_widget_set_valign(nameEntry, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(idStrip), nameEntry);

    GtkWidget* groupEntry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(groupEntry), "Group (optional)");
    gtk_editable_set_text(GTK_EDITABLE(groupEntry), m_initialGroup.toUtf8().constData());
    gtk_widget_set_size_request(groupEntry, 180, -1);
    gtk_widget_set_valign(groupEntry, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(idStrip), groupEntry);

    gtk_box_append(GTK_BOX(outer), idStrip);
    gtk_box_append(GTK_BOX(outer), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    // Split body: Sidebar tabs (Custom / Import / Modrinth / CurseForge) + Content Stack
    GtkWidget* split = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_vexpand(split, TRUE);

    GtkWidget* navBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(navBox, "prism-sidebar-pane");
    gtk_widget_set_size_request(navBox, 190, -1);
    GtkWidget* navList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(navList), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(navList, "prism-nav-list");
    gtk_box_append(GTK_BOX(navBox), navList);
    gtk_box_append(GTK_BOX(split), navBox);

    GtkWidget* stack = gtk_stack_new();
    gtk_widget_set_hexpand(stack, TRUE);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_box_append(GTK_BOX(split), stack);
    gtk_box_append(GTK_BOX(outer), split);

    // ---- Tab 1: Custom Vanilla / Mod Loader ----
    GtkWidget* customPage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(customPage, 16);
    gtk_widget_set_margin_end(customPage, 16);
    gtk_widget_set_margin_top(customPage, 12);
    gtk_widget_set_margin_bottom(customPage, 14);

    GtkWidget* filterRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* verSearch = gtk_search_entry_new();
    gtk_widget_add_css_class(verSearch, "prism-search-entry");
    gtk_widget_set_hexpand(verSearch, TRUE);
    g_object_set(verSearch, "placeholder-text", "Filter Minecraft versions...", nullptr);
    gtk_box_append(GTK_BOX(filterRow), verSearch);

    GtkWidget* relToggle = gtk_toggle_button_new_with_label("Releases");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(relToggle), TRUE);
    gtk_widget_add_css_class(relToggle, "pill");
    GtkWidget* snapToggle = gtk_toggle_button_new_with_label("Snapshots");
    gtk_widget_add_css_class(snapToggle, "pill");
    GtkWidget* oldToggle = gtk_toggle_button_new_with_label("Betas / Alphas");
    gtk_widget_add_css_class(oldToggle, "pill");
    GtkWidget* verRefreshBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(verRefreshBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("reload"), 16));
    gtk_widget_add_css_class(verRefreshBtn, "circular");
    gtk_widget_set_tooltip_text(verRefreshBtn, "Refresh version list");
    gtk_box_append(GTK_BOX(filterRow), relToggle);
    gtk_box_append(GTK_BOX(filterRow), snapToggle);
    gtk_box_append(GTK_BOX(filterRow), oldToggle);
    gtk_box_append(GTK_BOX(filterRow), verRefreshBtn);
    gtk_box_append(GTK_BOX(customPage), filterRow);

    GtkWidget* verScroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(verScroll, TRUE);
    GtkWidget* verListBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(verListBox), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(verListBox, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(verScroll), verListBox);
    gtk_box_append(GTK_BOX(customPage), verScroll);

    // Mod Loader Card
    GtkWidget* loaderCard = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_add_css_class(loaderCard, "prism-card-box");

    GtkWidget* loaderTop = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* loaderLbl = gtk_label_new("Mod Loader");
    gtk_widget_add_css_class(loaderLbl, "heading");
    gtk_box_append(GTK_BOX(loaderTop), loaderLbl);

    // Populate dynamically from Prism's ModLoaderType::all() (matching CustomPage)
    std::vector<ModLoaderType> availableLoaders;
    GtkStringList* loaderModel = gtk_string_list_new(nullptr);
    gtk_string_list_append(loaderModel, "None (Vanilla)");
    for (const auto loader : ModLoaderType::all()) {
        if (loader.componentId().has_value()) {
            availableLoaders.push_back(loader);
            gtk_string_list_append(loaderModel, loader.displayName().toUtf8().constData());
        }
    }
    GtkWidget* loaderDrop = gtk_drop_down_new(G_LIST_MODEL(loaderModel), nullptr);
    gtk_box_append(GTK_BOX(loaderTop), loaderDrop);

    GtkWidget* loaderVerDrop = gtk_drop_down_new_from_strings(nullptr);
    gtk_widget_set_hexpand(loaderVerDrop, TRUE);
    gtk_widget_set_sensitive(loaderVerDrop, FALSE);
    gtk_box_append(GTK_BOX(loaderTop), loaderVerDrop);

    GtkWidget* loaderRefreshBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(loaderRefreshBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("reload"), 16));
    gtk_widget_add_css_class(loaderRefreshBtn, "circular");
    gtk_widget_set_tooltip_text(loaderRefreshBtn, "Refresh mod loader versions");
    gtk_box_append(GTK_BOX(loaderTop), loaderRefreshBtn);
    gtk_box_append(GTK_BOX(loaderCard), loaderTop);

    GtkWidget* loaderStatusLbl = gtk_label_new("Vanilla Minecraft (no mod loader)");
    gtk_label_set_xalign(GTK_LABEL(loaderStatusLbl), 0.0f);
    gtk_widget_add_css_class(loaderStatusLbl, "caption");
    gtk_widget_add_css_class(loaderStatusLbl, "dim-label");
    gtk_box_append(GTK_BOX(loaderCard), loaderStatusLbl);

    gtk_box_append(GTK_BOX(customPage), loaderCard);
    gtk_stack_add_named(GTK_STACK(stack), customPage, "custom");

    // ---- Tab 2: Import Archive / URL ----
    GtkWidget* importPage = adw_preferences_page_new();
    GtkWidget* impGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(impGrp), "Import Modpack or Instance");
    adw_preferences_group_set_description(ADW_PREFERENCES_GROUP(impGrp),
                                          "Import a local Prism/MultiMC .zip, Modrinth .mrpack, CurseForge .zip, or direct URL.");

    GtkWidget* impUrlRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(impUrlRow), "File Path or URL");
    if (!m_importUrl.isEmpty()) {
        gtk_editable_set_text(GTK_EDITABLE(impUrlRow), m_importUrl.toUtf8().constData());
    }
    GtkWidget* impBrowseBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(impBrowseBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 16));
    gtk_widget_set_valign(impBrowseBtn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(impBrowseBtn, "flat");
    gtk_widget_set_tooltip_text(impBrowseBtn, "Browse local archive");
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(impUrlRow), impBrowseBtn);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(impGrp), impUrlRow);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(importPage), ADW_PREFERENCES_GROUP(impGrp));
    gtk_stack_add_named(GTK_STACK(stack), importPage, "import");

    // ---- Tab 3: Modpack Browser (Modrinth / CurseForge) ----
    GtkWidget* packPage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(packPage, 16);
    gtk_widget_set_margin_end(packPage, 16);
    gtk_widget_set_margin_top(packPage, 12);
    gtk_widget_set_margin_bottom(packPage, 14);

    GtkWidget* packSearchRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* packSearchEntry = gtk_search_entry_new();
    gtk_widget_add_css_class(packSearchEntry, "prism-search-entry");
    gtk_widget_set_hexpand(packSearchEntry, TRUE);
    g_object_set(packSearchEntry, "placeholder-text", "Search modpacks...", nullptr);

    GtkWidget* packSortDrop = gtk_drop_down_new_from_strings(nullptr);
    gtk_widget_set_size_request(packSortDrop, 168, -1);

    GtkWidget* packSearchBtn = gtk_button_new_with_label("Search");
    gtk_widget_add_css_class(packSearchBtn, "pill");

    gtk_box_append(GTK_BOX(packSearchRow), packSearchEntry);
    gtk_box_append(GTK_BOX(packSearchRow), packSortDrop);
    gtk_box_append(GTK_BOX(packSearchRow), packSearchBtn);
    gtk_box_append(GTK_BOX(packPage), packSearchRow);

    GtkWidget* packSplit = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_set_vexpand(packSplit, TRUE);

    GtkWidget* packListCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(packListCol, 360, -1);

    GtkWidget* packScroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(packScroll, TRUE);
    GtkWidget* packListBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(packListBox), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(packListBox, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(packScroll), packListBox);
    gtk_box_append(GTK_BOX(packListCol), packScroll);

    GtkWidget* packLoadMoreBtn = gtk_button_new_with_label("Load More");
    gtk_widget_add_css_class(packLoadMoreBtn, "pill");
    gtk_widget_set_visible(packLoadMoreBtn, FALSE);
    gtk_box_append(GTK_BOX(packListCol), packLoadMoreBtn);
    gtk_box_append(GTK_BOX(packSplit), packListCol);

    GtkWidget* packDetailBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_hexpand(packDetailBox, TRUE);

    GtkWidget* packDetailHdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* packDetailIcon = gtk_picture_new();
    gtk_widget_set_size_request(packDetailIcon, 52, 52);
    gtk_picture_set_content_fit(GTK_PICTURE(packDetailIcon), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_visible(packDetailIcon, FALSE);
    gtk_box_append(GTK_BOX(packDetailHdr), packDetailIcon);

    GtkWidget* packTitleCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(packTitleCol, TRUE);
    gtk_widget_set_valign(packTitleCol, GTK_ALIGN_CENTER);

    GtkWidget* packTitleLbl = gtk_label_new("Select a modpack");
    gtk_label_set_xalign(GTK_LABEL(packTitleLbl), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(packTitleLbl), TRUE);
    gtk_widget_add_css_class(packTitleLbl, "title-3");
    gtk_box_append(GTK_BOX(packTitleCol), packTitleLbl);

    GtkWidget* packAuthorLbl = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(packAuthorLbl), 0.0f);
    gtk_widget_add_css_class(packAuthorLbl, "caption");
    gtk_widget_add_css_class(packAuthorLbl, "dim-label");
    gtk_box_append(GTK_BOX(packTitleCol), packAuthorLbl);
    gtk_box_append(GTK_BOX(packDetailHdr), packTitleCol);

    GtkWidget* packWebBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(packWebBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("globe"), 16));
    gtk_widget_add_css_class(packWebBtn, "circular");
    gtk_widget_set_valign(packWebBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(packWebBtn, "Open project website");
    gtk_widget_set_visible(packWebBtn, FALSE);
    gtk_box_append(GTK_BOX(packDetailHdr), packWebBtn);
    gtk_box_append(GTK_BOX(packDetailBox), packDetailHdr);

    GtkWidget* packDescScroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(packDescScroll, TRUE);
    GtkWidget* packDescLbl = gtk_label_new("Browse popular modpacks from Modrinth or CurseForge.");
    gtk_label_set_xalign(GTK_LABEL(packDescLbl), 0.0f);
    gtk_label_set_yalign(GTK_LABEL(packDescLbl), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(packDescLbl), TRUE);
    gtk_label_set_selectable(GTK_LABEL(packDescLbl), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(packDescScroll), packDescLbl);
    gtk_box_append(GTK_BOX(packDetailBox), packDescScroll);

    GtkWidget* packVerStatusLbl = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(packVerStatusLbl), 0.0f);
    gtk_widget_add_css_class(packVerStatusLbl, "caption");
    gtk_widget_add_css_class(packVerStatusLbl, "dim-label");
    gtk_box_append(GTK_BOX(packDetailBox), packVerStatusLbl);

    GtkWidget* packVerDrop = gtk_drop_down_new_from_strings(nullptr);
    gtk_widget_set_sensitive(packVerDrop, FALSE);
    gtk_box_append(GTK_BOX(packDetailBox), packVerDrop);
    gtk_box_append(GTK_BOX(packSplit), packDetailBox);
    gtk_box_append(GTK_BOX(packPage), packSplit);

    gtk_stack_add_named(GTK_STACK(stack), packPage, "modpacks");

    // Populate navigation items using active icon pack
    struct TabItem {
        const char* id;
        const char* stackPage;
        const char* label;
        const char* icon;
    };
    const std::vector<TabItem> tabs = {
        { "custom", "custom", "Custom", "dice" },
        { "import", "import", "Import", "download" },
        { "modrinth", "modpacks", "Modrinth", "extensions" },
        { "curseforge", "modpacks", "CurseForge", "container" },
    };
    for (const auto& t : tabs) {
        GtkWidget* row = gtk_list_box_row_new();
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(t.icon), 17);
        GtkWidget* lbl = gtk_label_new(t.label);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_box_append(GTK_BOX(box), ic);
        gtk_box_append(GTK_BOX(box), lbl);
        gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
        g_object_set_data_full(G_OBJECT(row), "tab-id", g_strdup(t.id), g_free);
        g_object_set_data_full(G_OBJECT(row), "stack-page", g_strdup(t.stackPage), g_free);
        gtk_list_box_append(GTK_LIST_BOX(navList), row);
    }

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), outer);
    adw_dialog_set_child(dialog, tv);

    // Heap-owned state guarded by shared_ptr / weak_ptr so async network callbacks can NEVER crash or UAF
    struct NewInstState {
        bool alive = true;
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWindow* parent = nullptr;
        QString iconKey = QStringLiteral("default");
        QString activeTab = QStringLiteral("custom");
        std::vector<ModLoaderType> loaders;

        GtkWidget* createBtn = nullptr;
        GtkWidget* iconPic = nullptr;
        GtkWidget* nameEntry = nullptr;
        GtkWidget* groupEntry = nullptr;
        GtkWidget* stack = nullptr;
        GtkWidget* verSearch = nullptr;
        GtkWidget* relToggle = nullptr;
        GtkWidget* snapToggle = nullptr;
        GtkWidget* oldToggle = nullptr;
        GtkWidget* verListBox = nullptr;
        GtkWidget* loaderDrop = nullptr;
        GtkWidget* loaderVerDrop = nullptr;
        GtkWidget* loaderStatusLbl = nullptr;
        GtkWidget* impUrlRow = nullptr;

        GtkWidget* packSearchEntry = nullptr;
        GtkWidget* packSortDrop = nullptr;
        GtkWidget* packListBox = nullptr;
        GtkWidget* packLoadMoreBtn = nullptr;
        GtkWidget* packDetailIcon = nullptr;
        GtkWidget* packTitleLbl = nullptr;
        GtkWidget* packAuthorLbl = nullptr;
        GtkWidget* packWebBtn = nullptr;
        GtkWidget* packDescLbl = nullptr;
        GtkWidget* packVerStatusLbl = nullptr;
        GtkWidget* packVerDrop = nullptr;

        Meta::VersionList::Ptr mcVersions;
        QList<BaseVersion::Ptr> filteredMc;
        BaseVersion::Ptr selectedMc;
        Task::Ptr activeMcTask;

        Meta::VersionList::Ptr loaderVersionsList;
        QList<BaseVersion::Ptr> filteredLoaders;
        Task::Ptr activeLoaderTask;
        uint64_t loaderGen = 0;

        QList<ResourceAPI::SortingMethod> sortMethods;
        bool updatingSortCombo = false;
        int packOffset = 0;
        QList<ModPlatform::IndexedPack::Ptr> packs;
        QHash<int, GtkWidget*> packRowIcons;
        QHash<QString, QString> logoCachePaths;
        ModPlatform::IndexedPack::Ptr selectedPack;
        QVector<ModPlatform::IndexedVersion> packVersions;
        Task::Ptr activeSearchTask;
        Task::Ptr activeVerTask;
        Task::Ptr activeDetailTask;
        QList<Task::Ptr> logoTasks;
        uint64_t searchGen = 0;
        uint64_t detailGen = 0;

        std::unique_ptr<InstanceTask> resultTask;
        QMap<QString, QString> extraInfo;
        QObject ctx;

        const ResourceAPI& currentPackApi() const
        {
            if (activeTab == QStringLiteral("curseforge")) {
                return FlameAPI::get();
            }
            return ModrinthAPI::get();
        }

        void updateCreateSensitivity()
        {
            if (!alive || !createBtn) {
                return;
            }
            bool canCreate = false;
            if (activeTab == QStringLiteral("custom")) {
                canCreate = (selectedMc != nullptr);
                guint lIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(loaderDrop));
                if (canCreate && lIdx > 0 && filteredLoaders.isEmpty()) {
                    // Allow user to wait or pick a valid loader version
                    canCreate = false;
                }
            } else if (activeTab == QStringLiteral("import")) {
                QString raw = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(impUrlRow))).trimmed();
                canCreate = !raw.isEmpty();
            } else {
                guint vIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(packVerDrop));
                canCreate = (selectedPack != nullptr && vIdx < static_cast<guint>(packVersions.size()) &&
                             !packVersions[static_cast<int>(vIdx)].downloadUrl.isEmpty());
            }
            gtk_widget_set_sensitive(createBtn, canCreate ? TRUE : FALSE);
        }
    };

    auto st = std::make_shared<NewInstState>();
    st->loop = g_main_loop_new(nullptr, FALSE);
    st->dialog = dialog;
    st->parent = m_parent;
    st->loaders = std::move(availableLoaders);
    st->createBtn = createBtn;
    st->iconPic = iconPic;
    st->nameEntry = nameEntry;
    st->groupEntry = groupEntry;
    st->stack = stack;
    st->verSearch = verSearch;
    st->relToggle = relToggle;
    st->snapToggle = snapToggle;
    st->oldToggle = oldToggle;
    st->verListBox = verListBox;
    st->loaderDrop = loaderDrop;
    st->loaderVerDrop = loaderVerDrop;
    st->loaderStatusLbl = loaderStatusLbl;
    st->impUrlRow = impUrlRow;
    st->packSearchEntry = packSearchEntry;
    st->packSortDrop = packSortDrop;
    st->packListBox = packListBox;
    st->packLoadMoreBtn = packLoadMoreBtn;
    st->packDetailIcon = packDetailIcon;
    st->packTitleLbl = packTitleLbl;
    st->packAuthorLbl = packAuthorLbl;
    st->packWebBtn = packWebBtn;
    st->packDescLbl = packDescLbl;
    st->packVerStatusLbl = packVerStatusLbl;
    st->packVerDrop = packVerDrop;
    st->extraInfo = m_extraInfo;

    // ---- Minecraft Version Loading & Filtering ----
    auto rebuildMcList = [weak = std::weak_ptr<NewInstState>(st)]() {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        while (GtkWidget* child = gtk_widget_get_first_child(s->verListBox)) {
            gtk_list_box_remove(GTK_LIST_BOX(s->verListBox), child);
        }
        s->filteredMc.clear();
        if (!s->mcVersions || s->mcVersions->count() == 0) {
            GtkWidget* row = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Loading Minecraft versions...");
            gtk_list_box_append(GTK_LIST_BOX(s->verListBox), row);
            s->updateCreateSensitivity();
            return;
        }

        const QString filter = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->verSearch))).trimmed();
        const bool showRel = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(s->relToggle)) == TRUE;
        const bool showSnap = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(s->snapToggle)) == TRUE;
        const bool showOld = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(s->oldToggle)) == TRUE;

        for (int i = 0; i < s->mcVersions->count(); ++i) {
            auto v = s->mcVersions->at(i);
            if (!v) {
                continue;
            }
            const QString type = v->typeString().toLower();
            const bool isRelease = (type == QStringLiteral("release"));
            const bool isSnap = (type == QStringLiteral("snapshot"));
            const bool isOld = (type == QStringLiteral("beta") || type == QStringLiteral("alpha") ||
                                type == QStringLiteral("old_beta") || type == QStringLiteral("old_alpha") ||
                                type == QStringLiteral("experiment"));
            if (!((isRelease && showRel) || (isSnap && showSnap) || (isOld && showOld))) {
                continue;
            }
            if (!filter.isEmpty() && !v->descriptor().contains(filter, Qt::CaseInsensitive)) {
                continue;
            }

            s->filteredMc.append(v);
            GtkWidget* row = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), v->descriptor().toUtf8().constData());
            adw_action_row_set_subtitle(ADW_ACTION_ROW(row), type.toUtf8().constData());
            g_object_set_data(G_OBJECT(row), "ver-idx", GINT_TO_POINTER(s->filteredMc.size() - 1));
            gtk_list_box_append(GTK_LIST_BOX(s->verListBox), row);
            if (s->filteredMc.size() >= 150) {
                break;
            }
        }

        if (s->filteredMc.isEmpty()) {
            GtkWidget* row = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "No Minecraft versions match your filter");
            gtk_list_box_append(GTK_LIST_BOX(s->verListBox), row);
            s->selectedMc = nullptr;
            s->updateCreateSensitivity();
        } else if (GtkListBoxRow* first = gtk_list_box_get_row_at_index(GTK_LIST_BOX(s->verListBox), 0)) {
            gtk_list_box_select_row(GTK_LIST_BOX(s->verListBox), first);
        }
    };

    auto loadMcVersions = [weak = std::weak_ptr<NewInstState>(st), rebuildMcList](bool forceReload) {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        s->mcVersions = APPLICATION->metadataIndex()->get(QStringLiteral("net.minecraft"));
        if (s->mcVersions->isLoaded() && !forceReload && s->mcVersions->count() > 0) {
            rebuildMcList();
            return;
        }

        while (GtkWidget* child = gtk_widget_get_first_child(s->verListBox)) {
            gtk_list_box_remove(GTK_LIST_BOX(s->verListBox), child);
        }
        GtkWidget* waitRow = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(waitRow), "Fetching Minecraft versions...");
        gtk_list_box_append(GTK_LIST_BOX(s->verListBox), waitRow);

        // Keep activeMcTask alive on State so SequentialTask is NEVER prematurely destroyed!
        s->activeMcTask = s->mcVersions->getLoadTask(forceReload);
        if (s->activeMcTask) {
            QObject::connect(s->activeMcTask.get(), &Task::succeeded, &s->ctx, [weak, rebuildMcList]() {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive) {
                    return;
                }
                stLock->activeMcTask.reset();
                rebuildMcList();
            });
            QObject::connect(s->activeMcTask.get(), &Task::failed, &s->ctx, [weak](const QString& reason) {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive) {
                    return;
                }
                stLock->activeMcTask.reset();
                while (GtkWidget* child = gtk_widget_get_first_child(stLock->verListBox)) {
                    gtk_list_box_remove(GTK_LIST_BOX(stLock->verListBox), child);
                }
                GtkWidget* errRow = adw_action_row_new();
                adw_preferences_row_set_title(ADW_PREFERENCES_ROW(errRow), "Failed to load Minecraft versions");
                adw_action_row_set_subtitle(ADW_ACTION_ROW(errRow), reason.toUtf8().constData());
                gtk_list_box_append(GTK_LIST_BOX(stLock->verListBox), errRow);
                stLock->updateCreateSensitivity();
            });
            if (!s->activeMcTask->isRunning()) {
                s->activeMcTask->start();
            }
        }
    };

    // ---- Mod Loader Version Resolution (100% matching Prism's CustomPage.cpp!) ----
    auto refreshLoaderVersions = [weak = std::weak_ptr<NewInstState>(st)](bool forceReload) {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        const uint64_t gen = ++s->loaderGen;
        guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->loaderDrop));
        if (idx == 0 || (idx - 1) >= s->loaders.size()) {
            s->activeLoaderTask.reset();
            s->filteredLoaders.clear();
            gtk_drop_down_set_model(GTK_DROP_DOWN(s->loaderVerDrop), nullptr);
            gtk_widget_set_sensitive(s->loaderVerDrop, FALSE);
            gtk_label_set_text(GTK_LABEL(s->loaderStatusLbl), "Vanilla Minecraft (no mod loader)");
            s->updateCreateSensitivity();
            return;
        }

        const ModLoaderType loader = s->loaders[idx - 1];
        const auto compId = loader.componentId();
        if (!compId.has_value()) {
            return;
        }

        const QString mcVer = s->selectedMc ? s->selectedMc->descriptor() : QString();
        if (mcVer.isEmpty()) {
            s->filteredLoaders.clear();
            gtk_drop_down_set_model(GTK_DROP_DOWN(s->loaderVerDrop), nullptr);
            gtk_widget_set_sensitive(s->loaderVerDrop, FALSE);
            gtk_label_set_text(GTK_LABEL(s->loaderStatusLbl), "Select a Minecraft version first.");
            s->updateCreateSensitivity();
            return;
        }

        // Check loader minGameVersion (e.g. Fabric/Quilt require Minecraft >= 1.14)
        if (const auto minVer = loader.minGameVersion(); minVer.has_value() && Version(mcVer) < minVer.value()) {
            s->filteredLoaders.clear();
            gtk_drop_down_set_model(GTK_DROP_DOWN(s->loaderVerDrop), nullptr);
            gtk_widget_set_sensitive(s->loaderVerDrop, FALSE);
            QString msg = QStringLiteral("%1 requires Minecraft %2 or newer.").arg(loader.displayName(), minVer->toString());
            gtk_label_set_text(GTK_LABEL(s->loaderStatusLbl), msg.toUtf8().constData());
            s->updateCreateSensitivity();
            return;
        }

        s->loaderVersionsList = APPLICATION->metadataIndex()->get(compId.value());

        auto populate = [weak, gen, loader, mcVer]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->loaderGen != gen || !stLock->loaderVersionsList) {
                return;
            }
            stLock->filteredLoaders.clear();
            GtkStringList* sl = gtk_string_list_new(nullptr);
            guint recommendedIdx = 0;
            bool foundRecommended = false;

            auto* vlist = stLock->loaderVersionsList.get();
            for (int i = 0; i < vlist->count(); ++i) {
                QModelIndex mi = vlist->index(i, 0);
                // Exact-if-present ParentVersionRole matching (identical to CustomPage::updateLoaderList):
                // Fabric & Quilt have empty ParentVersionRole; Forge/NeoForge/LiteLoader set exact MC version.
                const QString parentVer = vlist->data(mi, BaseVersionList::ParentVersionRole).toString();
                if (!parentVer.isEmpty() && parentVer != mcVer) {
                    continue;
                }
                auto v = vlist->at(i);
                if (!v) {
                    continue;
                }
                const bool rec = vlist->data(mi, BaseVersionList::RecommendedRole).toBool();
                QString label = v->descriptor();
                if (rec) {
                    label += QStringLiteral("  ★ Recommended");
                    if (!foundRecommended) {
                        recommendedIdx = static_cast<guint>(stLock->filteredLoaders.size());
                        foundRecommended = true;
                    }
                }
                stLock->filteredLoaders.append(v);
                gtk_string_list_append(sl, label.toUtf8().constData());
                if (stLock->filteredLoaders.size() >= 100) {
                    break;
                }
            }

            gtk_drop_down_set_model(GTK_DROP_DOWN(stLock->loaderVerDrop), G_LIST_MODEL(sl));
            g_object_unref(sl);

            if (stLock->filteredLoaders.isEmpty()) {
                gtk_widget_set_sensitive(stLock->loaderVerDrop, FALSE);
                QString msg = QStringLiteral("No %1 versions available for Minecraft %2.").arg(loader.displayName(), mcVer);
                gtk_label_set_text(GTK_LABEL(stLock->loaderStatusLbl), msg.toUtf8().constData());
            } else {
                gtk_widget_set_sensitive(stLock->loaderVerDrop, TRUE);
                gtk_drop_down_set_selected(GTK_DROP_DOWN(stLock->loaderVerDrop), recommendedIdx);
                QString msg = QStringLiteral("%1 compatible %2 version(s) found for Minecraft %3.")
                                  .arg(stLock->filteredLoaders.size())
                                  .arg(loader.displayName(), mcVer);
                gtk_label_set_text(GTK_LABEL(stLock->loaderStatusLbl), msg.toUtf8().constData());
            }
            stLock->updateCreateSensitivity();
        };

        if (s->loaderVersionsList->isLoaded() && !forceReload && s->loaderVersionsList->count() > 0) {
            populate();
            return;
        }

        s->filteredLoaders.clear();
        gtk_drop_down_set_model(GTK_DROP_DOWN(s->loaderVerDrop), nullptr);
        gtk_widget_set_sensitive(s->loaderVerDrop, FALSE);
        QString loadingMsg = QStringLiteral("Loading %1 versions...").arg(loader.displayName());
        gtk_label_set_text(GTK_LABEL(s->loaderStatusLbl), loadingMsg.toUtf8().constData());
        s->updateCreateSensitivity();

        // Keep activeLoaderTask alive on State so SequentialTask completes!
        s->activeLoaderTask = s->loaderVersionsList->getLoadTask(forceReload);
        if (s->activeLoaderTask) {
            QObject::connect(s->activeLoaderTask.get(), &Task::succeeded, &s->ctx, [weak, gen, populate]() {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive || stLock->loaderGen != gen) {
                    return;
                }
                stLock->activeLoaderTask.reset();
                populate();
            });
            QObject::connect(s->activeLoaderTask.get(), &Task::failed, &s->ctx, [weak, gen, loader](const QString& reason) {
                auto stLock = weak.lock();
                if (!stLock || !stLock->alive || stLock->loaderGen != gen) {
                    return;
                }
                stLock->activeLoaderTask.reset();
                QString errMsg = QStringLiteral("Failed to load %1 versions: %2").arg(loader.displayName(), reason);
                gtk_label_set_text(GTK_LABEL(stLock->loaderStatusLbl), errMsg.toUtf8().constData());
                stLock->updateCreateSensitivity();
            });
            if (!s->activeLoaderTask->isRunning()) {
                s->activeLoaderTask->start();
            }
        }
    };

    // ---- Async Thumbnail Downloader ----
    auto queuePackThumbnail = [weak = std::weak_ptr<NewInstState>(st)](int packIdx,
                                                                       const ModPlatform::IndexedPack::Ptr& pack,
                                                                       const QString& providerBase,
                                                                       uint64_t gen) {
        auto s = weak.lock();
        if (!s || !s->alive || !pack || pack->logoUrl.isEmpty() || !APPLICATION->metacache()) {
            return;
        }
        QString safeName = pack->logoName;
        if (safeName.isEmpty()) {
            safeName = QStringLiteral("%1.png").arg(pack->addonId.toString());
        }
        auto entry = APPLICATION->metacache()->resolveEntry(providerBase, QStringLiteral("logos/%1").arg(safeName));
        if (!entry) {
            return;
        }
        const QString fullPath = entry->getFullPath();
        auto applyLogo = [weak, packIdx, pack, fullPath, gen]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            QImage img(fullPath);
            if (img.isNull()) {
                return;
            }
            stLock->logoCachePaths.insert(pack->addonId.toString(), fullPath);
            if (GtkWidget* pic = stLock->packRowIcons.value(packIdx, nullptr)) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(72, 72, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
                    g_object_unref(tex);
                }
            }
            if (stLock->selectedPack && stLock->selectedPack->addonId == pack->addonId) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(104, 104, Qt::KeepAspectRatio, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(stLock->packDetailIcon), GDK_PAINTABLE(tex));
                    gtk_widget_set_visible(stLock->packDetailIcon, TRUE);
                    g_object_unref(tex);
                }
            }
        };

        if (!entry->isStale() && QFileInfo::exists(fullPath)) {
            applyLogo();
            return;
        }

        auto job = makeShared<NetJob>(QStringLiteral("PackLogo::%1").arg(safeName), APPLICATION->network());
        job->setAskRetry(false);
        job->addNetAction(Net::ApiRequest::makeCached(QUrl(pack->logoUrl), entry));
        s->logoTasks.append(job);
        QObject::connect(job.get(), &Task::succeeded, &s->ctx, [weak, job, applyLogo]() {
            applyLogo();
            if (auto stLock = weak.lock()) {
                stLock->logoTasks.removeOne(job);
            }
        });
        QObject::connect(job.get(), &Task::failed, &s->ctx, [weak, job](const QString&) {
            if (auto stLock = weak.lock()) {
                stLock->logoTasks.removeOne(job);
            }
        });
        job->start();
    };

    // ---- Modpack Search (Modrinth & CurseForge) ----
    auto syncSortDropdown = [weak = std::weak_ptr<NewInstState>(st)]() {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        s->updatingSortCombo = true;
        s->sortMethods = s->currentPackApi().getSortingMethods();
        GtkStringList* sl = gtk_string_list_new(nullptr);
        for (const auto& m : s->sortMethods) {
            gtk_string_list_append(sl, m.readableName.toUtf8().constData());
        }
        gtk_drop_down_set_model(GTK_DROP_DOWN(s->packSortDrop), G_LIST_MODEL(sl));
        g_object_unref(sl);
        if (!s->sortMethods.isEmpty()) {
            gtk_drop_down_set_selected(GTK_DROP_DOWN(s->packSortDrop), 0);
        }
        s->updatingSortCombo = false;
    };

    auto searchModpacks = [weak = std::weak_ptr<NewInstState>(st), queuePackThumbnail](bool append) {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        if (s->activeSearchTask && s->activeSearchTask->isRunning()) {
            s->activeSearchTask->abort();
        }
        const uint64_t gen = ++s->searchGen;

        if (!append) {
            s->packOffset = 0;
            while (GtkWidget* child = gtk_widget_get_first_child(s->packListBox)) {
                gtk_list_box_remove(GTK_LIST_BOX(s->packListBox), child);
            }
            s->packs.clear();
            s->packRowIcons.clear();
            s->logoTasks.clear();
            s->selectedPack = nullptr;
            s->packVersions.clear();
            gtk_widget_set_visible(s->packLoadMoreBtn, FALSE);
            gtk_widget_set_visible(s->packDetailIcon, FALSE);
            gtk_widget_set_visible(s->packWebBtn, FALSE);
            gtk_label_set_text(GTK_LABEL(s->packTitleLbl), "Select a modpack");
            gtk_label_set_text(GTK_LABEL(s->packAuthorLbl), "");
            gtk_label_set_text(GTK_LABEL(s->packDescLbl), "Click a modpack on the left to inspect its details and versions.");
            gtk_label_set_text(GTK_LABEL(s->packVerStatusLbl), "");
            gtk_drop_down_set_model(GTK_DROP_DOWN(s->packVerDrop), nullptr);
            gtk_widget_set_sensitive(s->packVerDrop, FALSE);
            s->updateCreateSensitivity();

            GtkWidget* waitRow = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(waitRow), "Searching modpacks...");
            gtk_list_box_append(GTK_LIST_BOX(s->packListBox), waitRow);
        } else {
            gtk_widget_set_sensitive(s->packLoadMoreBtn, FALSE);
            gtk_button_set_label(GTK_BUTTON(s->packLoadMoreBtn), "Loading...");
        }

        const bool isCf = (s->activeTab == QStringLiteral("curseforge"));
        const QString providerBase = isCf ? QStringLiteral("FlamePacks") : QStringLiteral("ModrinthPacks");
        const ResourceAPI& api = s->currentPackApi();

        ResourceAPI::SearchArgs args;
        args.type = ModPlatform::ResourceType::Modpack;
        args.offset = s->packOffset;
        args.side = ModPlatform::SideType::NoSide;
        QString q = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->packSearchEntry))).trimmed();
        if (!q.isEmpty()) {
            args.search = q;
        }
        guint sortIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->packSortDrop));
        if (sortIdx < static_cast<guint>(s->sortMethods.size())) {
            args.sorting = s->sortMethods[static_cast<int>(sortIdx)];
        } else if (!s->sortMethods.isEmpty()) {
            args.sorting = s->sortMethods.first();
        }

        // NOTE: resp is owned by Net::RPCSink inside job — NEVER delete resp!
        auto [job, resp] = api.searchProjectsTask(args);
        job->setAskRetry(false);
        s->activeSearchTask = job;

        QObject::connect(job.get(), &Task::succeeded, &s->ctx, [weak, resp, gen, append, providerBase, queuePackThumbnail]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            if (!append) {
                while (GtkWidget* child = gtk_widget_get_first_child(stLock->packListBox)) {
                    gtk_list_box_remove(GTK_LIST_BOX(stLock->packListBox), child);
                }
            }
            int added = 0;
            if (resp) {
                for (const auto& p : *resp) {
                    auto ptr = std::make_shared<ModPlatform::IndexedPack>(p);
                    const int idx = stLock->packs.size();
                    stLock->packs.append(ptr);

                    GtkWidget* row = adw_action_row_new();
                    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), ptr->name.toUtf8().constData());
                    QString sub = ptr->description.simplified().left(110);
                    adw_action_row_set_subtitle(ADW_ACTION_ROW(row), sub.toUtf8().constData());

                    GtkWidget* pic = gtk_picture_new();
                    gtk_widget_set_size_request(pic, 36, 36);
                    gtk_widget_set_valign(pic, GTK_ALIGN_CENTER);
                    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
                    adw_action_row_add_prefix(ADW_ACTION_ROW(row), pic);
                    stLock->packRowIcons.insert(idx, pic);

                    g_object_set_data(G_OBJECT(row), "pack-idx", GINT_TO_POINTER(idx));
                    gtk_list_box_append(GTK_LIST_BOX(stLock->packListBox), row);
                    queuePackThumbnail(idx, ptr, providerBase, gen);
                    added++;
                }
            }
            stLock->packOffset += added;
            gtk_widget_set_sensitive(stLock->packLoadMoreBtn, TRUE);
            gtk_button_set_label(GTK_BUTTON(stLock->packLoadMoreBtn), "Load More");
            gtk_widget_set_visible(stLock->packLoadMoreBtn, added >= ResourceAPI::SearchPageSize ? TRUE : FALSE);

            if (stLock->packs.isEmpty()) {
                GtkWidget* emptyRow = adw_action_row_new();
                adw_preferences_row_set_title(ADW_PREFERENCES_ROW(emptyRow), "No modpacks found");
                adw_action_row_set_subtitle(ADW_ACTION_ROW(emptyRow), "Try a different search term or sort order.");
                gtk_list_box_append(GTK_LIST_BOX(stLock->packListBox), emptyRow);
            }
        });

        QObject::connect(job.get(), &Task::failed, &s->ctx, [weak, gen, append](const QString& err) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            if (!append) {
                while (GtkWidget* child = gtk_widget_get_first_child(stLock->packListBox)) {
                    gtk_list_box_remove(GTK_LIST_BOX(stLock->packListBox), child);
                }
                GtkWidget* errRow = adw_action_row_new();
                adw_preferences_row_set_title(ADW_PREFERENCES_ROW(errRow), "Failed to load modpacks");
                adw_action_row_set_subtitle(ADW_ACTION_ROW(errRow), err.toUtf8().constData());
                gtk_list_box_append(GTK_LIST_BOX(stLock->packListBox), errRow);
            }
            gtk_widget_set_sensitive(stLock->packLoadMoreBtn, TRUE);
            gtk_button_set_label(GTK_BUTTON(stLock->packLoadMoreBtn), "Load More");
        });

        job->start();
    };

    // ---- Signals ----
    struct SignalCtx {
        std::shared_ptr<NewInstState> s;
        std::function<void()> rebuildMc;
        std::function<void(bool)> loadMc;
        std::function<void(bool)> refreshLoader;
        std::function<void()> syncSort;
        std::function<void(bool)> searchPacks;
    };
    auto sig = std::make_shared<SignalCtx>(
        SignalCtx{ st, rebuildMcList, loadMcVersions, refreshLoaderVersions, syncSortDropdown, searchModpacks });

    auto onNavSelected = +[](GtkListBox*, GtkListBoxRow* row, gpointer ud) {
        if (!row) {
            return;
        }
        auto* c = static_cast<SignalCtx*>(ud);
        const char* tid = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "tab-id"));
        const char* sp = static_cast<const char*>(g_object_get_data(G_OBJECT(row), "stack-page"));
        if (tid) {
            c->s->activeTab = QString::fromUtf8(tid);
        }
        if (sp) {
            gtk_stack_set_visible_child_name(GTK_STACK(c->s->stack), sp);
        }
        if (c->s->activeTab == QStringLiteral("modrinth") || c->s->activeTab == QStringLiteral("curseforge")) {
            c->syncSort();
            c->searchPacks(false);
        }
        c->s->updateCreateSensitivity();
    };
    g_signal_connect(navList, "row-selected", G_CALLBACK(onNavSelected), sig.get());

    auto onMcSelected = +[](GtkListBox*, GtkListBoxRow* row, gpointer ud) {
        if (!row) {
            return;
        }
        auto* c = static_cast<SignalCtx*>(ud);
        gpointer rawIdx = g_object_get_data(G_OBJECT(row), "ver-idx");
        if (!rawIdx && c->s->filteredMc.isEmpty()) {
            return;
        }
        int idx = GPOINTER_TO_INT(rawIdx);
        if (idx >= 0 && idx < c->s->filteredMc.size()) {
            c->s->selectedMc = c->s->filteredMc[idx];
            QString curName = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(c->s->nameEntry))).trimmed();
            if (curName.isEmpty() || curName.startsWith(QStringLiteral("Minecraft "))) {
                QString sug = QStringLiteral("Minecraft %1").arg(c->s->selectedMc->descriptor());
                gtk_editable_set_text(GTK_EDITABLE(c->s->nameEntry), sug.toUtf8().constData());
            }
            c->refreshLoader(false);
            c->s->updateCreateSensitivity();
        }
    };
    g_signal_connect(verListBox, "row-selected", G_CALLBACK(onMcSelected), sig.get());

    auto onMcFilterChanged = +[](GtkWidget*, gpointer ud) { static_cast<SignalCtx*>(ud)->rebuildMc(); };
    g_signal_connect(verSearch, "search-changed", G_CALLBACK(onMcFilterChanged), sig.get());
    g_signal_connect(relToggle, "toggled", G_CALLBACK(onMcFilterChanged), sig.get());
    g_signal_connect(snapToggle, "toggled", G_CALLBACK(onMcFilterChanged), sig.get());
    g_signal_connect(oldToggle, "toggled", G_CALLBACK(onMcFilterChanged), sig.get());

    g_signal_connect(verRefreshBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SignalCtx*>(ud)->loadMc(true); }), sig.get());

    g_signal_connect(loaderDrop, "notify::selected",
                     G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) { static_cast<SignalCtx*>(ud)->refreshLoader(false); }), sig.get());
    g_signal_connect(loaderRefreshBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SignalCtx*>(ud)->refreshLoader(true); }), sig.get());

    g_signal_connect(impUrlRow, "changed",
                     G_CALLBACK(+[](GtkEditable*, gpointer ud) { static_cast<SignalCtx*>(ud)->s->updateCreateSensitivity(); }), sig.get());

    g_signal_connect(packSearchBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SignalCtx*>(ud)->searchPacks(false); }), sig.get());
    g_signal_connect(packSearchEntry, "activate",
                     G_CALLBACK(+[](GtkSearchEntry*, gpointer ud) { static_cast<SignalCtx*>(ud)->searchPacks(false); }), sig.get());
    g_signal_connect(packSortDrop, "notify::selected",
                     G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) {
                         auto* c = static_cast<SignalCtx*>(ud);
                         if (!c->s->updatingSortCombo) {
                             c->searchPacks(false);
                         }
                     }),
                     sig.get());
    g_signal_connect(packLoadMoreBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SignalCtx*>(ud)->searchPacks(true); }), sig.get());

    g_signal_connect(packVerDrop, "notify::selected",
                     G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) { static_cast<SignalCtx*>(ud)->s->updateCreateSensitivity(); }),
                     sig.get());

    g_signal_connect(packWebBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* c = static_cast<SignalCtx*>(ud);
                         if (c->s->selectedPack && !c->s->selectedPack->websiteUrl.isEmpty()) {
                             DesktopServices::openUrl(QUrl(c->s->selectedPack->websiteUrl));
                         }
                     }),
                     sig.get());

    auto onPackSelected = +[](GtkListBox*, GtkListBoxRow* row, gpointer ud) {
        if (!row) {
            return;
        }
        auto* c = static_cast<SignalCtx*>(ud);
        auto s = c->s;
        int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "pack-idx"));
        if (idx < 0 || idx >= s->packs.size()) {
            return;
        }

        const uint64_t dgen = ++s->detailGen;
        if (s->activeVerTask && s->activeVerTask->isRunning()) {
            s->activeVerTask->abort();
        }
        if (s->activeDetailTask && s->activeDetailTask->isRunning()) {
            s->activeDetailTask->abort();
        }

        s->selectedPack = s->packs[idx];
        s->packVersions.clear();

        gtk_label_set_text(GTK_LABEL(s->packTitleLbl), s->selectedPack->name.toUtf8().constData());
        gtk_label_set_text(GTK_LABEL(s->packAuthorLbl), formatAuthors(s->selectedPack->authors).toUtf8().constData());
        gtk_label_set_text(GTK_LABEL(s->packDescLbl), cleanPackDescription(s->selectedPack->description).toUtf8().constData());
        gtk_widget_set_visible(s->packWebBtn, !s->selectedPack->websiteUrl.isEmpty() ? TRUE : FALSE);
        gtk_editable_set_text(GTK_EDITABLE(s->nameEntry), s->selectedPack->name.toUtf8().constData());

        // Show cached logo in detail header immediately if already downloaded
        const QString logoPath = s->logoCachePaths.value(s->selectedPack->addonId.toString());
        if (!logoPath.isEmpty()) {
            QImage img(logoPath);
            if (!img.isNull()) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(104, 104, Qt::KeepAspectRatio, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(s->packDetailIcon), GDK_PAINTABLE(tex));
                    gtk_widget_set_visible(s->packDetailIcon, TRUE);
                    g_object_unref(tex);
                }
            } else {
                gtk_widget_set_visible(s->packDetailIcon, FALSE);
            }
        } else {
            gtk_widget_set_visible(s->packDetailIcon, FALSE);
        }

        gtk_label_set_text(GTK_LABEL(s->packVerStatusLbl), "Loading available versions...");
        gtk_drop_down_set_model(GTK_DROP_DOWN(s->packVerDrop), nullptr);
        gtk_widget_set_sensitive(s->packVerDrop, FALSE);
        s->updateCreateSensitivity();

        const ResourceAPI& api = s->currentPackApi();
        std::weak_ptr<NewInstState> weak = s;

        // 1. Fetch full project details (body + authors + website) — NEVER delete detailResp!
        auto [detailJob, detailResp] = api.getProjectTask(s->selectedPack->addonId.toString(), true, false);
        s->activeDetailTask = detailJob;
        QObject::connect(detailJob.get(), &Task::succeeded, &s->ctx, [weak, detailResp, dgen]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen || !detailResp) {
                return;
            }
            if (!detailResp->authors.isEmpty()) {
                gtk_label_set_text(GTK_LABEL(stLock->packAuthorLbl), formatAuthors(detailResp->authors).toUtf8().constData());
            }
            if (!detailResp->websiteUrl.isEmpty()) {
                stLock->selectedPack->websiteUrl = detailResp->websiteUrl;
                gtk_widget_set_visible(stLock->packWebBtn, TRUE);
            }
            QString fullBody = cleanPackDescription(detailResp->extraData.body);
            if (!fullBody.isEmpty()) {
                gtk_label_set_text(GTK_LABEL(stLock->packDescLbl), fullBody.toUtf8().constData());
            }
        });
        detailJob->start();

        // 2. Fetch downloadable versions — ALWAYS provide onSucceed, onFail, AND onAbort!
        ResourceAPI::VersionSearchArgs vargs;
        vargs.pack = s->selectedPack;
        vargs.resourceType = ModPlatform::ResourceType::Modpack;

        ResourceAPI::Callback<QVector<ModPlatform::IndexedVersion>> cbs;
        cbs.onSucceed = [weak, dgen](QVector<ModPlatform::IndexedVersion>& vers) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen) {
                return;
            }
            stLock->packVersions = vers;
            GtkStringList* sl = gtk_string_list_new(nullptr);
            for (const auto& v : vers) {
                gtk_string_list_append(sl, versionLabelForPack(v).toUtf8().constData());
            }
            gtk_drop_down_set_model(GTK_DROP_DOWN(stLock->packVerDrop), G_LIST_MODEL(sl));
            g_object_unref(sl);

            if (vers.isEmpty()) {
                gtk_widget_set_sensitive(stLock->packVerDrop, FALSE);
                gtk_label_set_text(GTK_LABEL(stLock->packVerStatusLbl),
                                   "No downloadable versions available (author may have disabled 3rd-party downloads).");
            } else {
                gtk_widget_set_sensitive(stLock->packVerDrop, TRUE);
                QString msg = QStringLiteral("%1 version(s) available:").arg(vers.size());
                gtk_label_set_text(GTK_LABEL(stLock->packVerStatusLbl), msg.toUtf8().constData());
            }
            stLock->updateCreateSensitivity();
        };
        cbs.onFail = [weak, dgen](const QString& reason, int) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen) {
                return;
            }
            QString msg = QStringLiteral("Failed to load versions: %1").arg(reason);
            gtk_label_set_text(GTK_LABEL(stLock->packVerStatusLbl), msg.toUtf8().constData());
            stLock->updateCreateSensitivity();
        };
        cbs.onAbort = []() {};

        s->activeVerTask = api.getProjectVersions(vargs, cbs);
        if (s->activeVerTask) {
            s->activeVerTask->start();
        }
    };
    g_signal_connect(packListBox, "row-selected", G_CALLBACK(onPackSelected), sig.get());

    g_signal_connect(
        iconBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* c = static_cast<SignalCtx*>(ud);
            GtkIconPickerDialog picker(c->s->parent, c->s->iconKey);
            if (auto chosen = picker.run()) {
                c->s->iconKey = *chosen;
                if (GdkTexture* tex = textureForInstanceIcon(c->s->iconKey, 52, 10)) {
                    gtk_picture_set_paintable(GTK_PICTURE(c->s->iconPic), GDK_PAINTABLE(tex));
                    g_object_unref(tex);
                }
            }
        }),
        sig.get());

    g_signal_connect(
        impBrowseBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* c = static_cast<SignalCtx*>(ud);
            if (auto path = GtkDialogService::askOpenFile(c->s->parent, QStringLiteral("Select Modpack Archive"),
                                                          QStringLiteral("Modpack Archives"), { "*.zip", "*.mrpack" })) {
                gtk_editable_set_text(GTK_EDITABLE(c->s->impUrlRow), path->toUtf8().constData());
                if (QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(c->s->nameEntry))).trimmed().isEmpty()) {
                    gtk_editable_set_text(GTK_EDITABLE(c->s->nameEntry), QFileInfo(*path).completeBaseName().toUtf8().constData());
                }
                c->s->updateCreateSensitivity();
            }
        }),
        sig.get());

    g_signal_connect(cancelBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { adw_dialog_force_close(static_cast<SignalCtx*>(ud)->s->dialog); }),
                     sig.get());

    auto onCreateClicked = +[](GtkButton*, gpointer ud) {
        auto* c = static_cast<SignalCtx*>(ud);
        auto s = c->s;
        QString name = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->nameEntry))).trimmed();
        QString group = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->groupEntry))).trimmed();
        QString iconToUse = s->iconKey;

        if (s->activeTab == QStringLiteral("custom")) {
            if (!s->selectedMc) {
                return;
            }
            if (name.isEmpty()) {
                name = QStringLiteral("Minecraft %1").arg(s->selectedMc->descriptor());
            }

            guint lIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->loaderDrop));
            guint lvIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->loaderVerDrop));
            if (lIdx > 0 && (lIdx - 1) < s->loaders.size() && lvIdx < static_cast<guint>(s->filteredLoaders.size())) {
                const auto compId = s->loaders[lIdx - 1].componentId();
                if (compId.has_value()) {
                    s->resultTask = std::make_unique<VanillaCreationTask>(s->selectedMc, compId.value(),
                                                                          s->filteredLoaders[static_cast<int>(lvIdx)]);
                }
            } else {
                s->resultTask = std::make_unique<VanillaCreationTask>(s->selectedMc);
            }
        } else if (s->activeTab == QStringLiteral("import")) {
            QString raw = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->impUrlRow))).trimmed();
            if (raw.isEmpty()) {
                return;
            }
            QUrl url = QUrl::fromUserInput(raw);
            if (name.isEmpty()) {
                name = QFileInfo(raw).completeBaseName();
            }
            s->resultTask = std::make_unique<InstanceImportTask>(url, true, nullptr, s->extraInfo);
        } else {
            guint vIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->packVerDrop));
            if (!s->selectedPack || vIdx >= static_cast<guint>(s->packVersions.size())) {
                return;
            }
            const auto& ver = s->packVersions[static_cast<int>(vIdx)];
            if (ver.downloadUrl.isEmpty()) {
                return;
            }
            QMap<QString, QString> extra;
            extra[QStringLiteral("pack_id")] = s->selectedPack->addonId.toString();
            extra[QStringLiteral("pack_version_id")] = ver.fileId.toString();
            extra[QStringLiteral("original_instance_id")] = QString();
            if (name.isEmpty()) {
                name = s->selectedPack->name;
            }
            // If user kept default icon and we already cached the modpack's logo, install it cleanly!
            if (iconToUse == QStringLiteral("default") && APPLICATION->icons()) {
                const QString logoPath = s->logoCachePaths.value(s->selectedPack->addonId.toString());
                if (!logoPath.isEmpty() && QFileInfo::exists(logoPath)) {
                    QString key = s->selectedPack->logoName.isEmpty() ? s->selectedPack->slug : s->selectedPack->logoName;
                    if (!key.isEmpty()) {
                        APPLICATION->icons()->addIcon(key, s->selectedPack->name, logoPath, IconType::Transient);
                        iconToUse = key;
                    }
                }
            }
            s->resultTask = std::make_unique<InstanceImportTask>(QUrl(ver.downloadUrl), true, nullptr, extra);
        }

        if (s->resultTask) {
            s->resultTask->setName(name);
            s->resultTask->setGroup(group);
            s->resultTask->setIcon(iconToUse);
            adw_dialog_force_close(s->dialog);
        }
    };
    g_signal_connect(createBtn, "clicked", G_CALLBACK(onCreateClicked), sig.get());

    g_signal_connect(dialog, "closed",
                     G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         auto* c = static_cast<SignalCtx*>(ud);
                         c->s->alive = false;
                         if (c->s->activeSearchTask && c->s->activeSearchTask->isRunning())
                             c->s->activeSearchTask->abort();
                         if (c->s->activeVerTask && c->s->activeVerTask->isRunning())
                             c->s->activeVerTask->abort();
                         if (c->s->activeDetailTask && c->s->activeDetailTask->isRunning())
                             c->s->activeDetailTask->abort();
                         if (c->s->activeMcTask && c->s->activeMcTask->isRunning())
                             c->s->activeMcTask->abort();
                         if (c->s->activeLoaderTask && c->s->activeLoaderTask->isRunning())
                             c->s->activeLoaderTask->abort();
                         g_main_loop_quit(c->s->loop);
                     }),
                     sig.get());

    // Start loading Minecraft versions immediately
    loadMcVersions(false);

    // Select initial tab (Import if URL was dropped, otherwise Custom)
    int initialIdx = m_importUrl.isEmpty() ? 0 : 1;
    if (GtkListBoxRow* r = gtk_list_box_get_row_at_index(GTK_LIST_BOX(navList), initialIdx)) {
        gtk_list_box_select_row(GTK_LIST_BOX(navList), r);
    }

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st->loop);
    g_main_loop_unref(st->loop);
    return st->resultTask.release();
}

}  // namespace PrismGtk
