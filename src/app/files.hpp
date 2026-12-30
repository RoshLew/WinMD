// UTF-8 file reading and safe writing, and string conversion.
#pragma once

#include <string>

namespace files
{
    std::wstring widen(const std::string& utf8);
    std::string narrow(const std::wstring& wide);

    // Reads a UTF-8 file. A BOM is removed; `crlf` reports the line endings found.
    // Fails on files that are not valid UTF-8, so they are never rewritten damaged.
    bool read(const std::wstring& path, std::wstring& text, bool& crlf, std::wstring& error);

    // Writes to a temporary file first, so a failed save leaves the old file intact.
    bool write(const std::wstring& path, const std::string& utf8, std::wstring& error);
}
