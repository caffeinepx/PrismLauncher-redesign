// SPDX-License-Identifier: GPL-3.0-only
#include "GtkSetupWizard.h"

#include "Application.h"
#include "java/JavaInstallList.h"
#include "minecraft/auth/AccountList.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkThemeManager.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkMSALoginDialog.h"

#include <QHostInfo>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkSetupWizard::GtkSetupWizard(GtkWindow* parent) : m_parent(parent) {}

void GtkSetupWizard::run()
{
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Welcome to Prism Launcher");
    adw_dialog_set_content_width(dialog, 560);
    adw_dialog_set_content_height(dialog, 480);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_widget_set_vexpand(stack, TRUE);

    // Step 1: Appearance Preset
    GtkWidget* step1 = adw_preferences_page_new();
    GtkWidget* grp1 = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp1), "Appearance");

    GtkWidget* presetRow = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(presetRow), "Theme");
    const char* presets[] = { "GTK", "ClassicPrism", nullptr };
    GtkStringList* presetList = gtk_string_list_new(presets);
    adw_combo_row_set_model(ADW_COMBO_ROW(presetRow), G_LIST_MODEL(presetList));
    adw_combo_row_set_selected(ADW_COMBO_ROW(presetRow), GtkThemeManager::instance().isClassicPrismTheme() ? 1 : 0);
    g_object_unref(presetList);
    g_signal_connect(
        presetRow, "notify::selected",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            guint idx = adw_combo_row_get_selected(ADW_COMBO_ROW(obj));
            GtkThemeManager::instance().setThemePreset(idx == 1 ? QStringLiteral("classicprism") : QStringLiteral("gtk"));
        }),
        nullptr);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp1), presetRow);

    GtkWidget* blurRow = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(blurRow), "Background Blur");
    adw_switch_row_set_active(ADW_SWITCH_ROW(blurRow), GtkThemeManager::instance().blurEnabled() ? TRUE : FALSE);
    g_signal_connect(
        blurRow, "notify::active",
        G_CALLBACK(+[](GObject* obj, GParamSpec*, gpointer) {
            GtkThemeManager::instance().setBlurEnabled(adw_switch_row_get_active(ADW_SWITCH_ROW(obj)) == TRUE);
        }),
        nullptr);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp1), blurRow);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(step1), ADW_PREFERENCES_GROUP(grp1));
    gtk_stack_add_named(GTK_STACK(stack), step1, "theme");

    // Step 2: Java Setup
    GtkWidget* step2 = adw_preferences_page_new();
    GtkWidget* grp2 = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(grp2), "Java Runtime");
    adw_preferences_group_set_description(ADW_PREFERENCES_GROUP(grp2),
                                          "Select a Java binary or let Prism detect installed runtimes.");

    GtkWidget* javaPathRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(javaPathRow), "Java Executable Path");
    QString curJava = APPLICATION->settings()->get("JavaPath").toString();
    gtk_editable_set_text(GTK_EDITABLE(javaPathRow), curJava.toUtf8().constData());

    GtkWidget* browseJavaBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(browseJavaBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("folder"), 16));
    gtk_widget_set_valign(browseJavaBtn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(browseJavaBtn, "flat");
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(javaPathRow), browseJavaBtn);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp2), javaPathRow);

    GtkWidget* maxMemRow = adw_spin_row_new_with_range(512, 65536, 512);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(maxMemRow), "Maximum Memory (MiB)");
    adw_spin_row_set_value(ADW_SPIN_ROW(maxMemRow), APPLICATION->settings()->get("MaxMemAlloc").toInt());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(grp2), maxMemRow);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(step2), ADW_PREFERENCES_GROUP(grp2));
    gtk_stack_add_named(GTK_STACK(stack), step2, "java");

    // Step 3: Account Sign-in
    GtkWidget* step3 = adw_status_page_new();
    adw_status_page_set_icon_name(ADW_STATUS_PAGE(step3), "system-users-symbolic");
    adw_status_page_set_title(ADW_STATUS_PAGE(step3), "Sign In to Minecraft");
    adw_status_page_set_description(ADW_STATUS_PAGE(step3),
                                    "Link your Microsoft account to play Minecraft, or skip and configure it later.");
    GtkWidget* signBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(signBox, GTK_ALIGN_CENTER);
    GtkWidget* msBtn = gtk_button_new_with_label("Sign in with Microsoft");
    gtk_widget_add_css_class(msBtn, "suggested-action");
    gtk_widget_add_css_class(msBtn, "pill");
    gtk_box_append(GTK_BOX(signBox), msBtn);
    adw_status_page_set_child(ADW_STATUS_PAGE(step3), signBox);
    gtk_stack_add_named(GTK_STACK(stack), step3, "account");

    // Bottom navigation bar
    GtkWidget* bottomBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_margin_start(bottomBar, 20);
    gtk_widget_set_margin_end(bottomBar, 20);
    gtk_widget_set_margin_top(bottomBar, 10);
    gtk_widget_set_margin_bottom(bottomBar, 16);

    GtkWidget* backBtn = gtk_button_new_with_label("Back");
    gtk_widget_add_css_class(backBtn, "pill");
    gtk_widget_set_visible(backBtn, FALSE);
    gtk_box_append(GTK_BOX(bottomBar), backBtn);

    GtkWidget* sp = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(sp, TRUE);
    gtk_box_append(GTK_BOX(bottomBar), sp);

    GtkWidget* nextBtn = gtk_button_new_with_label("Next");
    gtk_widget_add_css_class(nextBtn, "suggested-action");
    gtk_widget_add_css_class(nextBtn, "pill");
    gtk_box_append(GTK_BOX(bottomBar), nextBtn);

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), stack);
    adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(tv), bottomBar);
    adw_dialog_set_child(dialog, tv);

    struct WizState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWindow* parent = nullptr;
        GtkWidget* stack = nullptr;
        GtkWidget* backBtn = nullptr;
        GtkWidget* nextBtn = nullptr;
        GtkWidget* javaPathRow = nullptr;
        GtkWidget* maxMemRow = nullptr;
        int page = 0;
    };
    WizState st{ g_main_loop_new(nullptr, FALSE), dialog, m_parent, stack, backBtn, nextBtn, javaPathRow, maxMemRow, 0 };

    auto syncStep = [](WizState* s) {
        const char* names[] = { "theme", "java", "account" };
        gtk_stack_set_visible_child_name(GTK_STACK(s->stack), names[s->page]);
        gtk_widget_set_visible(s->backBtn, s->page > 0 ? TRUE : FALSE);
        gtk_button_set_label(GTK_BUTTON(s->nextBtn), s->page == 2 ? "Finish" : "Next");
    };

    g_signal_connect(
        browseJavaBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<WizState*>(ud);
            if (auto path = GtkDialogService::askOpenFile(s->parent, QStringLiteral("Select Java Executable"))) {
                gtk_editable_set_text(GTK_EDITABLE(s->javaPathRow), path->toUtf8().constData());
            }
        }),
        &st);

    g_signal_connect(
        msBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<WizState*>(ud);
            if (auto acc = GtkMSALoginDialog::runLogin(s->parent)) {
                APPLICATION->accounts()->addAccount(acc);
                APPLICATION->accounts()->setDefaultAccount(acc);
            }
        }),
        &st);

    auto onBackClicked = +[](GtkButton*, gpointer ud) {
        auto* s = static_cast<WizState*>(ud);
        if (s->page > 0) {
            s->page--;
            const char* names[] = { "theme", "java", "account" };
            gtk_stack_set_visible_child_name(GTK_STACK(s->stack), names[s->page]);
            gtk_widget_set_visible(s->backBtn, s->page > 0 ? TRUE : FALSE);
            gtk_button_set_label(GTK_BUTTON(s->nextBtn), "Next");
        }
    };
    g_signal_connect(backBtn, "clicked", G_CALLBACK(onBackClicked), &st);

    auto onNextClicked = +[](GtkButton*, gpointer ud) {
        auto* s = static_cast<WizState*>(ud);
        if (s->page < 2) {
            s->page++;
            const char* names[] = { "theme", "java", "account" };
            gtk_stack_set_visible_child_name(GTK_STACK(s->stack), names[s->page]);
            gtk_widget_set_visible(s->backBtn, TRUE);
            gtk_button_set_label(GTK_BUTTON(s->nextBtn), s->page == 2 ? "Finish" : "Next");
        } else {
            QString jp = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(s->javaPathRow))).trimmed();
            if (!jp.isEmpty()) {
                APPLICATION->settings()->set("JavaPath", jp);
            }
            APPLICATION->settings()->set("MaxMemAlloc", static_cast<int>(adw_spin_row_get_value(ADW_SPIN_ROW(s->maxMemRow))));
            APPLICATION->settings()->set("Language", QStringLiteral("en_US"));
            APPLICATION->settings()->set("LastHostname", QHostInfo::localHostName());
            adw_dialog_force_close(s->dialog);
        }
    };
    g_signal_connect(nextBtn, "clicked", G_CALLBACK(onNextClicked), &st);

    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<WizState*>(ud)->loop);
                     }),
                     &st);

    syncStep(&st);
    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);
}

}  // namespace PrismGtk
