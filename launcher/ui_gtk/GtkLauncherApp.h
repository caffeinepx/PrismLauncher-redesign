// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_bridge/UiCallbacks.h"

#include <QObject>
#include <QString>
#include <map>
#include <memory>

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkInstanceWindow;
class GtkMainWindow;
class GtkSettingsWindow;
class GtkViewLogWindow;

class GtkLauncherApp : public QObject, public PrismUi::UiCallbacks {
    Q_OBJECT
   public:
    GtkLauncherApp();
    ~GtkLauncherApp() override;

    int run(int argc, char** argv);

    // PrismUi::UiCallbacks implementation
    PrismUi::MessageResponse showMessage(const PrismUi::MessageRequest& req) override;
    bool runTaskWithProgress(Task* task, const QString& title, bool canSkip) override;
    std::optional<QString> askOfflineName(const QString& title, const QString& message, const QString& defaultName) override;
    PrismUi::AccountSelectionResult selectAccount(const QString& message, bool showDefaultCheckbox) override;
    MinecraftAccountPtr runMsaLogin() override;
    bool runProfileSetup(const MinecraftAccountPtr& account) override;
    std::optional<QString> askSaveFile(const QString& title,
                                       const QString& initialPath,
                                       const QString& filterName,
                                       const QString& extension) override;
    void askNetworkRetry(const QString& jobName,
                         int attempt,
                         int succeeded,
                         const QList<std::pair<QUrl, QString>>& failedRequests,
                         std::function<void(bool retry)> onDone) override;
    bool confirmUntrustedMods(const QString& title, const QString& text, const QStringList& urls) override;
    bool confirmBlockedMods(const QString& title, const QString& text, QList<PrismUi::BlockedModEntry>& mods) override;
    bool selectOptionalMods(const QString& title, QStringList& modNames, QList<bool>& selected) override;

    void showMainWindow(bool minimized = false) override;
    void showGlobalSettings(const QString& openPage = {}) override;
    void showInstanceWindow(MinecraftInstance* instance, const QString& page = {}) override;
    void showLogWindow() override;
    void showSetupWizard() override;
    void processImportUrls(const QList<QUrl>& urls) override;
    bool saveInstanceWindow(MinecraftInstance* instance) override;
    void closeInstanceWindow(MinecraftInstance* instance) override;
    void closeCurrentWindow() override;
    void quitApplication() override;
    void showToast(const QString& message) override;
    bool openUrl(const QUrl& url) override;

   private:
    static void onActivate(GApplication* app, gpointer userData);
    GtkWindow* activeWindow() const;

    AdwApplication* m_adwApp = nullptr;
    std::unique_ptr<GtkMainWindow> m_mainWindow;
    std::unique_ptr<GtkSettingsWindow> m_settingsWindow;
    std::unique_ptr<GtkViewLogWindow> m_logWindow;
    std::map<QString, std::unique_ptr<GtkInstanceWindow>> m_instanceWindows;
    bool m_activated = false;
};

}  // namespace PrismGtk
