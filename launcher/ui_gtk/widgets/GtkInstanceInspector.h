// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include "ui_gtk/GtkCompat.h"
#include <memory>

#include "ui_gtk/widgets/GtkHexPlayButton.h"

class MinecraftInstance;

namespace PrismGtk {

// Right-hand translucent frosted-glass inspector sidebar matching the reference design.
class GtkInstanceInspector : public QObject {
    Q_OBJECT
   public:
    explicit GtkInstanceInspector(QObject* parent = nullptr);
    ~GtkInstanceInspector() override = default;

    GtkWidget* widget() const { return m_root; }
    void setInstance(MinecraftInstance* instance);
    void refresh();

    void setLaunchCallback(std::function<void(MinecraftInstance*)> cb) { m_onLaunch = std::move(cb); }
    void setLaunchOfflineCallback(std::function<void(MinecraftInstance*)> cb) { m_onLaunchOffline = std::move(cb); }
    void setLaunchDemoCallback(std::function<void(MinecraftInstance*)> cb) { m_onLaunchDemo = std::move(cb); }
    void setLaunchCustomAccountCallback(std::function<void(MinecraftInstance*)> cb) { m_onLaunchCustom = std::move(cb); }
    void setKillCallback(std::function<void(MinecraftInstance*)> cb) { m_onKill = std::move(cb); }
    void setEditCallback(std::function<void(MinecraftInstance*)> cb) { m_onEdit = std::move(cb); }
    void setOpenFolderCallback(std::function<void(MinecraftInstance*, const QString& sub)> cb) { m_onFolder = std::move(cb); }
    void setExportCallback(std::function<void(MinecraftInstance*, const QString& format)> cb) { m_onExport = std::move(cb); }
    void setDuplicateCallback(std::function<void(MinecraftInstance*)> cb) { m_onDuplicate = std::move(cb); }
    void setShortcutCallback(std::function<void(MinecraftInstance*)> cb) { m_onShortcut = std::move(cb); }
    void setDeleteCallback(std::function<void(MinecraftInstance*)> cb) { m_onDelete = std::move(cb); }
    void setChangeIconCallback(std::function<void(MinecraftInstance*)> cb) { m_onChangeIcon = std::move(cb); }
    void setRenameCallback(std::function<void(MinecraftInstance*, const QString& newName)> cb) { m_onRename = std::move(cb); }
    void setAddInstanceCallback(std::function<void()> cb) { m_onAddInstance = std::move(cb); }

    void startInlineRename();

   private:
    GtkWidget* createActionTile(const char* iconName, const char* label, bool destructive, GCallback cb);
    void finishInlineRename(bool commit);
    void updateMetadata();

    MinecraftInstance* m_instance = nullptr;

    GtkWidget* m_root = nullptr;
    GtkWidget* m_stack = nullptr;
    GtkWidget* m_emptyPage = nullptr;
    GtkWidget* m_detailBox = nullptr;

    GtkWidget* m_heroIcon = nullptr;
    GtkWidget* m_titleStack = nullptr;
    GtkWidget* m_titleBtn = nullptr;
    GtkWidget* m_titleLabel = nullptr;
    GtkWidget* m_titleEntry = nullptr;

    GtkWidget* m_moreBtn = nullptr;
    std::unique_ptr<GtkHexPlayButton> m_playBtn;
    GtkWidget* m_killBtn = nullptr;

    GtkWidget* m_folderBtn = nullptr;
    GtkWidget* m_folderPopover = nullptr;
    GtkWidget* m_exportBtn = nullptr;
    GtkWidget* m_exportPopover = nullptr;

    GtkWidget* m_metaVersion = nullptr;
    GtkWidget* m_metaLastPlayed = nullptr;
    GtkWidget* m_metaLastDuration = nullptr;
    GtkWidget* m_metaInstanceTotal = nullptr;
    GtkWidget* m_metaGlobalTotal = nullptr;

    std::function<void(MinecraftInstance*)> m_onLaunch;
    std::function<void(MinecraftInstance*)> m_onLaunchOffline;
    std::function<void(MinecraftInstance*)> m_onLaunchDemo;
    std::function<void(MinecraftInstance*)> m_onLaunchCustom;
    std::function<void(MinecraftInstance*)> m_onKill;
    std::function<void(MinecraftInstance*)> m_onEdit;
    std::function<void(MinecraftInstance*, const QString&)> m_onFolder;
    std::function<void(MinecraftInstance*, const QString&)> m_onExport;
    std::function<void(MinecraftInstance*)> m_onDuplicate;
    std::function<void(MinecraftInstance*)> m_onShortcut;
    std::function<void(MinecraftInstance*)> m_onDelete;
    std::function<void(MinecraftInstance*)> m_onChangeIcon;
    std::function<void(MinecraftInstance*, const QString&)> m_onRename;
    std::function<void()> m_onAddInstance;
};

}  // namespace PrismGtk
