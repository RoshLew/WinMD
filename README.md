# WinMD

A distraction-free Markdown editor for Windows, written in C++17 with the Win32 API. No third-party libraries.

Download file and run > [https://github.com/RoshLew/WinMD/blob/main/winmd.exe](https://github.com/RoshLew/WinMD/releases/download/Markdown/winmd.exe)

## Build

With Cygwin (packages `mingw64-x86_64-gcc-g++` and `mingw64-x86_64-binutils`), from a Cygwin terminal:

    ./build.sh            # build/winmd.exe
    ./build.sh test       # parser and statistics tests
    ./build.sh run

Or with MSYS2: needs UCRT64 `g++` and `mingw32-make`, with `ucrt64\bin` on `PATH`.

    mingw32-make          # build\winmd.exe
    mingw32-make test     # parser and statistics tests
    mingw32-make run

The executable is statically linked, so it can be copied and run on its own.
Open a file with `build\winmd.exe sample.md`, or drag it onto the window.

## Features

- Markdown highlighting and a live formatted preview
- Outline of headings; click to jump
- Focus mode, full screen, light and dark themes, adjustable text size
- Word, character and reading-time counts
- Find and replace, bold/italic/code shortcuts, HTML export
- Printing of the formatted document, with page numbers
- UTF-8 files; line endings preserved; saves do not overwrite until complete

| Key | Action |
|-----|--------|
| F8 | Focus mode |
| F9 | Outline |
| F10 | Preview |
| F11 | Full screen |
| Ctrl+D | Dark theme |
| Ctrl+E | Export HTML |
| Ctrl+P | Print |

## Layout

    src/core   Markdown parser, HTML/RTF renderers, statistics (portable)
    src/app    Windows interface
    res        menu, keyboard shortcuts and icon (make_icon.py redraws it)
    tests      core tests

## Limitations

- The Markdown support is a practical subset, not full CommonMark: no reference links,
  autolinks, raw HTML or multi-paragraph list items.
- The preview shows images as their alt text, and does not follow links or the editor's scroll position.
- Highlighting re-runs over the whole document, so very large files will feel slow.
