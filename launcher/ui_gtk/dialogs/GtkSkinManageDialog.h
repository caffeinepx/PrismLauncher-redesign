// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "minecraft/auth/MinecraftAccount.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkSkinManageDialog {
   public:
    GtkSkinManageDialog(GtkWindow* parent, MinecraftAccountPtr account);
    void run();

   private:
    GtkWindow* m_parent = nullptr;
    MinecraftAccountPtr m_account;
};

}  // namespace PrismGtk
