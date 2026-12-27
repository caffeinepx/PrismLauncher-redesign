// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_gtk/GtkCompat.h"

class InstanceTask;
class MinecraftInstance;

namespace PrismGtk {

class GtkCopyInstanceDialog {
   public:
    GtkCopyInstanceDialog(GtkWindow* parent, MinecraftInstance* instance);
    InstanceTask* runAndExtractTask();

   private:
    GtkWindow* m_parent = nullptr;
    MinecraftInstance* m_instance = nullptr;
};

}  // namespace PrismGtk
