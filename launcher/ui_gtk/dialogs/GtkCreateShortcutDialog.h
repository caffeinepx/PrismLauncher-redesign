// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_gtk/GtkCompat.h"

class MinecraftInstance;

namespace PrismGtk {

class GtkCreateShortcutDialog {
   public:
    GtkCreateShortcutDialog(GtkWindow* parent, MinecraftInstance* instance);
    bool run();

   private:
    GtkWindow* m_parent = nullptr;
    MinecraftInstance* m_instance = nullptr;
};

}  // namespace PrismGtk
