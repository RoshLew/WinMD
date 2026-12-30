// Prints the formatted document, always in dark-on-white colours.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "../core/markdown.hpp"

namespace printing
{
    // Asks for a printer and prints. Returns false with an empty `error` if the user cancelled.
    bool print(HWND owner, const std::vector<md::Block>& blocks, const std::wstring& title, std::wstring& error);

    // Prints pages `first` to `last`, counted from 1, on a printer device context.
    // `output` is a file to print to, or null for the printer's own destination.
    bool printPages(HDC dc, const std::vector<md::Block>& blocks, const std::wstring& title,
                    int first, int last, const wchar_t* output, std::wstring& error);
}
