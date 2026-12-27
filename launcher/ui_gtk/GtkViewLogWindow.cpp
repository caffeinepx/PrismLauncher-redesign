// SPDX-License-Identifier: GPL-3.0-only
#include "GtkViewLogWindow.h"

#include "Application.h"
#include "launch/LogModel.h"

namespace PrismGtk {

GtkViewLogWindow::GtkViewLogWindow(AdwApplication* app, QObject* parent) : QObject(parent)
{
    m_window = adw_window_new();
    gtk_window_set_application(GTK_WINDOW(m_window), GTK_APPLICATION(app));
    gtk_window_set_title(GTK_WINDOW(m_window), "Prism Launcher Logs");
    gtk_window_set_default_size(GTK_WINDOW(m_window), 860, 560);
    gtk_widget_add_css_class(m_window, "prism-window");

    GtkWidget* tv = adw_toolbar_view_new();
    gtk_widget_add_css_class(tv, "prism-main-canvas");
    GtkWidget* header = adw_header_bar_new();

    m_searchEntry = gtk_search_entry_new();
    gtk_widget_add_css_class(m_searchEntry, "prism-search-entry");
    g_object_set(m_searchEntry, "placeholder-text", "Filter logs...", nullptr);
    g_signal_connect(
        m_searchEntry, "search-changed",
        G_CALLBACK(+[](GtkSearchEntry* e, gpointer ud) {
            auto* self = static_cast<GtkViewLogWindow*>(ud);
            const char* txt = gtk_editable_get_text(GTK_EDITABLE(e));
            self->m_filter = QString::fromUtf8(txt ? txt : "").trimmed();
            self->reloadLogText();
        }),
        this);
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), m_searchEntry);

    GtkWidget* copyBtn = gtk_button_new_with_label("Copy");
    gtk_widget_add_css_class(copyBtn, "pill");
    auto onCopyClicked = +[](GtkButton* b, gpointer ud) {
        auto* self = static_cast<GtkViewLogWindow*>(ud);
        GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(self->m_textView));
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_bounds(buf, &start, &end);
        char* txt = gtk_text_buffer_get_text(buf, &start, &end, FALSE);
        gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)), txt ? txt : "");
        g_free(txt);
    };
    g_signal_connect(copyBtn, "clicked", G_CALLBACK(onCopyClicked), this);
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), copyBtn);

    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* scroll = gtk_scrolled_window_new();
    m_textView = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(m_textView), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(m_textView), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(m_textView), GTK_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(m_textView, "prism-log-view");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), m_textView);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), scroll);
    adw_window_set_content(ADW_WINDOW(m_window), tv);

    g_signal_connect(
        m_window, "close-request",
        G_CALLBACK(+[](GtkWindow*, gpointer ud) -> gboolean {
            emit static_cast<GtkViewLogWindow*>(ud)->closed();
            return FALSE;
        }),
        this);

    if (APPLICATION_DYN && APPLICATION->logModel) {
        connect(APPLICATION->logModel.get(), &QAbstractItemModel::rowsInserted, this, &GtkViewLogWindow::reloadLogText);
    }

    reloadLogText();
}

void GtkViewLogWindow::present()
{
    gtk_window_present(GTK_WINDOW(m_window));
}

void GtkViewLogWindow::reloadLogText()
{
    if (!APPLICATION_DYN || !APPLICATION->logModel) {
        return;
    }
    auto* model = APPLICATION->logModel.get();
    QString out;
    const int rows = model->rowCount();
    const int startRow = std::max(0, rows - 2500);
    for (int i = startRow; i < rows; ++i) {
        QString line = model->data(model->index(i, 0), Qt::DisplayRole).toString();
        if (!m_filter.isEmpty() && !line.contains(m_filter, Qt::CaseInsensitive)) {
            continue;
        }
        out += line;
        out += '\n';
    }
    QByteArray utf8 = out.toUtf8();
    GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(m_textView));
    gtk_text_buffer_set_text(buf, utf8.constData(), utf8.size());
}

}  // namespace PrismGtk
