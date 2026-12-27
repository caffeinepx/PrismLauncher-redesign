// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_gtk/GtkCompat.h"

class NewsChecker;

namespace PrismGtk {

class GtkNewsDialog {
   public:
    GtkNewsDialog(GtkWindow* parent, NewsChecker* checker);
    void run();

   private:
    GtkWindow* m_parent = nullptr;
    NewsChecker* m_checker = nullptr;
};

}  // namespace PrismGtk
