// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "ui_bridge/UiCallbacks.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

class GtkDialogService {
   public:
    static PrismUi::MessageResponse showMessage(GtkWindow* parent, const PrismUi::MessageRequest& req);
    static bool runTaskWithProgress(GtkWindow* parent, Task* task, const QString& title = {}, bool canSkip = false);
    static std::optional<QString> askTextInput(GtkWindow* parent,
                                               const QString& title,
                                               const QString& message,
                                               const QString& defaultValue = {},
                                               const QString& placeholder = {},
                                               const QString& confirmLabel = QStringLiteral("OK"));
    static std::optional<QString> askOfflineName(GtkWindow* parent,
                                                 const QString& title,
                                                 const QString& message,
                                                 const QString& defaultName);
    static PrismUi::AccountSelectionResult selectAccount(GtkWindow* parent,
                                                         const QString& message,
                                                         bool showDefaultCheckbox);
    static bool runProfileSetup(GtkWindow* parent, const MinecraftAccountPtr& account);
    static std::optional<QString> askSaveFile(GtkWindow* parent,
                                              const QString& title,
                                              const QString& initialPath,
                                              const QString& filterName,
                                              const QString& extension);
    static std::optional<QString> askOpenFile(GtkWindow* parent,
                                              const QString& title,
                                              const QString& filterName = {},
                                              const QStringList& patterns = {});
    static std::optional<QString> askSelectFolder(GtkWindow* parent,
                                                  const QString& title,
                                                  const QString& initialPath = {});
    static void askNetworkRetry(GtkWindow* parent,
                                const QString& jobName,
                                int attempt,
                                int succeeded,
                                const QList<std::pair<QUrl, QString>>& failedRequests,
                                std::function<void(bool retry)> onDone);
    static bool confirmUntrustedMods(GtkWindow* parent,
                                     const QString& title,
                                     const QString& text,
                                     const QStringList& urls);
    static bool confirmBlockedMods(GtkWindow* parent,
                                   const QString& title,
                                   const QString& text,
                                   QList<PrismUi::BlockedModEntry>& mods);
    static bool selectOptionalMods(GtkWindow* parent,
                                   const QString& title,
                                   QStringList& modNames,
                                   QList<bool>& selected);
};

}  // namespace PrismGtk
