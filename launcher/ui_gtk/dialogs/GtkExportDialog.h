// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include "ui_gtk/GtkCompat.h"

class MinecraftInstance;

namespace PrismGtk {

class GtkExportDialog {
   public:
    // format: "zip", "mrpack", or "curseforge"
    GtkExportDialog(GtkWindow* parent, MinecraftInstance* instance, const QString& format);
    bool run();

   private:
    GtkWindow* m_parent = nullptr;
    MinecraftInstance* m_instance = nullptr;
    QString m_format;
};

}  // namespace PrismGtk
