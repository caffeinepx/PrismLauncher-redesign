// SPDX-License-Identifier: GPL-3.0-only
#include "GtkDialogService.h"

#include "Application.h"
#include "DesktopServices.h"
#include "minecraft/auth/AccountList.h"
#include "minecraft/auth/AuthFlow.h"
#include "minecraft/auth/MinecraftAccount.h"
#include "tasks/Task.h"
#include "ui_gtk/GtkImageBridge.h"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QRegularExpression>
#include <memory>

namespace PrismGtk {

namespace {

QString stripHtmlBasic(QString s)
{
    s.replace(QStringLiteral("<br />"), QStringLiteral("\n"));
    s.replace(QStringLiteral("<br/>"), QStringLiteral("\n"));
    s.replace(QStringLiteral("<br>"), QStringLiteral("\n"));
    static const QRegularExpression tagRe(QStringLiteral("<[^>]*>"));
    s.remove(tagRe);
    return s;
}

GtkWindow* resolveParent(GtkWindow* parent)
{
    if (parent && GTK_IS_WINDOW(parent)) {
        return parent;
    }
    GListModel* toplevels = gtk_window_get_toplevels();
    guint n = g_list_model_get_n_items(toplevels);
    for (guint i = 0; i < n; ++i) {
        auto* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
        if (win && gtk_widget_get_visible(GTK_WIDGET(win))) {
            g_object_unref(win);
            return win;
        }
        if (win) {
            g_object_unref(win);
        }
    }
    return nullptr;
}

}  // namespace

PrismUi::MessageResponse GtkDialogService::showMessage(GtkWindow* parent, const PrismUi::MessageRequest& req)
{
    GtkWindow* win = resolveParent(parent);
    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(
        adw_alert_dialog_new(req.title.toUtf8().constData(), stripHtmlBasic(req.text).toUtf8().constData()));

    GtkWidget* extraBox = nullptr;
    GtkWidget* checkBtn = nullptr;

    if (!req.detailedText.isEmpty() || !req.checkBoxText.isEmpty()) {
        extraBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        if (!req.detailedText.isEmpty()) {
            GtkWidget* expander = gtk_expander_new("Show details");
            GtkWidget* scroll = gtk_scrolled_window_new();
            gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 140);
            gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), 260);
            gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroll), 400);

            GtkWidget* tv = gtk_text_view_new();
            gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
            gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD_CHAR);
            gtk_widget_add_css_class(tv, "prism-log-view");
            GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
            const QByteArray dt = req.detailedText.toUtf8();
            gtk_text_buffer_set_text(buf, dt.constData(), dt.size());
            gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), tv);
            gtk_expander_set_child(GTK_EXPANDER(expander), scroll);
            gtk_box_append(GTK_BOX(extraBox), expander);
        }
        if (!req.checkBoxText.isEmpty()) {
            QString cbLabel = req.checkBoxText;
            cbLabel.remove('&');
            checkBtn = gtk_check_button_new_with_label(cbLabel.toUtf8().constData());
            gtk_check_button_set_active(GTK_CHECK_BUTTON(checkBtn), req.checkBoxChecked ? TRUE : FALSE);
            gtk_box_append(GTK_BOX(extraBox), checkBtn);
        }
        adw_alert_dialog_set_extra_child(dialog, extraBox);
    }

    auto hasBtn = [&](PrismUi::DialogButton b) { return (req.buttons & static_cast<int>(b)) != 0; };

    if (hasBtn(PrismUi::DialogButton::Cancel)) {
        adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
        adw_alert_dialog_set_close_response(dialog, "cancel");
    }
    if (hasBtn(PrismUi::DialogButton::Abort)) {
        adw_alert_dialog_add_response(dialog, "abort", "Abort");
        adw_alert_dialog_set_response_appearance(dialog, "abort", ADW_RESPONSE_DESTRUCTIVE);
        adw_alert_dialog_set_close_response(dialog, "abort");
    }
    if (hasBtn(PrismUi::DialogButton::No)) {
        QString lbl = req.noLabel.isEmpty() ? QStringLiteral("No") : req.noLabel;
        lbl.remove('&');
        adw_alert_dialog_add_response(dialog, "no", lbl.toUtf8().constData());
        if (!hasBtn(PrismUi::DialogButton::Cancel)) {
            adw_alert_dialog_set_close_response(dialog, "no");
        }
    }
    if (hasBtn(PrismUi::DialogButton::Ignore)) {
        adw_alert_dialog_add_response(dialog, "ignore", "Ignore");
    }
    if (hasBtn(PrismUi::DialogButton::Custom2) && !req.custom2Label.isEmpty()) {
        QString lbl = req.custom2Label;
        lbl.remove('&');
        adw_alert_dialog_add_response(dialog, "custom2", lbl.toUtf8().constData());
    }
    if (hasBtn(PrismUi::DialogButton::Custom1) && !req.custom1Label.isEmpty()) {
        QString lbl = req.custom1Label;
        lbl.remove('&');
        adw_alert_dialog_add_response(dialog, "custom1", lbl.toUtf8().constData());
        adw_alert_dialog_set_response_appearance(dialog, "custom1", ADW_RESPONSE_SUGGESTED);
    }
    if (hasBtn(PrismUi::DialogButton::Retry)) {
        adw_alert_dialog_add_response(dialog, "retry", "Retry");
        adw_alert_dialog_set_response_appearance(dialog, "retry", ADW_RESPONSE_SUGGESTED);
    }
    if (hasBtn(PrismUi::DialogButton::Yes)) {
        QString lbl = req.yesLabel.isEmpty() ? QStringLiteral("Yes") : req.yesLabel;
        lbl.remove('&');
        adw_alert_dialog_add_response(dialog, "yes", lbl.toUtf8().constData());
        adw_alert_dialog_set_response_appearance(
            dialog, "yes", req.severity == PrismUi::MessageSeverity::Critical ? ADW_RESPONSE_DESTRUCTIVE : ADW_RESPONSE_SUGGESTED);
    }
    if (hasBtn(PrismUi::DialogButton::Ok)) {
        adw_alert_dialog_add_response(dialog, "ok", "OK");
        adw_alert_dialog_set_response_appearance(dialog, "ok", ADW_RESPONSE_SUGGESTED);
    }

    auto responseIdFor = [](PrismUi::DialogButton b) -> const char* {
        switch (b) {
            case PrismUi::DialogButton::Ok:
                return "ok";
            case PrismUi::DialogButton::Cancel:
                return "cancel";
            case PrismUi::DialogButton::Yes:
                return "yes";
            case PrismUi::DialogButton::No:
                return "no";
            case PrismUi::DialogButton::Ignore:
                return "ignore";
            case PrismUi::DialogButton::Abort:
                return "abort";
            case PrismUi::DialogButton::Retry:
                return "retry";
            case PrismUi::DialogButton::Custom1:
                return "custom1";
            case PrismUi::DialogButton::Custom2:
                return "custom2";
            default:
                return "ok";
        }
    };

    if (hasBtn(req.defaultButton)) {
        adw_alert_dialog_set_default_response(dialog, responseIdFor(req.defaultButton));
    }

    if (!req.modal) {
        adw_dialog_present(ADW_DIALOG(dialog), win ? GTK_WIDGET(win) : nullptr);
        return { PrismUi::DialogButton::Ok, false };
    }

    struct LoopState {
        GMainLoop* loop = nullptr;
        PrismUi::MessageResponse resp;
        GtkWidget* checkBtn = nullptr;
    };
    LoopState state;
    state.loop = g_main_loop_new(nullptr, FALSE);
    state.checkBtn = checkBtn;

    auto onChoose = +[](GObject* source, GAsyncResult* res, gpointer userData) {
        auto* st = static_cast<LoopState*>(userData);
        const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(source), res);
        QString rid = id ? QString::fromUtf8(id) : QString();
        if (rid == "ok")
            st->resp.button = PrismUi::DialogButton::Ok;
        else if (rid == "yes")
            st->resp.button = PrismUi::DialogButton::Yes;
        else if (rid == "no")
            st->resp.button = PrismUi::DialogButton::No;
        else if (rid == "ignore")
            st->resp.button = PrismUi::DialogButton::Ignore;
        else if (rid == "abort")
            st->resp.button = PrismUi::DialogButton::Abort;
        else if (rid == "retry")
            st->resp.button = PrismUi::DialogButton::Retry;
        else if (rid == "custom1")
            st->resp.button = PrismUi::DialogButton::Custom1;
        else if (rid == "custom2")
            st->resp.button = PrismUi::DialogButton::Custom2;
        else
            st->resp.button = PrismUi::DialogButton::Cancel;

        if (st->checkBtn) {
            st->resp.checkBoxChecked = gtk_check_button_get_active(GTK_CHECK_BUTTON(st->checkBtn)) == TRUE;
        }
        g_main_loop_quit(st->loop);
    };

    adw_alert_dialog_choose(dialog, win ? GTK_WIDGET(win) : nullptr, nullptr, onChoose, &state);
    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    return state.resp;
}

bool GtkDialogService::runTaskWithProgress(GtkWindow* parent, Task* task, const QString& title, bool canSkip)
{
    if (!task) {
        return true;
    }
    if (task->isFinished()) {
        return task->wasSuccessful();
    }

    GtkWindow* win = resolveParent(parent);
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, title.isEmpty() ? "Working..." : title.toUtf8().constData());
    adw_dialog_set_content_width(dialog, 440);
    adw_dialog_set_can_close(dialog, FALSE);

    GtkWidget* toolbarView = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    adw_header_bar_set_show_end_title_buttons(ADW_HEADER_BAR(header), FALSE);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbarView), header);

    GtkWidget* content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(content, 24);
    gtk_widget_set_margin_end(content, 24);
    gtk_widget_set_margin_top(content, 12);
    gtk_widget_set_margin_bottom(content, 22);

    GtkWidget* statusLabel = gtk_label_new(task->getStatus().isEmpty() ? "Please wait..." : task->getStatus().toUtf8().constData());
    gtk_label_set_xalign(GTK_LABEL(statusLabel), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(statusLabel), TRUE);
    gtk_widget_add_css_class(statusLabel, "heading");
    gtk_box_append(GTK_BOX(content), statusLabel);

    GtkWidget* detailsLabel = gtk_label_new(task->getDetails().toUtf8().constData());
    gtk_label_set_xalign(GTK_LABEL(detailsLabel), 0.0f);
    gtk_label_set_wrap(GTK_LABEL(detailsLabel), TRUE);
    gtk_widget_add_css_class(detailsLabel, "dim-label");
    gtk_box_append(GTK_BOX(content), detailsLabel);

    GtkWidget* progressBar = gtk_progress_bar_new();
    gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(progressBar), TRUE);
    gtk_box_append(GTK_BOX(content), progressBar);

    GtkWidget* btnRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(btnRow, GTK_ALIGN_END);
    gtk_widget_set_margin_top(btnRow, 6);

    GtkWidget* actionBtn = gtk_button_new_with_label(canSkip ? "Skip" : "Cancel");
    gtk_widget_add_css_class(actionBtn, "pill");
    gtk_widget_set_sensitive(actionBtn, (canSkip || task->canAbort()) ? TRUE : FALSE);
    gtk_box_append(GTK_BOX(btnRow), actionBtn);
    gtk_box_append(GTK_BOX(content), btnRow);

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbarView), content);
    adw_dialog_set_child(dialog, toolbarView);

    struct ProgressState {
        GMainLoop* loop = nullptr;
        Task* task = nullptr;
        AdwDialog* dialog = nullptr;
        GtkWidget* progressBar = nullptr;
        bool done = false;
        guint pulseTimer = 0;
        bool indeterminate = true;
    };
    auto state = std::make_shared<ProgressState>();
    state->loop = g_main_loop_new(nullptr, FALSE);
    state->task = task;
    state->dialog = dialog;
    state->progressBar = progressBar;

    QObject ctx;
    QObject::connect(task, &Task::status, &ctx, [statusLabel](const QString& st) {
        gtk_label_set_text(GTK_LABEL(statusLabel), st.toUtf8().constData());
    });
    QObject::connect(task, &Task::details, &ctx, [detailsLabel](const QString& dt) {
        gtk_label_set_text(GTK_LABEL(detailsLabel), dt.toUtf8().constData());
    });
    QObject::connect(task, &Task::progress, &ctx, [progressBar, state](qint64 current, qint64 total) {
        if (total > 0) {
            state->indeterminate = false;
            double frac = std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0);
            gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(progressBar), frac);
            QString pct = QStringLiteral("%1%").arg(static_cast<int>(frac * 100));
            gtk_progress_bar_set_text(GTK_PROGRESS_BAR(progressBar), pct.toUtf8().constData());
        } else {
            state->indeterminate = true;
        }
    });
    QObject::connect(task, &Task::aborted, &ctx, [state]() {
        if (!state->done) {
            state->done = true;
            adw_dialog_force_close(state->dialog);
            g_main_loop_quit(state->loop);
        }
    });
    QObject::connect(task, &Task::finished, &ctx, [state]() {
        if (!state->done) {
            state->done = true;
            adw_dialog_force_close(state->dialog);
            g_main_loop_quit(state->loop);
        }
    });
    QObject::connect(task, &Task::abortStatusChanged, &ctx, [actionBtn, canSkip](bool abortable) {
        gtk_widget_set_sensitive(actionBtn, (canSkip || abortable) ? TRUE : FALSE);
    });
    QObject::connect(task, &Task::abortButtonTextChanged, &ctx, [actionBtn](const QString& text) {
        gtk_button_set_label(GTK_BUTTON(actionBtn), text.toUtf8().constData());
    });

    auto onAction = +[](GtkButton*, gpointer userData) {
        auto* raw = static_cast<ProgressState*>(userData);
        if (raw->task && raw->task->canAbort()) {
            raw->task->abort();
        } else if (!raw->done) {
            raw->done = true;
            adw_dialog_force_close(raw->dialog);
            g_main_loop_quit(raw->loop);
        }
    };
    g_signal_connect(actionBtn, "clicked", G_CALLBACK(onAction), state.get());

    state->pulseTimer = g_timeout_add(
        90,
        +[](gpointer userData) -> gboolean {
            auto* raw = static_cast<ProgressState*>(userData);
            if (raw->done) {
                return G_SOURCE_REMOVE;
            }
            if (raw->indeterminate && raw->progressBar) {
                gtk_progress_bar_pulse(GTK_PROGRESS_BAR(raw->progressBar));
            }
            return G_SOURCE_CONTINUE;
        },
        state.get());

    adw_dialog_present(dialog, win ? GTK_WIDGET(win) : nullptr);

    if (!task->isRunning() && !task->isFinished()) {
        QMetaObject::invokeMethod(task, &Task::start, Qt::QueuedConnection);
    }

    if (!state->done && !task->isFinished()) {
        g_main_loop_run(state->loop);
    }

    if (state->pulseTimer) {
        g_source_remove(state->pulseTimer);
        state->pulseTimer = 0;
    }
    g_main_loop_unref(state->loop);
    return task->wasSuccessful();
}

std::optional<QString> GtkDialogService::askTextInput(GtkWindow* parent,
                                                      const QString& title,
                                                      const QString& message,
                                                      const QString& defaultValue,
                                                      const QString& placeholder,
                                                      const QString& confirmLabel)
{
    GtkWindow* win = resolveParent(parent);
    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(
        adw_alert_dialog_new(title.toUtf8().constData(), message.toUtf8().constData()));

    GtkWidget* entry = gtk_entry_new();
    gtk_editable_set_text(GTK_EDITABLE(entry), defaultValue.toUtf8().constData());
    if (!placeholder.isEmpty()) {
        gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder.toUtf8().constData());
    }
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    adw_alert_dialog_set_extra_child(dialog, entry);

    adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
    adw_alert_dialog_add_response(dialog, "ok", confirmLabel.toUtf8().constData());
    adw_alert_dialog_set_response_appearance(dialog, "ok", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(dialog, "ok");
    adw_alert_dialog_set_close_response(dialog, "cancel");

    struct InputState {
        GMainLoop* loop = nullptr;
        GtkWidget* entry = nullptr;
        std::optional<QString> result;
    };
    InputState state{ g_main_loop_new(nullptr, FALSE), entry, std::nullopt };

    adw_alert_dialog_choose(
        dialog, win ? GTK_WIDGET(win) : nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* st = static_cast<InputState*>(userData);
            const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(src), res);
            if (id && g_strcmp0(id, "ok") == 0) {
                const char* txt = gtk_editable_get_text(GTK_EDITABLE(st->entry));
                st->result = QString::fromUtf8(txt ? txt : "").trimmed();
            }
            g_main_loop_quit(st->loop);
        },
        &state);

    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    return state.result;
}

std::optional<QString> GtkDialogService::askOfflineName(GtkWindow* parent,
                                                        const QString& title,
                                                        const QString& message,
                                                        const QString& defaultName)
{
    auto res = askTextInput(parent, title, message, defaultName, QStringLiteral("Player name"), QStringLiteral("Continue"));
    if (res && res->isEmpty()) {
        return std::nullopt;
    }
    return res;
}

PrismUi::AccountSelectionResult GtkDialogService::selectAccount(GtkWindow* parent,
                                                                  const QString& message,
                                                                  bool showDefaultCheckbox)
{
    PrismUi::AccountSelectionResult result;
    auto* accounts = APPLICATION->accounts();
    if (!accounts || accounts->count() == 0) {
        return result;
    }

    GtkWindow* win = resolveParent(parent);
    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(adw_alert_dialog_new("Select Account", message.toUtf8().constData()));

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    GtkWidget* listBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(listBox), GTK_SELECTION_SINGLE);
    gtk_widget_add_css_class(listBox, "boxed-list");

    for (int i = 0; i < accounts->count(); ++i) {
        auto acc = accounts->at(i);
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), acc->profileName().toUtf8().constData());
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row),
                                    acc->accountType() == AccountType::Offline ? "Offline Account" : "Microsoft Account");
        if (GdkTexture* face = textureForAccountFace(acc, 32)) {
            GtkWidget* img = gtk_image_new_from_paintable(GDK_PAINTABLE(face));
            gtk_image_set_pixel_size(GTK_IMAGE(img), 32);
            adw_action_row_add_prefix(ADW_ACTION_ROW(row), img);
            g_object_unref(face);
        }
        g_object_set_data(G_OBJECT(row), "acc-idx", GINT_TO_POINTER(i));
        gtk_list_box_append(GTK_LIST_BOX(listBox), row);
    }
    if (GtkListBoxRow* first = gtk_list_box_get_row_at_index(GTK_LIST_BOX(listBox), 0)) {
        gtk_list_box_select_row(GTK_LIST_BOX(listBox), first);
    }
    gtk_box_append(GTK_BOX(box), listBox);

    GtkWidget* defaultCheck = nullptr;
    if (showDefaultCheckbox) {
        defaultCheck = gtk_check_button_new_with_label("Set as default account");
        gtk_box_append(GTK_BOX(box), defaultCheck);
    }
    adw_alert_dialog_set_extra_child(dialog, box);

    adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
    adw_alert_dialog_add_response(dialog, "ok", "Use Account");
    adw_alert_dialog_set_response_appearance(dialog, "ok", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(dialog, "ok");

    struct SelState {
        GMainLoop* loop = nullptr;
        GtkWidget* listBox = nullptr;
        GtkWidget* defaultCheck = nullptr;
        AccountList* accounts = nullptr;
        PrismUi::AccountSelectionResult res;
    };
    SelState state;
    state.loop = g_main_loop_new(nullptr, FALSE);
    state.listBox = listBox;
    state.defaultCheck = defaultCheck;
    state.accounts = accounts;

    adw_alert_dialog_choose(
        dialog, win ? GTK_WIDGET(win) : nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* st = static_cast<SelState*>(userData);
            const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(src), res);
            if (id && g_strcmp0(id, "ok") == 0) {
                if (GtkListBoxRow* sel = gtk_list_box_get_selected_row(GTK_LIST_BOX(st->listBox))) {
                    int idx = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sel), "acc-idx"));
                    if (idx >= 0 && idx < st->accounts->count()) {
                        st->res.account = st->accounts->at(idx);
                    }
                }
                if (st->defaultCheck) {
                    st->res.useAsGlobalDefault = gtk_check_button_get_active(GTK_CHECK_BUTTON(st->defaultCheck)) == TRUE;
                }
            }
            g_main_loop_quit(st->loop);
        },
        &state);

    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    return state.res;
}

bool GtkDialogService::runProfileSetup(GtkWindow* parent, const MinecraftAccountPtr& account)
{
    auto name = askTextInput(parent, QStringLiteral("Set Minecraft Profile Name"),
                             QStringLiteral("This Microsoft account needs a Minecraft username before playing."),
                             QString(), QStringLiteral("Username (3-16 characters)"), QStringLiteral("Set Name"));
    if (!name || name->isEmpty() || !account) {
        return false;
    }
    account->accountData()->minecraftProfile.name = *name;
    return true;
}

std::optional<QString> GtkDialogService::askSaveFile(GtkWindow* parent,
                                                     const QString& title,
                                                     const QString& initialPath,
                                                     const QString& filterName,
                                                     const QString& extension)
{
    GtkWindow* win = resolveParent(parent);
    GtkFileDialog* fd = gtk_file_dialog_new();
    gtk_file_dialog_set_title(fd, title.toUtf8().constData());

    QFileInfo fi(initialPath);
    if (!fi.path().isEmpty()) {
        GFile* folder = g_file_new_for_path(fi.path().toUtf8().constData());
        gtk_file_dialog_set_initial_folder(fd, folder);
        g_object_unref(folder);
    }
    if (!fi.fileName().isEmpty()) {
        gtk_file_dialog_set_initial_name(fd, fi.fileName().toUtf8().constData());
    }
    if (!filterName.isEmpty() && !extension.isEmpty()) {
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, filterName.toUtf8().constData());
        QString pat = QStringLiteral("*") + extension;
        gtk_file_filter_add_pattern(filter, pat.toUtf8().constData());
        GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
        g_list_store_append(filters, filter);
        gtk_file_dialog_set_filters(fd, G_LIST_MODEL(filters));
        g_object_unref(filter);
        g_object_unref(filters);
    }

    struct FileState {
        GMainLoop* loop = nullptr;
        std::optional<QString> path;
    };
    FileState state{ g_main_loop_new(nullptr, FALSE), std::nullopt };

    gtk_file_dialog_save(
        fd, win, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* st = static_cast<FileState*>(userData);
            GError* err = nullptr;
            GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(src), res, &err);
            if (file) {
                char* p = g_file_get_path(file);
                if (p) {
                    st->path = QString::fromUtf8(p);
                    g_free(p);
                }
                g_object_unref(file);
            }
            if (err) {
                g_error_free(err);
            }
            g_main_loop_quit(st->loop);
        },
        &state);

    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    g_object_unref(fd);
    return state.path;
}

std::optional<QString> GtkDialogService::askOpenFile(GtkWindow* parent,
                                                     const QString& title,
                                                     const QString& filterName,
                                                     const QStringList& patterns)
{
    GtkWindow* win = resolveParent(parent);
    GtkFileDialog* fd = gtk_file_dialog_new();
    gtk_file_dialog_set_title(fd, title.toUtf8().constData());

    if (!filterName.isEmpty() && !patterns.isEmpty()) {
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, filterName.toUtf8().constData());
        for (const auto& pat : patterns) {
            gtk_file_filter_add_pattern(filter, pat.toUtf8().constData());
        }
        GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
        g_list_store_append(filters, filter);
        gtk_file_dialog_set_filters(fd, G_LIST_MODEL(filters));
        g_object_unref(filter);
        g_object_unref(filters);
    }

    struct FileState {
        GMainLoop* loop = nullptr;
        std::optional<QString> path;
    };
    FileState state{ g_main_loop_new(nullptr, FALSE), std::nullopt };

    gtk_file_dialog_open(
        fd, win, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* st = static_cast<FileState*>(userData);
            GError* err = nullptr;
            GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, &err);
            if (file) {
                char* p = g_file_get_path(file);
                if (p) {
                    st->path = QString::fromUtf8(p);
                    g_free(p);
                }
                g_object_unref(file);
            }
            if (err) {
                g_error_free(err);
            }
            g_main_loop_quit(st->loop);
        },
        &state);

    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    g_object_unref(fd);
    return state.path;
}

std::optional<QString> GtkDialogService::askSelectFolder(GtkWindow* parent,
                                                         const QString& title,
                                                         const QString& initialPath)
{
    GtkWindow* win = resolveParent(parent);
    GtkFileDialog* fd = gtk_file_dialog_new();
    gtk_file_dialog_set_title(fd, title.toUtf8().constData());
    if (!initialPath.isEmpty() && QDir(initialPath).exists()) {
        GFile* folder = g_file_new_for_path(initialPath.toUtf8().constData());
        gtk_file_dialog_set_initial_folder(fd, folder);
        g_object_unref(folder);
    }

    struct FolderState {
        GMainLoop* loop = nullptr;
        std::optional<QString> path;
    };
    FolderState state{ g_main_loop_new(nullptr, FALSE), std::nullopt };

    gtk_file_dialog_select_folder(
        fd, win, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* st = static_cast<FolderState*>(userData);
            GError* err = nullptr;
            GFile* file = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(src), res, &err);
            if (file) {
                char* p = g_file_get_path(file);
                if (p) {
                    st->path = QString::fromUtf8(p);
                    g_free(p);
                }
                g_object_unref(file);
            }
            if (err) {
                g_error_free(err);
            }
            g_main_loop_quit(st->loop);
        },
        &state);

    g_main_loop_run(state.loop);
    g_main_loop_unref(state.loop);
    g_object_unref(fd);
    return state.path;
}

void GtkDialogService::askNetworkRetry(GtkWindow* parent,
                                       const QString& jobName,
                                       int attempt,
                                       int succeeded,
                                       const QList<std::pair<QUrl, QString>>& failedRequests,
                                       std::function<void(bool retry)> onDone)
{
    GtkWindow* win = resolveParent(parent);
    QString body = QStringLiteral("Network job \"%1\" failed on attempt %2 (%3 succeeded, %4 failed).")
                       .arg(jobName)
                       .arg(attempt)
                       .arg(succeeded)
                       .arg(failedRequests.size());
    QString details;
    for (const auto& pair : failedRequests) {
        details += QStringLiteral("%1 — %2\n").arg(pair.first.toString(), pair.second);
    }

    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(adw_alert_dialog_new("Download Failed", body.toUtf8().constData()));
    if (!details.isEmpty()) {
        GtkWidget* expander = gtk_expander_new("Failed requests");
        GtkWidget* scroll = gtk_scrolled_window_new();
        gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 120);
        gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroll), 400);
        GtkWidget* tv = gtk_text_view_new();
        gtk_text_view_set_editable(GTK_TEXT_VIEW(tv), FALSE);
        gtk_widget_add_css_class(tv, "prism-log-view");
        QByteArray dUtf8 = details.toUtf8();
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), dUtf8.constData(), dUtf8.size());
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), tv);
        gtk_expander_set_child(GTK_EXPANDER(expander), scroll);
        adw_alert_dialog_set_extra_child(dialog, expander);
    }

    adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
    adw_alert_dialog_add_response(dialog, "retry", "Retry");
    adw_alert_dialog_set_response_appearance(dialog, "retry", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(dialog, "retry");

    auto* cb = new std::function<void(bool)>(std::move(onDone));
    adw_alert_dialog_choose(
        dialog, win ? GTK_WIDGET(win) : nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* fn = static_cast<std::function<void(bool)>*>(userData);
            const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(src), res);
            bool retry = (id && g_strcmp0(id, "retry") == 0);
            if (fn && *fn) {
                (*fn)(retry);
            }
            delete fn;
        },
        cb);
}

bool GtkDialogService::confirmUntrustedMods(GtkWindow* parent,
                                            const QString& title,
                                            const QString& text,
                                            const QStringList& urls)
{
    PrismUi::MessageRequest req;
    req.severity = PrismUi::MessageSeverity::Warning;
    req.title = title.isEmpty() ? QStringLiteral("Untrusted Download Sources") : title;
    req.text = text;
    req.detailedText = urls.join("\n");
    req.buttons = static_cast<int>(PrismUi::DialogButton::Yes) | static_cast<int>(PrismUi::DialogButton::Cancel);
    req.yesLabel = QStringLiteral("Download Anyway");
    req.defaultButton = PrismUi::DialogButton::Cancel;
    return showMessage(parent, req).button == PrismUi::DialogButton::Yes;
}

bool GtkDialogService::confirmBlockedMods(GtkWindow* parent,
                                          const QString& title,
                                          const QString& text,
                                          QList<PrismUi::BlockedModEntry>& mods)
{
    GtkWindow* win = resolveParent(parent);
    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(
        adw_alert_dialog_new(title.isEmpty() ? "Blocked Mods Require Manual Download" : title.toUtf8().constData(),
                             stripHtmlBasic(text).toUtf8().constData()));

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroll), 440);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 220);

    GtkWidget* list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(list, "boxed-list");

    for (const auto& mod : mods) {
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), mod.name.toUtf8().constData());
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), mod.websiteUrl.toUtf8().constData());
        if (!mod.websiteUrl.isEmpty()) {
            GtkWidget* openBtn = gtk_button_new_with_label("Open");
            gtk_widget_set_valign(openBtn, GTK_ALIGN_CENTER);
            g_object_set_data_full(G_OBJECT(openBtn), "url", g_strdup(mod.websiteUrl.toUtf8().constData()), g_free);
            g_signal_connect(
                openBtn, "clicked",
                G_CALLBACK(+[](GtkButton* btn, gpointer) {
                    const char* u = static_cast<const char*>(g_object_get_data(G_OBJECT(btn), "url"));
                    if (u) {
                        DesktopServices::openUrl(QUrl(QString::fromUtf8(u)));
                    }
                }),
                nullptr);
            adw_action_row_add_suffix(ADW_ACTION_ROW(row), openBtn);
        }
        gtk_list_box_append(GTK_LIST_BOX(list), row);
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    adw_alert_dialog_set_extra_child(dialog, scroll);

    adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
    adw_alert_dialog_add_response(dialog, "ok", "Continue");
    adw_alert_dialog_set_response_appearance(dialog, "ok", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(dialog, "ok");

    struct BlockState {
        GMainLoop* loop = nullptr;
        bool ok = false;
    };
    BlockState st{ g_main_loop_new(nullptr, FALSE), false };
    adw_alert_dialog_choose(
        dialog, win ? GTK_WIDGET(win) : nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* s = static_cast<BlockState*>(userData);
            const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(src), res);
            s->ok = (id && g_strcmp0(id, "ok") == 0);
            g_main_loop_quit(s->loop);
        },
        &st);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);
    return st.ok;
}

bool GtkDialogService::selectOptionalMods(GtkWindow* parent,
                                          const QString& title,
                                          QStringList& modNames,
                                          QList<bool>& selected)
{
    GtkWindow* win = resolveParent(parent);
    AdwAlertDialog* dialog = ADW_ALERT_DIALOG(
        adw_alert_dialog_new(title.isEmpty() ? "Optional Mods" : title.toUtf8().constData(),
                             "Select which optional mods to include in this modpack."));

    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scroll), 400);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scroll), 240);

    GtkWidget* list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_widget_add_css_class(list, "boxed-list");

    std::vector<GtkWidget*> checks;
    for (int i = 0; i < modNames.size(); ++i) {
        GtkWidget* row = adw_switch_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), modNames[i].toUtf8().constData());
        adw_switch_row_set_active(ADW_SWITCH_ROW(row), (i < selected.size() && selected[i]) ? TRUE : FALSE);
        gtk_list_box_append(GTK_LIST_BOX(list), row);
        checks.push_back(row);
    }

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    adw_alert_dialog_set_extra_child(dialog, scroll);

    adw_alert_dialog_add_response(dialog, "cancel", "Cancel");
    adw_alert_dialog_add_response(dialog, "ok", "Continue");
    adw_alert_dialog_set_response_appearance(dialog, "ok", ADW_RESPONSE_SUGGESTED);

    struct OptState {
        GMainLoop* loop = nullptr;
        bool ok = false;
    };
    OptState st{ g_main_loop_new(nullptr, FALSE), false };
    adw_alert_dialog_choose(
        dialog, win ? GTK_WIDGET(win) : nullptr, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer userData) {
            auto* s = static_cast<OptState*>(userData);
            const char* id = adw_alert_dialog_choose_finish(ADW_ALERT_DIALOG(src), res);
            s->ok = (id && g_strcmp0(id, "ok") == 0);
            g_main_loop_quit(s->loop);
        },
        &st);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    if (st.ok) {
        selected.resize(modNames.size());
        for (int i = 0; i < static_cast<int>(checks.size()); ++i) {
            selected[i] = adw_switch_row_get_active(ADW_SWITCH_ROW(checks[i])) == TRUE;
        }
    }
    return st.ok;
}

}  // namespace PrismGtk
