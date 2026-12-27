// SPDX-License-Identifier: GPL-3.0-only
#include "GtkSkinManageDialog.h"

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "minecraft/skins/SkinList.h"
#include "minecraft/skins/SkinModel.h"
#include "minecraft/skins/SkinRequests.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkDialogService.h"

#include <QBuffer>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkSkinManageDialog::GtkSkinManageDialog(GtkWindow* parent, MinecraftAccountPtr account)
    : m_parent(parent), m_account(std::move(account))
{
}

void GtkSkinManageDialog::run()
{
    if (!m_account) {
        return;
    }

    const QString skinsDir = APPLICATION->settings()->get("SkinsDir").toString();
    FS::ensureFolderPathExists(skinsDir);
    SkinList skinList(nullptr, skinsDir, m_account);

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Manage Skins");
    adw_dialog_set_content_width(dialog, 820);
    adw_dialog_set_content_height(dialog, 560);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    GtkWidget* addFileBtn = gtk_button_new_with_label("Add Skin...");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), addFileBtn);

    GtkWidget* folderBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(folderBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 17));
    gtk_widget_set_tooltip_text(folderBtn, "Open Skins Folder");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), folderBtn);

    GtkWidget* applyBtn = gtk_button_new_with_label("Apply Skin");
    gtk_widget_add_css_class(applyBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), applyBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* split = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_margin_start(split, 18);
    gtk_widget_set_margin_end(split, 18);
    gtk_widget_set_margin_top(split, 10);
    gtk_widget_set_margin_bottom(split, 18);

    // Left: 3D Preview & Options Card
    GtkWidget* leftCol = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_size_request(leftCol, 270, -1);
    gtk_widget_add_css_class(leftCol, "prism-card-box");

    GtkWidget* previewPic = gtk_picture_new();
    gtk_widget_set_size_request(previewPic, 220, 220);
    gtk_widget_set_halign(previewPic, GTK_ALIGN_CENTER);
    gtk_picture_set_content_fit(GTK_PICTURE(previewPic), GTK_CONTENT_FIT_CONTAIN);
    gtk_box_append(GTK_BOX(leftCol), previewPic);

    GtkWidget* skinNameLbl = gtk_label_new("Current Skin");
    gtk_widget_add_css_class(skinNameLbl, "title-4");
    gtk_box_append(GTK_BOX(leftCol), skinNameLbl);

    GtkWidget* optGroup = adw_preferences_group_new();
    GtkWidget* slimRow = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(slimRow), "Slim Arms (Alex)");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(optGroup), slimRow);

    GtkWidget* capeRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(capeRow), "Cape");
    GtkStringList* capeNames = gtk_string_list_new(nullptr);
    gtk_string_list_append(capeNames, "No Cape");
    QStringList capeIds;
    capeIds << QString();
    int activeCapeIdx = 0;
    const auto& capes = m_account->accountData()->minecraftProfile.capes;
    const QString curCapeId = m_account->accountData()->minecraftProfile.currentCape;
    for (const auto& c : capes) {
        capeIds << c.id;
        gtk_string_list_append(capeNames, c.alias.toUtf8().constData());
        if (c.id == curCapeId) {
            activeCapeIdx = capeIds.size() - 1;
        }
    }
    adw_combo_row_set_model(ADW_COMBO_ROW(capeRow), G_LIST_MODEL(capeNames));
    adw_combo_row_set_selected(ADW_COMBO_ROW(capeRow), static_cast<guint>(activeCapeIdx));
    g_object_unref(capeNames);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(optGroup), capeRow);
    gtk_box_append(GTK_BOX(leftCol), optGroup);

    GtkWidget* deleteSkinBtn = gtk_button_new_with_label("Delete Selected Skin");
    gtk_widget_add_css_class(deleteSkinBtn, "destructive-action");
    gtk_widget_set_margin_top(deleteSkinBtn, 6);
    gtk_box_append(GTK_BOX(leftCol), deleteSkinBtn);

    gtk_box_append(GTK_BOX(split), leftCol);

    // Right: Skin Library Grid
    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_hexpand(scroll, TRUE);
    gtk_widget_set_vexpand(scroll, TRUE);

    GtkWidget* flow = gtk_flow_box_new();
    gtk_widget_add_css_class(flow, "prism-instance-flow");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_SINGLE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 10);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), flow);
    gtk_box_append(GTK_BOX(split), scroll);

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), split);
    adw_dialog_set_child(dialog, tv);

    struct SkinState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWindow* parent = nullptr;
        SkinList* list = nullptr;
        MinecraftAccountPtr account;
        GtkWidget* flow = nullptr;
        GtkWidget* previewPic = nullptr;
        GtkWidget* skinNameLbl = nullptr;
        GtkWidget* slimRow = nullptr;
        GtkWidget* capeRow = nullptr;
        QStringList capeIds;
        QString selectedKey;
    };

    SkinState st{ g_main_loop_new(nullptr, FALSE), dialog, m_parent, &skinList, m_account, flow, previewPic,
                  skinNameLbl, slimRow, capeRow, capeIds, {} };

    auto updatePreview = [](SkinState* s) {
        QByteArray pngBytes;
        bool slim = adw_switch_row_get_active(ADW_SWITCH_ROW(s->slimRow)) == TRUE;
        if (auto* sm = s->list->skin(s->selectedKey)) {
            QBuffer buf(&pngBytes);
            buf.open(QIODevice::WriteOnly);
            sm->getTexture().save(&buf, "PNG");
            gtk_label_set_text(GTK_LABEL(s->skinNameLbl), sm->name().toUtf8().constData());
        } else {
            pngBytes = s->account->accountData()->minecraftProfile.skin.data;
            gtk_label_set_text(GTK_LABEL(s->skinNameLbl), s->account->profileName().toUtf8().constData());
        }
        if (GdkTexture* tex = renderSkinBustTexture(pngBytes, slim, 200)) {
            gtk_picture_set_paintable(GTK_PICTURE(s->previewPic), GDK_PAINTABLE(tex));
            g_object_unref(tex);
        }
    };

    auto rebuildGrid = [updatePreview](SkinState* s) {
        while (GtkWidget* child = gtk_widget_get_first_child(s->flow)) {
            gtk_flow_box_remove(GTK_FLOW_BOX(s->flow), child);
        }
        for (int i = 0; i < s->list->rowCount(); ++i) {
            QModelIndex idx = s->list->index(i, 0);
            QString key = s->list->data(idx, Qt::DisplayRole).toString();
            SkinModel* sm = s->list->skin(key);
            if (!sm)
                continue;

            GtkWidget* tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
            gtk_widget_set_halign(tile, GTK_ALIGN_CENTER);
            gtk_widget_add_css_class(tile, "prism-card-box");

            QByteArray png;
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            sm->getTexture().save(&buf, "PNG");
            GtkWidget* pic = gtk_picture_new();
            gtk_widget_set_size_request(pic, 84, 84);
            gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
            if (GdkTexture* tex = renderSkinBustTexture(png, sm->getModel() == SkinModel::SLIM, 84)) {
                gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
                g_object_unref(tex);
            }
            gtk_box_append(GTK_BOX(tile), pic);

            GtkWidget* lbl = gtk_label_new(key.toUtf8().constData());
            gtk_widget_add_css_class(lbl, "prism-instance-label");
            gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
            gtk_label_set_max_width_chars(GTK_LABEL(lbl), 12);
            gtk_box_append(GTK_BOX(tile), lbl);

            gtk_flow_box_append(GTK_FLOW_BOX(s->flow), tile);
            if (GtkWidget* fbc = gtk_widget_get_parent(tile)) {
                g_object_set_data_full(G_OBJECT(fbc), "skin-key", g_strdup(key.toUtf8().constData()), g_free);
                if (key == s->selectedKey || (s->selectedKey.isEmpty() && i == 0)) {
                    s->selectedKey = key;
                    gtk_flow_box_select_child(GTK_FLOW_BOX(s->flow), GTK_FLOW_BOX_CHILD(fbc));
                }
            }
        }
        updatePreview(s);
    };

    rebuildGrid(&st);

    g_signal_connect(
        flow, "selected-children-changed",
        G_CALLBACK(+[](GtkFlowBox* fb, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            GList* sel = gtk_flow_box_get_selected_children(fb);
            if (sel && sel->data) {
                const char* k = static_cast<const char*>(g_object_get_data(G_OBJECT(sel->data), "skin-key"));
                if (k) {
                    s->selectedKey = QString::fromUtf8(k);
                    if (auto* sm = s->list->skin(s->selectedKey)) {
                        adw_switch_row_set_active(ADW_SWITCH_ROW(s->slimRow), sm->getModel() == SkinModel::SLIM ? TRUE : FALSE);
                        QByteArray png;
                        QBuffer buf(&png);
                        buf.open(QIODevice::WriteOnly);
                        sm->getTexture().save(&buf, "PNG");
                        if (GdkTexture* tex = renderSkinBustTexture(png, sm->getModel() == SkinModel::SLIM, 200)) {
                            gtk_picture_set_paintable(GTK_PICTURE(s->previewPic), GDK_PAINTABLE(tex));
                            g_object_unref(tex);
                        }
                        gtk_label_set_text(GTK_LABEL(s->skinNameLbl), sm->name().toUtf8().constData());
                    }
                }
            }
            g_list_free(sel);
        }),
        &st);

    g_signal_connect(
        slimRow, "notify::active",
        G_CALLBACK(+[](GObject*, GParamSpec*, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            bool slim = adw_switch_row_get_active(ADW_SWITCH_ROW(s->slimRow)) == TRUE;
            QByteArray png;
            if (auto* sm = s->list->skin(s->selectedKey)) {
                sm->setModel(slim ? SkinModel::SLIM : SkinModel::CLASSIC);
                QBuffer buf(&png);
                buf.open(QIODevice::WriteOnly);
                sm->getTexture().save(&buf, "PNG");
            } else {
                png = s->account->accountData()->minecraftProfile.skin.data;
            }
            if (GdkTexture* tex = renderSkinBustTexture(png, slim, 200)) {
                gtk_picture_set_paintable(GTK_PICTURE(s->previewPic), GDK_PAINTABLE(tex));
                g_object_unref(tex);
            }
        }),
        &st);

    g_signal_connect(
        folderBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            DesktopServices::openPath(s->list->getDir());
        }),
        &st);

    g_signal_connect(
        addFileBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            if (auto path = GtkDialogService::askOpenFile(s->parent, QStringLiteral("Import Minecraft Skin"),
                                                          QStringLiteral("PNG Skin"), { "*.png" })) {
                QString key = s->list->installSkin(*path);
                if (!key.isEmpty()) {
                    s->selectedKey = key;
                    adw_dialog_force_close(s->dialog);
                }
            }
        }),
        &st);

    g_signal_connect(
        deleteSkinBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            if (!s->selectedKey.isEmpty()) {
                s->list->deleteSkin(s->selectedKey, true);
                s->selectedKey.clear();
                adw_dialog_force_close(s->dialog);
            }
        }),
        &st);

    g_signal_connect(
        applyBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<SkinState*>(ud);
            auto* sm = s->list->skin(s->selectedKey);
            if (!sm) {
                adw_dialog_force_close(s->dialog);
                return;
            }
            const QString token = s->account->accessToken();
            auto job = makeShared<NetJob>("Skin Upload", APPLICATION->network());
            job->addNetAction(makeSkinUploadRequest(token, sm->getPath(), sm->getModelString()));
            guint capeIdx = adw_combo_row_get_selected(ADW_COMBO_ROW(s->capeRow));
            if (capeIdx < static_cast<guint>(s->capeIds.size())) {
                job->addNetAction(makeCapeChangeRequest(token, s->capeIds[static_cast<int>(capeIdx)]));
            }
            if (GtkDialogService::runTaskWithProgress(s->parent, job.get(), QStringLiteral("Applying Skin"))) {
                s->account->refresh();
                adw_dialog_force_close(s->dialog);
            }
        }),
        &st);

    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<SkinState*>(ud)->loop);
                     }),
                     &st);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);
}

}  // namespace PrismGtk
