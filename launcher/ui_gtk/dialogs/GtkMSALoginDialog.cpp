// SPDX-License-Identifier: GPL-3.0-only
#include "GtkMSALoginDialog.h"

#include "DesktopServices.h"
#include "minecraft/auth/AuthFlow.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"

#include <QObject>
#include <QUrl>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

MinecraftAccountPtr GtkMSALoginDialog::runLogin(GtkWindow* parent)
{
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Sign in with Microsoft");
    adw_dialog_set_content_width(dialog, 440);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    GtkWidget* cancelBtn = gtk_button_new_with_label("Cancel");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), cancelBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_start(content, 24);
    gtk_widget_set_margin_end(content, 24);
    gtk_widget_set_margin_top(content, 12);
    gtk_widget_set_margin_bottom(content, 24);
    gtk_widget_set_halign(content, GTK_ALIGN_CENTER);

    GtkWidget* statusLbl = gtk_label_new("Contacting Microsoft authentication servers...");
    gtk_label_set_wrap(GTK_LABEL(statusLbl), TRUE);
    gtk_label_set_justify(GTK_LABEL(statusLbl), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(statusLbl, "heading");
    gtk_box_append(GTK_BOX(content), statusLbl);

    GtkWidget* spinner = gtk_spinner_new();
    gtk_widget_set_size_request(spinner, 28, 28);
    gtk_spinner_start(GTK_SPINNER(spinner));
    gtk_box_append(GTK_BOX(content), spinner);

    GtkWidget* qrPic = gtk_picture_new();
    gtk_widget_set_size_request(qrPic, 196, 196);
    gtk_widget_set_halign(qrPic, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(qrPic, FALSE);
    gtk_box_append(GTK_BOX(content), qrPic);

    GtkWidget* codeCard = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(codeCard, "prism-card-box");
    gtk_widget_set_halign(codeCard, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(codeCard, FALSE);

    GtkWidget* codeLbl = gtk_label_new("");
    gtk_label_set_selectable(GTK_LABEL(codeLbl), TRUE);
    gtk_widget_add_css_class(codeLbl, "title-2");
    gtk_box_append(GTK_BOX(codeCard), codeLbl);

    GtkWidget* copyBtn = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(copyBtn), GtkIconPackManager::instance().createIcon(QStringLiteral("copy"), 16));
    gtk_widget_set_tooltip_text(copyBtn, "Copy code");
    gtk_widget_add_css_class(copyBtn, "flat");
    gtk_box_append(GTK_BOX(codeCard), copyBtn);
    gtk_box_append(GTK_BOX(content), codeCard);

    GtkWidget* openBtn = gtk_button_new_with_label("Open Sign-in Page in Browser");
    gtk_widget_add_css_class(openBtn, "suggested-action");
    gtk_widget_add_css_class(openBtn, "pill");
    gtk_widget_set_halign(openBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(openBtn, FALSE);
    gtk_box_append(GTK_BOX(content), openBtn);

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), content);
    adw_dialog_set_child(dialog, tv);

    struct LoginState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        MinecraftAccountPtr account;
        shared_qobject_ptr<AuthFlow> flow;
        QString authUrl;
        QString userCode;
        bool succeeded = false;
    };

    LoginState st;
    st.loop = g_main_loop_new(nullptr, FALSE);
    st.dialog = dialog;
    st.account = MinecraftAccount::createBlankMSA();
    st.flow = st.account->login(true);

    QObject ctx;
    QObject::connect(st.flow.get(), &Task::status, &ctx, [statusLbl](const QString& msg) {
        gtk_label_set_text(GTK_LABEL(statusLbl), msg.toUtf8().constData());
    });
    QObject::connect(st.flow.get(), &AuthFlow::authorizeWithBrowser, &ctx, [&st, openBtn, statusLbl](const QUrl& url) {
        st.authUrl = url.toString();
        gtk_label_set_text(GTK_LABEL(statusLbl), "Finish signing in via your browser...");
        gtk_widget_set_visible(openBtn, TRUE);
        DesktopServices::openUrl(url);
    });
    QObject::connect(
        st.flow.get(), &AuthFlow::authorizeWithBrowserWithExtra, &ctx,
        [&st, statusLbl, qrPic, codeCard, codeLbl, openBtn](QString url, QString code, int) {
            st.authUrl = url;
            st.userCode = code;
            QString fullUrl = url;
            if (!code.isEmpty() && !fullUrl.contains(QStringLiteral("otc="))) {
                fullUrl += (fullUrl.contains('?') ? "&otc=" : "?otc=") + code;
            }
            gtk_label_set_text(GTK_LABEL(statusLbl), "Enter the code below or scan the QR code to sign in:");
            gtk_label_set_text(GTK_LABEL(codeLbl), code.toUtf8().constData());
            gtk_widget_set_visible(codeCard, TRUE);
            gtk_widget_set_visible(openBtn, TRUE);
            if (GdkTexture* qr = renderQrCodeTexture(fullUrl, 196)) {
                gtk_picture_set_paintable(GTK_PICTURE(qrPic), GDK_PAINTABLE(qr));
                g_object_unref(qr);
                gtk_widget_set_visible(qrPic, TRUE);
            }
        });
    QObject::connect(st.flow.get(), &Task::succeeded, &ctx, [&st]() {
        st.succeeded = true;
        adw_dialog_force_close(st.dialog);
    });
    QObject::connect(st.flow.get(), &Task::failed, &ctx, [statusLbl, spinner](const QString& reason) {
        gtk_spinner_stop(GTK_SPINNER(spinner));
        gtk_widget_set_visible(spinner, FALSE);
        QString err = QStringLiteral("Sign-in failed: %1").arg(reason);
        gtk_label_set_text(GTK_LABEL(statusLbl), err.toUtf8().constData());
    });

    g_signal_connect(
        copyBtn, "clicked",
        G_CALLBACK(+[](GtkButton* btn, gpointer ud) {
            auto* s = static_cast<LoginState*>(ud);
            if (!s->userCode.isEmpty()) {
                GdkClipboard* cb = gtk_widget_get_clipboard(GTK_WIDGET(btn));
                gdk_clipboard_set_text(cb, s->userCode.toUtf8().constData());
            }
        }),
        &st);

    g_signal_connect(
        openBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<LoginState*>(ud);
            if (!s->authUrl.isEmpty()) {
                QString u = s->authUrl;
                if (!s->userCode.isEmpty() && !u.contains(QStringLiteral("otc="))) {
                    u += (u.contains('?') ? "&otc=" : "?otc=") + s->userCode;
                }
                DesktopServices::openUrl(QUrl(u));
            }
        }),
        &st);

    g_signal_connect(
        cancelBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer ud) {
            auto* s = static_cast<LoginState*>(ud);
            if (s->flow && s->flow->isRunning()) {
                s->flow->abort();
            }
            adw_dialog_force_close(s->dialog);
        }),
        &st);

    g_signal_connect(
        dialog, "closed",
        G_CALLBACK(+[](AdwDialog*, gpointer ud) {
            auto* s = static_cast<LoginState*>(ud);
            if (!s->succeeded && s->flow && s->flow->isRunning()) {
                s->flow->abort();
            }
            g_main_loop_quit(s->loop);
        }),
        &st);

    adw_dialog_present(dialog, parent ? GTK_WIDGET(parent) : nullptr);
    st.flow->start();
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    return st.succeeded ? st.account : nullptr;
}

}  // namespace PrismGtk
