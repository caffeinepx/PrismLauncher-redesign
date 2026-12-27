// SPDX-License-Identifier: GPL-3.0-only
#include "UiCallbacks.h"

namespace PrismUi {

namespace {
UiCallbacks* g_uiCallbacks = nullptr;
}

void UiCallbacks::setInstance(UiCallbacks* instance)
{
    g_uiCallbacks = instance;
}

UiCallbacks* UiCallbacks::instance()
{
    return g_uiCallbacks;
}

}  // namespace PrismUi
