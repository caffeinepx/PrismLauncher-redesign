// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QString>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkSettingsWindow : public QObject {
    Q_OBJECT
   public:
    explicit GtkSettingsWindow(AdwApplication* app, QObject* parent = nullptr);
    ~GtkSettingsWindow() override = default;

    void present(const QString& openPage = {});
    GtkWindow* window() const { return GTK_WINDOW(m_window); }

   signals:
    void closed();

   private:
    GtkWidget* buildLauncherPage();
    GtkWidget* buildAppearancePage();
    GtkWidget* buildLanguagePage();
    GtkWidget* buildMinecraftPage();
    GtkWidget* buildJavaPage();
    GtkWidget* buildAccountsPage();
    GtkWidget* buildApisPage();
    GtkWidget* buildToolsPage();
    GtkWidget* buildProxyPage();

    void rebuildAccountsGroup();
    void rebuildIconPackCombo();
    void runJavaDetectDialog(GtkWidget* javaPathRow);
    void applyProxyFromWidgets();

    GtkWidget* m_window = nullptr;
    GtkWidget* m_splitView = nullptr;
    GtkWidget* m_navList = nullptr;
    GtkWidget* m_stack = nullptr;
    GtkWidget* m_contentHeaderTitle = nullptr;
    GtkWidget* m_accountsGroup = nullptr;
    GtkWidget* m_accountsListBox = nullptr;
    GtkWidget* m_glassGroup = nullptr;
    GtkWidget* m_iconPackRow = nullptr;
    QStringList m_iconPackIds;
    bool m_updatingIconPackCombo = false;

    // Proxy widgets for live application
    GtkWidget* m_proxyTypeRow = nullptr;
    GtkWidget* m_proxyAddrRow = nullptr;
    GtkWidget* m_proxyPortRow = nullptr;
    GtkWidget* m_proxyUserRow = nullptr;
    GtkWidget* m_proxyPassRow = nullptr;
};

}  // namespace PrismGtk
