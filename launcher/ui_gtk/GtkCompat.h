// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Safely include GTK4/Libadwaita alongside Qt headers without colliding on Qt's `signals` macro.
#ifdef signals
#pragma push_macro("signals")
#undef signals
#define PRISM_GTK_RESTORE_SIGNALS 1
#endif

#include <adwaita.h>
#include <gtk/gtk.h>

#ifdef PRISM_GTK_RESTORE_SIGNALS
#pragma pop_macro("signals")
#undef PRISM_GTK_RESTORE_SIGNALS
#endif
