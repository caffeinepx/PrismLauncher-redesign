// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "modplatform/ResourceType.h"

#include <QObject>
#include <QString>
#include "ui_gtk/GtkCompat.h"

class LaunchTask;
class MinecraftInstance;
class ResourceFolderModel;

namespace PrismGtk {

class GtkInstanceWindow : public QObject {
    Q_OBJECT
   public:
    GtkInstanceWindow(AdwApplication* app, MinecraftInstance* instance, QObject* parent = nullptr);
    ~GtkInstanceWindow() override;

    void present(const QString& pageId = {});
    bool saveAll();
    void closeWindow();
    GtkWindow* window() const { return GTK_WINDOW(m_window); }
    QString instanceId() const;

   signals:
    void closed(const QString& instanceId);

   private:
    GtkWidget* buildConsolePage();
    GtkWidget* buildVersionPage();
    GtkWidget* buildResourceFolderPage(ResourceFolderModel* model,
                                       const QString& title,
                                       ModPlatform::ResourceType downloadType,
                                       bool allowDownload);
    GtkWidget* buildNotesPage();
    GtkWidget* buildWorldsPage();
    GtkWidget* buildScreenshotsPage();
    GtkWidget* buildSettingsPage();
    GtkWidget* buildOtherLogsPage();

    void updateLaunchButtons();
    void attachLaunchTask(LaunchTask* task);
    void refreshConsoleText();
    void refreshVersionList();
    void refreshWorldsList();
    void refreshScreenshots();
    void refreshOtherLogs();
    void openInstallLoaderDialog();
    void openChangeMcVersionDialog();

    MinecraftInstance* m_instance = nullptr;
    LaunchTask* m_launchTask = nullptr;
    bool m_restartQueued = false;

    GtkWidget* m_window = nullptr;
    GtkWidget* m_navList = nullptr;
    GtkWidget* m_stack = nullptr;
    GtkWidget* m_headerTitle = nullptr;

    // Sidebar launch buttons
    GtkWidget* m_launchBtn = nullptr;
    GtkWidget* m_restartBtn = nullptr;
    GtkWidget* m_killBtn = nullptr;

    // Console widgets
    GtkWidget* m_consoleView = nullptr;
    GtkWidget* m_consoleSearch = nullptr;
    QString m_consoleFilter;

    // Dynamic lists
    GtkWidget* m_versionList = nullptr;
    GtkWidget* m_worldsList = nullptr;
    GtkWidget* m_screenshotsFlow = nullptr;
    GtkWidget* m_notesView = nullptr;
    GtkWidget* m_otherLogDrop = nullptr;
    GtkWidget* m_otherLogView = nullptr;
    QStringList m_otherLogPaths;
};

}  // namespace PrismGtk
