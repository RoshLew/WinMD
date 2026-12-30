// Dark menus and scroll bars. Windows has no public API for these, so everything here
// is optional: where the system lacks support, the standard light look remains.
#pragma once

#include <windows.h>

#include "theme.hpp"

namespace darkmode
{
    void apply(HWND window, bool dark);          // popup menus and the menu bar
    void applyScrollBars(HWND control, bool dark);

    // Paints the menu bar in the theme's colours. Returns true when the message was handled.
    bool menuMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, const Theme& theme,
                     LRESULT& result);
}
