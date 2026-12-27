// SPDX-License-Identifier: GPL-3.0-only
#include "GtkResourceDownloadDialog.h"

#include "Application.h"
#include "DesktopServices.h"
#include "ResourceDownloadTask.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/ResourceFolderModel.h"
#include "modplatform/flame/FlameAPI.h"
#include "modplatform/modrinth/ModrinthAPI.h"
#include "net/ApiRequest.h"
#include "net/HttpMetaCache.h"
#include "net/NetJob.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkDialogService.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <QVector>
#include <cstdint>
#include <memory>

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

namespace {

QString resourceTypeTitle(ModPlatform::ResourceType t)
{
    switch (t) {
        case ModPlatform::ResourceType::Mod:
            return QStringLiteral("Download Mods");
        case ModPlatform::ResourceType::ResourcePack:
            return QStringLiteral("Download Resource Packs");
        case ModPlatform::ResourceType::TexturePack:
            return QStringLiteral("Download Texture Packs");
        case ModPlatform::ResourceType::ShaderPack:
            return QStringLiteral("Download Shader Packs");
        case ModPlatform::ResourceType::DataPack:
            return QStringLiteral("Download Data Packs");
        default:
            return QStringLiteral("Download Resources");
    }
}

QString cleanBodyText(const QString& raw)
{
    if (raw.isEmpty()) {
        return {};
    }
    QString text = raw;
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

QString formatVersionChoice(const ModPlatform::IndexedVersion& v)
{
    QString s = v.getVersionDisplayString().trimmed();
    if (s.endsWith(QStringLiteral("—"))) {
        s.chop(1);
        s = s.trimmed();
    }
    if (!s.isEmpty() && s != QStringLiteral("—")) {
        return s;
    }
    return v.version.isEmpty() ? v.fileName : QStringLiteral("%1 — %2").arg(v.version, v.fileName);
}

}  // namespace

GtkResourceDownloadDialog::GtkResourceDownloadDialog(GtkWindow* parent,
                                                     MinecraftInstance* instance,
                                                     ResourceFolderModel* targetModel,
                                                     ModPlatform::ResourceType type,
                                                     QObject* parentObj)
    : QObject(parentObj), m_parent(parent), m_instance(instance), m_model(targetModel), m_type(type)
{
}

void GtkResourceDownloadDialog::run()
{
    if (!m_instance || !m_model) {
        return;
    }

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, resourceTypeTitle(m_type).toUtf8().constData());
    adw_dialog_set_content_width(dialog, 960);
    adw_dialog_set_content_height(dialog, 650);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    // Provider selector: Modrinth / CurseForge
    GtkWidget* provBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(provBox, "linked");
    GtkWidget* mrBtn = gtk_toggle_button_new_with_label("Modrinth");
    GtkWidget* cfBtn = gtk_toggle_button_new_with_label("CurseForge");
    gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(cfBtn), GTK_TOGGLE_BUTTON(mrBtn));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(mrBtn), TRUE);
    gtk_box_append(GTK_BOX(provBox), mrBtn);
    gtk_box_append(GTK_BOX(provBox), cfBtn);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), provBox);

    // Compatibility filter toggle (filter by instance MC version + mod loader)
    GtkWidget* filterToggle = gtk_toggle_button_new_with_label("Match Instance");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(filterToggle), TRUE);
    gtk_widget_add_css_class(filterToggle, "pill");
    gtk_widget_set_tooltip_text(filterToggle, "Filter results by this instance's Minecraft version and mod loader");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), filterToggle);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* body = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);

    // Left column: search + sort + results list + Load More
    GtkWidget* leftCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_size_request(leftCol, 450, -1);
    gtk_widget_set_margin_start(leftCol, 14);
    gtk_widget_set_margin_end(leftCol, 10);
    gtk_widget_set_margin_top(leftCol, 10);
    gtk_widget_set_margin_bottom(leftCol, 14);

    GtkWidget* searchRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget* searchEntry = gtk_search_entry_new();
    gtk_widget_add_css_class(searchEntry, "prism-search-entry");
    gtk_widget_set_hexpand(searchEntry, TRUE);
    g_object_set(searchEntry, "placeholder-text", "Search projects...", nullptr);

    GtkWidget* sortDrop = gtk_drop_down_new_from_strings(nullptr);
    gtk_widget_set_size_request(sortDrop, 152, -1);

    GtkWidget* searchBtn = gtk_button_new_with_label("Search");
    gtk_widget_add_css_class(searchBtn, "pill");
    gtk_box_append(GTK_BOX(searchRow), searchEntry);
    gtk_box_append(GTK_BOX(searchRow), sortDrop);
    gtk_box_append(GTK_BOX(searchRow), searchBtn);
    gtk_box_append(GTK_BOX(leftCol), searchRow);

    GtkWidget* listScroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(listScroll, TRUE);
    GtkWidget* resultsList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(resultsList), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(resultsList, "boxed-list");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(listScroll), resultsList);
    gtk_box_append(GTK_BOX(leftCol), listScroll);

    GtkWidget* loadMoreBtn = gtk_button_new_with_label("Load More");
    gtk_widget_add_css_class(loadMoreBtn, "pill");
    gtk_widget_set_visible(loadMoreBtn, FALSE);
    gtk_box_append(GTK_BOX(leftCol), loadMoreBtn);

    gtk_box_append(GTK_BOX(body), leftCol);
    gtk_box_append(GTK_BOX(body), gtk_separator_new(GTK_ORIENTATION_VERTICAL));

    // Right column: icon + details + version dropdown + Install CTA
    GtkWidget* rightCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_hexpand(rightCol, TRUE);
    gtk_widget_set_margin_start(rightCol, 16);
    gtk_widget_set_margin_end(rightCol, 16);
    gtk_widget_set_margin_top(rightCol, 14);
    gtk_widget_set_margin_bottom(rightCol, 16);

    GtkWidget* detailHdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* detailIcon = gtk_picture_new();
    gtk_widget_set_size_request(detailIcon, 52, 52);
    gtk_picture_set_content_fit(GTK_PICTURE(detailIcon), GTK_CONTENT_FIT_CONTAIN);
    gtk_widget_set_visible(detailIcon, FALSE);
    gtk_box_append(GTK_BOX(detailHdr), detailIcon);

    GtkWidget* titleCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(titleCol, TRUE);
    gtk_widget_set_valign(titleCol, GTK_ALIGN_CENTER);

    GtkWidget* detailTitle = gtk_label_new("Select a project");
    gtk_label_set_xalign(GTK_LABEL(detailTitle), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(detailTitle), TRUE);
    gtk_widget_add_css_class(detailTitle, "title-2");
    gtk_box_append(GTK_BOX(titleCol), detailTitle);

    GtkWidget* detailSub = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(detailSub), 0.0f);
    gtk_widget_add_css_class(detailSub, "caption");
    gtk_widget_add_css_class(detailSub, "dim-label");
    gtk_box_append(GTK_BOX(titleCol), detailSub);
    gtk_box_append(GTK_BOX(detailHdr), titleCol);

    GtkWidget* webBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(webBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("globe"), 16));
    gtk_widget_add_css_class(webBtn, "circular");
    gtk_widget_set_valign(webBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(webBtn, "Open project website");
    gtk_widget_set_visible(webBtn, FALSE);
    gtk_box_append(GTK_BOX(detailHdr), webBtn);
    gtk_box_append(GTK_BOX(rightCol), detailHdr);

    GtkWidget* descScroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(descScroll, TRUE);
    GtkWidget* descLabel = gtk_label_new("Search Modrinth or CurseForge to browse compatible files for this instance.");
    gtk_label_set_xalign(GTK_LABEL(descLabel), 0.0f);
    gtk_label_set_yalign(GTK_LABEL(descLabel), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(descLabel), TRUE);
    gtk_label_set_selectable(GTK_LABEL(descLabel), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(descScroll), descLabel);
    gtk_box_append(GTK_BOX(rightCol), descScroll);

    GtkWidget* verStatusLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(verStatusLabel), 0.0f);
    gtk_widget_add_css_class(verStatusLabel, "caption");
    gtk_widget_add_css_class(verStatusLabel, "dim-label");
    gtk_box_append(GTK_BOX(rightCol), verStatusLabel);

    GtkWidget* verDrop = gtk_drop_down_new_from_strings(nullptr);
    gtk_widget_set_hexpand(verDrop, TRUE);
    gtk_widget_set_sensitive(verDrop, FALSE);
    gtk_box_append(GTK_BOX(rightCol), verDrop);

    GtkWidget* installBtn = gtk_button_new_with_label("Install Selected Version");
    gtk_widget_add_css_class(installBtn, "suggested-action");
    gtk_widget_add_css_class(installBtn, "pill");
    gtk_widget_set_sensitive(installBtn, FALSE);
    gtk_box_append(GTK_BOX(rightCol), installBtn);

    gtk_box_append(GTK_BOX(body), rightCol);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), body);
    adw_dialog_set_child(dialog, tv);

    struct BrowserState {
        bool alive = true;
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWindow* parent = nullptr;
        MinecraftInstance* instance = nullptr;
        ResourceFolderModel* model = nullptr;
        ModPlatform::ResourceType type;
        bool useFlame = false;

        GtkWidget* filterToggle = nullptr;
        GtkWidget* searchEntry = nullptr;
        GtkWidget* sortDrop = nullptr;
        GtkWidget* resultsList = nullptr;
        GtkWidget* loadMoreBtn = nullptr;
        GtkWidget* detailIcon = nullptr;
        GtkWidget* detailTitle = nullptr;
        GtkWidget* detailSub = nullptr;
        GtkWidget* webBtn = nullptr;
        GtkWidget* descLabel = nullptr;
        GtkWidget* verStatusLabel = nullptr;
        GtkWidget* verDrop = nullptr;
        GtkWidget* installBtn = nullptr;

        QList<ResourceAPI::SortingMethod> sortMethods;
        bool updatingSortCombo = false;
        int offset = 0;

        QList<ModPlatform::IndexedPack::Ptr> packs;
        QHash<int, GtkWidget*> rowIcons;
        QHash<QString, QString> logoPaths;
        ModPlatform::IndexedPack::Ptr selectedPack;
        QVector<ModPlatform::IndexedVersion> versions;

        Task::Ptr activeSearchTask;
        Task::Ptr activeVersionsTask;
        Task::Ptr activeDetailTask;
        QList<Task::Ptr> logoTasks;
        uint64_t searchGen = 0;
        uint64_t detailGen = 0;
        QObject ctx;

        const ResourceAPI& currentApi() const
        {
            if (useFlame) {
                return FlameAPI::get();
            }
            return ModrinthAPI::get();
        }
    };

    auto st = std::make_shared<BrowserState>();
    st->loop = g_main_loop_new(nullptr, FALSE);
    st->dialog = dialog;
    st->parent = m_parent;
    st->instance = m_instance;
    st->model = m_model;
    st->type = m_type;
    st->filterToggle = filterToggle;
    st->searchEntry = searchEntry;
    st->sortDrop = sortDrop;
    st->resultsList = resultsList;
    st->loadMoreBtn = loadMoreBtn;
    st->detailIcon = detailIcon;
    st->detailTitle = detailTitle;
    st->detailSub = detailSub;
    st->webBtn = webBtn;
    st->descLabel = descLabel;
    st->verStatusLabel = verStatusLabel;
    st->verDrop = verDrop;
    st->installBtn = installBtn;

    auto syncSortCombo = [weak = std::weak_ptr<BrowserState>(st)]() {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        s->updatingSortCombo = true;
        s->sortMethods = s->currentApi().getSortingMethods();
        GtkStringList* sl = gtk_string_list_new(nullptr);
        for (const auto& m : s->sortMethods) {
            gtk_string_list_append(sl, m.readableName.toUtf8().constData());
        }
        gtk_drop_down_set_model(GTK_DROP_DOWN(s->sortDrop), G_LIST_MODEL(sl));
        g_object_unref(sl);
        if (!s->sortMethods.isEmpty()) {
            gtk_drop_down_set_selected(GTK_DROP_DOWN(s->sortDrop), 0);
        }
        s->updatingSortCombo = false;
    };

    auto queueThumbnail = [weak = std::weak_ptr<BrowserState>(st)](int idx,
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
        auto applyLogo = [weak, idx, pack, fullPath, gen]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            QImage img(fullPath);
            if (img.isNull()) {
                return;
            }
            stLock->logoPaths.insert(pack->addonId.toString(), fullPath);
            if (GtkWidget* pic = stLock->rowIcons.value(idx, nullptr)) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(72, 72, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
                    g_object_unref(tex);
                }
            }
            if (stLock->selectedPack && stLock->selectedPack->addonId == pack->addonId) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(104, 104, Qt::KeepAspectRatio, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(stLock->detailIcon), GDK_PAINTABLE(tex));
                    gtk_widget_set_visible(stLock->detailIcon, TRUE);
                    g_object_unref(tex);
                }
            }
        };

        if (!entry->isStale() && QFileInfo::exists(fullPath)) {
            applyLogo();
            return;
        }
        auto job = makeShared<NetJob>(QStringLiteral("ResLogo::%1").arg(safeName), APPLICATION->network());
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

    auto performSearch = [weak = std::weak_ptr<BrowserState>(st), queueThumbnail](bool append) {
        auto s = weak.lock();
        if (!s || !s->alive) {
            return;
        }
        if (s->activeSearchTask && s->activeSearchTask->isRunning()) {
            s->activeSearchTask->abort();
        }
        const uint64_t gen = ++s->searchGen;

        if (!append) {
            s->offset = 0;
            while (GtkWidget* child = gtk_widget_get_first_child(s->resultsList)) {
                gtk_list_box_remove(GTK_LIST_BOX(s->resultsList), child);
            }
            s->packs.clear();
            s->rowIcons.clear();
            s->logoTasks.clear();
            s->selectedPack = nullptr;
            s->versions.clear();
            gtk_widget_set_visible(s->loadMoreBtn, FALSE);
            gtk_widget_set_visible(s->detailIcon, FALSE);
            gtk_widget_set_visible(s->webBtn, FALSE);
            gtk_label_set_text(GTK_LABEL(s->detailTitle), "Select a project");
            gtk_label_set_text(GTK_LABEL(s->detailSub), "");
            gtk_label_set_text(GTK_LABEL(s->descLabel), "Choose a result on the left to inspect versions and install.");
            gtk_label_set_text(GTK_LABEL(s->verStatusLabel), "");
            gtk_drop_down_set_model(GTK_DROP_DOWN(s->verDrop), nullptr);
            gtk_widget_set_sensitive(s->verDrop, FALSE);
            gtk_widget_set_sensitive(s->installBtn, FALSE);
            gtk_button_set_label(GTK_BUTTON(s->installBtn), "Install Selected Version");

            GtkWidget* loadingRow = adw_action_row_new();
            adw_preferences_row_set_title(ADW_PREFERENCES_ROW(loadingRow), "Searching...");
            gtk_list_box_append(GTK_LIST_BOX(s->resultsList), loadingRow);
        } else {
            gtk_widget_set_sensitive(s->loadMoreBtn, FALSE);
            gtk_button_set_label(GTK_BUTTON(s->loadMoreBtn), "Loading...");
        }

        ResourceAPI::SearchArgs args;
        args.type = s->type;
        args.offset = s->offset;
        args.side = ModPlatform::SideType::NoSide;

        const char* q = gtk_editable_get_text(GTK_EDITABLE(s->searchEntry));
        QString query = QString::fromUtf8(q ? q : "").trimmed();
        if (!query.isEmpty()) {
            args.search = query;
        }

        const bool filterByInstance = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(s->filterToggle)) == TRUE;
        if (filterByInstance) {
            if (auto profile = s->instance->getPackProfile()) {
                QString mcVer = profile->getComponentVersion(QStringLiteral("net.minecraft"));
                if (!mcVer.isEmpty()) {
                    args.versions = std::vector<Version>{ Version(mcVer) };
                }
                if (s->type == ModPlatform::ResourceType::Mod) {
                    args.loaders = profile->getSupportedModLoadersOrOverride();
                }
            }
        }

        guint sortIdx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->sortDrop));
        if (sortIdx < static_cast<guint>(s->sortMethods.size())) {
            args.sorting = s->sortMethods[static_cast<int>(sortIdx)];
        } else if (!s->sortMethods.isEmpty()) {
            args.sorting = s->sortMethods.first();
        }

        const QString providerBase = s->useFlame ? QStringLiteral("FlameMods") : QStringLiteral("ModrinthMods");

        // NOTE: responsePtr is owned by Net::RPCSink inside job — NEVER delete responsePtr!
        auto [job, responsePtr] = s->currentApi().searchProjectsTask(args);
        job->setAskRetry(false);
        s->activeSearchTask = job;

        QObject::connect(job.get(), &Task::succeeded, &s->ctx, [weak, responsePtr, gen, append, providerBase, queueThumbnail]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            if (!append) {
                while (GtkWidget* child = gtk_widget_get_first_child(stLock->resultsList)) {
                    gtk_list_box_remove(GTK_LIST_BOX(stLock->resultsList), child);
                }
            }
            int added = 0;
            if (responsePtr) {
                for (const auto& item : *responsePtr) {
                    auto ptr = std::make_shared<ModPlatform::IndexedPack>(item);
                    const int idx = stLock->packs.size();
                    stLock->packs.append(ptr);

                    GtkWidget* row = adw_action_row_new();
                    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), ptr->name.toUtf8().constData());
                    adw_action_row_set_subtitle(ADW_ACTION_ROW(row), ptr->description.simplified().left(115).toUtf8().constData());

                    GtkWidget* pic = gtk_picture_new();
                    gtk_widget_set_size_request(pic, 36, 36);
                    gtk_widget_set_valign(pic, GTK_ALIGN_CENTER);
                    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
                    adw_action_row_add_prefix(ADW_ACTION_ROW(row), pic);
                    stLock->rowIcons.insert(idx, pic);

                    g_object_set_data(G_OBJECT(row), "pack-idx", GINT_TO_POINTER(idx));
                    gtk_list_box_append(GTK_LIST_BOX(stLock->resultsList), row);
                    queueThumbnail(idx, ptr, providerBase, gen);
                    added++;
                }
            }
            stLock->offset += added;
            gtk_widget_set_sensitive(stLock->loadMoreBtn, TRUE);
            gtk_button_set_label(GTK_BUTTON(stLock->loadMoreBtn), "Load More");
            gtk_widget_set_visible(stLock->loadMoreBtn, added >= ResourceAPI::SearchPageSize ? TRUE : FALSE);

            if (stLock->packs.isEmpty()) {
                GtkWidget* emptyRow = adw_action_row_new();
                adw_preferences_row_set_title(ADW_PREFERENCES_ROW(emptyRow), "No matching results found");
                adw_action_row_set_subtitle(ADW_ACTION_ROW(emptyRow),
                                            "Try clearing your search or toggling off 'Match Instance'.");
                gtk_list_box_append(GTK_LIST_BOX(stLock->resultsList), emptyRow);
            }
        });

        QObject::connect(job.get(), &Task::failed, &s->ctx, [weak, gen, append](const QString& reason) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->searchGen != gen) {
                return;
            }
            if (!append) {
                while (GtkWidget* child = gtk_widget_get_first_child(stLock->resultsList)) {
                    gtk_list_box_remove(GTK_LIST_BOX(stLock->resultsList), child);
                }
                GtkWidget* errRow = adw_action_row_new();
                adw_preferences_row_set_title(ADW_PREFERENCES_ROW(errRow), "Search failed");
                adw_action_row_set_subtitle(ADW_ACTION_ROW(errRow), reason.toUtf8().constData());
                gtk_list_box_append(GTK_LIST_BOX(stLock->resultsList), errRow);
            }
            gtk_widget_set_sensitive(stLock->loadMoreBtn, TRUE);
            gtk_button_set_label(GTK_BUTTON(stLock->loadMoreBtn), "Load More");
        });

        job->start();
    };

    struct SigCtx {
        std::shared_ptr<BrowserState> s;
        std::function<void()> syncSort;
        std::function<void(bool)> search;
    };
    auto sig = std::make_shared<SigCtx>(SigCtx{ st, syncSortCombo, performSearch });

    auto onResultSelected = +[](GtkListBox*, GtkListBoxRow* row, gpointer ud) {
        if (!row) {
            return;
        }
        auto* c = static_cast<SigCtx*>(ud);
        auto s = c->s;
        int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "pack-idx"));
        if (idx < 0 || idx >= s->packs.size()) {
            return;
        }

        const uint64_t dgen = ++s->detailGen;
        if (s->activeVersionsTask && s->activeVersionsTask->isRunning()) {
            s->activeVersionsTask->abort();
        }
        if (s->activeDetailTask && s->activeDetailTask->isRunning()) {
            s->activeDetailTask->abort();
        }

        s->selectedPack = s->packs[idx];
        s->versions.clear();
        gtk_label_set_text(GTK_LABEL(s->detailTitle), s->selectedPack->name.toUtf8().constData());
        QString authorStr;
        if (!s->selectedPack->authors.isEmpty()) {
            QStringList names;
            for (const auto& a : s->selectedPack->authors) {
                if (!a.name.isEmpty())
                    names << a.name;
            }
            if (!names.isEmpty())
                authorStr = QStringLiteral("by %1").arg(names.join(QStringLiteral(", ")));
        }
        gtk_label_set_text(GTK_LABEL(s->detailSub), authorStr.toUtf8().constData());
        gtk_label_set_text(GTK_LABEL(s->descLabel), cleanBodyText(s->selectedPack->description).toUtf8().constData());
        gtk_widget_set_visible(s->webBtn, !s->selectedPack->websiteUrl.isEmpty() ? TRUE : FALSE);
        gtk_label_set_text(GTK_LABEL(s->verStatusLabel), "Loading compatible versions...");
        gtk_drop_down_set_model(GTK_DROP_DOWN(s->verDrop), nullptr);
        gtk_widget_set_sensitive(s->verDrop, FALSE);
        gtk_widget_set_sensitive(s->installBtn, FALSE);
        gtk_button_set_label(GTK_BUTTON(s->installBtn), "Install Selected Version");

        const QString logoPath = s->logoPaths.value(s->selectedPack->addonId.toString());
        if (!logoPath.isEmpty()) {
            QImage img(logoPath);
            if (!img.isNull()) {
                if (GdkTexture* tex = textureFromQImage(img.scaled(104, 104, Qt::KeepAspectRatio, Qt::SmoothTransformation))) {
                    gtk_picture_set_paintable(GTK_PICTURE(s->detailIcon), GDK_PAINTABLE(tex));
                    gtk_widget_set_visible(s->detailIcon, TRUE);
                    g_object_unref(tex);
                }
            } else {
                gtk_widget_set_visible(s->detailIcon, FALSE);
            }
        } else {
            gtk_widget_set_visible(s->detailIcon, FALSE);
        }

        const ResourceAPI& api = s->currentApi();
        std::weak_ptr<BrowserState> weak = s;

        // 1. Fetch full project details (body + authors + website) — NEVER delete detailResp!
        auto [detailJob, detailResp] = api.getProjectTask(s->selectedPack->addonId.toString(), true, false);
        s->activeDetailTask = detailJob;
        QObject::connect(detailJob.get(), &Task::succeeded, &s->ctx, [weak, detailResp, dgen]() {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen || !detailResp) {
                return;
            }
            if (!detailResp->authors.isEmpty()) {
                QStringList names;
                for (const auto& a : detailResp->authors) {
                    if (!a.name.isEmpty())
                        names << a.name;
                }
                if (!names.isEmpty()) {
                    QString auth = QStringLiteral("by %1").arg(names.join(QStringLiteral(", ")));
                    gtk_label_set_text(GTK_LABEL(stLock->detailSub), auth.toUtf8().constData());
                }
            }
            if (!detailResp->websiteUrl.isEmpty()) {
                stLock->selectedPack->websiteUrl = detailResp->websiteUrl;
                gtk_widget_set_visible(stLock->webBtn, TRUE);
            }
            QString body = cleanBodyText(detailResp->extraData.body);
            if (!body.isEmpty()) {
                gtk_label_set_text(GTK_LABEL(stLock->descLabel), body.toUtf8().constData());
            }
        });
        detailJob->start();

        // 2. Fetch versions — ALWAYS provide onSucceed, onFail, AND onAbort!
        ResourceAPI::VersionSearchArgs vargs;
        vargs.pack = s->selectedPack;
        vargs.resourceType = s->type;
        if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(s->filterToggle)) == TRUE) {
            if (auto profile = s->instance->getPackProfile()) {
                QString mcVer = profile->getComponentVersion(QStringLiteral("net.minecraft"));
                if (!mcVer.isEmpty()) {
                    vargs.mcVersions = std::vector<Version>{ Version(mcVer) };
                }
                if (s->type == ModPlatform::ResourceType::Mod) {
                    vargs.loaders = profile->getSupportedModLoadersOrOverride();
                }
            }
        }

        ResourceAPI::Callback<QVector<ModPlatform::IndexedVersion>> cbs;
        cbs.onSucceed = [weak, dgen](QVector<ModPlatform::IndexedVersion>& vers) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen) {
                return;
            }
            stLock->versions = vers;
            GtkStringList* sl = gtk_string_list_new(nullptr);
            for (const auto& v : vers) {
                gtk_string_list_append(sl, formatVersionChoice(v).toUtf8().constData());
            }
            gtk_drop_down_set_model(GTK_DROP_DOWN(stLock->verDrop), G_LIST_MODEL(sl));
            g_object_unref(sl);

            if (vers.isEmpty()) {
                gtk_widget_set_sensitive(stLock->verDrop, FALSE);
                gtk_widget_set_sensitive(stLock->installBtn, FALSE);
                gtk_label_set_text(GTK_LABEL(stLock->verStatusLabel),
                                   "No compatible versions found. Try toggling off 'Match Instance' above.");
            } else {
                gtk_widget_set_sensitive(stLock->verDrop, TRUE);
                gtk_widget_set_sensitive(stLock->installBtn, TRUE);
                QString msg = QStringLiteral("%1 compatible version(s):").arg(vers.size());
                gtk_label_set_text(GTK_LABEL(stLock->verStatusLabel), msg.toUtf8().constData());
            }
        };
        cbs.onFail = [weak, dgen](const QString& err, int) {
            auto stLock = weak.lock();
            if (!stLock || !stLock->alive || stLock->detailGen != dgen) {
                return;
            }
            QString msg = QStringLiteral("Failed to load versions: %1").arg(err);
            gtk_label_set_text(GTK_LABEL(stLock->verStatusLabel), msg.toUtf8().constData());
        };
        cbs.onAbort = []() {};

        s->activeVersionsTask = api.getProjectVersions(vargs, cbs);
        if (s->activeVersionsTask) {
            s->activeVersionsTask->start();
        }
    };
    g_signal_connect(resultsList, "row-selected", G_CALLBACK(onResultSelected), sig.get());

    g_signal_connect(searchBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SigCtx*>(ud)->search(false); }), sig.get());
    g_signal_connect(searchEntry, "activate",
                     G_CALLBACK(+[](GtkSearchEntry*, gpointer ud) { static_cast<SigCtx*>(ud)->search(false); }), sig.get());
    g_signal_connect(loadMoreBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { static_cast<SigCtx*>(ud)->search(true); }), sig.get());
    g_signal_connect(filterToggle, "toggled",
                     G_CALLBACK(+[](GtkToggleButton*, gpointer ud) { static_cast<SigCtx*>(ud)->search(false); }), sig.get());
    g_signal_connect(sortDrop, "notify::selected",
                     G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) {
                         auto* c = static_cast<SigCtx*>(ud);
                         if (!c->s->updatingSortCombo) {
                             c->search(false);
                         }
                     }),
                     sig.get());
    g_signal_connect(cfBtn, "toggled",
                     G_CALLBACK(+[](GtkToggleButton* b, gpointer ud) {
                         auto* c = static_cast<SigCtx*>(ud);
                         c->s->useFlame = gtk_toggle_button_get_active(b) == TRUE;
                         c->syncSort();
                         c->search(false);
                     }),
                     sig.get());

    g_signal_connect(webBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* c = static_cast<SigCtx*>(ud);
                         if (c->s->selectedPack && !c->s->selectedPack->websiteUrl.isEmpty()) {
                             DesktopServices::openUrl(QUrl(c->s->selectedPack->websiteUrl));
                         }
                     }),
                     sig.get());

    g_signal_connect(
        installBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* c = static_cast<SigCtx*>(ud);
            auto s = c->s;
            guint idx = gtk_drop_down_get_selected(GTK_DROP_DOWN(s->verDrop));
            if (!s->selectedPack || idx >= static_cast<guint>(s->versions.size())) {
                return;
            }
            const auto ver = s->versions[static_cast<int>(idx)];
            auto dl = makeShared<ResourceDownloadTask>(s->selectedPack, ver, s->model);
            if (GtkDialogService::runTaskWithProgress(s->parent, dl.get(),
                                                      QStringLiteral("Installing %1").arg(s->selectedPack->name))) {
                s->model->update();
                gtk_button_set_label(GTK_BUTTON(s->installBtn), "Installed ✓ (Install Another)");
            }
        }),
        sig.get());

    g_signal_connect(dialog, "closed",
                     G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         auto* c = static_cast<SigCtx*>(ud);
                         c->s->alive = false;
                         if (c->s->activeSearchTask && c->s->activeSearchTask->isRunning())
                             c->s->activeSearchTask->abort();
                         if (c->s->activeVersionsTask && c->s->activeVersionsTask->isRunning())
                             c->s->activeVersionsTask->abort();
                         if (c->s->activeDetailTask && c->s->activeDetailTask->isRunning())
                             c->s->activeDetailTask->abort();
                         g_main_loop_quit(c->s->loop);
                     }),
                     sig.get());

    syncSortCombo();
    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    performSearch(false);
    g_main_loop_run(st->loop);
    g_main_loop_unref(st->loop);
}

}  // namespace PrismGtk
