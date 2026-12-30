#pragma once

#include <windows.h>

struct Theme
{
    COLORREF background, text, muted, accent, codeBackground, dimmed, panel;
};

inline const Theme kLightTheme = {
    RGB(252, 251, 248), RGB(40, 40, 40),    RGB(140, 136, 128), RGB(24, 100, 171),
    RGB(238, 236, 230), RGB(196, 193, 186), RGB(243, 241, 236)
};

inline const Theme kDarkTheme = {
    RGB(30, 31, 34),    RGB(214, 212, 207), RGB(130, 128, 122), RGB(110, 170, 235),
    RGB(46, 48, 53),    RGB(84, 83, 80),    RGB(37, 38, 42)
};
