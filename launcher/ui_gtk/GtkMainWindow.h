// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QUrl>
#include "ui_gtk/GtkCompat.h"
#include <memory>

#include "QObjectPtr.h"

class InstanceTask;
class MinecraftInstance;
class NewsChecker;

namespace PrismGtk {

class GtkAccountOverlay;
class GtkInstanceGrid;
class GtkInstanceInspector;

class GtkMainWindow : public QObject {
    Q_OBJECT
   public:
    explicit GtkMainWindow(AdwApplication* app, QObject* parent = nullptr);
    ~GtkMainWindow() override;

    GtkWindow* window() const { return GTK_WINDOW(m_window); }
    void present(bool minimized = false);
    void showToast(const QString& message, const QString& actionLabel = {}, std::function<void()> onAction = {});
    void processUrls(const QList<QUrl>& urls);
    void refreshThemeDependentUi();

   private:
    GtkWidget* buildLeftPane();
    GtkWidget* buildHeaderBar();
    GtkWidget* buildHelpPopover();
    GtkWidget* buildFoldersPopover();
    void updateCatBackground();
    void updateNewsIndicator();
    void toggleSearchBar();

    // Actions
    void actionAddInstance(const QString& url = {}, const QMap<QString, QString>& extraInfo = {});
    void actionLaunch(MinecraftInstance* inst, bool offline = false, bool demo = false, bool customAccount = false);
    void actionKill(MinecraftInstance* inst);
    void actionEdit(MinecraftInstance* inst);
    void actionOpenFolder(MinecraftInstance* inst, const QString& sub);
    void actionExport(MinecraftInstance* inst, const QString& format);
    void actionDuplicate(MinecraftInstance* inst);
    void actionCreateShortcut(MinecraftInstance* inst);
    void actionDelete(MinecraftInstance* inst);
    void actionUndoTrash();
    void actionChangeIcon(MinecraftInstance* inst);
    void actionRename(MinecraftInstance* inst, const QString& newName);
    void actionChangeGroup(MinecraftInstance* inst);
    void actionRenameGroup(const QString& group);
    void actionDeleteGroup(const QString& group);
    void actionOpenNews();
    void actionManageSkins();
    void actionAddMicrosoftAccount();
    void actionAddOfflineAccount();
    void actionCheckUpdatesOrRefresh();
    void actionAbout();
    void runInstanceCreationTask(InstanceTask* task);

    AdwApplication* m_app = nullptr;
    GtkWidget* m_window = nullptr;
    GtkWidget* m_toastOverlay = nullptr;
    GtkWidget* m_splitView = nullptr;

    GtkWidget* m_newsDot = nullptr;
    GtkWidget* m_searchRevealer = nullptr;
    GtkWidget* m_searchEntry = nullptr;
    GtkWidget* m_catToggleBtn = nullptr;
    GtkWidget* m_catPicture = nullptr;

    std::unique_ptr<GtkInstanceGrid> m_grid;
    std::unique_ptr<GtkInstanceInspector> m_inspector;
    std::unique_ptr<GtkAccountOverlay> m_accountOverlay;
    unique_qobject_ptr<NewsChecker> m_newsChecker;
};

}  // namespace PrismGtk
