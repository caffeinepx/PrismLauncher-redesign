// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include "ui_gtk/GtkCompat.h"

class MinecraftInstance;

namespace PrismGtk {

class GtkInstanceGrid : public QObject {
    Q_OBJECT
   public:
    explicit GtkInstanceGrid(QObject* parent = nullptr);
    ~GtkInstanceGrid() override = default;

    GtkWidget* widget() const { return m_root; }

    void rebuild();
    void setFilterText(const QString& text);
    void selectInstanceById(const QString& id);
    MinecraftInstance* selectedInstance() const { return m_selectedInstance; }

    void setSelectionChangedCallback(std::function<void(MinecraftInstance*)> cb) { m_onSelectionChanged = std::move(cb); }
    void setActivateCallback(std::function<void(MinecraftInstance*)> cb) { m_onActivate = std::move(cb); }
    void setLaunchOfflineCallback(std::function<void(MinecraftInstance*)> cb) { m_onLaunchOffline = std::move(cb); }
    void setEditCallback(std::function<void(MinecraftInstance*)> cb) { m_onEdit = std::move(cb); }
    void setChangeGroupCallback(std::function<void(MinecraftInstance*)> cb) { m_onChangeGroup = std::move(cb); }
    void setRenameCallback(std::function<void(MinecraftInstance*)> cb) { m_onRename = std::move(cb); }
    void setChangeIconCallback(std::function<void(MinecraftInstance*)> cb) { m_onChangeIcon = std::move(cb); }
    void setOpenFolderCallback(std::function<void(MinecraftInstance*)> cb) { m_onOpenFolder = std::move(cb); }
    void setExportCallback(std::function<void(MinecraftInstance*, const QString&)> cb) { m_onExport = std::move(cb); }
    void setDuplicateCallback(std::function<void(MinecraftInstance*)> cb) { m_onDuplicate = std::move(cb); }
    void setShortcutCallback(std::function<void(MinecraftInstance*)> cb) { m_onShortcut = std::move(cb); }
    void setDeleteCallback(std::function<void(MinecraftInstance*)> cb) { m_onDelete = std::move(cb); }
    void setRenameGroupCallback(std::function<void(const QString&)> cb) { m_onRenameGroup = std::move(cb); }
    void setDeleteGroupCallback(std::function<void(const QString&)> cb) { m_onDeleteGroup = std::move(cb); }
    void setDropUrlsCallback(std::function<void(const QList<QUrl>&)> cb) { m_onDropUrls = std::move(cb); }
    void setAddInstanceCallback(std::function<void()> cb) { m_onAddInstance = std::move(cb); }

   private:
    GtkWidget* buildGroupSection(const QString& groupKey,
                                 const QString& displayTitle,
                                 const QList<MinecraftInstance*>& instances);
    GtkWidget* buildInstanceTile(MinecraftInstance* inst);
    void applySelectionStyles();
    void showInstanceContextMenu(GtkWidget* anchor, double x, double y, MinecraftInstance* inst);
    void showGroupContextMenu(GtkWidget* anchor, double x, double y, const QString& groupName);

    GtkWidget* m_root = nullptr;
    GtkWidget* m_stack = nullptr;
    GtkWidget* m_scroll = nullptr;
    GtkWidget* m_groupsBox = nullptr;
    GtkWidget* m_emptyPage = nullptr;
    GtkWidget* m_emptyTitle = nullptr;
    GtkWidget* m_emptyDesc = nullptr;

    QString m_filterText;
    QString m_selectedId;
    MinecraftInstance* m_selectedInstance = nullptr;
    QHash<QString, GtkWidget*> m_tileById;

    std::function<void(MinecraftInstance*)> m_onSelectionChanged;
    std::function<void(MinecraftInstance*)> m_onActivate;
    std::function<void(MinecraftInstance*)> m_onLaunchOffline;
    std::function<void(MinecraftInstance*)> m_onEdit;
    std::function<void(MinecraftInstance*)> m_onChangeGroup;
    std::function<void(MinecraftInstance*)> m_onRename;
    std::function<void(MinecraftInstance*)> m_onChangeIcon;
    std::function<void(MinecraftInstance*)> m_onOpenFolder;
    std::function<void(MinecraftInstance*, const QString&)> m_onExport;
    std::function<void(MinecraftInstance*)> m_onDuplicate;
    std::function<void(MinecraftInstance*)> m_onShortcut;
    std::function<void(MinecraftInstance*)> m_onDelete;
    std::function<void(const QString&)> m_onRenameGroup;
    std::function<void(const QString&)> m_onDeleteGroup;
    std::function<void(const QList<QUrl>&)> m_onDropUrls;
    std::function<void()> m_onAddInstance;
};

}  // namespace PrismGtk
