// SPDX-License-Identifier: GPL-3.0-only
#include "GtkExportDialog.h"

#include "FileSystem.h"
#include "archive/ExportToZipTask.h"
#include "minecraft/MinecraftInstance.h"
#include "modplatform/flame/FlamePackExportTask.h"
#include "modplatform/modrinth/ModrinthPackExportTask.h"
#include "ui_gtk/dialogs/GtkDialogService.h"

#include <QDir>
#include <QDirIterator>
#include <QStandardPaths>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

GtkExportDialog::GtkExportDialog(GtkWindow* parent, MinecraftInstance* instance, const QString& format)
    : m_parent(parent), m_instance(instance), m_format(format)
{
}

bool GtkExportDialog::run()
{
    if (!m_instance) {
        return false;
    }

    const bool isMrpack = (m_format == QStringLiteral("mrpack"));
    const bool isFlame = (m_format == QStringLiteral("curseforge"));

    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, isMrpack ? "Export Modrinth Pack (.mrpack)"
                                          : (isFlame ? "Export CurseForge Pack (.zip)" : "Export Prism Archive (.zip)"));
    adw_dialog_set_content_width(dialog, 480);

    GtkWidget* tv = adw_toolbar_view_new();
    GtkWidget* header = adw_header_bar_new();
    GtkWidget* cancelBtn = gtk_button_new_with_label("Cancel");
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), cancelBtn);
    GtkWidget* exportBtn = gtk_button_new_with_label("Export...");
    gtk_widget_add_css_class(exportBtn, "suggested-action");
    adw_header_bar_pack_end(ADW_HEADER_BAR(header), exportBtn);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(tv), header);

    GtkWidget* page = adw_preferences_page_new();
    GtkWidget* metaGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(metaGrp), "Pack Information");

    GtkWidget* nameRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(nameRow), "Pack Name");
    gtk_editable_set_text(GTK_EDITABLE(nameRow), m_instance->name().toUtf8().constData());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(metaGrp), nameRow);

    GtkWidget* verRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(verRow), "Version");
    gtk_editable_set_text(GTK_EDITABLE(verRow), "1.0.0");
    if (isMrpack || isFlame) {
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(metaGrp), verRow);
    }

    GtkWidget* extraRow = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(extraRow), isFlame ? "Author" : "Summary");
    if (isMrpack || isFlame) {
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(metaGrp), extraRow);
    }
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(metaGrp));

    GtkWidget* incGrp = adw_preferences_group_new();
    adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(incGrp), "Included Folders");
    auto addSwitch = [&](const char* title, bool on) {
        GtkWidget* r = adw_switch_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(r), title);
        adw_switch_row_set_active(ADW_SWITCH_ROW(r), on ? TRUE : FALSE);
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(incGrp), r);
        return r;
    };
    GtkWidget* swSaves = addSwitch("Include Worlds / Saves", false);
    GtkWidget* swLogs = addSwitch("Include Logs & Crash Reports", false);
    GtkWidget* swScreenshots = addSwitch("Include Screenshots", false);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(incGrp));

    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(tv), page);
    adw_dialog_set_child(dialog, tv);

    struct ExpState {
        GMainLoop* loop = nullptr;
        AdwDialog* dialog = nullptr;
        bool accepted = false;
    };
    ExpState st{ g_main_loop_new(nullptr, FALSE), dialog, false };

    g_signal_connect(cancelBtn, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer ud) { adw_dialog_force_close(static_cast<ExpState*>(ud)->dialog); }), &st);
    g_signal_connect(exportBtn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer ud) {
                         auto* s = static_cast<ExpState*>(ud);
                         s->accepted = true;
                         adw_dialog_force_close(s->dialog);
                     }),
                     &st);
    g_signal_connect(dialog, "closed", G_CALLBACK(+[](AdwDialog*, gpointer ud) {
                         g_main_loop_quit(static_cast<ExpState*>(ud)->loop);
                     }),
                     &st);

    adw_dialog_present(dialog, m_parent ? GTK_WIDGET(m_parent) : nullptr);
    g_main_loop_run(st.loop);
    g_main_loop_unref(st.loop);

    if (!st.accepted) {
        return false;
    }

    const QString name = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(nameRow))).trimmed();
    const QString version = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(verRow))).trimmed();
    const QString extra = QString::fromUtf8(gtk_editable_get_text(GTK_EDITABLE(extraRow))).trimmed();
    const bool incSaves = adw_switch_row_get_active(ADW_SWITCH_ROW(swSaves)) == TRUE;
    const bool incLogs = adw_switch_row_get_active(ADW_SWITCH_ROW(swLogs)) == TRUE;
    const bool incScreens = adw_switch_row_get_active(ADW_SWITCH_ROW(swScreenshots)) == TRUE;

    const QString ext = isMrpack ? QStringLiteral(".mrpack") : QStringLiteral(".zip");
    const QString defaultPath =
        FS::PathCombine(QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
                        FS::RemoveInvalidFilenameChars(name.isEmpty() ? m_instance->name() : name) + ext);
    auto outPath = GtkDialogService::askSaveFile(m_parent, QStringLiteral("Save Exported Archive"), defaultPath,
                                                 isMrpack ? QStringLiteral("Modrinth Modpack") : QStringLiteral("ZIP Archive"), ext);
    if (!outPath || outPath->isEmpty()) {
        return false;
    }

    auto shouldExclude = [=](const QString& relPath) -> bool {
        if (!incSaves && (relPath.startsWith("saves/") || relPath.contains("/saves/")))
            return true;
        if (!incLogs && (relPath.startsWith("logs/") || relPath.contains("/logs/") || relPath.contains("crash-reports")))
            return true;
        if (!incScreens && (relPath.startsWith("screenshots/") || relPath.contains("/screenshots/")))
            return true;
        return false;
    };

    if (isMrpack) {
        ModrinthPackExportTask task(name, version, extra, true, m_instance, *outPath,
                                    [shouldExclude](const QFileInfo& fi) { return shouldExclude(fi.filePath()); });
        return GtkDialogService::runTaskWithProgress(m_parent, &task, QStringLiteral("Exporting Modrinth Pack"));
    }

    if (isFlame) {
        FlamePackExportOptions opts;
        opts.name = name;
        opts.version = version;
        opts.author = extra;
        opts.optionalFiles = true;
        opts.instance = m_instance;
        opts.output = *outPath;
        opts.recommendedRAM = m_instance->settings()->get("MaxMemAlloc").toInt();
        opts.filter = [shouldExclude](const QFileInfo& fi) { return shouldExclude(fi.filePath()); };
        FlamePackExportTask task(std::move(opts));
        return GtkDialogService::runTaskWithProgress(m_parent, &task, QStringLiteral("Exporting CurseForge Pack"));
    }

    // Standard Prism .zip export
    QDir rootDir(m_instance->instanceRoot());
    QFileInfoList files;
    QDirIterator it(rootDir.absolutePath(), QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        QString rel = rootDir.relativeFilePath(it.filePath());
        if (!shouldExclude(rel)) {
            files.append(it.fileInfo());
        }
    }
    MMCZip::ExportToZipTask task(*outPath, rootDir, files, FS::RemoveInvalidFilenameChars(name), false);
    return GtkDialogService::runTaskWithProgress(m_parent, &task, QStringLiteral("Exporting Instance Archive"));
}

}  // namespace PrismGtk
