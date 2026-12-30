#include "darkmode.hpp"

#include <uxtheme.h>

namespace darkmode
{
namespace
{
    // Undocumented messages and structures the system uses to paint a themed menu bar.
    constexpr UINT kDrawMenu = 0x0091;
    constexpr UINT kDrawMenuItem = 0x0092;

    struct MenuInfo
    {
        HMENU menu;
        HDC dc;
        DWORD flags;
    };

    struct MenuItemInfo
    {
        DRAWITEMSTRUCT draw;
        MenuInfo menu;
        int position;  // further fields follow, unused here
    };

    void fill(HDC dc, const RECT& r, COLORREF color)
    {
        const HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &r, brush);
        DeleteObject(brush);
    }

    void drawBar(HWND window, HDC dc, const Theme& theme)
    {
        MENUBARINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMenuBarInfo(window, OBJID_MENU, 0, &info)) return;
        RECT frame{};
        GetWindowRect(window, &frame);
        OffsetRect(&info.rcBar, -frame.left, -frame.top);
        fill(dc, info.rcBar, theme.panel);
    }

    void drawItem(const MenuItemInfo& item, const Theme& theme)
    {
        wchar_t label[64] = L"";
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STRING;
        info.dwTypeData = label;
        info.cch = 64;
        GetMenuItemInfoW(item.menu.menu, static_cast<UINT>(item.position), TRUE, &info);

        const UINT state = item.draw.itemState;
        const HDC dc = item.menu.dc;
        RECT r = item.draw.rcItem;
        fill(dc, r, (state & (ODS_HOTLIGHT | ODS_SELECTED)) ? theme.codeBackground : theme.panel);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, (state & (ODS_INACTIVE | ODS_GRAYED | ODS_DISABLED)) ? theme.muted : theme.text);
        DrawTextW(dc, label, -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | ((state & ODS_NOACCEL) ? DT_HIDEPREFIX : 0));
    }

    // The system leaves a light line between the menu bar and the client area.
    void coverLine(HWND window, const Theme& theme)
    {
        if (!GetMenu(window) || IsIconic(window)) return;
        RECT client{}, frame{};
        GetClientRect(window, &client);
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&client), 2);
        GetWindowRect(window, &frame);
        OffsetRect(&client, -frame.left, -frame.top);
        const RECT line{ client.left, client.top - 1, client.right, client.top };
        const HDC dc = GetWindowDC(window);
        fill(dc, line, theme.panel);
        ReleaseDC(window, dc);
    }
}

void apply(HWND window, bool dark)
{
    // uxtheme exports these by number only: 135 SetPreferredAppMode, 136 FlushMenuThemes.
    const HMODULE module = GetModuleHandleW(L"uxtheme.dll");
    if (module)
    {
        const auto setMode = reinterpret_cast<int(WINAPI*)(int)>(
            reinterpret_cast<void*>(GetProcAddress(module, MAKEINTRESOURCEA(135))));
        const auto flush = reinterpret_cast<void(WINAPI*)()>(
            reinterpret_cast<void*>(GetProcAddress(module, MAKEINTRESOURCEA(136))));
        if (setMode) setMode(dark ? 2 /* force dark */ : 3 /* force light */);
        if (flush) flush();
    }
    DrawMenuBar(window);
}

void applyScrollBars(HWND control, bool dark)
{
    SetWindowTheme(control, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
}

bool menuMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, const Theme& theme, LRESULT& result)
{
    switch (message)
    {
    case kDrawMenu:
        drawBar(window, reinterpret_cast<const MenuInfo*>(lParam)->dc, theme);
        result = 0;
        return true;
    case kDrawMenuItem:
        drawItem(*reinterpret_cast<const MenuItemInfo*>(lParam), theme);
        result = 0;
        return true;
    case WM_NCPAINT:
    case WM_NCACTIVATE:
        result = DefWindowProcW(window, message, wParam, lParam);
        coverLine(window, theme);
        return true;
    }
    return false;
}
}
