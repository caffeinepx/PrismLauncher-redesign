#include "InstanceTask.h"
#include <QApplication>
#include <QDir>

#include "Application.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/MinecraftLoadAndCheck.h"
#include "settings/SettingsObject.h"
#include "tasks/SequentialTask.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui_bridge/UiCallbacks.h"

#include <QPushButton>

InstanceNameChange askForChangingInstanceName(QWidget* parent, const QString& oldName, const QString& newName)
{
    if (auto* ui = PrismUi::UiCallbacks::instance()) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Question;
        req.title = QObject::tr("Change instance name");
        req.text = QObject::tr("The instance's name seems to include the old version. Would you like to update it?\n\nOld name: %1\nNew name: %2")
                       .arg(oldName, newName);
        req.buttons = static_cast<int>(PrismUi::DialogButton::Yes) | static_cast<int>(PrismUi::DialogButton::No);
        return ui->showMessage(req).button == PrismUi::DialogButton::Yes ? InstanceNameChange::ShouldChange : InstanceNameChange::ShouldKeep;
    }
    auto* dialog =
        CustomMessageBox::selectable(parent, QObject::tr("Change instance name"),
                                     QObject::tr("The instance's name seems to include the old version. Would you like to update it?\n\n"
                                                 "Old name: %1\n"
                                                 "New name: %2")
                                         .arg(oldName, newName),
                                     QMessageBox::Question, QMessageBox::No | QMessageBox::Yes);
    auto result = dialog->exec();

    if (result == QMessageBox::Yes) {
        return InstanceNameChange::ShouldChange;
    }
    return InstanceNameChange::ShouldKeep;
}

ShouldUpdate askIfShouldUpdate(QWidget* parent, const QString& originalVersionName)
{
    if (APPLICATION->settings()->get("SkipModpackUpdatePrompt").toBool()) {
        return ShouldUpdate::SkipUpdating;
    }

    if (auto* ui = PrismUi::UiCallbacks::instance()) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Info;
        req.title = QObject::tr("Similar modpack was found!");
        req.text = QObject::tr("One or more of your instances are from this same modpack%1. Do you want to create a "
                               "separate instance, or update the existing one?")
                       .arg(originalVersionName);
        req.buttons = static_cast<int>(PrismUi::DialogButton::Custom1) | static_cast<int>(PrismUi::DialogButton::Custom2) |
                      static_cast<int>(PrismUi::DialogButton::Cancel);
        req.custom1Label = QObject::tr("Update existing instance");
        req.custom2Label = QObject::tr("Create new instance");
        auto btn = ui->showMessage(req).button;
        if (btn == PrismUi::DialogButton::Custom1)
            return ShouldUpdate::Update;
        if (btn == PrismUi::DialogButton::Custom2)
            return ShouldUpdate::SkipUpdating;
        return ShouldUpdate::Cancel;
    }

    auto* info = CustomMessageBox::selectable(
        parent, QObject::tr("Similar modpack was found!"),
        QObject::tr(
            "One or more of your instances are from this same modpack%1. Do you want to create a "
            "separate instance, or update the existing one?\n\nNOTE: Make sure you made a backup of your important instance data before "
            "updating, as worlds can be corrupted and some configuration may be lost (due to pack overrides).")
            .arg(originalVersionName),
        QMessageBox::Information, QMessageBox::Cancel);
    QAbstractButton* update = info->addButton(QObject::tr("Update existing instance"), QMessageBox::AcceptRole);
    QAbstractButton* skip = info->addButton(QObject::tr("Create new instance"), QMessageBox::ResetRole);

    info->exec();

    if (info->clickedButton() == update) {
        return ShouldUpdate::Update;
    }
    if (info->clickedButton() == skip) {
        return ShouldUpdate::SkipUpdating;
    }
    return ShouldUpdate::Cancel;
}

QString InstanceTask::name() const
{
    if (!m_modifiedName.isEmpty()) {
        return modifiedName();
    }
    if (!m_originalVersion.isEmpty()) {
        return QString("%1 %2").arg(m_originalName, m_originalVersion);
    }

    return m_originalName;
}

QString InstanceTask::originalName() const
{
    return m_originalName;
}

QString InstanceTask::modifiedName() const
{
    if (!m_modifiedName.isEmpty()) {
        return m_modifiedName;
    }
    return m_originalName;
}

QString InstanceTask::version() const
{
    return m_originalVersion;
}

void InstanceTask::setOriginalName(const QString& name, const QString& version)
{
    m_originalName = name;
    m_originalVersion = version;
}
void InstanceTask::setOverride(bool override, const QString& instanceIdToOverride)
{
    m_overrideExisting = override;
    if (!instanceIdToOverride.isEmpty()) {
        m_originalInstanceId = instanceIdToOverride;
    }
}

ShouldDeleteSaves askIfShouldDeleteSaves(QWidget* parent)
{
    if (auto* ui = PrismUi::UiCallbacks::instance()) {
        PrismUi::MessageRequest req;
        req.severity = PrismUi::MessageSeverity::Question;
        req.title = QObject::tr("Delete Existing Save Files");
        req.text = QObject::tr("An earlier version of this mod pack installed save files.\nWould you like to remove those existing saves as part of this update?");
        req.buttons = static_cast<int>(PrismUi::DialogButton::Yes) | static_cast<int>(PrismUi::DialogButton::No);
        return ui->showMessage(req).button == PrismUi::DialogButton::Yes ? ShouldDeleteSaves::Yes : ShouldDeleteSaves::No;
    }
    auto* dialog = CustomMessageBox::selectable(parent, QObject::tr("Delete Existing Save Files"),
                                                QObject::tr("An earlier version of this mod pack installed save files.\n"
                                                            "Would you like to remove those existing saves as part of this update?"),
                                                QMessageBox::Question, QMessageBox::No | QMessageBox::Yes);
    auto result = dialog->exec();
    return result == QMessageBox::Yes ? ShouldDeleteSaves::Yes : ShouldDeleteSaves::No;
}

void InstanceTask::scheduleToDelete(QWidget* parent, const QDir& dir, const QString& path, bool checkDisabled)
{
    if (path.isEmpty()) {
        return;
    }
    if (path.startsWith("saves/")) {
        if (m_shouldDeleteSaves == ShouldDeleteSaves::NotAsked) {
            m_shouldDeleteSaves = askIfShouldDeleteSaves(parent);
        }
        if (m_shouldDeleteSaves == ShouldDeleteSaves::No) {
            return;
        }
    }
    qDebug() << "Scheduling" << path << "for removal";
    m_filesToRemove.append(dir.absoluteFilePath(path));
    if (checkDisabled) {
        if (path.endsWith(".disabled")) {  // remove it if it was enabled/disabled by user
            m_filesToRemove.append(dir.absoluteFilePath(path.chopped(9)));
        } else {
            m_filesToRemove.append(dir.absoluteFilePath(path + ".disabled"));
        }
    }
}

void InstanceTask::downloadFiles(MinecraftInstance* inst)
{
    if (!APPLICATION->settings()->get("DownloadGameFilesDuringInstanceCreation").toBool()) {
        emitSucceeded();
        return;
    }
    setAbortable(true);
    setAbortButtonText(tr("Skip"));
    qDebug() << "Downloading game files";

    auto updateTasks = inst->createUpdateTask();
    if (updateTasks.isEmpty()) {
        emitSucceeded();
        return;
    }
    auto task = makeShared<SequentialTask>();
    task->addTask(makeShared<MinecraftLoadAndCheck>(inst, Net::Mode::Online));
    for (const auto& t : updateTasks) {
        task->addTask(t);
    }
    connect(task.get(), &Task::finished, this, [this, task] {
        if (!isRunning()) {
            return;
        }
        if (!task->wasSuccessful()) {
            if (auto* ui = PrismUi::UiCallbacks::instance()) {
                PrismUi::MessageRequest req;
                req.severity = PrismUi::MessageSeverity::Warning;
                req.title = tr("Error");
                req.text = tr("Could not download game files: %1").arg(task->failReason());
                req.modal = false;
                ui->showMessage(req);
            } else {
                CustomMessageBox::selectable(QApplication::activeWindow(), tr("Error"),
                                             tr("Could not download game files: %1").arg(task->failReason()), QMessageBox::Warning)
                    ->show();
            }
        }
        emitSucceeded();
    });
    propagateFromOther(task.get());
    setDetails(tr("Downloading game files"));

    m_gameFilesTask = task;
    m_gameFilesTask->start();
}

bool InstanceTask::abort()
{
    if (!canAbort()) {
        return false;
    }

    if (m_gameFilesTask) {
        return m_gameFilesTask->abort();
    }

    return Task::abort();
}
