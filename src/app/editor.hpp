// The Markdown editing pane: a RichEdit control that only ever holds plain text,
// with highlighting and focus mode applied as display formatting.
#pragma once

#include <windows.h>
#include <richedit.h>

#include <string>

#include "theme.hpp"

namespace editor
{
    HWND create(HWND parent, int id);

    std::wstring text(HWND edit);               // lines separated by '\r'
    void setText(HWND edit, const std::wstring& value);

    void highlight(HWND edit, const Theme& theme, int points, bool focus);
    void layout(HWND edit);                     // keeps a comfortable line length

    void wrapSelection(HWND edit, const wchar_t* mark);  // toggles **, * or `
    void goToLine(HWND edit, std::size_t line);
    bool find(HWND edit, const std::wstring& what, bool down, bool matchCase, bool wholeWord);
}
