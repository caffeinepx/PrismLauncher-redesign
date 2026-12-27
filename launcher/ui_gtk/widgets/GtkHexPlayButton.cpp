// SPDX-License-Identifier: GPL-3.0-only
#include "GtkHexPlayButton.h"

#include "ui_gtk/GtkThemeManager.h"

#include <array>
#include <cmath>

namespace PrismGtk {

GtkHexPlayButton::GtkHexPlayButton(int size)
{
    m_area = gtk_drawing_area_new();
    gtk_widget_set_size_request(m_area, size, size);
    gtk_widget_set_can_focus(m_area, TRUE);
    gtk_widget_set_focusable(m_area, TRUE);
    gtk_widget_set_cursor_from_name(m_area, "pointer");
    gtk_widget_set_tooltip_text(m_area, "Launch instance");
    gtk_accessible_update_property(GTK_ACCESSIBLE(m_area), GTK_ACCESSIBLE_PROPERTY_LABEL, "Launch instance", -1);

    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(m_area), &GtkHexPlayButton::onDraw, this, nullptr);

    GtkEventController* motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "enter", G_CALLBACK(&GtkHexPlayButton::onEnter), this);
    g_signal_connect(motion, "leave", G_CALLBACK(&GtkHexPlayButton::onLeave), this);
    gtk_widget_add_controller(m_area, motion);

    GtkGesture* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "pressed", G_CALLBACK(&GtkHexPlayButton::onPressed), this);
    g_signal_connect(click, "released", G_CALLBACK(&GtkHexPlayButton::onReleased), this);
    gtk_widget_add_controller(m_area, GTK_EVENT_CONTROLLER(click));
}

GtkHexPlayButton::~GtkHexPlayButton() = default;

void GtkHexPlayButton::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    gtk_widget_set_sensitive(m_area, enabled ? TRUE : FALSE);
    queueDraw();
}

void GtkHexPlayButton::setRunning(bool running)
{
    if (m_running == running) {
        return;
    }
    m_running = running;
    gtk_widget_set_tooltip_text(m_area, running ? "Open running instance console" : "Launch instance");
    queueDraw();
}

void GtkHexPlayButton::queueDraw()
{
    if (m_area) {
        gtk_widget_queue_draw(m_area);
    }
}

void GtkHexPlayButton::onEnter(GtkEventControllerMotion*, double, double, gpointer userData)
{
    auto* self = static_cast<GtkHexPlayButton*>(userData);
    self->m_hovered = true;
    self->queueDraw();
}

void GtkHexPlayButton::onLeave(GtkEventControllerMotion*, gpointer userData)
{
    auto* self = static_cast<GtkHexPlayButton*>(userData);
    self->m_hovered = false;
    self->m_pressed = false;
    self->queueDraw();
}

void GtkHexPlayButton::onPressed(GtkGestureClick*, int, double, double, gpointer userData)
{
    auto* self = static_cast<GtkHexPlayButton*>(userData);
    if (!self->m_enabled) {
        return;
    }
    self->m_pressed = true;
    self->queueDraw();
}

void GtkHexPlayButton::onReleased(GtkGestureClick*, int, double x, double y, gpointer userData)
{
    auto* self = static_cast<GtkHexPlayButton*>(userData);
    const bool wasPressed = self->m_pressed;
    self->m_pressed = false;
    self->queueDraw();

    if (wasPressed && self->m_enabled && self->m_onClicked) {
        const int w = gtk_widget_get_width(self->m_area);
        const int h = gtk_widget_get_height(self->m_area);
        if (x >= 0 && y >= 0 && x <= w && y <= h) {
            self->m_onClicked();
        }
    }
}

void GtkHexPlayButton::drawHexagon(cairo_t* cr, double cx, double cy, double radius, double cornerRadius)
{
    std::array<std::pair<double, double>, 6> pts;
    // Pointy-top hexagon matching the reference screenshot
    for (int i = 0; i < 6; ++i) {
        double angle = -M_PI / 2.0 + i * (M_PI / 3.0);
        pts[i] = { cx + radius * std::cos(angle), cy + radius * std::sin(angle) };
    }

    cairo_new_sub_path(cr);
    for (int i = 0; i < 6; ++i) {
        const auto& prev = pts[(i + 5) % 6];
        const auto& curr = pts[i];
        const auto& next = pts[(i + 1) % 6];

        double dx1 = prev.first - curr.first;
        double dy1 = prev.second - curr.second;
        double len1 = std::hypot(dx1, dy1);

        double dx2 = next.first - curr.first;
        double dy2 = next.second - curr.second;
        double len2 = std::hypot(dx2, dy2);

        double p1x = curr.first + (dx1 / len1) * cornerRadius;
        double p1y = curr.second + (dy1 / len1) * cornerRadius;
        double p2x = curr.first + (dx2 / len2) * cornerRadius;
        double p2y = curr.second + (dy2 / len2) * cornerRadius;

        if (i == 0) {
            cairo_move_to(cr, p1x, p1y);
        } else {
            cairo_line_to(cr, p1x, p1y);
        }
        cairo_curve_to(cr, curr.first, curr.second, curr.first, curr.second, p2x, p2y);
    }
    cairo_close_path(cr);
}

void GtkHexPlayButton::onDraw(GtkDrawingArea*, cairo_t* cr, int width, int height, gpointer userData)
{
    auto* self = static_cast<GtkHexPlayButton*>(userData);
    const double cx = width * 0.5;
    const double cy = height * 0.5;
    const double scale = self->m_pressed ? 0.94 : (self->m_hovered ? 1.03 : 1.0);
    const double baseR = std::min(width, height) * 0.46;
    const double r = baseR * scale;

    const bool defaultTheme = GtkThemeManager::instance().isDefaultTheme();

    // Accent base color: Prism Lime (#9be845) in Default theme, or Adwaita accent in GTK theme
    double ar = 0.608, ag = 0.910, ab = 0.271;
    double fr = 0.075, fg = 0.110, fb = 0.031;

    if (!defaultTheme) {
        ar = 0.208;
        ag = 0.518;
        ab = 0.894;
#if ADW_CHECK_VERSION(1, 6, 0)
        AdwStyleManager* sm = adw_style_manager_get_default();
        if (GdkRGBA* accent = adw_style_manager_get_accent_color_rgba(sm)) {
            ar = accent->red;
            ag = accent->green;
            ab = accent->blue;
            gdk_rgba_free(accent);
        }
#endif
        double lum = 0.2126 * ar + 0.7152 * ag + 0.0722 * ab;
        if (lum < 0.45) {
            fr = fg = fb = 0.98;
        } else {
            fr = fg = fb = 0.08;
        }
    }

    if (self->m_hovered && self->m_enabled) {
        ar = std::min(1.0, ar + 0.07);
        ag = std::min(1.0, ag + 0.05);
        ab = std::min(1.0, ab + 0.07);
    }

    const double alpha = self->m_enabled ? 1.0 : 0.35;

    // Soft ambient glow behind the lime hexagon in Default theme
    if (defaultTheme && self->m_enabled) {
        cairo_pattern_t* glow = cairo_pattern_create_radial(cx, cy, r * 0.3, cx, cy, r * 1.12);
        cairo_pattern_add_color_stop_rgba(glow, 0.0, ar, ag, ab, self->m_hovered ? 0.32 : 0.18);
        cairo_pattern_add_color_stop_rgba(glow, 1.0, ar, ag, ab, 0.0);
        cairo_set_source(cr, glow);
        cairo_arc(cr, cx, cy, r * 1.12, 0, 2 * M_PI);
        cairo_fill(cr);
        cairo_pattern_destroy(glow);
    }

    // Hexagon body with subtle top-to-bottom depth gradient
    self->drawHexagon(cr, cx, cy, r, r * 0.26);
    cairo_pattern_t* grad = cairo_pattern_create_linear(cx, cy - r, cx, cy + r);
    cairo_pattern_add_color_stop_rgba(grad, 0.0, std::min(1.0, ar + 0.05), std::min(1.0, ag + 0.04), std::min(1.0, ab + 0.05), alpha);
    cairo_pattern_add_color_stop_rgba(grad, 1.0, ar * 0.88, ag * 0.90, ab * 0.85, alpha);
    cairo_set_source(cr, grad);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(grad);

    // Subtle crisp rim highlight
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, self->m_enabled ? 0.24 : 0.08);
    cairo_set_line_width(cr, 1.1);
    cairo_stroke(cr);

    // Inner glyph: crisp play triangle (or terminal/bars when running)
    cairo_set_source_rgba(cr, fr, fg, fb, self->m_enabled ? 0.95 : 0.55);
    if (!self->m_running) {
        const double tri = r * 0.36;
        const double ox = cx + r * 0.06;
        cairo_new_sub_path(cr);
        cairo_move_to(cr, ox - tri * 0.72, cy - tri * 0.88);
        cairo_line_to(cr, ox + tri * 0.98, cy);
        cairo_line_to(cr, ox - tri * 0.72, cy + tri * 0.88);
        cairo_close_path(cr);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_set_line_width(cr, 2.5);
        cairo_stroke_preserve(cr);
        cairo_fill(cr);
    } else {
        // Running: crisp console chevron `>_` glyph
        cairo_set_line_width(cr, 2.8);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        double s = r * 0.26;
        cairo_move_to(cr, cx - s * 1.1, cy - s * 0.7);
        cairo_line_to(cr, cx - s * 0.2, cy);
        cairo_line_to(cr, cx - s * 1.1, cy + s * 0.7);
        cairo_move_to(cr, cx + s * 0.15, cy + s * 0.65);
        cairo_line_to(cr, cx + s * 1.15, cy + s * 0.65);
        cairo_stroke(cr);
    }
}

}  // namespace PrismGtk
