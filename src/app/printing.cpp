#include "printing.hpp"

#include <commdlg.h>
#include <richedit.h>

#include <algorithm>
#include <climits>

namespace printing
{
namespace
{
    constexpr LONG kMargin = 1440;  // one inch, in twips

    // Page geometry in twips, measured from the corner of the printable area as RichEdit expects.
    struct Page
    {
        RECT sheet, body;
    };

    Page measurePage(HDC dc)
    {
        const int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
        auto x = [&](int index) { return static_cast<LONG>(MulDiv(GetDeviceCaps(dc, index), 1440, dpiX)); };
        auto y = [&](int index) { return static_cast<LONG>(MulDiv(GetDeviceCaps(dc, index), 1440, dpiY)); };
        const LONG left = x(PHYSICALOFFSETX), top = y(PHYSICALOFFSETY);
        const LONG width = x(PHYSICALWIDTH), height = y(PHYSICALHEIGHT);
        // Small paper gets narrower margins, so that there is always room for text.
        const LONG marginX = std::min(kMargin, width / 8), marginY = std::min(kMargin, height / 8);

        Page page{};
        page.sheet = { -left, -top, width - left, height - top };
        page.body = { marginX - left, marginY - top, width - marginX - left, height - marginY - top };
        return page;
    }

    // Lays out one page from character `from`, drawing it if asked. Returns where the next page starts.
    LONG formatPage(HWND view, HDC dc, const Page& page, LONG from, bool draw)
    {
        FORMATRANGE range{};
        range.hdc = range.hdcTarget = dc;
        range.rc = page.body;
        range.rcPage = page.sheet;
        range.chrg = { from, -1 };
        return static_cast<LONG>(SendMessageW(view, EM_FORMATRANGE, draw, reinterpret_cast<LPARAM>(&range)));
    }

    // Character offsets at which each page starts.
    std::vector<LONG> paginate(HWND view, HDC dc, const Page& page)
    {
        GETTEXTLENGTHEX query{ GTL_NUMCHARS | GTL_PRECISE, 1200 };
        const LONG length = static_cast<LONG>(SendMessageW(view, EM_GETTEXTLENGTHEX,
                                                           reinterpret_cast<WPARAM>(&query), 0));
        std::vector<LONG> starts;
        for (LONG at = 0; at < length;)
        {
            starts.push_back(at);
            const LONG next = formatPage(view, dc, page, at, false);
            if (next <= at) break;
            at = next;
        }
        SendMessageW(view, EM_FORMATRANGE, FALSE, 0);  // drop the cached layout
        return starts;
    }

    void drawPageNumber(HDC dc, const Page& page, std::size_t number, std::size_t total)
    {
        const int dpiX = GetDeviceCaps(dc, LOGPIXELSX), dpiY = GetDeviceCaps(dc, LOGPIXELSY);
        const std::wstring label = std::to_wstring(number) + L" / " + std::to_wstring(total);
        const int saved = SaveDC(dc);
        const HFONT font = CreateFontW(-MulDiv(9, dpiY, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       DEFAULT_QUALITY, DEFAULT_PITCH, L"Georgia");
        SelectObject(dc, font);
        SetTextAlign(dc, TA_CENTER | TA_TOP);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(100, 100, 100));
        // Centred, a third of the way into the bottom margin.
        const LONG y = page.body.bottom + (page.sheet.bottom - page.body.bottom) / 3;
        TextOutW(dc, MulDiv((page.body.left + page.body.right) / 2, dpiX, 1440), MulDiv(y, dpiY, 1440),
                 label.c_str(), static_cast<int>(label.size()));
        RestoreDC(dc, saved);
        DeleteObject(font);
    }
}

bool printPages(HDC dc, const std::vector<md::Block>& blocks, const std::wstring& title,
                int first, int last, const wchar_t* output, std::wstring& error)
{
    const HWND view = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_POPUP | ES_MULTILINE | ES_READONLY,
                                      0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!view) { error = L"The document could not be prepared for printing."; return false; }

    const Page page = measurePage(dc);
    const std::string rtf = md::toRtf(blocks, { 0x000000, 0xFFFFFF, 0x555555, 0x1864AB, 0xEEEEEE },
                                      static_cast<int>(page.body.right - page.body.left));
    SendMessageW(view, EM_EXLIMITTEXT, 0, INT_MAX);
    SETTEXTEX set{ ST_DEFAULT, CP_ACP };  // text starting "{\rtf" is read as RTF
    SendMessageW(view, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&set), reinterpret_cast<LPARAM>(rtf.c_str()));

    const std::vector<LONG> starts = paginate(view, dc, page);
    const std::size_t from = static_cast<std::size_t>(std::max(first, 1));
    const std::size_t to = std::min(static_cast<std::size_t>(std::max(last, 0)), starts.size());
    bool ok = false;
    if (from > to) error = L"There are no pages to print in that range.";
    else
    {
        DOCINFOW info{};
        info.cbSize = sizeof(info);
        info.lpszDocName = title.c_str();
        info.lpszOutput = output;
        if (StartDocW(dc, &info) <= 0)
        {
            // Dismissing a "save as PDF" prompt is a cancel, not a failure.
            if (GetLastError() != ERROR_CANCELLED) error = L"The printer could not be started.";
        }
        else
        {
            ok = true;
            for (std::size_t n = from; ok && n <= to; ++n)
            {
                ok = StartPage(dc) > 0;
                if (!ok) break;
                formatPage(view, dc, page, starts[n - 1], true);
                drawPageNumber(dc, page, n, starts.size());
                ok = EndPage(dc) > 0;
            }
            if (ok) ok = EndDoc(dc) > 0;
            else AbortDoc(dc);
            if (!ok) error = L"Printing did not finish.";
        }
    }
    SendMessageW(view, EM_FORMATRANGE, FALSE, 0);
    DestroyWindow(view);
    return ok;
}

bool print(HWND owner, const std::vector<md::Block>& blocks, const std::wstring& title, std::wstring& error)
{
    PRINTDLGW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.Flags = PD_RETURNDC | PD_ALLPAGES | PD_NOSELECTION | PD_USEDEVMODECOPIESANDCOLLATE;
    dialog.nMinPage = dialog.nFromPage = dialog.nToPage = 1;
    dialog.nMaxPage = 9999;
    dialog.nCopies = 1;

    const bool chosen = PrintDlgW(&dialog) != FALSE;
    if (!chosen && CommDlgExtendedError() != 0) error = L"No printer is available.";
    if (dialog.hDevMode) GlobalFree(dialog.hDevMode);
    if (dialog.hDevNames) GlobalFree(dialog.hDevNames);
    if (!chosen) return false;
    if (!dialog.hDC) { error = L"The printer could not be opened."; return false; }

    const bool range = (dialog.Flags & PD_PAGENUMS) != 0;
    const HCURSOR previous = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const bool ok = printPages(dialog.hDC, blocks, title, range ? dialog.nFromPage : 1,
                               range ? dialog.nToPage : INT_MAX, nullptr, error);
    SetCursor(previous);
    DeleteDC(dialog.hDC);
    return ok;
}
}
