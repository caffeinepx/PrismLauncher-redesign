// SPDX-License-Identifier: GPL-3.0-only
#include "GtkIconPickerDialog.h"

#include "Application.h"
#include "icons/IconList.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkDialogService.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkIconPickerDialog::GtkIconPickerDialog(GtkWindow* parent, const QString& currentKey)
    : m_parent(parent), m_currentKey(currentKey)
{
}

std::optional<QString> GtkIconPickerDialog::run()
{
    auto* iconList = APPLICATION->icons();
    if (!iconList) {
        return std::nullopt;
    }

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Choose Instance Icon");
    adw_dialog_set_content_width(dialog, 580);
    adw_dialog_set_content_height(dialog, 500);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    GtkWidget* importBtn = gtk_button_new_with_label("Add Icon...");
    gtk_widget_add_css_class(importBtn, "flat");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), importBtn);

    GtkWidget* selectBtn = gtk_button_new_with_label("Select");
    gtk_widget_add_css_class(selectBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), selectBtn);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* body = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_margin_start(body, 16);
    gtk_widget_set_margin_end(body, 16);
    gtk_widget_set_margin_top(body, 8);
    gtk_widget_set_margin_bottom(body, 16);

    GtkWidget* search = gtk_search_entry_new();
    gtk_widget_add_css_class(search, "prism-search-entry");
    g_object_set(search, "placeholder-text", "Filter icons...", nullptr);
    gtk_box_append(GTK_BOX(body), search);

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget* flow = gtk_flow_box_new();
    gtk_widget_add_css_class(flow, "prism-instance-flow");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_SINGLE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 8);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 6);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), flow);
    gtk_box_append(GTK_BOX(body), scroll);

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), body);
    adw_dialog_set_child(dialog, tv);

    struct PickerState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWindow* parent = nullptr;
        GtkWidget* flow = nullptr;
        IconList* iconList = nullptr;
        QString selectedKey;
        QString filter;
        bool accepted = false;
    };
    PickerState st{ g_main_loop_new(nullptr, FALSE), dialog, m_parent, flow, iconList, m_currentKey, {}, false };

    auto populate = [](PickerState* s) {
        while (GtkWidget* child = gtk_widget_get_first_child(s->flow)) {
            gtk_flow_box_remove(GTK_FLOW_BOX(s->flow), child);
        }
        for (int i = 0; i < s->iconList->rowCount(); ++i) {
            QModelIndex idx = s->iconList->index(i, 0);
            QString key = s->iconList->data(idx, Qt::UserRole).toString();
            QString name = s->iconList->data(idx, Qt::DisplayRole).toString();
            if (!s->filter.isEmpty() && !key.contains(s->filter, Qt::CaseInsensitive) && !name.contains(s->filter, Qt::CaseInsensitive)) {
                continue;
            }
            GtkWidget* tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
            gtk_widget_set_halign(tile, GTK_ALIGN_CENTER);
            gtk_widget_set_margin_top(tile, 4);
            gtk_widget_set_margin_bottom(tile, 4);

            GtkWidget* pic = gtk_picture_new();
            gtk_widget_set_size_request(pic, 52, 52);
            gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
            if (GdkTexture* tex = textureForInstanceIcon(key, 56, 10)) {
                gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
                g_object_unref(tex);
            }
            gtk_box_append(GTK_BOX(tile), pic);

            GtkWidget* lbl = gtk_label_new(name.isEmpty() ? key.toUtf8().constData() : name.toUtf8().constData());
            gtk_widget_add_css_class(lbl, "prism-instance-label");
            gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
            gtk_label_set_max_width_chars(GTK_LABEL(lbl), 11);
            gtk_box_append(GTK_BOX(tile), lbl);

            gtk_flow_box_append(GTK_FLOW_BOX(s->flow), tile);
            GtkFlowBoxChild* fbc = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(s->flow),
                                                                   static_cast<int>(g_list_model_get_n_items(
                                                                       G_LIST_MODEL(gtk_widget_observe_children(s->flow)))) -
                                                                       1);
            if (fbc) {
                g_object_set_data_full(G_OBJECT(fbc), "icon-key", g_strdup(key.toUtf8().constData()), g_free);
                if (key == s->selectedKey) {
                    gtk_flow_box_select_child(GTK_FLOW_BOX(s->flow), fbc);
                }
            }
        }
    };

    populate(&st);

    g_signal_connect(
        flow, "selected-children-changed",
        G_CALLBACK(+[](GtkFlowBox* fb, gpointer ud) {
            auto* s = static_cast<PickerState*>(ud);
            GList* sel = gtk_flow_box_get_selected_children(fb);
            if (sel && sel->data) {
                const char* k = static_cast<const char*>(g_object_get_data(G_OBJECT(sel->data), "icon-key"));
                if (k)
                    s->selectedKey = QString::fromUtf8(k);
            }
            g_list_free(sel);
        }),
        &st);

    g_signal_connect(
        flow, "child-activated",
        G_CALLBACK(+[](GtkFlowBox*, GtkFlowBoxChild* child, gpointer ud) {
            auto* s = static_cast<PickerState*>(ud);
            const char* k = static_cast<const char*>(g_object_get_data(G_OBJECT(child), "icon-key"));
            if (k) {
                s->selectedKey = QString::fromUtf8(k);
                s->accepted = true;
                adw_dialog_force_close(s->dialog);
            }
        }),
        &st);

    g_signal_connect(
        search, "search-changed",
        G_CALLBACK(+[](GtkSearchEntry* e, gpointer ud) {
            auto* s = static_cast<PickerState*>(ud);
            const char* txt = gtk_editable_get_text(GTK_EDITABLE(e));
            s->filter = QString::fromUtf8(txt ? txt : "").trimmed();
            while (GtkWidget* child = gtk_widget_get_first_child(s->flow)) {
                gtk_flow_box_remove(GTK_FLOW_BOX(s->flow), child);
            }
            for (int i = 0; i < s->iconList->rowCount(); ++i) {
                QModelIndex idx = s->iconList->index(i, 0);
                QString key = s->iconList->data(idx, Qt::UserRole).toString();
                QString name = s->iconList->data(idx, Qt::DisplayRole).toString();
                if (!s->filter.isEmpty() && !key.contains(s->filter, Qt::CaseInsensitive) &&
                    !name.contains(s->filter, Qt::CaseInsensitive)) {
                    continue;
                }
                GtkWidget* tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
                gtk_widget_set_halign(tile, GTK_ALIGN_CENTER);
                GtkWidget* pic = gtk_picture_new();
                gtk_widget_set_size_request(pic, 52, 52);
                gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
                if (GdkTexture* tex = textureForInstanceIcon(key, 56, 10)) {
                    gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
                    g_object_unref(tex);
                }
                gtk_box_append(GTK_BOX(tile), pic);
                GtkWidget* lbl = gtk_label_new(name.isEmpty() ? key.toUtf8().constData() : name.toUtf8().constData());
                gtk_widget_add_css_class(lbl, "prism-instance-label");
                gtk_label_set_ellipsize(GTK_LABEL(lbl), PANGO_ELLIPSIZE_END);
                gtk_label_set_max_width_chars(GTK_LABEL(lbl), 11);
                gtk_box_append(GTK_BOX(tile), lbl);
                gtk_flow_box_append(GTK_FLOW_BOX(s->flow), tile);
                GtkWidget* parentChild = gtk_widget_get_parent(tile);
                if (parentChild && GTK_IS_FLOW_BOX_CHILD(parentChild)) {
                    g_object_set_data_full(G_OBJECT(parentChild), "icon-key", g_strdup(key.toUtf8().constData()), g_free);
                }
            }
        }),
        &st);

    g_signal_connect(
        importBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<PickerState*>(ud);
            if (auto path = GtkDialogService::askOpenFile(s->parent, QStringLiteral("Add Custom Icon"),
                                                          QStringLiteral("Images"),
                                                          { "*.png", "*.svg", "*.jpg", "*.jpeg", "*.webp", "*.ico" })) {
                s->iconList->installIcons({ *path });
                s->selectedKey = QFileInfo(*path).completeBaseName();
                s->accepted = true;
                adw_dialog_force_close(s->dialog);
            }
        }),
        &st);

    g_signal_connect(
        selectBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<PickerState*>(ud);
            s->accepted = !s->selectedKey.isEmpty();
            adw_dialog_force_close(s->dialog);
        }),
        &st);

    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<PickerState*>(ud)->loop);
                     }),
                     &st);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    if (st.accepted && !st.selectedKey.isEmpty()) {
        return st.selectedKey;
    }
    return std::nullopt;
}

}  // namespace PrismGtk
