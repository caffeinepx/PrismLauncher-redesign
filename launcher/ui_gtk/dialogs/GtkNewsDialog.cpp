// SPDX-License-Identifier: GPL-3.0-only
#include "GtkNewsDialog.h"

#include "BuildConfig.h"
#include "DesktopServices.h"
#include "news/NewsChecker.h"
#include "ui_gtk/GtkIconPackManager.h"

#include <QRegularExpression>
#include <QUrl>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkNewsDialog::GtkNewsDialog(GtkWindow* parent, NewsChecker* checker) : m_parent(parent), m_checker(checker) {}

void GtkNewsDialog::run()
{
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Launcher News");
    adw_dialog_set_content_width(dialog, 620);
    adw_dialog_set_content_height(dialog, 520);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    if (!BuildConfig.NEWS_OPEN_URL.isEmpty()) {
        GtkWidget* moreBtn = gtk_button_new_with_label("More News");
        gtk_widget_add_css_class(moreBtn, "flat");
        g_signal_connect(moreBtn, "clicked",
                         G_CALLBACK(+[](GtkButton*, gpointer) { DesktopServices::openUrl(QUrl(BuildConfig.NEWS_OPEN_URL)); }),
                         nullptr);
        adw_header_bar_pack_end(ADW_HEADER_BAR(header), moreBtn);
    }
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* scroll = gtk_scrolled_window_new();
    GtkWidget* listBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(listBox, 20);
    gtk_widget_set_margin_end(listBox, 20);
    gtk_widget_set_margin_top(listBox, 12);
    gtk_widget_set_margin_bottom(listBox, 20);

    QList<NewsEntryPtr> entries = m_checker ? m_checker->getNewsEntries() : QList<NewsEntryPtr>{};
    if (entries.isEmpty()) {
        GtkWidget* emptyBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
        gtk_widget_set_halign(emptyBox, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(emptyBox, GTK_ALIGN_CENTER);
        gtk_widget_set_margin_top(emptyBox, 64);

        GtkWidget* ring = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(ring, "prism-empty-icon-ring");
        gtk_widget_set_halign(ring, GTK_ALIGN_CENTER);
        GtkWidget* ic = GtkIconPackManager::instance().createIcon(QStringLiteral("reader"), 28, IconTint::Muted);
        gtk_widget_set_hexpand(ic, TRUE);
        gtk_widget_set_vexpand(ic, TRUE);
        gtk_box_append(GTK_BOX(ring), ic);
        gtk_box_append(GTK_BOX(emptyBox), ring);

        GtkWidget* ttl = gtk_label_new("No News Loaded");
        gtk_widget_add_css_class(ttl, "title-3");
        gtk_box_append(GTK_BOX(emptyBox), ttl);

        QString desc = (m_checker && !m_checker->getLastLoadErrorMsg().isEmpty())
                           ? m_checker->getLastLoadErrorMsg()
                           : QStringLiteral("No news articles are currently available.");
        GtkWidget* dlbl = gtk_label_new(desc.toUtf8().constData());
        gtk_label_set_wrap(GTK_LABEL(dlbl), TRUE);
        gtk_widget_add_css_class(dlbl, "dim-label");
        gtk_box_append(GTK_BOX(emptyBox), dlbl);
        gtk_box_append(GTK_BOX(listBox), emptyBox);
    } else {
        static const QRegularExpression htmlTag(QStringLiteral("<[^>]*>"));
        for (const auto& entry : entries) {
            GtkWidget* card = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
            gtk_widget_add_css_class(card, "prism-card-box");

            GtkWidget* topRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            GtkWidget* title = gtk_label_new(entry->title.toUtf8().constData());
            gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
            gtk_label_set_wrap(GTK_LABEL(title), TRUE);
            gtk_widget_set_hexpand(title, TRUE);
            gtk_widget_add_css_class(title, "title-4");
            gtk_box_append(GTK_BOX(topRow), title);

            if (!entry->link.isEmpty()) {
                GtkWidget* openBtn = gtk_button_new_with_label("Read");
                gtk_widget_add_css_class(openBtn, "pill");
                g_object_set_data_full(G_OBJECT(openBtn), "url", g_strdup(entry->link.toUtf8().constData()), g_free);
                g_signal_connect(
                    openBtn, "clicked",
                    G_CALLBACK(+[](GtkButton* b, gpointer) {
                        const char* u = static_cast<const char*>(g_object_get_data(G_OBJECT(b), "url"));
                        if (u)
                            DesktopServices::openUrl(QUrl(QString::fromUtf8(u)));
                    }),
                    nullptr);
                gtk_box_append(GTK_BOX(topRow), openBtn);
            }
            gtk_box_append(GTK_BOX(card), topRow);

            QString excerpt = entry->content;
            excerpt.remove(htmlTag);
            excerpt = excerpt.simplified();
            if (excerpt.size() > 320) {
                excerpt = excerpt.left(320) + QStringLiteral("...");
            }
            if (!excerpt.isEmpty()) {
                GtkWidget* body = gtk_label_new(excerpt.toUtf8().constData());
                gtk_label_set_xalign(GTK_LABEL(body), 0.0f);
                gtk_label_set_wrap(GTK_LABEL(body), TRUE);
                gtk_widget_add_css_class(body, "dim-label");
                gtk_box_append(GTK_BOX(card), body);
            }
            gtk_box_append(GTK_BOX(listBox), card);
        }
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), listBox);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), scroll);
    adw_dialog_set_child(dialog, tv);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
}

}  // namespace PrismGtk
