// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include "ui_gtk/GtkCompat.h"
#include <optional>

namespace PrismGtk {

class GtkIconPickerDialog {
   public:
    GtkIconPickerDialog(GtkWindow* parent, const QString& currentKey);
    std::optional<QString> run();

   private:
    GtkWindow* m_parent = nullptr;
    QString m_currentKey;
};

}  // namespace PrismGtk
