// SPDX-License-Identifier: GPL-3.0-only
#include "GtkCreateShortcutDialog.h"

#include "minecraft/MinecraftInstance.h"
#include "minecraft/ShortcutUtils.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/dialogs/GtkIconPickerDialog.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkCreateShortcutDialog::GtkCreateShortcutDialog(GtkWindow* parent, MinecraftInstance* instance)
    : m_parent(parent), m_instance(instance)
{
}

bool GtkCreateShortcutDialog::run()
{
    if (!m_instance) {
        return false;
    }

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Create Shortcut");
    adw_dialog_set_content_width(dialog, 440);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    GtkWidget* cancelBtn = gtk_button_new_with_label("Cancel");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), cancelBtn);
    GtkWidget* createBtn = gtk_button_new_with_label("Create");
    gtk_widget_add_css_class(createBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), createBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* grp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp), "Desktop Entry");

    GtkWidget* nameRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(nameRow), "Shortcut Name");
    gtk_editable_set_text(GTK_EDITABLE(nameRow), m_instance->name().toUtf8().constData());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), nameRow);

    GtkWidget* targetRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(targetRow), "Location");
    const char* targets[] = { "Applications Menu", "Desktop", "Choose Custom File...", nullptr };
    GtkStringList* targetList = gtk_string_list_new(targets);
    adw_combo_row_set_model(ADW_COMBO_ROW(targetRow), G_LIST_MODEL(targetList));
    g_object_unref(targetList);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp), targetRow);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(grp));
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), page);
    adw_dialog_set_child(dialog, tv);

    struct ShortState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        bool accepted = false;
    };
    ShortState st{ g_main_loop_new(nullptr, FALSE), dialog, false };

    g_signal_connect(cancelBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { adw_dialog_force_close(static_cast<ShortState*>(ud)->dialog); }), &st);
    g_signal_connect(createBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* s = static_cast<ShortState*>(ud);
                         s->accepted = true;
                         adw_dialog_force_close(s->dialog);
                     }),
                     &st);
    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<ShortState*>(ud)->loop);
                     }),
                     &st);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    if (!st.accepted) {
        return false;
    }

    QString name = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(nameRow))).trimmed();
    if (name.isEmpty()) {
        name = m_instance->name();
    }
    guint sel = adw_combo_row_get_selected(ADW_COMBO_ROW(targetRow));

    ShortcutUtils::Shortcut sc;
    sc.instance = m_instance;
    sc.name = name;
    sc.targetString = QStringLiteral("instance");
    sc.iconKey = m_instance->iconKey();
    if (sel == 0) {
        sc.target = ShortcutTarget::Applications;
        return ShortcutUtils::createInstanceShortcutInApplications(sc);
    }
    if (sel == 1) {
        sc.target = ShortcutTarget::Desktop;
        return ShortcutUtils::createInstanceShortcutOnDesktop(sc);
    }
    sc.target = ShortcutTarget::Other;
    return ShortcutUtils::createInstanceShortcutInOther(sc);
}

}  // namespace PrismGtk
