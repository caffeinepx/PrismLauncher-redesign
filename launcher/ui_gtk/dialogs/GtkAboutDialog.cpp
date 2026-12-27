// SPDX-License-Identifier: GPL-3.0-only
#include "GtkAboutDialog.h"

#include "BuildConfig.h"

#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

void showGtkAboutDialog(GtkWindow* parent)
{
    AdwAboutDialog* about = ADW_ABOUT_DIALOG(adw_about_dialog_new());
    adw_about_dialog_set_application_name(about, BuildConfig.LAUNCHER_DISPLAYNAME.toUtf8().constData());
    adw_about_dialog_set_application_icon(about, BuildConfig.LAUNCHER_APPID.toUtf8().constData());
    QString ver = BuildConfig.printableVersionString();
    if (!BuildConfig.GIT_COMMIT.isEmpty()) {
        ver += QStringLiteral(" (%1)").arg(BuildConfig.GIT_COMMIT.left(8));
    }
    adw_about_dialog_set_version(about, ver.toUtf8().constData());
    adw_about_dialog_set_comments(about, "A custom launcher for Minecraft — redesigned for Linux with GTK4 and Libadwaita.");
    adw_about_dialog_set_website(about, "https://prismlauncher.org");
    if (!BuildConfig.BUG_TRACKER_URL.isEmpty()) {
        adw_about_dialog_set_issue_url(about, BuildConfig.BUG_TRACKER_URL.toUtf8().constData());
    }
    adw_about_dialog_set_license_type(about, GTK_LICENSE_GPL_3_0);
    adw_about_dialog_set_copyright(about, BuildConfig.LAUNCHER_COPYRIGHT.toUtf8().constData());

    const char* developers[] = { "Prism Launcher Contributors", "MultiMC Contributors", nullptr };
    adw_about_dialog_set_developers(about, developers);

    adw_dialog_present(ADW_DIALOG(about), parent ? GTK_WIDGET(parent) : nullptr);
}

}  // namespace PrismGtk
