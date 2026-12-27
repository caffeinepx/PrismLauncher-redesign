// SPDX-License-Identifier: GPL-3.0-only
#include "GtkLauncherApp.h"

#include "Application.h"
#include "BuildConfig.h"
#include "minecraft/MinecraftInstance.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkInstanceWindow.h"
#include "ui_gtk/GtkMainWindow.h"
#include "ui_gtk/GtkSettingsWindow.h"
#include "ui_gtk/GtkThemeManager.h"
#include "ui_gtk/GtkViewLogWindow.h"
#include "ui_gtk/dialogs/GtkDialogService.h"
#include "ui_gtk/dialogs/GtkMSALoginDialog.h"
#include "ui_gtk/dialogs/GtkSetupWizard.h"

#include <QProcess>
#include <QUrl>

namespace PrismGtk {

GtkLauncherApp::GtkLauncherApp()
{
    m_adwApp = adw_application_new(BuildConfig.LAUNCHER_APPID.toUtf8().constData(), G_APPLICATION_NON_UNIQUE);
    g_signal_connect(m_adwApp, "activate", G_CALLBACK(&GtkLauncherApp::onActivate), this);
    PrismUi::UiCallbacks::setInstance(this);
}

GtkLauncherApp::~GtkLauncherApp()
{
    if (PrismUi::UiCallbacks::instance() == this) {
        PrismUi::UiCallbacks::setInstance(nullptr);
    }
    m_instanceWindows.clear();
    m_logWindow.reset();
    m_settingsWindow.reset();
    m_mainWindow.reset();
    if (m_adwApp) {
        g_object_unref(m_adwApp);
        m_adwApp = nullptr;
    }
}

int GtkLauncherApp::run(int /*argc*/, char** /*argv*/)
{
    // Pass 0 args to GApplication so GTK doesn't reject Prism CLI flags already parsed by QCommandLineParser
    char* emptyArgv[] = { const_cast<char*>("prismlauncher"), nullptr };
    return g_application_run(G_APPLICATION(m_adwApp), 1, emptyArgv);
}

void GtkLauncherApp::onActivate(GApplication*, gpointer userData)
{
    auto* self = static_cast<GtkLauncherApp*>(userData);
    if (self->m_activated) {
        self->showMainWindow(false);
        return;
    }
    self->m_activated = true;

    GtkThemeManager::instance().initialize();

    if (AdwStyleManager* sm = adw_style_manager_get_default()) {
        auto onSystemStyleChanged = +[](GObject*, GParamSpec*, gpointer ud) {
            auto* s = static_cast<GtkLauncherApp*>(ud);
            GtkThemeManager::instance().applyFromSettings();
            GtkIconPackManager::instance().reloadAllIcons();
            if (s->m_mainWindow) {
                s->m_mainWindow->refreshThemeDependentUi();
            }
        };
        g_signal_connect(sm, "notify::dark", G_CALLBACK(onSystemStyleChanged), self);
#if ADW_CHECK_VERSION(1, 6, 0)
        g_signal_connect(sm, "notify::accent-color", G_CALLBACK(onSystemStyleChanged), self);
#endif
    }

    if (APPLICATION_DYN) {
        QObject::connect(APPLICATION, &Application::globalSettingsApplied, self, [self]() {
            GtkThemeManager::instance().applyFromSettings();
            GtkIconPackManager::instance().reloadAllIcons();
            if (self->m_mainWindow) {
                self->m_mainWindow->refreshThemeDependentUi();
            }
        });
        APPLICATION->startGtkStartup();
    }
}

GtkWindow* GtkLauncherApp::activeWindow() const
{
    if (m_adwApp) {
        if (GtkWindow* w = gtk_application_get_active_window(GTK_APPLICATION(m_adwApp))) {
            return w;
        }
    }
    return m_mainWindow ? m_mainWindow->window() : nullptr;
}

PrismUi::MessageResponse GtkLauncherApp::showMessage(const PrismUi::MessageRequest& req)
{
    return GtkDialogService::showMessage(activeWindow(), req);
}

bool GtkLauncherApp::runTaskWithProgress(Task* task, const QString& title, bool canSkip)
{
    return GtkDialogService::runTaskWithProgress(activeWindow(), task, title, canSkip);
}

std::optional<QString> GtkLauncherApp::askOfflineName(const QString& title, const QString& message, const QString& defaultName)
{
    return GtkDialogService::askOfflineName(activeWindow(), title, message, defaultName);
}

PrismUi::AccountSelectionResult GtkLauncherApp::selectAccount(const QString& message, bool showDefaultCheckbox)
{
    return GtkDialogService::selectAccount(activeWindow(), message, showDefaultCheckbox);
}

MinecraftAccountPtr GtkLauncherApp::runMsaLogin()
{
    return GtkMSALoginDialog::runLogin(activeWindow());
}

bool GtkLauncherApp::runProfileSetup(const MinecraftAccountPtr& account)
{
    return GtkDialogService::runProfileSetup(activeWindow(), account);
}

std::optional<QString> GtkLauncherApp::askSaveFile(const QString& title,
                                                   const QString& initialPath,
                                                   const QString& filterName,
                                                   const QString& extension)
{
    return GtkDialogService::askSaveFile(activeWindow(), title, initialPath, filterName, extension);
}

void GtkLauncherApp::askNetworkRetry(const QString& jobName,
                                     int attempt,
                                     int succeeded,
                                     const QList<std::pair<QUrl, QString>>& failedRequests,
                                     std::function<void(bool retry)> onDone)
{
    GtkDialogService::askNetworkRetry(activeWindow(), jobName, attempt, succeeded, failedRequests, std::move(onDone));
}

bool GtkLauncherApp::confirmUntrustedMods(const QString& title, const QString& text, const QStringList& urls)
{
    return GtkDialogService::confirmUntrustedMods(activeWindow(), title, text, urls);
}

bool GtkLauncherApp::confirmBlockedMods(const QString& title, const QString& text, QList<PrismUi::BlockedModEntry>& mods)
{
    return GtkDialogService::confirmBlockedMods(activeWindow(), title, text, mods);
}

bool GtkLauncherApp::selectOptionalMods(const QString& title, QStringList& modNames, QList<bool>& selected)
{
    return GtkDialogService::selectOptionalMods(activeWindow(), title, modNames, selected);
}

void GtkLauncherApp::showMainWindow(bool minimized)
{
    if (!m_mainWindow) {
        m_mainWindow = std::make_unique<GtkMainWindow>(m_adwApp, this);
    }
    m_mainWindow->present(minimized);
}

void GtkLauncherApp::showGlobalSettings(const QString& openPage)
{
    if (!m_settingsWindow) {
        m_settingsWindow = std::make_unique<GtkSettingsWindow>(m_adwApp, this);
        connect(m_settingsWindow.get(), &GtkSettingsWindow::closed, this, [this]() { m_settingsWindow.reset(); });
    }
    m_settingsWindow->present(openPage);
}

void GtkLauncherApp::showInstanceWindow(MinecraftInstance* instance, const QString& page)
{
    if (!instance) {
        return;
    }
    const QString id = instance->id();
    auto it = m_instanceWindows.find(id);
    if (it == m_instanceWindows.end()) {
        auto win = std::make_unique<GtkInstanceWindow>(m_adwApp, instance, this);
        connect(win.get(), &GtkInstanceWindow::closed, this, [this](const QString& closedId) {
            m_instanceWindows.erase(closedId);
        });
        it = m_instanceWindows.emplace(id, std::move(win)).first;
    }
    it->second->present(page);
}

void GtkLauncherApp::showLogWindow()
{
    if (!m_logWindow) {
        m_logWindow = std::make_unique<GtkViewLogWindow>(m_adwApp, this);
        connect(m_logWindow.get(), &GtkViewLogWindow::closed, this, [this]() { m_logWindow.reset(); });
    }
    m_logWindow->present();
}

void GtkLauncherApp::showSetupWizard()
{
    GtkSetupWizard wiz(activeWindow());
    wiz.run();
}

void GtkLauncherApp::processImportUrls(const QList<QUrl>& urls)
{
    if (!m_mainWindow) {
        showMainWindow(false);
    }
    m_mainWindow->processUrls(urls);
}

bool GtkLauncherApp::saveInstanceWindow(MinecraftInstance* instance)
{
    if (!instance) {
        return true;
    }
    auto it = m_instanceWindows.find(instance->id());
    if (it != m_instanceWindows.end()) {
        return it->second->saveAll();
    }
    return true;
}

void GtkLauncherApp::closeInstanceWindow(MinecraftInstance* instance)
{
    if (!instance) {
        return;
    }
    auto it = m_instanceWindows.find(instance->id());
    if (it != m_instanceWindows.end()) {
        it->second->closeWindow();
    }
}

void GtkLauncherApp::closeCurrentWindow()
{
    if (GtkWindow* w = activeWindow()) {
        gtk_window_close(w);
    }
}

void GtkLauncherApp::quitApplication()
{
    if (m_adwApp) {
        g_application_quit(G_APPLICATION(m_adwApp));
    }
}

void GtkLauncherApp::showToast(const QString& message)
{
    if (m_mainWindow) {
        m_mainWindow->showToast(message);
    }
}

bool GtkLauncherApp::openUrl(const QUrl& url)
{
    if (!url.isValid()) {
        return false;
    }

    GtkWindow* win = activeWindow();

    if (url.isLocalFile()) {
        const QString localPath = url.toLocalFile();
        GFile* file = g_file_new_for_path(localPath.toUtf8().constData());
        GtkFileLauncher* launcher = gtk_file_launcher_new(file);
        g_object_unref(file);

        auto* pathCopy = new QString(localPath);
        auto onFileDone = +[](GObject* source, GAsyncResult* res, gpointer userData) {
            auto* p = static_cast<QString*>(userData);
            GError* err = nullptr;
            gboolean ok = gtk_file_launcher_launch_finish(GTK_FILE_LAUNCHER(source), res, &err);
            if (!ok) {
                const bool dismissed = err && g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED);
                if (err) {
                    g_error_free(err);
                }
                if (!dismissed) {
                    QProcess::startDetached(QStringLiteral("xdg-open"), { *p });
                }
            }
            delete p;
            g_object_unref(source);
        };
        gtk_file_launcher_launch(launcher, win, nullptr, onFileDone, pathCopy);
        return true;
    }

    const QString uriStr = url.toString();
    GtkUriLauncher* launcher = gtk_uri_launcher_new(uriStr.toUtf8().constData());
    auto* uriCopy = new QString(uriStr);
    auto onUriDone = +[](GObject* source, GAsyncResult* res, gpointer userData) {
        auto* u = static_cast<QString*>(userData);
        GError* err = nullptr;
        gboolean ok = gtk_uri_launcher_launch_finish(GTK_URI_LAUNCHER(source), res, &err);
        if (!ok) {
            const bool dismissed = err && g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED);
            if (err) {
                g_error_free(err);
            }
            if (!dismissed) {
                QProcess::startDetached(QStringLiteral("xdg-open"), { *u });
            }
        }
        delete u;
        g_object_unref(source);
    };
    gtk_uri_launcher_launch(launcher, win, nullptr, onUriDone, uriCopy);
    return true;
}

}  // namespace PrismGtk
