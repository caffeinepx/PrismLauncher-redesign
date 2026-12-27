// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "modplatform/ResourceType.h"

#include <QObject>
#include "ui_gtk/GtkCompat.h"

class MinecraftInstance;
class ResourceFolderModel;

namespace PrismGtk {

class GtkResourceDownloadDialog : public QObject {
    Q_OBJECT
   public:
    GtkResourceDownloadDialog(GtkWindow* parent,
                              MinecraftInstance* instance,
                              ResourceFolderModel* targetModel,
                              ModPlatform::ResourceType type,
                              QObject* parentObj = nullptr);
    ~GtkResourceDownloadDialog() override = default;

    void run();

   private:
    GtkWindow* m_parent = nullptr;
    MinecraftInstance* m_instance = nullptr;
    ResourceFolderModel* m_model = nullptr;
    ModPlatform::ResourceType m_type;
};

}  // namespace PrismGtk
