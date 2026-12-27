// SPDX-License-Identifier: GPL-3.0-only
#include "GtkAccountOverlay.h"

#include "Application.h"
#include "minecraft/auth/AccountList.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkAccountOverlay::GtkAccountOverlay(QObject* parent) : QObject(parent)
{
    // Overlay container so the frosted pill sits neatly across the bottom of the 3D bust
    m_root = gtk_overlay_new();
    gtk_widget_set_halign(m_root, GTK_ALIGN_START);
    gtk_widget_set_valign(m_root, GTK_ALIGN_END);
    gtk_widget_add_css_class(m_root, "prism-account-overlay");

    // 3D character bust
    m_bustPicture = gtk_picture_new();
    gtk_widget_set_size_request(m_bustPicture, 78, 86);
    gtk_widget_set_margin_bottom(m_bustPicture, 14);
    gtk_widget_set_halign(m_bustPicture, GTK_ALIGN_CENTER);
    gtk_widget_set_can_target(m_bustPicture, TRUE);
    gtk_widget_set_cursor_from_name(m_bustPicture, "pointer");
    gtk_picture_set_content_fit(GTK_PICTURE(m_bustPicture), GTK_CONTENT_FIT_CONTAIN);
    gtk_overlay_set_child(GTK_OVERLAY(m_root), m_bustPicture);

    // Frosted pill menu button ("kdcMC >") pinned to bottom of bust
    m_pillBtn = gtk_menu_button_new();
    gtk_widget_set_halign(m_pillBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(m_pillBtn, GTK_ALIGN_END);
    gtk_widget_add_css_class(m_pillBtn, "prism-account-pill");
    gtk_widget_set_cursor_from_name(m_pillBtn, "pointer");

    GtkWidget* pillInner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign(pillInner, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(pillInner, GTK_ALIGN_CENTER);
    m_nameLabel = gtk_label_new("No Account");
    gtk_label_set_single_line_mode(GTK_LABEL(m_nameLabel), TRUE);
    gtk_label_set_ellipsize(GTK_LABEL(m_nameLabel), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(m_nameLabel), 18);
    GtkWidget* chevron = GtkIconPackManager::instance().createIcon(QStringLiteral("chevron-right"), 12, IconTint::Muted);
    gtk_box_append(GTK_BOX(pillInner), m_nameLabel);
    gtk_box_append(GTK_BOX(pillInner), chevron);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(m_pillBtn), pillInner);

    // Popover for switching accounts & opening Skins / Manage Accounts
    m_popover = gtk_popover_new();
    gtk_popover_set_position(GTK_POPOVER(m_popover), GTK_POS_TOP);
    GtkWidget* popBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(popBox, 8);
    gtk_widget_set_margin_end(popBox, 8);
    gtk_widget_set_margin_top(popBox, 8);
    gtk_widget_set_margin_bottom(popBox, 8);
    gtk_widget_set_size_request(popBox, 240, -1);

    GtkWidget* headerLbl = gtk_label_new("Accounts");
    gtk_label_set_xalign(GTK_LABEL(headerLbl), 0.0f);
    gtk_widget_set_margin_start(headerLbl, 6);
    gtk_widget_add_css_class(headerLbl, "caption-heading");
    gtk_widget_add_css_class(headerLbl, "dim-label");
    gtk_box_append(GTK_BOX(popBox), headerLbl);

    m_popoverList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(m_popoverList), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(m_popoverList, "prism-nav-list");
    gtk_box_append(GTK_BOX(popBox), m_popoverList);

    gtk_box_append(GTK_BOX(popBox), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    auto makePopAction = [&](const char* iconName, const char* text, std::function<void()>* cbPtr) {
        GtkWidget* btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "flat");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
        GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(iconName), 16);
        GtkWidget* lbl = gtk_label_new(text);
        gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
        gtk_box_append(GTK_BOX(row), ic);
        gtk_box_append(GTK_BOX(row), lbl);
        gtk_button_set_child(GTK_BUTTON(btn), row);
        g_object_set_data(G_OBJECT(btn), "popover", m_popover);
        g_signal_connect(
            btn, "clicked",
            G_CALLBACK(+[](GtkButton* b, gpointer userData) {
                if (auto* pop = GTK_POPOVER(g_object_get_data(G_OBJECT(b), "popover"))) {
                    gtk_popover_popdown(pop);
                }
                auto* fn = static_cast<std::function<void()>*>(userData);
                if (fn && *fn) {
                    (*fn)();
                }
            }),
            cbPtr);
        gtk_box_append(GTK_BOX(popBox), btn);
    };

    makePopAction("plus", "Add Microsoft Account", &m_onAddMicrosoft);
    makePopAction("user", "Add Offline Account", &m_onAddOffline);
    makePopAction("palette", "Manage Skins", &m_onManageSkins);
    makePopAction("settings", "Manage Accounts", &m_onManageAccounts);

    gtk_popover_set_child(GTK_POPOVER(m_popover), popBox);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(m_pillBtn), m_popover);

    gtk_overlay_add_overlay(GTK_OVERLAY(m_root), m_pillBtn);
    // Measure the pill so long names like "No Account" are never clamped to the 78px bust width
    gtk_overlay_set_measure_overlay(GTK_OVERLAY(m_root), m_pillBtn, TRUE);

    // Clicking the 3D bust also opens the popover
    GtkGesture* bustClick = gtk_gesture_click_new();
    g_signal_connect(
        bustClick, "released",
        G_CALLBACK(+[](GtkGestureClick*, int, double, double, gpointer userData) {
            auto* self = static_cast<GtkAccountOverlay*>(userData);
            gtk_menu_button_popup(GTK_MENU_BUTTON(self->m_pillBtn));
        }),
        this);
    gtk_widget_add_controller(m_bustPicture, GTK_EVENT_CONTROLLER(bustClick));

    if (APPLICATION_DYN && APPLICATION->accounts()) {
        auto* accounts = APPLICATION->accounts();
        connect(accounts, &AccountList::listChanged, this, &GtkAccountOverlay::refresh);
        connect(accounts, &AccountList::defaultAccountChanged, this, &GtkAccountOverlay::refresh);
        connect(accounts, &AccountList::listActivityChanged, this, &GtkAccountOverlay::refresh);
    }

    refresh();
}

void GtkAccountOverlay::refresh()
{
    MinecraftAccountPtr active;
    if (APPLICATION_DYN && APPLICATION->accounts()) {
        active = APPLICATION->accounts()->defaultAccount();
    }

    if (active) {
        gtk_label_set_text(GTK_LABEL(m_nameLabel), active->profileName().toUtf8().constData());
        const auto& skin = active->accountData()->minecraftProfile.skin;
        const bool slim = (skin.variant.compare(QStringLiteral("SLIM"), Qt::CaseInsensitive) == 0);
        if (GdkTexture* bust = renderSkinBustTexture(skin.data, slim, 84)) {
            gtk_picture_set_paintable(GTK_PICTURE(m_bustPicture), GDK_PAINTABLE(bust));
            g_object_unref(bust);
        }
    } else {
        gtk_label_set_text(GTK_LABEL(m_nameLabel), "No Account");
        if (GdkTexture* bust = renderSkinBustTexture({}, false, 84)) {
            gtk_picture_set_paintable(GTK_PICTURE(m_bustPicture), GDK_PAINTABLE(bust));
            g_object_unref(bust);
        }
    }

    rebuildPopover();
}

void GtkAccountOverlay::rebuildPopover()
{
    while (GtkWidget* child = gtk_widget_get_first_child(m_popoverList)) {
        gtk_list_box_remove(GTK_LIST_BOX(m_popoverList), child);
    }

    if (!APPLICATION_DYN || !APPLICATION->accounts()) {
        return;
    }

    auto* accounts = APPLICATION->accounts();
    const auto defaultAcc = accounts->defaultAccount();

    if (accounts->count() == 0) {
        GtkWidget* emptyLbl = gtk_label_new("No accounts added yet");
        gtk_widget_add_css_class(emptyLbl, "dim-label");
        gtk_widget_set_margin_top(emptyLbl, 6);
        gtk_widget_set_margin_bottom(emptyLbl, 6);
        gtk_list_box_append(GTK_LIST_BOX(m_popoverList), emptyLbl);
        return;
    }

    for (int i = 0; i < accounts->count(); ++i) {
        auto acc = accounts->at(i);
        GtkWidget* btn = gtk_button_new();
        gtk_widget_add_css_class(btn, "flat");
        GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);

        if (GdkTexture* face = textureForAccountFace(acc, 24)) {
            GtkWidget* img = gtk_image_new_from_paintable(GDK_PAINTABLE(face));
            gtk_image_set_pixel_size(GTK_IMAGE(img), 24);
            gtk_box_append(GTK_BOX(rowBox), img);
            g_object_unref(face);
        }

        GtkWidget* textBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        gtk_widget_set_hexpand(textBox, TRUE);
        GtkWidget* nameLbl = gtk_label_new(acc->profileName().toUtf8().constData());
        gtk_label_set_xalign(GTK_LABEL(nameLbl), 0.0f);
        GtkWidget* subLbl = gtk_label_new(acc->accountType() == AccountType::Offline ? "Offline" : "Microsoft");
        gtk_label_set_xalign(GTK_LABEL(subLbl), 0.0f);
        gtk_widget_add_css_class(subLbl, "caption");
        gtk_widget_add_css_class(subLbl, "dim-label");
        gtk_box_append(GTK_BOX(textBox), nameLbl);
        gtk_box_append(GTK_BOX(textBox), subLbl);
        gtk_box_append(GTK_BOX(rowBox), textBox);

        if (defaultAcc == acc) {
            GtkWidget* check = GtkIconPackManager::instance().createIcon(QStringLiteral("check"), 16, IconTint::Accent);
            gtk_box_append(GTK_BOX(rowBox), check);
        }

        gtk_button_set_child(GTK_BUTTON(btn), rowBox);
        g_object_set_data(G_OBJECT(btn), "acc-idx", GINT_TO_POINTER(i));
        g_object_set_data(G_OBJECT(btn), "popover", m_popover);
        g_signal_connect(
            btn, "clicked",
            G_CALLBACK(+[](GtkButton* b, gpointer) {
                int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "acc-idx"));
                if (auto* pop = GTK_POPOVER(g_object_get_data(G_OBJECT(b), "popover"))) {
                    gtk_popover_popdown(pop);
                }
                if (APPLICATION_DYN && APPLICATION->accounts() && idx >= 0 && idx < APPLICATION->accounts()->count()) {
                    APPLICATION->accounts()->setDefaultAccount(APPLICATION->accounts()->at(idx));
                }
            }),
            nullptr);

        gtk_list_box_append(GTK_LIST_BOX(m_popoverList), btn);
    }
}

}  // namespace PrismGtk
