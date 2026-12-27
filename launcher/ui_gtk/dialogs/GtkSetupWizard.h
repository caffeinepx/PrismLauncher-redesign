// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkSetupWizard {
   public:
    explicit GtkSetupWizard(GtkWindow* parent);
    void run();

   private:
    GtkWindow* m_parent = nullptr;
};

}  // namespace PrismGtk
