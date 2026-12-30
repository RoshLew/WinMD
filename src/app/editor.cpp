#include "editor.hpp"

#include <commctrl.h>
#include <richole.h>
#include <tom.h>

#include <algorithm>
#include <cwchar>

namespace editor
{
namespace
{
    // IID_ITextDocument, declared here because MinGW's import libraries omit it.
    const GUID kTextDocumentId = { 0x8CC497C0, 0xA1DF, 0x11CE,
                                   { 0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D } };

    ITextDocument* document(HWND edit)
    {
        IUnknown* ole = nullptr;
        SendMessageW(edit, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(&ole));
        if (!ole) return nullptr;
        ITextDocument* doc = nullptr;
        ole->QueryInterface(kTextDocumentId, reinterpret_cast<void**>(&doc));
        ole->Release();
        return doc;
    }

    void pastePlain(HWND edit)
    {
        SendMessageW(edit, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
    }

    LRESULT CALLBACK subclass(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                              UINT_PTR, DWORD_PTR)
    {
        const bool control = GetKeyState(VK_CONTROL) < 0;
        const bool shift = GetKeyState(VK_SHIFT) < 0;
        switch (message)
        {
        case WM_PASTE:
            pastePlain(window);
            return 0;
        case WM_KEYDOWN:
            if ((control && wParam == 'V') || (shift && wParam == VK_INSERT))
            {
                pastePlain(window);
                return 0;
            }
            // RichEdit's paragraph alignment and line spacing shortcuts have no meaning in Markdown.
            if (control && (wParam == 'L' || wParam == 'R' || wParam == 'J' || wParam == '1'
                            || wParam == '2' || wParam == '5'))
                return 0;
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, subclass, 1);
            break;
        }
        return DefSubclassProc(window, message, wParam, lParam);
    }

    void format(HWND edit, LONG from, LONG to, COLORREF color, DWORD effects = 0)
    {
        if (to <= from) return;
        CHARRANGE range{ from, to };
        SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
        CHARFORMAT2W f{};
        f.cbSize = sizeof(f);
        f.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_STRIKEOUT;
        f.dwEffects = effects;
        f.crTextColor = color;
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&f));
    }

    // Colours one line's inline marks. `base` is the line's offset in the document.
    void highlightInline(HWND edit, const Theme& theme, const std::wstring& line, LONG base, DWORD effects)
    {
        auto at = [base](std::size_t i) { return base + static_cast<LONG>(i); };
        for (std::size_t i = 0; i < line.size(); ++i)
        {
            const wchar_t c = line[i];
            if (c == L'\\') { ++i; continue; }
            if (c == L'`')
            {
                const std::size_t end = line.find(L'`', i + 1);
                if (end == std::wstring::npos) continue;
                format(edit, at(i), at(end + 1), theme.accent, effects);
                i = end;
            }
            else if (c == L'[')
            {
                const std::size_t mid = line.find(L"](", i + 1);
                const std::size_t end = mid == std::wstring::npos ? mid : line.find(L')', mid + 2);
                if (end == std::wstring::npos) continue;
                format(edit, at(i), at(i + 1), theme.muted, effects);
                format(edit, at(i + 1), at(mid), theme.accent, effects);
                format(edit, at(mid), at(end + 1), theme.muted, effects);
                i = end;
            }
            else if (c == L'*' || c == L'_' || c == L'~')
            {
                const bool doubled = i + 1 < line.size() && line[i + 1] == c;
                if (c == L'~' && !doubled) continue;
                if (c == L'_' && i > 0 && iswalnum(line[i - 1])) continue;
                const std::wstring mark(doubled ? 2 : 1, c);
                const std::size_t start = i + mark.size();
                if (start >= line.size() || iswspace(line[start])) { i = start - 1; continue; }
                const std::size_t end = line.find(mark, start + 1);
                if (end == std::wstring::npos || iswspace(line[end - 1])) { i = start - 1; continue; }
                const DWORD style = c == L'~' ? CFE_STRIKEOUT : doubled ? CFE_BOLD : CFE_ITALIC;
                format(edit, at(i), at(start), theme.muted, effects);
                format(edit, at(start), at(end), theme.text, effects | style);
                format(edit, at(end), at(end + mark.size()), theme.muted, effects);
                i = end + mark.size() - 1;
            }
        }
    }

    // Length of a leading heading, quote or list mark.
    std::size_t prefixLength(const std::wstring& line)
    {
        std::size_t i = line.find_first_not_of(L" \t");
        if (i == std::wstring::npos) return 0;
        if (line[i] == L'>') return line.find_first_not_of(L"> \t", i) == std::wstring::npos
                                    ? line.size() : line.find_first_not_of(L"> \t", i);
        if ((line[i] == L'-' || line[i] == L'*' || line[i] == L'+') && i + 1 < line.size() && line[i + 1] == L' ')
            return i + 2;
        std::size_t n = i;
        while (n < line.size() && iswdigit(line[n])) ++n;
        if (n > i && n + 1 < line.size() && (line[n] == L'.' || line[n] == L')') && line[n + 1] == L' ')
            return n + 2;
        return 0;
    }
}

HWND create(HWND parent, int id)
{
    HWND edit = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
        0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        GetModuleHandleW(nullptr), nullptr);
    if (!edit) return nullptr;
    SendMessageW(edit, EM_EXLIMITTEXT, 0, 16 * 1024 * 1024);
    SendMessageW(edit, EM_SETUNDOLIMIT, 1000, 0);
    SendMessageW(edit, EM_SETLANGOPTIONS, 0,
                 SendMessageW(edit, EM_GETLANGOPTIONS, 0, 0) & ~IMF_AUTOFONT);
    SendMessageW(edit, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
    SetWindowSubclass(edit, subclass, 1, 0);
    return edit;
}

std::wstring text(HWND edit)
{
    GETTEXTLENGTHEX length{ GTL_NUMCHARS | GTL_PRECISE, 1200 };
    const LONG count = static_cast<LONG>(SendMessageW(edit, EM_GETTEXTLENGTHEX,
                                                      reinterpret_cast<WPARAM>(&length), 0));
    if (count <= 0) return {};
    std::wstring out(static_cast<std::size_t>(count) + 1, L'\0');
    GETTEXTEX get{};
    get.cb = static_cast<DWORD>(out.size() * sizeof(wchar_t));
    get.flags = GT_DEFAULT;
    get.codepage = 1200;
    const LRESULT got = SendMessageW(edit, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&get),
                                     reinterpret_cast<LPARAM>(out.data()));
    out.resize(static_cast<std::size_t>(got));
    return out;
}

void setText(HWND edit, const std::wstring& value)
{
    SETTEXTEX set{ ST_DEFAULT, 1200 };
    SendMessageW(edit, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&set), reinterpret_cast<LPARAM>(value.c_str()));
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
}

void highlight(HWND edit, const Theme& theme, int points, bool focus)
{
    const std::wstring all = text(edit);

    // Formatting must not enter the undo history, raise change events or move the view.
    ITextDocument* doc = document(edit);
    if (doc) doc->Undo(tomSuspend, nullptr);
    const LRESULT mask = SendMessageW(edit, EM_SETEVENTMASK, 0, 0);
    SendMessageW(edit, WM_SETREDRAW, FALSE, 0);
    CHARRANGE selection{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    POINT scroll{};
    SendMessageW(edit, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));

    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, theme.background);
    CHARFORMAT2W base{};
    base.cbSize = sizeof(base);
    base.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_STRIKEOUT;
    base.yHeight = points * 20;
    base.crTextColor = focus ? theme.dimmed : theme.text;
    wcscpy(base.szFaceName, L"Consolas");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&base));
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&base));

    // In focus mode only the paragraph holding the cursor is coloured.
    std::size_t from = 0, to = all.size();
    if (focus)
    {
        const std::size_t cursor = std::min(static_cast<std::size_t>(std::max<LONG>(selection.cpMin, 0)), all.size());
        from = cursor == 0 ? std::wstring::npos : all.rfind(L"\r\r", cursor - 1);
        from = from == std::wstring::npos ? 0 : from + 2;
        const std::size_t next = all.find(L"\r\r", cursor == 0 ? 0 : cursor - 1);
        if (next != std::wstring::npos) to = std::max(next, from);
        format(edit, static_cast<LONG>(from), static_cast<LONG>(to), theme.text);
    }

    bool fenced = false;
    for (std::size_t start = 0; start <= all.size();)
    {
        std::size_t end = all.find(L'\r', start);
        if (end == std::wstring::npos) end = all.size();
        const std::wstring line = all.substr(start, end - start);
        const std::size_t first = line.find_first_not_of(L" \t");
        const bool fence = first != std::wstring::npos
            && (line.compare(first, 3, L"```") == 0 || line.compare(first, 3, L"~~~") == 0);
        const bool visible = !focus || (start >= from && start < to);

        if (visible && !line.empty())
        {
            const LONG a = static_cast<LONG>(start), b = static_cast<LONG>(end);
            std::size_t hashes = 0;
            while (hashes < line.size() && line[hashes] == L'#') ++hashes;

            if (fence) format(edit, a, b, theme.muted);
            else if (fenced) format(edit, a, b, theme.accent);
            else if (hashes >= 1 && hashes <= 6 && (hashes == line.size() || line[hashes] == L' '))
            {
                format(edit, a, b, theme.text, CFE_BOLD);
                format(edit, a, a + static_cast<LONG>(hashes), theme.muted, CFE_BOLD);
            }
            else
            {
                const std::size_t prefix = prefixLength(line);
                format(edit, a, a + static_cast<LONG>(prefix), theme.muted);
                highlightInline(edit, theme, line.substr(prefix), a + static_cast<LONG>(prefix), 0);
            }
        }
        if (fence) fenced = !fenced;
        start = end + 1;
    }

    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    SendMessageW(edit, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(edit, nullptr, TRUE);
    SendMessageW(edit, EM_SETEVENTMASK, 0, mask);
    if (doc)
    {
        doc->Undo(tomResume, nullptr);
        doc->Release();
    }
}

void layout(HWND edit)
{
    RECT r{};
    GetClientRect(edit, &r);
    const int column = MulDiv(760, static_cast<int>(GetDpiForWindow(edit)), 96);
    const int side = std::max(24, (static_cast<int>(r.right) - column) / 2);
    r.left += side;
    r.right -= side;
    r.top += 20;
    SendMessageW(edit, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&r));
}

void wrapSelection(HWND edit, const wchar_t* mark)
{
    CHARRANGE s{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&s));
    const std::wstring all = text(edit);
    const std::size_t a = std::min(static_cast<std::size_t>(s.cpMin), all.size());
    const std::size_t b = std::min(static_cast<std::size_t>(s.cpMax), all.size());
    const std::size_t n = wcslen(mark);
    std::wstring selected = all.substr(a, b - a);

    const bool wrapped = selected.size() >= 2 * n && selected.compare(0, n, mark) == 0
        && selected.compare(selected.size() - n, n, mark) == 0;
    selected = wrapped ? selected.substr(n, selected.size() - 2 * n) : mark + selected + mark;
    SendMessageW(edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(selected.c_str()));

    // Keep the text selected, or leave the cursor between the two new marks.
    CHARRANGE next{ static_cast<LONG>(a), static_cast<LONG>(a + selected.size()) };
    if (a == b) next.cpMin = next.cpMax = static_cast<LONG>(a + n);
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&next));
}

void goToLine(HWND edit, std::size_t line)
{
    const std::wstring all = text(edit);
    std::size_t at = 0;
    for (std::size_t i = 0; i < line; ++i)
    {
        const std::size_t next = all.find(L'\r', at);
        if (next == std::wstring::npos) break;
        at = next + 1;
    }
    CHARRANGE range{ static_cast<LONG>(at), static_cast<LONG>(at) };
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));

    // Scroll the line to the top of the view.
    const LRESULT target = SendMessageW(edit, EM_EXLINEFROMCHAR, 0, static_cast<LPARAM>(at));
    const LRESULT top = SendMessageW(edit, EM_GETFIRSTVISIBLELINE, 0, 0);
    SendMessageW(edit, EM_LINESCROLL, 0, target - top);
    SetFocus(edit);
}

bool find(HWND edit, const std::wstring& what, bool down, bool matchCase, bool wholeWord)
{
    if (what.empty()) return false;
    CHARRANGE selection{};
    SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    const WPARAM flags = (down ? FR_DOWN : 0) | (matchCase ? FR_MATCHCASE : 0) | (wholeWord ? FR_WHOLEWORD : 0);

    FINDTEXTEXW f{};
    f.lpstrText = what.c_str();
    f.chrg = { down ? selection.cpMax : selection.cpMin, down ? -1 : 0 };
    LRESULT at = SendMessageW(edit, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&f));
    if (at < 0)  // wrap around
    {
        f.chrg = { down ? 0 : static_cast<LONG>(text(edit).size()), down ? -1 : 0 };
        at = SendMessageW(edit, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&f));
    }
    if (at < 0) return false;
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&f.chrgText));
    SendMessageW(edit, EM_SCROLLCARET, 0, 0);
    return true;
}
}
