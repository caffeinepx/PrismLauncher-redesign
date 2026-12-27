// SPDX-License-Identifier: GPL-3.0-only
#include "GtkCopyInstanceDialog.h"

#include "Application.h"
#include "InstanceCopyPrefs.h"
#include "InstanceCopyTask.h"
#include "InstanceList.h"
#include "minecraft/MinecraftInstance.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkCopyInstanceDialog::GtkCopyInstanceDialog(GtkWindow* parent, MinecraftInstance* instance)
    : m_parent(parent), m_instance(instance)
{
}

InstanceTask* GtkCopyInstanceDialog::runAndExtractTask()
{
    if (!m_instance) {
        return nullptr;
    }

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Duplicate Instance");
    adw_dialog_set_content_width(dialog, 480);
    adw_dialog_set_content_height(dialog, 520);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();

    GtkWidget* cancelBtn = gtk_button_new_with_label("Cancel");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), cancelBtn);

    GtkWidget* copyBtn = gtk_button_new_with_label("Duplicate");
    gtk_widget_add_css_class(copyBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), copyBtn);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* page = adw_preferences_page_new();

    GtkWidget* idGroup = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(idGroup), "New Copy");

    GtkWidget* nameRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(nameRow), "Name");
    QString defaultName = QStringLiteral("%1 Copy").arg(m_instance->name());
    gtk_editable_set_text(GTK_EDITABLE(nameRow), defaultName.toUtf8().constData());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(idGroup), nameRow);

    GtkWidget* groupRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(groupRow), "Group");
    QString curGroup = APPLICATION->instances()->getInstanceGroup(m_instance->id());
    gtk_editable_set_text(GTK_EDITABLE(groupRow), curGroup.toUtf8().constData());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(idGroup), groupRow);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(idGroup));

    GtkWidget* optsGroup = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(optsGroup), "Include Data");

    auto makeSwitch = [&](const char* title, bool def) {
        GtkWidget* row = adw_switch_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
        adw_switch_row_set_active(ADW_SWITCH_ROW(row), def ? TRUE : FALSE);
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(optsGroup), row);
        return row;
    };

    GtkWidget* swSaves = makeSwitch("Worlds & Saves", true);
    GtkWidget* swPlaytime = makeSwitch("Keep Playtime", false);
    GtkWidget* swOptions = makeSwitch("Game Options & Configs", true);
    GtkWidget* swMods = makeSwitch("Mods", true);
    GtkWidget* swRes = makeSwitch("Resource Packs", true);
    GtkWidget* swShaders = makeSwitch("Shader Packs", true);
    GtkWidget* swServers = makeSwitch("Server List", true);
    GtkWidget* swScreens = makeSwitch("Screenshots", false);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(optsGroup));
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), page);
    adw_dialog_set_child(dialog, tv);

    struct CopyState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        bool accepted = false;
    };
    CopyState st{ g_main_loop_new(nullptr, FALSE), dialog, false };

    g_signal_connect(cancelBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { adw_dialog_force_close(static_cast<CopyState*>(ud)->dialog); }), &st);
    g_signal_connect(copyBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* s = static_cast<CopyState*>(ud);
                         s->accepted = true;
                         adw_dialog_force_close(s->dialog);
                     }),
                     &st);
    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<CopyState*>(ud)->loop);
                     }),
                     &st);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    if (!st.accepted) {
        return nullptr;
    }

    QString newName = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(nameRow))).trimmed();
    if (newName.isEmpty()) {
        newName = defaultName;
    }
    QString newGroup = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(groupRow))).trimmed();

    InstanceCopyPrefs prefs;
    prefs.copySaves = adw_switch_row_get_active(ADW_SWITCH_ROW(swSaves)) == TRUE;
    prefs.keepPlaytime = adw_switch_row_get_active(ADW_SWITCH_ROW(swPlaytime)) == TRUE;
    prefs.copyGameOptions = adw_switch_row_get_active(ADW_SWITCH_ROW(swOptions)) == TRUE;
    prefs.copyMods = adw_switch_row_get_active(ADW_SWITCH_ROW(swMods)) == TRUE;
    prefs.copyResourcePacks = adw_switch_row_get_active(ADW_SWITCH_ROW(swRes)) == TRUE;
    prefs.copyShaderPacks = adw_switch_row_get_active(ADW_SWITCH_ROW(swShaders)) == TRUE;
    prefs.copyServers = adw_switch_row_get_active(ADW_SWITCH_ROW(swServers)) == TRUE;
    prefs.copyScreenshots = adw_switch_row_get_active(ADW_SWITCH_ROW(swScreens)) == TRUE;

    auto* task = new InstanceCopyTask(m_instance, prefs);
    task->setName(newName);
    task->setGroup(newGroup);
    task->setIcon(m_instance->iconKey());
    return task;
}

}  // namespace PrismGtk
