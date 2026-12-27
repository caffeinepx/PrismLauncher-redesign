// SPDX-License-Identifier: GPL-3.0-only
#include "GtkInstanceGrid.h"

#include "Application.h"
#include "InstanceList.h"
#include "icons/IconList.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/SettingsObject.h"
#include "ui_gtk/GtkIconPackManager.h"
#include "ui_gtk/GtkImageBridge.h"
#include "ui_gtk/GtkThemeManager.h"

#include <QCollator>
#include <QMap>
#include "ui_gtk/GtkCompat.h"
#include <algorithm>

namespace PrismGtk {

namespace {

GtkWidget* makeMenuItem(const char* iconName, const char* label, GtkWidget* popover, std::function<void()> cb, bool destructive = false)
{
    GtkWidget* btn = gtk_button_new();
    gtk_widget_add_css_class(btn, "flat");
    if (destructive) {
        gtk_widget_add_css_class(btn, "destructive-action");
    }
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget* ic = GtkIconPackManager::instance().createIcon(QString::fromLatin1(iconName), 16,
                                                              destructive ? IconTint::Destructive : IconTint::Normal);
    GtkWidget* lbl = gtk_label_new(label);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0f);
    gtk_box_append(GTK_BOX(row), ic);
    gtk_box_append(GTK_BOX(row), lbl);
    gtk_button_set_child(GTK_BUTTON(btn), row);

    struct Payload {
        GtkWidget* pop;
        std::function<void()> fn;
    };
    auto* pl = new Payload{ popover, std::move(cb) };
    g_signal_connect_data(
        btn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* p = static_cast<Payload*>(userData);
            if (p->pop) {
                gtk_popover_popdown(GTK_POPOVER(p->pop));
            }
            if (p->fn) {
                p->fn();
            }
        }),
        pl, +[](gpointer data, GClosure*) { delete static_cast<Payload*>(data); }, static_cast<GConnectFlags>(0));
    return btn;
}

}  // namespace

GtkInstanceGrid::GtkInstanceGrid(QObject* parent) : QObject(parent)
{
    m_root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_hexpand(m_root, TRUE);
    gtk_widget_set_vexpand(m_root, TRUE);

    m_stack = gtk_stack_new();
    gtk_widget_set_hexpand(m_stack, TRUE);
    gtk_widget_set_vexpand(m_stack, TRUE);
    gtk_box_append(GTK_BOX(m_root), m_stack);

    m_scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(m_scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_add_css_class(m_scroll, "prism-instance-scroll");
    gtk_widget_set_hexpand(m_scroll, TRUE);
    gtk_widget_set_vexpand(m_scroll, TRUE);

    m_groupsBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(m_groupsBox, 18);
    gtk_widget_set_margin_end(m_groupsBox, 18);
    gtk_widget_set_margin_top(m_groupsBox, 4);
    // Leave generous bottom padding so the bottom-left floating skin avatar never obscures the last row
    gtk_widget_set_margin_bottom(m_groupsBox, 118);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(m_scroll), m_groupsBox);
    gtk_stack_add_named(GTK_STACK(m_stack), m_scroll, "grid");

    // Clean Empty state page using active icon pack
    m_emptyPage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_halign(m_emptyPage, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(m_emptyPage, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(m_emptyPage, 32);
    gtk_widget_set_margin_end(m_emptyPage, 32);

    GtkWidget* emptyRing = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(emptyRing, "prism-empty-icon-ring");
    gtk_widget_set_halign(emptyRing, GTK_ALIGN_CENTER);
    GtkWidget* emptyIc = GtkIconPackManager::instance().createIcon(QStringLiteral("plus"), 30, IconTint::Accent);
    gtk_widget_set_hexpand(emptyIc, TRUE);
    gtk_widget_set_vexpand(emptyIc, TRUE);
    gtk_box_append(GTK_BOX(emptyRing), emptyIc);
    gtk_box_append(GTK_BOX(m_emptyPage), emptyRing);

    m_emptyTitle = gtk_label_new("No Instances Yet");
    gtk_widget_add_css_class(m_emptyTitle, "title-2");
    gtk_box_append(GTK_BOX(m_emptyPage), m_emptyTitle);

    m_emptyDesc = gtk_label_new("Create a new Minecraft instance or drop a modpack archive (.zip / .mrpack) here.");
    gtk_label_set_wrap(GTK_LABEL(m_emptyDesc), TRUE);
    gtk_label_set_justify(GTK_LABEL(m_emptyDesc), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(m_emptyDesc, "dim-label");
    gtk_box_append(GTK_BOX(m_emptyPage), m_emptyDesc);

    GtkWidget* addBtn = gtk_button_new_with_label("Add Instance");
    gtk_widget_set_halign(addBtn, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(addBtn, "suggested-action");
    gtk_widget_add_css_class(addBtn, "pill");
    gtk_widget_set_margin_top(addBtn, 6);
    g_signal_connect(
        addBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* self = static_cast<GtkInstanceGrid*>(userData);
            if (self->m_onAddInstance) {
                self->m_onAddInstance();
            }
        }),
        this);
    gtk_box_append(GTK_BOX(m_emptyPage), addBtn);
    gtk_stack_add_named(GTK_STACK(m_stack), m_emptyPage, "empty");

    // Drag & Drop support for local archives & URLs
    GtkDropTarget* fileDrop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(
        fileDrop, "drop",
        G_CALLBACK(+[](GtkDropTarget*, const GValue* value, double, double, gpointer userData) -> gboolean {
            auto* self = static_cast<GtkInstanceGrid*>(userData);
            if (!self->m_onDropUrls || !G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST)) {
                return FALSE;
            }
            auto* list = static_cast<GdkFileList*>(g_value_get_boxed(value));
            GSList* files = gdk_file_list_get_files(list);
            QList<QUrl> urls;
            for (GSList* it = files; it != nullptr; it = it->next) {
                auto* gf = G_FILE(it->data);
                if (char* uri = g_file_get_uri(gf)) {
                    urls.append(QUrl(QString::fromUtf8(uri)));
                    g_free(uri);
                }
            }
            g_slist_free(files);
            if (!urls.isEmpty()) {
                self->m_onDropUrls(urls);
                return TRUE;
            }
            return FALSE;
        }),
        this);
    gtk_widget_add_controller(m_root, GTK_EVENT_CONTROLLER(fileDrop));

    if (APPLICATION_DYN && APPLICATION->instances()) {
        auto* list = APPLICATION->instances();
        connect(list, &InstanceList::instancesChanged, this, &GtkInstanceGrid::rebuild);
        connect(list, &InstanceList::dataChanged, this, [this](const QModelIndex&, const QModelIndex&) { rebuild(); });
        connect(list, &InstanceList::rowsInserted, this, [this]() { rebuild(); });
        connect(list, &InstanceList::rowsRemoved, this, [this]() { rebuild(); });
        connect(list, &InstanceList::modelReset, this, &GtkInstanceGrid::rebuild);
        connect(list, &InstanceList::instanceSelectRequest, this, &GtkInstanceGrid::selectInstanceById);
    }
    if (APPLICATION_DYN && APPLICATION->icons()) {
        connect(APPLICATION->icons(), &IconList::iconUpdated, this, [this](const QString&) { rebuild(); });
    }

    rebuild();
}

void GtkInstanceGrid::setFilterText(const QString& text)
{
    const QString trimmed = text.trimmed();
    if (m_filterText == trimmed) {
        return;
    }
    m_filterText = trimmed;
    rebuild();
}

void GtkInstanceGrid::rebuild()
{
    while (GtkWidget* child = gtk_widget_get_first_child(m_groupsBox)) {
        gtk_box_remove(GTK_BOX(m_groupsBox), child);
    }
    m_tileById.clear();

    if (!APPLICATION_DYN || !APPLICATION->instances()) {
        gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "empty");
        return;
    }

    auto* instList = APPLICATION->instances();
    if (instList->count() == 0) {
        gtk_label_set_text(GTK_LABEL(m_emptyTitle), "No Instances Yet");
        gtk_label_set_text(GTK_LABEL(m_emptyDesc),
                           "Create a new Minecraft instance or drop a modpack archive (.zip / .mrpack) here.");
        gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "empty");
        if (m_selectedInstance != nullptr) {
            m_selectedInstance = nullptr;
            m_selectedId.clear();
            if (m_onSelectionChanged) {
                m_onSelectionChanged(nullptr);
            }
        }
        return;
    }

    const QString sortMode =
        APPLICATION->settings() ? APPLICATION->settings()->get("InstSortMode").toString() : QStringLiteral("Name");

    QMap<QString, QList<MinecraftInstance*>> grouped;
    int totalMatched = 0;

    for (int i = 0; i < instList->count(); ++i) {
        MinecraftInstance* inst = instList->at(i);
        if (!inst) {
            continue;
        }
        if (!m_filterText.isEmpty() && !inst->name().contains(m_filterText, Qt::CaseInsensitive)) {
            continue;
        }
        QString grp = instList->getInstanceGroup(inst->id());
        grouped[grp].append(inst);
        totalMatched++;
    }

    if (totalMatched == 0) {
        gtk_label_set_text(GTK_LABEL(m_emptyTitle), "No Matching Instances");
        gtk_label_set_text(GTK_LABEL(m_emptyDesc), "Try clearing your search filter.");
        gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "empty");
        return;
    }

    gtk_stack_set_visible_child_name(GTK_STACK(m_stack), "grid");

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);

    auto sortInstances = [&](QList<MinecraftInstance*>& list) {
        std::sort(list.begin(), list.end(), [&](MinecraftInstance* a, MinecraftInstance* b) {
            if (sortMode == QStringLiteral("LastLaunch")) {
                if (a->lastLaunch() != b->lastLaunch()) {
                    return a->lastLaunch() > b->lastLaunch();
                }
            }
            return collator.compare(a->name(), b->name()) < 0;
        });
    };

    // Render Ungrouped ("") first, matching reference screenshot
    if (grouped.contains(QString())) {
        auto list = grouped.take(QString());
        sortInstances(list);
        gtk_box_append(GTK_BOX(m_groupsBox), buildGroupSection(QString(), QStringLiteral("Ungrouped"), list));
    }

    QStringList groupNames = grouped.keys();
    std::sort(groupNames.begin(), groupNames.end(), [&](const QString& a, const QString& b) {
        return collator.compare(a, b) < 0;
    });

    for (const QString& groupName : groupNames) {
        auto list = grouped.value(groupName);
        sortInstances(list);
        gtk_box_append(GTK_BOX(m_groupsBox), buildGroupSection(groupName, groupName, list));
    }

    // Reconcile selection (keep previous or auto-select first visible instance)
    MinecraftInstance* resolved = m_selectedId.isEmpty() ? nullptr : instList->getInstanceById(m_selectedId);
    if (!resolved || !m_tileById.contains(resolved->id())) {
        QString savedId = APPLICATION->settings() ? APPLICATION->settings()->get("SelectedInstance").toString() : QString();
        if (!savedId.isEmpty() && m_tileById.contains(savedId)) {
            resolved = instList->getInstanceById(savedId);
        } else if (!m_tileById.isEmpty()) {
            resolved = instList->getInstanceById(m_tileById.keys().first());
        }
    }

    const bool changed = (m_selectedInstance != resolved);
    m_selectedInstance = resolved;
    m_selectedId = resolved ? resolved->id() : QString();
    applySelectionStyles();

    if (changed && m_onSelectionChanged) {
        m_onSelectionChanged(m_selectedInstance);
    }
}

GtkWidget* GtkInstanceGrid::buildGroupSection(const QString& groupKey,
                                              const QString& displayTitle,
                                              const QList<MinecraftInstance*>& instances)
{
    auto* instList = APPLICATION->instances();
    const bool collapsed = instList ? instList->isGroupCollapsed(groupKey) : false;

    GtkWidget* section = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);

    // Collapsible header: chevron + group title + subtle horizontal rule extending to right
    GtkWidget* headerBtn = gtk_button_new();
    gtk_widget_add_css_class(headerBtn, "prism-group-header");
    gtk_widget_set_cursor_from_name(headerBtn, "pointer");

    GtkWidget* headerRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* chevron = GtkIconPackManager::instance().createIcon(
        collapsed ? QStringLiteral("chevron-right") : QStringLiteral("chevron-down"), 13, IconTint::Muted);
    gtk_widget_add_css_class(chevron, "prism-group-chevron");

    GtkWidget* titleLbl = gtk_label_new(displayTitle.toUtf8().constData());
    gtk_widget_add_css_class(titleLbl, "prism-group-title");

    GtkWidget* rule = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(rule, TRUE);
    gtk_widget_set_valign(rule, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(rule, "prism-group-rule");

    gtk_box_append(GTK_BOX(headerRow), chevron);
    gtk_box_append(GTK_BOX(headerRow), titleLbl);
    gtk_box_append(GTK_BOX(headerRow), rule);
    gtk_button_set_child(GTK_BUTTON(headerBtn), headerRow);
    gtk_box_append(GTK_BOX(section), headerBtn);

    // Smooth collapsible FlowBox container
    GtkWidget* revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), 170);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), collapsed ? FALSE : TRUE);

    GtkWidget* flow = gtk_flow_box_new();
    gtk_widget_add_css_class(flow, "prism-instance-flow");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 12);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow), 2);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 8);

    for (MinecraftInstance* inst : instances) {
        GtkWidget* tile = buildInstanceTile(inst);
        gtk_flow_box_append(GTK_FLOW_BOX(flow), tile);
        m_tileById.insert(inst->id(), tile);
    }

    gtk_revealer_set_child(GTK_REVEALER(revealer), flow);
    gtk_box_append(GTK_BOX(section), revealer);

    // Toggle collapse on header click
    struct TogglePayload {
        GtkWidget* revealer;
        GtkWidget* chevron;
        QString groupKey;
    };
    auto* tp = new TogglePayload{ revealer, chevron, groupKey };
    g_signal_connect_data(
        headerBtn, "clicked",
        G_CALLBACK(+[](GtkButton*, gpointer userData) {
            auto* p = static_cast<TogglePayload*>(userData);
            gboolean nowRevealed = !gtk_revealer_get_reveal_child(GTK_REVEALER(p->revealer));
            gtk_revealer_set_reveal_child(GTK_REVEALER(p->revealer), nowRevealed);
            GtkIconPackManager::instance().updateIconWidget(
                p->chevron, nowRevealed ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"), 13, IconTint::Muted);
            if (APPLICATION_DYN && APPLICATION->instances()) {
                APPLICATION->instances()->on_GroupStateChanged(p->groupKey, !nowRevealed);
            }
        }),
        tp, +[](gpointer data, GClosure*) { delete static_cast<TogglePayload*>(data); }, static_cast<GConnectFlags>(0));

    // Right-click menu for named groups
    if (!groupKey.isEmpty()) {
        GtkGesture* rclick = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rclick), GDK_BUTTON_SECONDARY);
        struct GrpCtx {
            GtkInstanceGrid* grid;
            GtkWidget* anchor;
            QString groupKey;
        };
        auto* gc = new GrpCtx{ this, headerBtn, groupKey };
        g_signal_connect_data(
            rclick, "released",
            G_CALLBACK(+[](GtkGestureClick*, int, double x, double y, gpointer userData) {
                auto* ctx = static_cast<GrpCtx*>(userData);
                ctx->grid->showGroupContextMenu(ctx->anchor, x, y, ctx->groupKey);
            }),
            gc, +[](gpointer data, GClosure*) { delete static_cast<GrpCtx*>(data); }, static_cast<GConnectFlags>(0));
        gtk_widget_add_controller(headerBtn, GTK_EVENT_CONTROLLER(rclick));
    }

    return section;
}

GtkWidget* GtkInstanceGrid::buildInstanceTile(MinecraftInstance* inst)
{
    const int iconSize = GtkThemeManager::instance().instanceIconSize();
    const int tileWidth = std::max(84, iconSize + 36);
    const int cornerRadius = std::max(8, iconSize / 5);

    GtkWidget* tile = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_add_css_class(tile, "prism-instance-tile");
    gtk_widget_set_halign(tile, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(tile, GTK_ALIGN_START);
    gtk_widget_set_size_request(tile, tileWidth, -1);
    gtk_widget_set_cursor_from_name(tile, "pointer");

    // Icon with optional running status dot overlay
    GtkWidget* iconOverlay = gtk_overlay_new();
    gtk_widget_set_halign(iconOverlay, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(iconOverlay, "prism-instance-icon-frame");

    GtkWidget* pic = gtk_picture_new();
    gtk_widget_set_size_request(pic, iconSize, iconSize);
    gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_CONTAIN);
    if (GdkTexture* tex = textureForInstanceIcon(inst->iconKey(), iconSize * 2, cornerRadius * 2)) {
        gtk_picture_set_paintable(GTK_PICTURE(pic), GDK_PAINTABLE(tex));
        g_object_unref(tex);
    }
    gtk_overlay_set_child(GTK_OVERLAY(iconOverlay), pic);

    if (inst->isRunning()) {
        GtkWidget* dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(dot, "prism-running-dot");
        gtk_widget_set_halign(dot, GTK_ALIGN_END);
        gtk_widget_set_valign(dot, GTK_ALIGN_START);
        gtk_overlay_add_overlay(GTK_OVERLAY(iconOverlay), dot);
    }

    gtk_box_append(GTK_BOX(tile), iconOverlay);

    // Centered label that gains the vibrant lime pill background on selection
    GtkWidget* nameLbl = gtk_label_new(inst->name().toUtf8().constData());
    gtk_widget_add_css_class(nameLbl, "prism-instance-label");
    gtk_label_set_justify(GTK_LABEL(nameLbl), GTK_JUSTIFY_CENTER);
    gtk_label_set_wrap(GTK_LABEL(nameLbl), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(nameLbl), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_lines(GTK_LABEL(nameLbl), 2);
    gtk_label_set_ellipsize(GTK_LABEL(nameLbl), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(nameLbl), 14);
    gtk_widget_set_halign(nameLbl, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(tile), nameLbl);

    // Primary click: select on single-click, launch on double-click
    struct TilePayload {
        GtkInstanceGrid* grid;
        QString instId;
        GtkWidget* tile;
    };
    auto* clickPl = new TilePayload{ this, inst->id(), tile };
    GtkGesture* lclick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(lclick), GDK_BUTTON_PRIMARY);
    g_signal_connect_data(
        lclick, "pressed",
        G_CALLBACK(+[](GtkGestureClick*, int nPress, double, double, gpointer userData) {
            auto* p = static_cast<TilePayload*>(userData);
            p->grid->selectInstanceById(p->instId);
            if (nPress == 2 && p->grid->m_selectedInstance && p->grid->m_onActivate) {
                p->grid->m_onActivate(p->grid->m_selectedInstance);
            }
        }),
        clickPl, +[](gpointer data, GClosure*) { delete static_cast<TilePayload*>(data); }, static_cast<GConnectFlags>(0));
    gtk_widget_add_controller(tile, GTK_EVENT_CONTROLLER(lclick));

    // Secondary click: context menu
    auto* rclickPl = new TilePayload{ this, inst->id(), tile };
    GtkGesture* rclick = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(rclick), GDK_BUTTON_SECONDARY);
    g_signal_connect_data(
        rclick, "released",
        G_CALLBACK(+[](GtkGestureClick*, int, double x, double y, gpointer userData) {
            auto* p = static_cast<TilePayload*>(userData);
            p->grid->selectInstanceById(p->instId);
            if (p->grid->m_selectedInstance) {
                p->grid->showInstanceContextMenu(p->tile, x, y, p->grid->m_selectedInstance);
            }
        }),
        rclickPl, +[](gpointer data, GClosure*) { delete static_cast<TilePayload*>(data); }, static_cast<GConnectFlags>(0));
    gtk_widget_add_controller(tile, GTK_EVENT_CONTROLLER(rclick));

    return tile;
}

void GtkInstanceGrid::selectInstanceById(const QString& id)
{
    if (!APPLICATION_DYN || !APPLICATION->instances()) {
        return;
    }
    MinecraftInstance* inst = APPLICATION->instances()->getInstanceById(id);
    if (!inst) {
        return;
    }
    m_selectedId = id;
    m_selectedInstance = inst;
    if (APPLICATION->settings()) {
        APPLICATION->settings()->set("SelectedInstance", id);
    }
    applySelectionStyles();
    if (m_onSelectionChanged) {
        m_onSelectionChanged(inst);
    }
}

void GtkInstanceGrid::applySelectionStyles()
{
    for (auto it = m_tileById.constBegin(); it != m_tileById.constEnd(); ++it) {
        if (it.key() == m_selectedId) {
            gtk_widget_add_css_class(it.value(), "selected");
        } else {
            gtk_widget_remove_css_class(it.value(), "selected");
        }
    }
}

void GtkInstanceGrid::showInstanceContextMenu(GtkWidget* anchor, double x, double y, MinecraftInstance* inst)
{
    GtkWidget* pop = gtk_popover_new();
    gtk_widget_set_parent(pop, anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(pop), FALSE);
    GdkRectangle rect{ static_cast<int>(x), static_cast<int>(y), 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &rect);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);

    gtk_box_append(GTK_BOX(box), makeMenuItem("play", "Launch", pop, [this, inst] {
                       if (m_onActivate)
                           m_onActivate(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("sleep", "Launch Offline", pop, [this, inst] {
                       if (m_onLaunchOffline)
                           m_onLaunchOffline(inst);
                   }));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), makeMenuItem("tune", "Edit Instance", pop, [this, inst] {
                       if (m_onEdit)
                           m_onEdit(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("folder", "Change Group...", pop, [this, inst] {
                       if (m_onChangeGroup)
                           m_onChangeGroup(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("rename", "Rename", pop, [this, inst] {
                       if (m_onRename)
                           m_onRename(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("palette", "Change Icon", pop, [this, inst] {
                       if (m_onChangeIcon)
                           m_onChangeIcon(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("folder", "Open Folder", pop, [this, inst] {
                       if (m_onOpenFolder)
                           m_onOpenFolder(inst);
                   }));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), makeMenuItem("share", "Export (.zip)", pop, [this, inst] {
                       if (m_onExport)
                           m_onExport(inst, QStringLiteral("zip"));
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("duplicate", "Duplicate", pop, [this, inst] {
                       if (m_onDuplicate)
                           m_onDuplicate(inst);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("forward", "Create Shortcut", pop, [this, inst] {
                       if (m_onShortcut)
                           m_onShortcut(inst);
                   }));
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_box_append(GTK_BOX(box), makeMenuItem("delete", "Delete", pop, [this, inst] {
                       if (m_onDelete)
                           m_onDelete(inst);
                   }, true));

    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(+[](GtkPopover* p, gpointer) { gtk_widget_unparent(GTK_WIDGET(p)); }), nullptr);
    gtk_popover_popup(GTK_POPOVER(pop));
}

void GtkInstanceGrid::showGroupContextMenu(GtkWidget* anchor, double x, double y, const QString& groupName)
{
    GtkWidget* pop = gtk_popover_new();
    gtk_widget_set_parent(pop, anchor);
    gtk_popover_set_has_arrow(GTK_POPOVER(pop), FALSE);
    GdkRectangle rect{ static_cast<int>(x), static_cast<int>(y), 1, 1 };
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &rect);

    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);

    gtk_box_append(GTK_BOX(box), makeMenuItem("rename", "Rename Group", pop, [this, groupName] {
                       if (m_onRenameGroup)
                           m_onRenameGroup(groupName);
                   }));
    gtk_box_append(GTK_BOX(box), makeMenuItem("delete", "Delete Group", pop, [this, groupName] {
                       if (m_onDeleteGroup)
                           m_onDeleteGroup(groupName);
                   }, true));

    gtk_popover_set_child(GTK_POPOVER(pop), box);
    g_signal_connect(pop, "closed", G_CALLBACK(+[](GtkPopover* p, gpointer) { gtk_widget_unparent(GTK_WIDGET(p)); }), nullptr);
    gtk_popover_popup(GTK_POPOVER(pop));
}

}  // namespace PrismGtk
