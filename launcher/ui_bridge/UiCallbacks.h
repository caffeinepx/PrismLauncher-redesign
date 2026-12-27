// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <optional>
#include <utility>

#include "minecraft/auth/MinecraftAccount.h"

class BaseInstance;
class MinecraftInstance;
class Task;

namespace PrismUi {

enum class MessageSeverity { Info, Warning, Critical, Question };

enum class DialogButton {
    None = 0,
    Ok = 1 << 0,
    Cancel = 1 << 1,
    Yes = 1 << 2,
    No = 1 << 3,
    Ignore = 1 << 4,
    Abort = 1 << 5,
    Retry = 1 << 6,
    Custom1 = 1 << 7,
    Custom2 = 1 << 8
};

struct MessageRequest {
    MessageSeverity severity = MessageSeverity::Info;
    QString title;
    QString text;
    QString detailedText;
    QString checkBoxText;
    bool checkBoxChecked = false;
    int buttons = static_cast<int>(DialogButton::Ok);
    DialogButton defaultButton = DialogButton::Ok;
    QString yesLabel;
    QString noLabel;
    QString custom1Label;
    QString custom2Label;
    bool modal = true;
};

struct MessageResponse {
    DialogButton button = DialogButton::Cancel;
    bool checkBoxChecked = false;
};

struct AccountSelectionResult {
    MinecraftAccountPtr account;
    bool useAsGlobalDefault = false;
};

struct BlockedModEntry {
    QString name;
    QString websiteUrl;
    QString hash;
    QString localPath;
    bool matched = false;
};

class UiCallbacks {
   public:
    virtual ~UiCallbacks() = default;

    static void setInstance(UiCallbacks* instance);
    static UiCallbacks* instance();

    // Alerts & confirmations
    virtual MessageResponse showMessage(const MessageRequest& req) = 0;

    // Modal task progress
    virtual bool runTaskWithProgress(Task* task, const QString& title = {}, bool canSkip = false) = 0;

    // Input & Account flows
    virtual std::optional<QString> askOfflineName(const QString& title, const QString& message, const QString& defaultName) = 0;
    virtual AccountSelectionResult selectAccount(const QString& message, bool showDefaultCheckbox) = 0;
    virtual MinecraftAccountPtr runMsaLogin() = 0;
    virtual bool runProfileSetup(const MinecraftAccountPtr& account) = 0;

    // Save-file picker for ShortcutUtils "Other"
    virtual std::optional<QString> askSaveFile(const QString& title, const QString& initialPath, const QString& filterName,
                                               const QString& extension) = 0;

    // Async network retry prompt
    virtual void askNetworkRetry(const QString& jobName,
                                 int attempt,
                                 int succeeded,
                                 const QList<std::pair<QUrl, QString>>& failedRequests,
                                 std::function<void(bool retry)> onDone) = 0;

    // Modpack prompts
    virtual bool confirmUntrustedMods(const QString& title, const QString& text, const QStringList& urls) = 0;
    virtual bool confirmBlockedMods(const QString& title, const QString& text, QList<BlockedModEntry>& mods) = 0;
    virtual bool selectOptionalMods(const QString& title, QStringList& modNames, QList<bool>& selected) = 0;

    // Top-level window routing (replaces Qt Application::show* / ShowGlobalSettings)
    virtual void showMainWindow(bool minimized = false) = 0;
    virtual void showGlobalSettings(const QString& openPage = {}) = 0;
    virtual void showInstanceWindow(MinecraftInstance* instance, const QString& page = {}) = 0;
    virtual void showLogWindow() = 0;
    virtual void showSetupWizard() = 0;
    virtual void processImportUrls(const QList<QUrl>& urls) = 0;
    virtual bool saveInstanceWindow(MinecraftInstance* instance) = 0;
    virtual void closeInstanceWindow(MinecraftInstance* instance) = 0;
    virtual void closeCurrentWindow() = 0;
    virtual void quitApplication() = 0;
    virtual void showToast(const QString& message) = 0;
    virtual bool openUrl(const QUrl& url) = 0;
};

}  // namespace PrismUi
