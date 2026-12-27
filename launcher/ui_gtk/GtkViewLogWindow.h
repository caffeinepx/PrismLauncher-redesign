// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkViewLogWindow : public QObject {
    Q_OBJECT
   public:
    explicit GtkViewLogWindow(AdwApplication* app, QObject* parent = nullptr);
    ~GtkViewLogWindow() override = default;

    void present();
    GtkWindow* window() const { return GTK_WINDOW(m_window); }

   signals:
    void closed();

   private:
    void reloadLogText();

    GtkWidget* m_window = nullptr;
    GtkWidget* m_textView = nullptr;
    GtkWidget* m_searchEntry = nullptr;
    QString m_filter;
};

}  // namespace PrismGtk
