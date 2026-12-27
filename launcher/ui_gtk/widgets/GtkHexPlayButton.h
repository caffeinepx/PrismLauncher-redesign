// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include "ui_gtk/GtkCompat.h"

namespace PrismGtk {

// Custom signature rounded-hexagon Play button matching the reference design.
class GtkHexPlayButton {
   public:
    explicit GtkHexPlayButton(int size = 70);
    ~GtkHexPlayButton();

    GtkWidget* widget() const { return m_area; }

    void setEnabled(bool enabled);
    void setRunning(bool running);
    void setClickedCallback(std::function<void()> cb) { m_onClicked = std::move(cb); }
    void queueDraw();

   private:
    static void onDraw(GtkDrawingArea* area, cairo_t* cr, int width, int height, gpointer userData);
    static void onEnter(GtkEventControllerMotion* ctrl, double x, double y, gpointer userData);
    static void onLeave(GtkEventControllerMotion* ctrl, gpointer userData);
    static void onPressed(GtkGestureClick* gesture, int nPress, double x, double y, gpointer userData);
    static void onReleased(GtkGestureClick* gesture, int nPress, double x, double y, gpointer userData);

    void drawHexagon(cairo_t* cr, double cx, double cy, double radius, double cornerRadius);

    GtkWidget* m_area = nullptr;
    bool m_enabled = false;
    bool m_running = false;
    bool m_hovered = false;
    bool m_pressed = false;
    std::function<void()> m_onClicked;
};

}  // namespace PrismGtk
