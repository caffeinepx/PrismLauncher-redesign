// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QMap>
#include <QString>
#include "ui_gtk/GtkCompat.h"

class InstanceTask;

namespace PrismGtk {

class GtkNewInstanceDialog {
   public:
    GtkNewInstanceDialog(GtkWindow* parent,
                         const QString& initialGroup = {},
                         const QString& importUrl = {},
                         const QMap<QString, QString>& extraInfo = {});

    InstanceTask* runAndExtractTask();

   private:
    GtkWindow* m_parent = nullptr;
    QString m_initialGroup;
    QString m_importUrl;
    QMap<QString, QString> m_extraInfo;
};

}  // namespace PrismGtk
