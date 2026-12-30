// WinMD: a distraction-free Markdown editor for Windows.
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <richedit.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "../core/markdown.hpp"
#include "../core/stats.hpp"
#include "darkmode.hpp"
#include "editor.hpp"
#include "files.hpp"
#include "printing.hpp"
#include "resource.h"
#include "theme.hpp"

namespace
{
    constexpr int ID_EDITOR = 1001;
    constexpr int ID_PREVIEW = 1002;
    constexpr int ID_OUTLINE = 1003;
    constexpr int ID_STATUS = 1004;
    constexpr UINT_PTR kRefreshTimer = 1;

    struct App
    {
        HWND window = nullptr, edit = nullptr, preview = nullptr, outline = nullptr, status = nullptr;
        HWND findDialog = nullptr;
        HFONT uiFont = nullptr;
        HBRUSH panelBrush = nullptr;

        std::wstring path;
        bool crlf = true;
        bool dirty = false;

        bool showOutline = true;
        bool showPreview = true;
        bool focus = false;
        bool dark = false;
        bool fullScreen = false;
        int points = 13;
        std::size_t focusStart = 0;  // paragraph lit by focus mode

        std::vector<md::Block> blocks;
        std::vector<std::size_t> headingLines;

        FINDREPLACEW find{};
        wchar_t findWhat[256] = L"";
        wchar_t replaceWith[256] = L"";

        WINDOWPLACEMENT placement{ sizeof(WINDOWPLACEMENT), 0, 0, {}, {}, {} };
    } app;

    const Theme& theme() { return app.dark ? kDarkTheme : kLightTheme; }

    int scaled(int value) { return MulDiv(value, static_cast<int>(GetDpiForWindow(app.window)), 96); }

    std::wstring fileName()
    {
        if (app.path.empty()) return L"Untitled";
        const std::size_t slash = app.path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? app.path : app.path.substr(slash + 1);
    }

    void updateTitle()
    {
        SetWindowTextW(app.window, ((app.dirty ? L"*" : L"") + fileName() + L" - WinMD").c_str());
    }

    void updateStatus()
    {
        const md::Stats stats = md::measure(app.blocks);
        CHARRANGE s{};
        SendMessageW(app.edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&s));
        const std::wstring all = editor::text(app.edit);
        const std::size_t cursor = std::min(static_cast<std::size_t>(std::max<LONG>(s.cpMax, 0)), all.size());
        const auto line = 1 + std::count(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(cursor), L'\r');
        const std::size_t lineStart = cursor == 0 ? std::wstring::npos : all.rfind(L'\r', cursor - 1);
        const std::size_t column = cursor - (lineStart == std::wstring::npos ? 0 : lineStart + 1) + 1;

        const std::wstring message = L"  " + std::to_wstring(stats.words) + L" words    "
            + std::to_wstring(stats.characters) + L" characters    "
            + std::to_wstring(stats.readingMinutes) + L" min read    Line "
            + std::to_wstring(line) + L", column " + std::to_wstring(column);
        SetWindowTextW(app.status, message.c_str());
    }

    struct StreamSource { const char* data; std::size_t left; };

    DWORD CALLBACK streamIn(DWORD_PTR cookie, LPBYTE buffer, LONG size, LONG* copied)
    {
        StreamSource& source = *reinterpret_cast<StreamSource*>(cookie);
        const std::size_t n = std::min(source.left, static_cast<std::size_t>(size));
        std::memcpy(buffer, source.data, n);
        source.data += n;
        source.left -= n;
        *copied = static_cast<LONG>(n);
        return 0;
    }

    unsigned rgb(COLORREF c)
    {
        return (static_cast<unsigned>(GetRValue(c)) << 16) | (static_cast<unsigned>(GetGValue(c)) << 8) | GetBValue(c);
    }

    void updatePreview()
    {
        if (!app.showPreview) return;
        const Theme& t = theme();
        RECT area{};
        SendMessageW(app.preview, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&area));
        const int twips = MulDiv(static_cast<int>(area.right - area.left), 1440,
                                 static_cast<int>(GetDpiForWindow(app.preview)));
        const std::string rtf = md::toRtf(app.blocks,
            { rgb(t.text), rgb(t.background), rgb(t.muted), rgb(t.accent), rgb(t.codeBackground) },
            std::max(1440, twips - 200));

        POINT scroll{};
        SendMessageW(app.preview, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        SendMessageW(app.preview, WM_SETREDRAW, FALSE, 0);
        SendMessageW(app.preview, EM_SETBKGNDCOLOR, 0, t.panel);
        StreamSource source{ rtf.data(), rtf.size() };
        EDITSTREAM stream{ reinterpret_cast<DWORD_PTR>(&source), 0, streamIn };
        SendMessageW(app.preview, EM_STREAMIN, SF_RTF, reinterpret_cast<LPARAM>(&stream));
        SendMessageW(app.preview, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
        SendMessageW(app.preview, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(app.preview, nullptr, TRUE);
    }

    void updateOutline()
    {
        std::vector<std::wstring> entries;
        app.headingLines.clear();
        for (const md::Block& b : app.blocks)
        {
            if (b.type != md::BlockType::Heading) continue;
            entries.push_back(std::wstring(static_cast<std::size_t>(b.level - 1) * 3, L' ')
                              + files::widen(md::plainText(b.spans)));
            app.headingLines.push_back(b.line);
        }
        SendMessageW(app.outline, WM_SETREDRAW, FALSE, 0);
        SendMessageW(app.outline, LB_RESETCONTENT, 0, 0);
        for (const std::wstring& entry : entries)
            SendMessageW(app.outline, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.c_str()));
        SendMessageW(app.outline, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(app.outline, nullptr, TRUE);
    }

    // Offset just past the blank line before the cursor.
    std::size_t paragraphStart()
    {
        CHARRANGE s{};
        SendMessageW(app.edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&s));
        const std::wstring all = editor::text(app.edit);
        const std::size_t cursor = std::min(static_cast<std::size_t>(std::max<LONG>(s.cpMin, 0)), all.size());
        const std::size_t blank = cursor == 0 ? std::wstring::npos : all.rfind(L"\r\r", cursor - 1);
        return blank == std::wstring::npos ? 0 : blank + 2;
    }

    void highlight()
    {
        if (app.focus) app.focusStart = paragraphStart();
        editor::highlight(app.edit, theme(), app.points, app.focus);
    }

    void refresh()
    {
        KillTimer(app.window, kRefreshTimer);
        app.blocks = md::parse(files::narrow(editor::text(app.edit)));
        highlight();
        updatePreview();
        updateOutline();
        updateStatus();
    }

    void layout()
    {
        RECT r{};
        GetClientRect(app.window, &r);
        const int statusHeight = app.fullScreen ? 0 : scaled(24);
        const int height = std::max(0, static_cast<int>(r.bottom) - statusHeight);
        const int outlineWidth = app.showOutline ? std::min(scaled(220), static_cast<int>(r.right) / 4) : 0;
        const int rest = static_cast<int>(r.right) - outlineWidth;
        const int previewWidth = app.showPreview ? rest * 45 / 100 : 0;

        ShowWindow(app.outline, app.showOutline ? SW_SHOW : SW_HIDE);
        ShowWindow(app.preview, app.showPreview ? SW_SHOW : SW_HIDE);
        ShowWindow(app.status, app.fullScreen ? SW_HIDE : SW_SHOW);
        MoveWindow(app.outline, 0, 0, outlineWidth, height, TRUE);
        MoveWindow(app.edit, outlineWidth, 0, rest - previewWidth, height, TRUE);
        MoveWindow(app.preview, outlineWidth + rest - previewWidth, 0, previewWidth, height, TRUE);
        MoveWindow(app.status, 0, height, r.right, statusHeight, TRUE);
        editor::layout(app.edit);

        RECT p{};
        GetClientRect(app.preview, &p);
        InflateRect(&p, -scaled(20), -scaled(16));
        SendMessageW(app.preview, EM_SETRECT, 0, reinterpret_cast<LPARAM>(&p));
        updatePreview();  // table widths follow the pane
    }

    void applyTheme()
    {
        const BOOL dark = app.dark;
        DwmSetWindowAttribute(app.window, 20 /* immersive dark title bar */, &dark, sizeof(dark));
        darkmode::apply(app.window, app.dark);
        for (HWND control : { app.edit, app.preview, app.outline }) darkmode::applyScrollBars(control, app.dark);
        if (app.panelBrush) DeleteObject(app.panelBrush);
        app.panelBrush = CreateSolidBrush(theme().panel);
        refresh();
        InvalidateRect(app.window, nullptr, TRUE);
        InvalidateRect(app.outline, nullptr, TRUE);
        InvalidateRect(app.status, nullptr, TRUE);
    }

    void updateMenu()
    {
        const HMENU menu = GetMenu(app.window);
        if (!menu) return;
        auto check = [menu](UINT id, bool on) { CheckMenuItem(menu, id, on ? MF_CHECKED : MF_UNCHECKED); };
        check(ID_VIEW_OUTLINE, app.showOutline);
        check(ID_VIEW_PREVIEW, app.showPreview);
        check(ID_VIEW_FOCUS, app.focus);
        check(ID_VIEW_DARK, app.dark);
        check(ID_VIEW_FULLSCREEN, app.fullScreen);
    }

    void toggleFullScreen()
    {
        static HMENU menu = nullptr;
        const LONG_PTR style = GetWindowLongPtrW(app.window, GWL_STYLE);
        app.fullScreen = !app.fullScreen;
        if (app.fullScreen)
        {
            MONITORINFO info{ sizeof(info), {}, {}, 0 };
            GetWindowPlacement(app.window, &app.placement);
            GetMonitorInfoW(MonitorFromWindow(app.window, MONITOR_DEFAULTTOPRIMARY), &info);
            menu = GetMenu(app.window);
            SetMenu(app.window, nullptr);
            SetWindowLongPtrW(app.window, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            const RECT& m = info.rcMonitor;
            SetWindowPos(app.window, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
        }
        else
        {
            SetWindowLongPtrW(app.window, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
            SetMenu(app.window, menu);
            SetWindowPlacement(app.window, &app.placement);
            SetWindowPos(app.window, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        }
        layout();
        updateMenu();
    }

    // ---- documents ------------------------------------------------------

    void showError(const std::wstring& message)
    {
        MessageBoxW(app.window, message.c_str(), L"WinMD", MB_OK | MB_ICONERROR);
    }

    bool chooseFile(bool save, const wchar_t* filter, const wchar_t* extension, std::wstring& path)
    {
        wchar_t buffer[MAX_PATH] = L"";
        if (path.size() < MAX_PATH) wcscpy(buffer, path.c_str());
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = app.window;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = buffer;
        dialog.nMaxFile = MAX_PATH;
        dialog.lpstrDefExt = extension;
        dialog.Flags = OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if (!(save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))) return false;
        path = buffer;
        return true;
    }

    const wchar_t* const kMarkdownFilter =
        L"Markdown (*.md;*.markdown;*.txt)\0*.md;*.markdown;*.txt\0All files (*.*)\0*.*\0";

    bool save(bool askName)
    {
        std::wstring path = app.path;
        if ((askName || path.empty()) && !chooseFile(true, kMarkdownFilter, L"md", path)) return false;

        const std::string source = files::narrow(editor::text(app.edit));
        std::string out;
        for (char c : source)
        {
            if (c == '\r') out += app.crlf ? "\r\n" : "\n";
            else out += c;
        }
        std::wstring error;
        if (!files::write(path, out, error)) { showError(error); return false; }
        app.path = path;
        app.dirty = false;
        updateTitle();
        return true;
    }

    // True when it is safe to replace the current document.
    bool confirmDiscard()
    {
        if (!app.dirty) return true;
        const std::wstring question = L"Save changes to " + fileName() + L"?";
        switch (MessageBoxW(app.window, question.c_str(), L"WinMD", MB_YESNOCANCEL | MB_ICONQUESTION))
        {
        case IDYES: return save(false);
        case IDNO: return true;
        default: return false;
        }
    }

    void load(const std::wstring& text, const std::wstring& path)
    {
        SendMessageW(app.edit, EM_SETEVENTMASK, 0, 0);
        editor::setText(app.edit, text);
        SendMessageW(app.edit, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
        app.path = path;
        app.dirty = false;
        refresh();
        updateTitle();
    }

    void openPath(const std::wstring& path)
    {
        std::wstring text, error;
        bool crlf = true;
        if (!files::read(path, text, crlf, error)) { showError(error); return; }
        app.crlf = crlf || text.find(L'\n') == std::wstring::npos;
        load(text, path);
    }

    void exportHtml()
    {
        std::wstring path = app.path;
        const std::size_t dot = path.find_last_of(L'.');
        if (dot != std::wstring::npos && path.find_first_of(L"\\/", dot) == std::wstring::npos) path.erase(dot);
        if (!path.empty()) path += L".html";
        if (!chooseFile(true, L"HTML (*.html)\0*.html\0", L"html", path)) return;

        const auto blocks = md::parse(files::narrow(editor::text(app.edit)));
        std::wstring error;
        if (!files::write(path, md::toHtml(blocks, files::narrow(fileName())), error)) showError(error);
    }

    void printDocument()
    {
        const auto blocks = md::parse(files::narrow(editor::text(app.edit)));
        if (blocks.empty()) { showError(L"There is nothing to print."); return; }
        std::wstring error;
        if (!printing::print(app.window, blocks, fileName(), error) && !error.empty()) showError(error);
    }

    // ---- find and replace -----------------------------------------------

    void showFind(bool replace)
    {
        if (app.findDialog) DestroyWindow(app.findDialog);
        app.find = {};
        app.find.lStructSize = sizeof(app.find);
        app.find.hwndOwner = app.window;
        app.find.lpstrFindWhat = app.findWhat;
        app.find.wFindWhatLen = 256;
        app.find.lpstrReplaceWith = app.replaceWith;
        app.find.wReplaceWithLen = 256;
        app.find.Flags = FR_DOWN;
        app.findDialog = replace ? ReplaceTextW(&app.find) : FindTextW(&app.find);
    }

    bool findNext()
    {
        const DWORD f = app.find.Flags;
        const bool found = editor::find(app.edit, app.findWhat, (f & FR_DOWN) != 0,
                                        (f & FR_MATCHCASE) != 0, (f & FR_WHOLEWORD) != 0);
        if (!found) MessageBeep(MB_ICONINFORMATION);
        return found;
    }

    bool selectionMatches()
    {
        CHARRANGE s{};
        SendMessageW(app.edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&s));
        const std::wstring all = editor::text(app.edit);
        if (s.cpMax < 0 || static_cast<std::size_t>(s.cpMax) > all.size()) return false;
        const std::wstring selected = all.substr(static_cast<std::size_t>(s.cpMin),
                                                 static_cast<std::size_t>(s.cpMax - s.cpMin));
        return (app.find.Flags & FR_MATCHCASE) ? selected == app.findWhat
                                               : lstrcmpiW(selected.c_str(), app.findWhat) == 0;
    }

    void replaceSelection()
    {
        SendMessageW(app.edit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(app.replaceWith));
    }

    void onFindMessage(const FINDREPLACEW& message)
    {
        if (message.Flags & FR_DIALOGTERM) { app.findDialog = nullptr; return; }
        app.find.Flags = message.Flags;
        if (message.Flags & FR_FINDNEXT) findNext();
        else if (message.Flags & FR_REPLACE)
        {
            if (selectionMatches()) replaceSelection();
            findNext();
        }
        else if (message.Flags & FR_REPLACEALL)
        {
            CHARRANGE start{ 0, 0 };
            SendMessageW(app.edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&start));
            const std::size_t length = wcslen(app.findWhat);
            LONG previous = -1;
            while (length && editor::find(app.edit, app.findWhat, true, (message.Flags & FR_MATCHCASE) != 0,
                                          (message.Flags & FR_WHOLEWORD) != 0))
            {
                CHARRANGE s{};
                SendMessageW(app.edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&s));
                if (s.cpMin <= previous) break;  // the search wrapped round
                replaceSelection();
                previous = s.cpMin + static_cast<LONG>(wcslen(app.replaceWith)) - 1;
            }
        }
    }

    // ---- window ---------------------------------------------------------

    void onCommand(int id)
    {
        switch (id)
        {
        case ID_FILE_NEW:
            if (confirmDiscard()) { app.crlf = true; load(L"", L""); }
            break;
        case ID_FILE_OPEN:
        {
            std::wstring path;
            if (confirmDiscard() && chooseFile(false, kMarkdownFilter, L"md", path)) openPath(path);
            break;
        }
        case ID_FILE_SAVE: save(false); break;
        case ID_FILE_SAVE_AS: save(true); break;
        case ID_FILE_EXPORT: exportHtml(); break;
        case ID_FILE_PRINT: printDocument(); break;
        case ID_FILE_EXIT: SendMessageW(app.window, WM_CLOSE, 0, 0); break;
        case ID_EDIT_UNDO: SendMessageW(app.edit, EM_UNDO, 0, 0); break;
        case ID_EDIT_REDO: SendMessageW(app.edit, EM_REDO, 0, 0); break;
        case ID_EDIT_CUT: SendMessageW(app.edit, WM_CUT, 0, 0); break;
        case ID_EDIT_COPY: SendMessageW(GetFocus() == app.preview ? app.preview : app.edit, WM_COPY, 0, 0); break;
        case ID_EDIT_PASTE: SendMessageW(app.edit, WM_PASTE, 0, 0); break;
        case ID_EDIT_SELECT_ALL: SendMessageW(app.edit, EM_SETSEL, 0, -1); break;
        case ID_EDIT_FIND: showFind(false); break;
        case ID_EDIT_REPLACE: showFind(true); break;
        case ID_EDIT_FIND_NEXT:
            if (app.findWhat[0]) findNext();
            else showFind(false);
            break;
        case ID_FORMAT_BOLD: editor::wrapSelection(app.edit, L"**"); break;
        case ID_FORMAT_ITALIC: editor::wrapSelection(app.edit, L"*"); break;
        case ID_FORMAT_CODE: editor::wrapSelection(app.edit, L"`"); break;
        case ID_VIEW_OUTLINE: app.showOutline = !app.showOutline; layout(); break;
        case ID_VIEW_PREVIEW: app.showPreview = !app.showPreview; layout(); break;
        case ID_VIEW_FOCUS: app.focus = !app.focus; highlight(); break;
        case ID_VIEW_DARK: app.dark = !app.dark; applyTheme(); break;
        case ID_VIEW_FULLSCREEN: toggleFullScreen(); break;
        case ID_VIEW_LARGER: app.points = std::min(app.points + 1, 32); highlight(); break;
        case ID_VIEW_SMALLER: app.points = std::max(app.points - 1, 8); highlight(); break;
        }
        updateMenu();
    }

    void createControls(HWND window)
    {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        app.window = window;
        app.edit = editor::create(window, ID_EDITOR);
        app.preview = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
            WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_PREVIEW)), instance, nullptr);
        app.outline = CreateWindowExW(0, L"LISTBOX", L"",
            WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_OUTLINE)), instance, nullptr);
        app.status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_CENTERIMAGE, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_STATUS)), instance, nullptr);

        app.uiFont = CreateFontW(-scaled(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH, L"Segoe UI");
        SendMessageW(app.outline, WM_SETFONT, reinterpret_cast<WPARAM>(app.uiFont), TRUE);
        SendMessageW(app.status, WM_SETFONT, reinterpret_cast<WPARAM>(app.uiFont), TRUE);
        DragAcceptFiles(window, TRUE);
        DragAcceptFiles(app.edit, TRUE);
    }

    UINT findMessageId = 0;

    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == findMessageId)
        {
            onFindMessage(*reinterpret_cast<const FINDREPLACEW*>(lParam));
            return 0;
        }
        LRESULT result = 0;
        if (app.dark && darkmode::menuMessage(window, message, wParam, lParam, theme(), result)) return result;
        switch (message)
        {
        case WM_CREATE:
            createControls(window);
            return app.edit ? 0 : -1;
        case WM_SIZE:
            if (app.edit) layout();
            return 0;
        case WM_SETFOCUS:
            SetFocus(app.edit);
            return 0;
        case WM_TIMER:
            if (wParam == kRefreshTimer) refresh();
            return 0;
        case WM_COMMAND:
            if (reinterpret_cast<HWND>(lParam) == app.edit && HIWORD(wParam) == EN_CHANGE)
            {
                if (!app.dirty) { app.dirty = true; updateTitle(); }
                SetTimer(window, kRefreshTimer, 250, nullptr);
            }
            else if (LOWORD(wParam) == ID_OUTLINE && HIWORD(wParam) == LBN_SELCHANGE)
            {
                const LRESULT i = SendMessageW(app.outline, LB_GETCURSEL, 0, 0);
                if (i >= 0 && static_cast<std::size_t>(i) < app.headingLines.size())
                    editor::goToLine(app.edit, app.headingLines[static_cast<std::size_t>(i)]);
            }
            else if (lParam == 0 || HIWORD(wParam) == 0)
            {
                onCommand(LOWORD(wParam));
            }
            return 0;
        case WM_NOTIFY:
        {
            const NMHDR* header = reinterpret_cast<const NMHDR*>(lParam);
            if (header->hwndFrom == app.edit && header->code == EN_SELCHANGE)
            {
                // Re-light only on moving to another paragraph, and never mid-selection:
                // resetting the selection would disturb Shift and arrow key movement.
                const CHARRANGE& s = reinterpret_cast<const SELCHANGE*>(lParam)->chrg;
                if (app.focus && s.cpMin == s.cpMax && paragraphStart() != app.focusStart) highlight();
                updateStatus();
            }
            return 0;
        }
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORSTATIC:
        {
            const HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, message == WM_CTLCOLORSTATIC ? theme().muted : theme().text);
            SetBkColor(dc, theme().panel);
            return reinterpret_cast<LRESULT>(app.panelBrush);
        }
        case WM_DROPFILES:
        {
            const HDROP drop = reinterpret_cast<HDROP>(wParam);
            wchar_t path[MAX_PATH] = L"";
            const bool got = DragQueryFileW(drop, 0, path, MAX_PATH) > 0;
            DragFinish(drop);
            if (got && confirmDiscard()) openPath(path);
            return 0;
        }
        case WM_CLOSE:
            if (confirmDiscard()) DestroyWindow(window);
            return 0;
        case WM_QUERYENDSESSION:
            return confirmDiscard();
        case WM_DESTROY:
            DeleteObject(app.uiFont);
            DeleteObject(app.panelBrush);
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!LoadLibraryW(L"Msftedit.dll")) return 1;
    findMessageId = RegisterWindowMessageW(FINDMSGSTRINGW);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    windowClass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    windowClass.lpszMenuName = MAKEINTRESOURCEW(IDR_MENU);
    windowClass.lpszClassName = L"WinMDWindow";
    RegisterClassExW(&windowClass);

    const HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"WinMD", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    SetWindowPos(window, nullptr, 0, 0, scaled(1200), scaled(760), SWP_NOMOVE | SWP_NOZORDER);

    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    applyTheme();
    load(L"", L"");
    if (arguments && count > 1) openPath(arguments[1]);
    LocalFree(arguments);
    updateMenu();
    ShowWindow(window, show);
    SetFocus(app.edit);

    const HACCEL accelerators = LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_ACCEL));
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        if (app.findDialog && IsDialogMessageW(app.findDialog, &message)) continue;
        if (TranslateAcceleratorW(window, accelerators, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
