// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <functional>
#include "ui_gtk/GtkCompat.h"

#include "minecraft/auth/MinecraftAccount.h"

namespace PrismGtk {

// Floating bottom-left 3D character bust + frosted pill badge ("kdcMC >")
// matching the reference design, with an interactive account switcher popover.
class GtkAccountOverlay : public QObject {
    Q_OBJECT
   public:
    explicit GtkAccountOverlay(QObject* parent = nullptr);
    ~GtkAccountOverlay() override = default;

    GtkWidget* widget() const { return m_root; }
    void refresh();

    void setManageAccountsCallback(std::function<void()> cb) { m_onManageAccounts = std::move(cb); }
    void setManageSkinsCallback(std::function<void()> cb) { m_onManageSkins = std::move(cb); }
    void setAddMicrosoftCallback(std::function<void()> cb) { m_onAddMicrosoft = std::move(cb); }
    void setAddOfflineCallback(std::function<void()> cb) { m_onAddOffline = std::move(cb); }

   private:
    void rebuildPopover();

    GtkWidget* m_root = nullptr;
    GtkWidget* m_bustPicture = nullptr;
    GtkWidget* m_pillBtn = nullptr;
    GtkWidget* m_nameLabel = nullptr;
    GtkWidget* m_popover = nullptr;
    GtkWidget* m_popoverList = nullptr;

    std::function<void()> m_onManageAccounts;
    std::function<void()> m_onManageSkins;
    std::function<void()> m_onAddMicrosoft;
    std::function<void()> m_onAddOffline;
};

}  // namespace PrismGtk
