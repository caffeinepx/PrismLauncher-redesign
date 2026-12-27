// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "minecraft/auth/MinecraftAccount.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkMSALoginDialog {
   public:
    static MinecraftAccountPtr runLogin(GtkWindow* parent);
};

}  // namespace PrismGtk
