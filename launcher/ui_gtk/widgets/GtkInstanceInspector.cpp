// SPDX-License-Identifier: GPL-3.0-only
#include "GtkInstanceInspector.h"

#include "Application.h"
#include "InstanceList.h"
#include "MMCTime.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"

#include <QDateTime>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

namespace {

QString formatCompactDuration(int64_t seconds)
{
    if (seconds <= 0) {
        return QStringLiteral("0s");
    }
    const int64_t hours = seconds / 3600;
    const int64_t mins = (seconds % 3600) / 60;
    const int64_t secs = seconds % 60;
    if (hours > 0) {
        return QStringLiteral("%1h %2min").arg(hours).arg(mins);
    }
    if (mins > 0) {
        return secs > 0 ? QStringLiteral("%1min %2s").arg(mins).arg(secs) : QStringLiteral("%1min").arg(mins);
    }
    return QStringLiteral("%1s").arg(secs);
}

GtkWidget* makePopoverRow(const char* iconName, const char* label, GtkWidget* popover, std::function<void()> cb)
{
    GtkWidget* btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(iconName), 16);
    GtkWidget* lbl = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_box_append(GTK_BOX(box), ic);
    gtk_box_append(GTK_BOX(box), lbl);
    gtk_button_set_child(GTK_BUTTON(btn), box);

    struct Payload {
        GtkWidget* popover;
        std::function<void()> cb;
    };
    auto* p = new Payload{ popover, std::move(cb) };
    g_signal_connect_data(
        btn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* pl = static_cast<Payload*>(userData);
            if (pl->popover) {
                gtk_popover_popdown(GTK_POPOVER(pl->popover));
            }
            if (pl->cb) {
                pl->cb();
            }
        }),
        p, +[](gpointer data, GClosure*) { delete static_cast<Payload*>(data); }, static_cast<GConnectFlags>(0));
    return btn;
}

}  // namespace

GtkInstanceInspector::GtkInstanceInspector(QObject* parent) : QObject(parent)
{
    m_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(m_root, "prism-inspector-pane");
    gtk_widget_set_size_request(m_root, 286, -1);

    // Top window-handle bar with native Linux right-side WindowControls (GNOME close/min/max)
    GtkWidget* topHandle = gtk_window_handle_new();
    GtkWidget* topBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(topBar, "prism-inspector-header");
    GtkWidget* spacer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_hexpand(spacer, TRUE);
    gtk_box_append(GTK_BOX(topBar), spacer);

    GtkWidget* endControls = gtk_window_controls_new(GTK_PACK_END);
    gtk_box_append(GTK_BOX(topBar), endControls);
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(topHandle), topBar);
    gtk_box_append(GTK_BOX(m_root), topHandle);

    // Stack switching between "empty" and "detail"
    m_stack = gtk_stack_new();
    gtk_widget_set_vexpand(m_stack, TRUE);
    gtk_stack_set_transition_type(GTK_STACK(m_stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(m_stack), 140);
    gtk_box_append(GTK_BOX(m_root), m_stack);

    // Empty page — subtle & non-redundant so the main canvas carries the primary CTA
    m_emptyPage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_valign(m_emptyPage, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(m_emptyPage, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(m_emptyPage, 28);
    gtk_widget_set_margin_end(m_emptyPage, 28);

    GtkWidget* emptyRing = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(emptyRing, "prism-empty-icon-ring");
    gtk_widget_set_halign(emptyRing, GTK_ALIGN_CENTER);
    GtkWidget* emptyIcon = GtkIconPackManager::instance().createIcon(QStringLiteral("info"), 28, IconTint::Muted);
    gtk_widget_set_hexpand(emptyIcon, TRUE);
    gtk_widget_set_vexpand(emptyIcon, TRUE);
    gtk_box_append(GTK_BOX(emptyRing), emptyIcon);
    gtk_box_append(GTK_BOX(m_emptyPage), emptyRing);

    GtkWidget* emptyTitle = gtk_label_new("No Instance Selected");
    gtk_widget_add_css_class(emptyTitle, "title-4");
    gtk_box_append(GTK_BOX(m_emptyPage), emptyTitle);

    GtkWidget* emptySub = gtk_label_new("Select an instance from the grid to inspect, edit, or launch it.");
    gtk_label_set_wrap(GTK_LABEL(emptySub), TRUE);
    gtk_label_set_justify(GTK_LABEL(emptySub), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(emptySub, "dim-label");
    gtk_box_append(GTK_BOX(m_emptyPage), emptySub);
    gtk_stack_add_named(GTK_STACK(m_stack), m_emptyPage, "empty");

    // Detail page (exact visual layout matching the reference screenshot)
    m_detailBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(m_detailBox, TRUE);

    // Hero section: centered 96px icon + editable bold title
    GtkWidget* heroBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_halign(heroBox, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(heroBox, 18);
    gtk_widget_set_margin_start(heroBox, 16);
    gtk_widget_set_margin_end(heroBox, 16);

    GtkWidget* heroBtn = gtk_button_new();
    gtk_widget_add_css_class(heroBtn, "prism-inspector-hero-btn");
    gtk_widget_set_cursor_from_name(heroBtn, "pointer");
    gtk_widget_set_tooltip_text(heroBtn, "Change instance icon");
    m_heroIcon = gtk_picture_new();
    gtk_widget_set_size_request(m_heroIcon, 96, 96);
    gtk_picture_set_content_fit(GTK_PICTURE(m_heroIcon), GTK_CONTENT_FIT_CONTAIN);
    gtk_button_set_child(GTK_BUTTON(heroBtn), m_heroIcon);
    g_signal_connect(
        heroBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onChangeIcon) {
                self->m_onChangeIcon(self->m_instance);
            }
        }),
        this);
    gtk_box_append(GTK_BOX(heroBox), heroBtn);

    // Inline-editable instance title
    m_titleStack = gtk_stack_new();
    m_titleBtn = gtk_button_new();
    gtk_widget_add_css_class(m_titleBtn, "prism-inspector-title-btn");
    gtk_widget_set_cursor_from_name(m_titleBtn, "pointer");
    gtk_widget_set_tooltip_text(m_titleBtn, "Click to rename instance");
    m_titleLabel = gtk_label_new("Instance");
    gtk_widget_add_css_class(m_titleLabel, "prism-inspector-title");
    gtk_label_set_ellipsize(GTK_LABEL(m_titleLabel), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(m_titleLabel), 18);
    gtk_button_set_child(GTK_BUTTON(m_titleBtn), m_titleLabel);
    g_signal_connect(
        m_titleBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            static_cast<GtkInstanceInspector*>(userData)->startInlineRename();
        }),
        this);

    m_titleEntry = gtk_entry_new();
    gtk_entry_set_alignment(GTK_ENTRY(m_titleEntry), 0.5f);
    gtk_widget_set_size_request(m_titleEntry, 210, -1);
    g_signal_connect(
        m_titleEntry, "activate",
        G_CALLBACK(+[](GtkEntry*, gpointer userData) {
            static_cast<GtkInstanceInspector*>(userData)->finishInlineRename(true);
        }),
        this);
    GtkEventController* keyCtrl = gtk_event_controller_key_new();
    g_signal_connect(
        keyCtrl, "key-pressed",
        G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint, GdkModifierType, gpointer userData) -> gboolean {
            if (keyval == GDK_KEY_Escape) {
                static_cast<GtkInstanceInspector*>(userData)->finishInlineRename(false);
                return TRUE;
            }
            return FALSE;
        }),
        this);
    gtk_widget_add_controller(m_titleEntry, keyCtrl);

    gtk_stack_add_named(GTK_STACK(m_titleStack), m_titleBtn, "label");
    gtk_stack_add_named(GTK_STACK(m_titleStack), m_titleEntry, "entry");
    gtk_box_append(GTK_BOX(heroBox), m_titleStack);
    gtk_box_append(GTK_BOX(m_detailBox), heroBox);

    // Centered 3-button Launch Cluster: (...)  |  [Rounded Hex Play]  |  (Hex-X Kill)
    GtkWidget* launchRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 16);
    gtk_widget_set_halign(launchRow, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(launchRow, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(launchRow, 22);
    gtk_widget_set_margin_bottom(launchRow, 24);

    // Left: More launch options (...)
    m_moreBtn = gtk_menu_button_new();
    gtk_widget_add_css_class(m_moreBtn, "prism-launch-side-menu");
    gtk_widget_set_valign(m_moreBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(m_moreBtn, "Launch options");
    GtkWidget* moreIcon = GtkIconPackManager::instance().createIcon(QStringLiteral("more"), 18);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(m_moreBtn), moreIcon);

    GtkWidget* morePopover = gtk_popover_new();
    GtkWidget* moreBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(moreBox, 6);
    gtk_widget_set_margin_end(moreBox, 6);
    gtk_widget_set_margin_top(moreBox, 6);
    gtk_widget_set_margin_bottom(moreBox, 6);
    gtk_box_append(GTK_BOX(moreBox), makePopoverRow("play", "Launch", morePopover, [this] {
                       if (m_instance && m_onLaunch)
                           m_onLaunch(m_instance);
                   }));
    gtk_box_append(GTK_BOX(moreBox), makePopoverRow("sleep", "Launch Offline", morePopover, [this] {
                       if (m_instance && m_onLaunchOffline)
                           m_onLaunchOffline(m_instance);
                   }));
    gtk_box_append(GTK_BOX(moreBox), makePopoverRow("dice", "Launch Demo", morePopover, [this] {
                       if (m_instance && m_onLaunchDemo)
                           m_onLaunchDemo(m_instance);
                   }));
    gtk_box_append(GTK_BOX(moreBox), makePopoverRow("user", "Launch with Account...", morePopover, [this] {
                       if (m_instance && m_onLaunchCustom)
                           m_onLaunchCustom(m_instance);
                   }));
    gtk_popover_set_child(GTK_POPOVER(morePopover), moreBox);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(m_moreBtn), morePopover);
    gtk_box_append(GTK_BOX(launchRow), m_moreBtn);

    // Center: Signature Rounded-Hexagon Lime Play Button
    m_playBtn = std::make_unique<GtkHexPlayButton>(74);
    m_playBtn->setClickedCallback([this] {
        if (m_instance && m_onLaunch) {
            m_onLaunch(m_instance);
        }
    });
    gtk_box_append(GTK_BOX(launchRow), m_playBtn->widget());

    // Right: Kill / Stop Button
    m_killBtn = gtk_button_new();
    gtk_widget_add_css_class(m_killBtn, "prism-launch-side-btn");
    gtk_widget_set_valign(m_killBtn, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(m_killBtn, "Kill running instance");
    GtkWidget* killIcon = GtkIconPackManager::instance().createIcon(QStringLiteral("close"), 18);
    gtk_button_set_child(GTK_BUTTON(m_killBtn), killIcon);
    g_signal_connect(
        m_killBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onKill) {
                self->m_onKill(self->m_instance);
            }
        }),
        this);
    gtk_box_append(GTK_BOX(launchRow), m_killBtn);
    gtk_box_append(GTK_BOX(m_detailBox), launchRow);

    // 2x3 Quick Action Grid matching the reference screenshot
    GtkWidget* actionGrid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(actionGrid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(actionGrid), 6);
    gtk_grid_set_column_homogeneous(GTK_GRID(actionGrid), TRUE);
    gtk_widget_set_halign(actionGrid, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(actionGrid, 16);
    gtk_widget_set_margin_end(actionGrid, 16);

    GtkWidget* editTile = createActionTile(
        "tune", "Edit", false,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onEdit) {
                self->m_onEdit(self->m_instance);
            }
        }));

    m_folderBtn = createActionTile(
        "folder", "Folder", false,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onFolder) {
                self->m_onFolder(self->m_instance, QStringLiteral("minecraft"));
            }
        }));
    // Right-click Folder tile opens subfolder quick-jump popover
    m_folderPopover = gtk_popover_new();
    gtk_widget_set_parent(m_folderPopover, m_folderBtn);
    GtkWidget* folderBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(folderBox, 6);
    gtk_widget_set_margin_end(folderBox, 6);
    gtk_widget_set_margin_top(folderBox, 6);
    gtk_widget_set_margin_bottom(folderBox, 6);
    gtk_box_append(GTK_BOX(folderBox), makePopoverRow("folder", ".minecraft Folder", m_folderPopover, [this] {
                       if (m_instance && m_onFolder)
                           m_onFolder(m_instance, QStringLiteral("minecraft"));
                   }));
    gtk_box_append(GTK_BOX(folderBox), makePopoverRow("folder", "Instance Root", m_folderPopover, [this] {
                       if (m_instance && m_onFolder)
                           m_onFolder(m_instance, QStringLiteral("root"));
                   }));
    gtk_box_append(GTK_BOX(folderBox), makePopoverRow("extensions", "Mods Folder", m_folderPopover, [this] {
                       if (m_instance && m_onFolder)
                           m_onFolder(m_instance, QStringLiteral("mods"));
                   }));
    gtk_box_append(GTK_BOX(folderBox), makePopoverRow("tune", "Configs Folder", m_folderPopover, [this] {
                       if (m_instance && m_onFolder)
                           m_onFolder(m_instance, QStringLiteral("config"));
                   }));
    gtk_box_append(GTK_BOX(folderBox), makePopoverRow("screenshot", "Screenshots Folder", m_folderPopover, [this] {
                       if (m_instance && m_onFolder)
                           m_onFolder(m_instance, QStringLiteral("screenshots"));
                   }));
    gtk_popover_set_child(GTK_POPOVER(m_folderPopover), folderBox);

    GtkGesture* folderRightClick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(folderRightClick), GDK_BUTTON_SECONDARY);
    g_signal_connect(
        folderRightClick, "released",
        G_CALLBACK(+[](GtkGestureClick*, int, double, double, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            gtk_popover_popup(GTK_POPOVER(self->m_folderPopover));
        }),
        this);
    gtk_widget_add_controller(m_folderBtn, GTK_EVENT_CONTROLLER(folderRightClick));

    m_exportBtn = createActionTile(
        "share", "Export", false,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            gtk_popover_popup(GTK_POPOVER(self->m_exportPopover));
        }));
    m_exportPopover = gtk_popover_new();
    gtk_widget_set_parent(m_exportPopover, m_exportBtn);
    GtkWidget* exportBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(exportBox, 6);
    gtk_widget_set_margin_end(exportBox, 6);
    gtk_widget_set_margin_top(exportBox, 6);
    gtk_widget_set_margin_bottom(exportBox, 6);
    gtk_box_append(GTK_BOX(exportBox), makePopoverRow("download", "Prism Archive (.zip)", m_exportPopover, [this] {
                       if (m_instance && m_onExport)
                           m_onExport(m_instance, QStringLiteral("zip"));
                   }));
    gtk_box_append(GTK_BOX(exportBox), makePopoverRow("download", "Modrinth Pack (.mrpack)", m_exportPopover, [this] {
                       if (m_instance && m_onExport)
                           m_onExport(m_instance, QStringLiteral("mrpack"));
                   }));
    gtk_box_append(GTK_BOX(exportBox), makePopoverRow("download", "CurseForge Pack (.zip)", m_exportPopover, [this] {
                       if (m_instance && m_onExport)
                           m_onExport(m_instance, QStringLiteral("curseforge"));
                   }));
    gtk_popover_set_child(GTK_POPOVER(m_exportPopover), exportBox);

    GtkWidget* dupTile = createActionTile(
        "duplicate", "Duplicate", false,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onDuplicate) {
                self->m_onDuplicate(self->m_instance);
            }
        }));

    GtkWidget* shortcutTile = createActionTile(
        "forward", "Create\nshortcut", false,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onShortcut) {
                self->m_onShortcut(self->m_instance);
            }
        }));

    GtkWidget* deleteTile = createActionTile(
        "delete", "Delete", true,
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceInspector*>(userData);
            if (self->m_instance && self->m_onDelete) {
                self->m_onDelete(self->m_instance);
            }
        }));

    gtk_grid_attach(GTK_GRID(actionGrid), editTile, 0, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(actionGrid), m_folderBtn, 1, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(actionGrid), m_exportBtn, 2, 0, 1, 1);
    gtk_grid_attach(GTK_GRID(actionGrid), dupTile, 0, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(actionGrid), shortcutTile, 1, 1, 1, 1);
    gtk_grid_attach(GTK_GRID(actionGrid), deleteTile, 2, 1, 1, 1);
    gtk_box_append(GTK_BOX(m_detailBox), actionGrid);

    // Expanding spacer pushing metadata footer to bottom-right
    GtkWidget* vspacer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_vexpand(vspacer, TRUE);
    gtk_box_append(GTK_BOX(m_detailBox), vspacer);

    // Bottom-Right Metadata Block
    GtkWidget* metaBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(metaBox, "prism-meta-box");
    gtk_widget_set_halign(metaBox, GTK_ALIGN_END);

    auto makeMetaLine = [&](bool primary) {
        GtkWidget* lbl = gtk_label_new("");
        gtk_label_set_xalign(GTK_LABEL(lbl), 1.0f);
        gtk_widget_set_halign(lbl, GTK_ALIGN_END);
        gtk_widget_add_css_class(lbl, primary ? "prism-meta-version" : "prism-meta-line");
        gtk_box_append(GTK_BOX(metaBox), lbl);
        return lbl;
    };

    m_metaVersion = makeMetaLine(true);
    m_metaLastPlayed = makeMetaLine(false);
    m_metaLastDuration = makeMetaLine(false);
    m_metaInstanceTotal = makeMetaLine(false);
    m_metaGlobalTotal = makeMetaLine(false);

    gtk_box_append(GTK_BOX(m_detailBox), metaBox);
    gtk_stack_add_named(GTK_STACK(m_stack), m_detailBox, "detail");
    gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "empty");
}

GtkWidget* GtkInstanceInspector::createActionTile(const char* iconName, const char* label, bool destructive, GCallback cb)
{
    GtkWidget* btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "prism-action-tile");
    if (destructive) {
        gtk_widget_add_css_class(btn, "destructive");
    }
    gtk_widget_set_cursor_from_name(btn, "pointer");

    GtkWidget* inner = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_halign(inner, GTK_ALIGN_CENTER);

    GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(iconName), 22,
                                                              destructive ? IconTint::Destructive : IconTint::Accent);
    gtk_box_append(GTK_BOX(inner), ic);

    GtkWidget* lbl = gtk_label_new(label);
    gtk_label_set_justify(GTK_LABEL(lbl), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(lbl, "prism-action-label");
    gtk_box_append(GTK_BOX(inner), lbl);

    gtk_button_set_child(GTK_BUTTON(btn), inner);
    g_signal_connect(btn, "clicked", cb, this);
    return btn;
}

void GtkInstanceInspector::setInstance(MinecraftInstance* instance)
{
    if (m_instance == instance) {
        refresh();
        return;
    }

    if (m_instance) {
        disconnect(m_instance, nullptr, this, nullptr);
    }

    m_instance = instance;

    if (m_instance) {
        connect(m_instance, &BaseInstance::propertiesChanged, this, &GtkInstanceInspector::refresh);
        connect(m_instance, &BaseInstance::runningStatusChanged, this, [this](bool) { refresh(); });
        connect(m_instance, &BaseInstance::statusChanged, this, [this](BaseInstance::Status, BaseInstance::Status st) {
            if (st == BaseInstance::Status::Gone) {
                setInstance(nullptr);
            }
        });
    }

    gtk_stack_set_visible_child_name(GTK_STACK(m_titleStack), "label");
    refresh();
}

void GtkInstanceInspector::refresh()
{
    if (!m_instance) {
        gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "empty");
        m_playBtn->setEnabled(false);
        m_playBtn->setRunning(false);
        return;
    }

    gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "detail");

    if (GdkTexture* tex = textureForInstanceIcon(m_instance->iconKey(), 96, 18)) {
        gtk_picture_set_paintable(GTK_PICTURE(m_heroIcon), GDK_PAINTABLE(tex));
        g_object_unref(tex);
    }

    gtk_label_set_text(GTK_LABEL(m_titleLabel), m_instance->name().toUtf8().constData());

    const bool running = m_instance->isRunning();
    m_playBtn->setEnabled(running || m_instance->canLaunch());
    m_playBtn->setRunning(running);

    gtk_widget_set_sensitive(m_killBtn, running ? TRUE : FALSE);
    if (running) {
        gtk_widget_add_css_class(m_killBtn, "kill-active");
    } else {
        gtk_widget_remove_css_class(m_killBtn, "kill-active");
    }

    updateMetadata();
}

void GtkInstanceInspector::updateMetadata()
{
    if (!m_instance) {
        return;
    }

    QString mcVer = QStringLiteral("Minecraft");
    if (auto profile = m_instance->getPackProfile()) {
        const QString ver = profile->getComponentVersion(QStringLiteral("net.minecraft"));
        if (!ver.isEmpty()) {
            mcVer = QStringLiteral("Minecraft %1").arg(ver);
        }
    }
    gtk_label_set_text(GTK_LABEL(m_metaVersion), mcVer.toUtf8().constData());

    const qint64 lastLaunchMs = m_instance->lastLaunch();
    if (lastLaunchMs > 0) {
        QDateTime dt = QDateTime::fromMSecsSinceEpoch(lastLaunchMs);
        QString lastStr = QStringLiteral("Last played: %1").arg(dt.toString(QStringLiteral("d/M/yy HH:mm")));
        gtk_label_set_text(GTK_LABEL(m_metaLastPlayed), lastStr.toUtf8().constData());
        gtk_widget_set_visible(m_metaLastPlayed, TRUE);
    } else {
        gtk_label_set_text(GTK_LABEL(m_metaLastPlayed), "Never played");
        gtk_widget_set_visible(m_metaLastPlayed, TRUE);
    }

    const int64_t lastDur = m_instance->lastTimePlayed();
    if (lastDur > 0) {
        QString durStr = QStringLiteral("for %1").arg(formatCompactDuration(lastDur));
        gtk_label_set_text(GTK_LABEL(m_metaLastDuration), durStr.toUtf8().constData());
        gtk_widget_set_visible(m_metaLastDuration, TRUE);
    } else {
        gtk_widget_set_visible(m_metaLastDuration, FALSE);
    }

    const int64_t instTotal = m_instance->totalTimePlayed();
    QString instTotalStr = QStringLiteral("Total played: %1").arg(formatCompactDuration(instTotal));
    gtk_label_set_text(GTK_LABEL(m_metaInstanceTotal), instTotalStr.toUtf8().constData());

    int64_t globalTotal = 0;
    if (APPLICATION_DYN && APPLICATION->instances()) {
        globalTotal = APPLICATION->instances()->getTotalPlayTime();
    }
    QString globalStr = QStringLiteral("Total playtime: %1").arg(formatCompactDuration(globalTotal));
    gtk_label_set_text(GTK_LABEL(m_metaGlobalTotal), globalStr.toUtf8().constData());
}

void GtkInstanceInspector::startInlineRename()
{
    if (!m_instance) {
        return;
    }
    gtk_editable_set_text(GTK_EDITABLE(m_titleEntry), m_instance->name().toUtf8().constData());
    gtk_stack_set_visible_child_name(GTK_STACK(m_titleStack), "entry");
    gtk_widget_grab_focus(m_titleEntry);
    gtk_editable_select_region(GTK_EDITABLE(m_titleEntry), 0, -1);
}

void GtkInstanceInspector::finishInlineRename(bool commit)
{
    gtk_stack_set_visible_child_name(GTK_STACK(m_titleStack), "label");
    if (!commit || !m_instance) {
        return;
    }
    const char* txt = gtk_editable_get_text(GTK_EDITABLE(m_titleEntry));
    QString newName = QString::fromUtf8(txt ? txt : "").trimmed();
    if (!newName.isEmpty() && newName != m_instance->name() && m_onRename) {
        m_onRename(m_instance, newName);
    }
}

}  // namespace PrismGtk
