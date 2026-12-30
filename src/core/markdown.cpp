#include "markdown.hpp"

#include <algorithm>
#include <cctype>

namespace md
{
namespace
{
    bool isSpace(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
    bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
    bool isAlnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }
    bool isPunct(char c) { return std::ispunct(static_cast<unsigned char>(c)) != 0; }

    std::string trim(const std::string& s)
    {
        std::size_t a = 0, b = s.size();
        while (a < b && isSpace(s[a])) ++a;
        while (b > a && isSpace(s[b - 1])) --b;
        return s.substr(a, b - a);
    }

    // ---- inline ---------------------------------------------------------

    void flush(Spans& out, std::string& pending, const Span& style)
    {
        if (pending.empty()) return;
        Span s = style;
        s.text = pending;
        out.push_back(s);
        pending.clear();
    }

    // Finds a closing delimiter run that follows a non-space character.
    std::size_t findCloser(const std::string& s, std::size_t from, const std::string& delim)
    {
        for (std::size_t i = from; i + delim.size() <= s.size(); ++i)
        {
            if (s[i] == '\\') { ++i; continue; }
            if (s[i] == '`')  // delimiters inside code do not count
            {
                const std::size_t end = s.find('`', i + 1);
                if (end != std::string::npos) { i = end; continue; }
            }
            if (s.compare(i, delim.size(), delim) != 0) continue;
            std::size_t run = i;
            while (run < s.size() && s[run] == delim[0]) ++run;
            // A '**' run inside single emphasis belongs to nested bold: step over it whole.
            if (delim.size() == 1 && run - i == 2 && (i == 0 || s[i - 1] != delim[0])) { ++i; continue; }
            // In '***' the bold closer is the last two, leaving one to close nested italic.
            if (delim.size() == 2 && run - i == 3) continue;
            if (i == from || isSpace(s[i - 1])) continue;
            const std::size_t after = i + delim.size();
            // A single '*' must not match half of a '**'.
            if (delim.size() == 1 && after < s.size() && s[after] == delim[0]) { ++i; continue; }
            // Underscores inside a word are literal.
            if (delim[0] == '_' && after < s.size() && isAlnum(s[after])) continue;
            return i;
        }
        return std::string::npos;
    }

    void parseInto(const std::string& s, Span style, Spans& out, int depth)
    {
        std::string pending;
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            const char c = s[i];
            if (c == '\\' && i + 1 < s.size() && isPunct(s[i + 1]))
            {
                pending += s[++i];
                continue;
            }
            if (c == '`')
            {
                const std::size_t end = s.find('`', i + 1);
                if (end != std::string::npos)
                {
                    flush(out, pending, style);
                    Span code = style;
                    code.code = true;
                    code.text = s.substr(i + 1, end - i - 1);
                    out.push_back(code);
                    i = end;
                    continue;
                }
            }
            const bool image = c == '!' && i + 1 < s.size() && s[i + 1] == '[';
            if (c == '[' || image)
            {
                const std::size_t open = image ? i + 1 : i;
                const std::size_t mid = s.find("](", open + 1);
                // The URL may hold balanced parentheses, as Wikipedia addresses do.
                std::size_t end = std::string::npos;
                for (std::size_t j = mid == std::string::npos ? s.size() : mid + 2, nest = 0; j < s.size(); ++j)
                {
                    if (s[j] == '(') ++nest;
                    else if (s[j] == ')')
                    {
                        if (nest == 0) { end = j; break; }
                        --nest;
                    }
                }
                if (end != std::string::npos)
                {
                    flush(out, pending, style);
                    Span link = style;
                    link.link = s.substr(mid + 2, end - mid - 2);
                    const std::string label = s.substr(open + 1, mid - open - 1);
                    if (image || depth > 8)
                    {
                        link.image = image;
                        link.text = label;
                        out.push_back(link);
                    }
                    else
                    {
                        parseInto(label, link, out, depth + 1);
                    }
                    i = end;
                    continue;
                }
            }
            if ((c == '*' || c == '_' || c == '~') && depth <= 8)
            {
                const bool doubled = i + 1 < s.size() && s[i + 1] == c;
                const std::string delim(doubled ? 2 : 1, c);
                const std::size_t start = i + delim.size();
                const bool intraword = c == '_' && i > 0 && isAlnum(s[i - 1]);
                const bool usable = (c != '~' || doubled) && !intraword
                    && start < s.size() && !isSpace(s[start]);
                const std::size_t end = usable ? findCloser(s, start, delim) : std::string::npos;
                if (end != std::string::npos)
                {
                    flush(out, pending, style);
                    Span inner = style;
                    if (c == '~') inner.strike = true;
                    else if (doubled) inner.bold = true;
                    else inner.italic = true;
                    parseInto(s.substr(start, end - start), inner, out, depth + 1);
                    i = end + delim.size() - 1;
                    continue;
                }
                pending += delim;
                i = start - 1;
                continue;
            }
            pending += c;
        }
        flush(out, pending, style);
    }

    // ---- blocks ---------------------------------------------------------

    std::vector<std::string> splitLines(const std::string& source)
    {
        std::vector<std::string> lines;
        std::string line;
        for (std::size_t i = 0; i < source.size(); ++i)
        {
            const char c = source[i];
            if (c == '\r' || c == '\n')
            {
                lines.push_back(line);
                line.clear();
                if (c == '\r' && i + 1 < source.size() && source[i + 1] == '\n') ++i;
            }
            else if (c == '\t') line += "    ";
            else line += c;
        }
        lines.push_back(line);
        return lines;
    }

    bool isRule(const std::string& t)
    {
        if (t.empty() || (t[0] != '-' && t[0] != '*' && t[0] != '_')) return false;
        int count = 0;
        for (char c : t)
        {
            if (c == t[0]) ++count;
            else if (c != ' ') return false;
        }
        return count >= 3;
    }

    int headingLevel(const std::string& t)
    {
        std::size_t n = 0;
        while (n < t.size() && t[n] == '#') ++n;
        if (n == 0 || n > 6 || (n < t.size() && t[n] != ' ')) return 0;
        return static_cast<int>(n);
    }

    bool listMarker(const std::string& t, bool& ordered, int& number, std::size_t& length)
    {
        if (t.size() >= 2 && (t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ')
        {
            ordered = false;
            length = 2;
            return true;
        }
        std::size_t n = 0;
        while (n < t.size() && n < 9 && isDigit(t[n])) ++n;
        if (n > 0 && n + 1 < t.size() && (t[n] == '.' || t[n] == ')') && t[n + 1] == ' ')
        {
            ordered = true;
            number = std::stoi(t.substr(0, n));
            length = n + 2;
            return true;
        }
        return false;
    }

    std::vector<std::string> tableCells(const std::string& line)
    {
        std::string t = trim(line);
        if (!t.empty() && t.front() == '|') t.erase(0, 1);
        if (!t.empty() && t.back() == '|') t.pop_back();
        std::vector<std::string> cells;
        std::string cell;
        for (std::size_t i = 0; i < t.size(); ++i)
        {
            if (t[i] == '\\' && i + 1 < t.size() && t[i + 1] == '|') { cell += '|'; ++i; }
            else if (t[i] == '|') { cells.push_back(trim(cell)); cell.clear(); }
            else cell += t[i];
        }
        cells.push_back(trim(cell));
        return cells;
    }

    bool isTableDivider(const std::string& line)
    {
        const std::string t = trim(line);
        if (t.find('|') == std::string::npos || t.find('-') == std::string::npos) return false;
        return t.find_first_not_of("|-: ") == std::string::npos;
    }

    // Removes leading '>' markers and returns how many there were.
    int stripQuote(std::string& line)
    {
        int depth = 0;
        std::size_t i = 0;
        for (;;)
        {
            std::size_t j = i;
            while (j < line.size() && j - i < 3 && line[j] == ' ') ++j;
            if (j >= line.size() || line[j] != '>') break;
            i = j + 1;
            if (i < line.size() && line[i] == ' ') ++i;
            ++depth;
        }
        line.erase(0, i);
        return depth;
    }

    // A table starts where the next line, at the same quote depth, is a divider.
    bool tableFollows(const std::vector<std::string>& lines, std::size_t i, int quote)
    {
        if (i + 1 >= lines.size()) return false;
        std::string next = lines[i + 1];
        return stripQuote(next) == quote && isTableDivider(next);
    }

    // ---- output helpers -------------------------------------------------

    std::string escapeHtml(const std::string& s)
    {
        std::string out;
        for (char c : s)
        {
            if (c == '&') out += "&amp;";
            else if (c == '<') out += "&lt;";
            else if (c == '>') out += "&gt;";
            else if (c == '"') out += "&quot;";
            else out += c;
        }
        return out;
    }

    // Exported pages must not carry script URLs.
    std::string safeUrl(const std::string& url)
    {
        std::string scheme;
        for (char c : url)
        {
            if (c == ':')
            {
                const bool ok = scheme == "http" || scheme == "https" || scheme == "mailto"
                    || scheme.size() == 1;  // a drive letter
                return ok ? url : "#";
            }
            if (c == '/' || c == '?' || c == '#') break;
            if (static_cast<unsigned char>(c) > ' ')
                scheme += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return url;
    }

    std::string htmlSpans(const Spans& spans)
    {
        std::string out;
        for (const Span& s : spans)
        {
            if (s.image)
            {
                out += "<img src=\"" + escapeHtml(safeUrl(s.link)) + "\" alt=\"" + escapeHtml(s.text) + "\">";
                continue;
            }
            std::string t = escapeHtml(s.text);
            if (s.code) t = "<code>" + t + "</code>";
            if (s.strike) t = "<del>" + t + "</del>";
            if (s.italic) t = "<em>" + t + "</em>";
            if (s.bold) t = "<strong>" + t + "</strong>";
            if (!s.link.empty()) t = "<a href=\"" + escapeHtml(safeUrl(s.link)) + "\">" + t + "</a>";
            out += t;
        }
        return out;
    }

    std::string rtfText(const std::string& s)
    {
        std::string out;
        for (std::size_t i = 0; i < s.size();)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            unsigned cp = c;
            int extra = 0;
            if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
            else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
            else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
            ++i;
            for (; extra > 0 && i < s.size(); --extra, ++i)
                cp = (cp << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);

            auto unit = [&out](unsigned u) {
                const int value = u > 32767 ? static_cast<int>(u) - 65536 : static_cast<int>(u);
                out += "\\u" + std::to_string(value) + "?";
            };
            if (cp == '\\' || cp == '{' || cp == '}') { out += '\\'; out += static_cast<char>(cp); }
            else if (cp == '\n') out += "\\line ";
            else if (cp < 128) out += static_cast<char>(cp);
            else if (cp < 0x10000) unit(cp);
            else
            {
                cp -= 0x10000;
                unit(0xD800 + (cp >> 10));
                unit(0xDC00 + (cp & 0x3FF));
            }
        }
        return out;
    }

    std::string rtfSpans(const Spans& spans)
    {
        std::string out;
        for (const Span& s : spans)
        {
            out += '{';
            if (s.bold) out += "\\b ";
            if (s.italic) out += "\\i ";
            if (s.strike) out += "\\strike ";
            if (s.code) out += "\\f1\\highlight5 ";
            if (!s.link.empty()) out += "\\cf4\\ul ";
            out += rtfText(s.image ? "[image: " + s.text + "]" : s.text);
            out += '}';
        }
        return out;
    }
}

Spans parseInline(const std::string& text)
{
    Spans out;
    parseInto(text, Span{}, out, 0);
    return out;
}

std::string plainText(const Spans& spans)
{
    std::string out;
    for (const Span& s : spans) out += s.text;
    return out;
}

std::vector<Block> parse(const std::string& source)
{
    const std::vector<std::string> lines = splitLines(source);
    std::vector<Block> blocks;

    // Text of the paragraph or list item still being collected.
    Block open;
    std::string openText;
    bool isOpen = false;
    std::vector<std::size_t> listIndents;

    auto close = [&] {
        if (!isOpen) return;
        open.spans = parseInline(openText);
        blocks.push_back(open);
        isOpen = false;
        openText.clear();
    };

    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        std::string line = lines[i];
        const int quote = stripQuote(line);
        const std::string t = trim(line);
        std::size_t indent = line.find_first_not_of(' ');
        if (indent == std::string::npos) indent = 0;

        Block b;
        b.line = i;
        b.quote = quote;

        if (t.empty()) { close(); continue; }

        // Fenced code.
        if (t.compare(0, 3, "```") == 0 || t.compare(0, 3, "~~~") == 0)
        {
            close();
            std::size_t n = 0;
            while (n < t.size() && t[n] == t[0]) ++n;
            const std::string fence = t.substr(0, n);
            b.type = BlockType::Code;
            b.language = trim(t.substr(n));
            bool first = true;
            for (++i; i < lines.size(); ++i)
            {
                std::string inner = lines[i];
                if (quote > 0) stripQuote(inner);
                const std::string it = trim(inner);
                if (it.compare(0, n, fence) == 0 && it.find_first_not_of(fence[0]) == std::string::npos) break;
                if (!first) b.code += '\n';
                b.code += inner.substr(std::min(indent, std::min(inner.find_first_not_of(' '), inner.size())));
                first = false;
            }
            blocks.push_back(b);
            continue;
        }

        if (const int level = headingLevel(t))
        {
            close();
            b.type = BlockType::Heading;
            b.level = level;
            std::string text = trim(t.substr(static_cast<std::size_t>(level)));
            // Optional closing hashes: "## Title ##".
            const std::size_t last = text.find_last_not_of('#');
            if (last == std::string::npos) text.clear();
            else if (last + 1 < text.size() && text[last] == ' ') text = trim(text.substr(0, last));
            b.spans = parseInline(text);
            blocks.push_back(b);
            continue;
        }

        // Setext headings: a paragraph underlined with === or ---.
        if (isOpen && open.type == BlockType::Paragraph && quote == open.quote
            && (t.find_first_not_of('=') == std::string::npos || t.find_first_not_of('-') == std::string::npos))
        {
            open.type = BlockType::Heading;
            open.level = t[0] == '=' ? 1 : 2;
            close();
            continue;
        }

        if (isRule(t))
        {
            close();
            b.type = BlockType::Rule;
            blocks.push_back(b);
            continue;
        }

        if (t.find('|') != std::string::npos && tableFollows(lines, i, quote))
        {
            close();
            b.type = BlockType::Table;
            auto addRow = [&b](const std::string& row, std::size_t columns) {
                std::vector<std::string> cells = tableCells(row);
                if (columns) cells.resize(columns);
                std::vector<Spans> parsed;
                for (const std::string& cell : cells) parsed.push_back(parseInline(cell));
                b.rows.push_back(parsed);
            };
            addRow(line, 0);
            const std::size_t columns = b.rows[0].size();
            for (i += 2; i < lines.size(); ++i)
            {
                std::string row = lines[i];
                if (stripQuote(row) != quote || row.find('|') == std::string::npos) break;
                addRow(row, columns);
            }
            --i;
            blocks.push_back(b);
            continue;
        }

        bool ordered = false;
        int number = 1;
        std::size_t markerLength = 0;
        if (listMarker(t, ordered, number, markerLength))
        {
            close();
            const bool continuing = !blocks.empty() && blocks.back().type == BlockType::ListItem;
            if (!continuing) listIndents.clear();
            while (!listIndents.empty() && indent < listIndents.back()) listIndents.pop_back();
            if (listIndents.empty() || indent > listIndents.back()) listIndents.push_back(indent);

            b.type = BlockType::ListItem;
            b.level = static_cast<int>(listIndents.size()) - 1;
            b.ordered = ordered;
            b.number = number;
            std::string text = t.substr(markerLength);
            if (text.size() >= 3 && text[0] == '[' && text[2] == ']' && (text.size() == 3 || text[3] == ' ')
                && (text[1] == ' ' || text[1] == 'x' || text[1] == 'X'))
            {
                b.task = text[1] == ' ' ? 0 : 1;
                text = text.substr(std::min<std::size_t>(4, text.size()));
            }
            open = b;
            openText = text;
            isOpen = true;
            continue;
        }

        // Continuation of the open paragraph or list item, else a new paragraph.
        if (isOpen && quote == open.quote)
        {
            openText += ' ';
            openText += t;
        }
        else
        {
            close();
            open = b;
            openText = t;
            isOpen = true;
        }
    }
    close();
    return blocks;
}

std::string toHtml(const std::vector<Block>& blocks, const std::string& title)
{
    std::string out =
        "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>"
        + escapeHtml(title) +
        "</title>\n<style>\n"
        "body{max-width:44rem;margin:3rem auto;padding:0 1rem;font:1.05rem/1.6 Georgia,serif;color:#222}\n"
        "pre,code{font-family:Consolas,monospace;background:#f2f2f2;border-radius:3px}\n"
        "pre{padding:.8rem;overflow-x:auto}\n"
        "blockquote{margin-left:0;padding-left:1rem;border-left:3px solid #bbb;color:#555}\n"
        "table{border-collapse:collapse}th,td{border:1px solid #ccc;padding:.3rem .7rem}\n"
        "img{max-width:100%}\n"
        "</style>\n</head>\n<body>\n";

    int quote = 0;
    std::vector<bool> lists;  // one entry per open list; true when ordered. Each has an open <li>.

    auto closeLists = [&](std::size_t keep) {
        while (lists.size() > keep)
        {
            out += lists.back() ? "</li>\n</ol>\n" : "</li>\n</ul>\n";
            lists.pop_back();
        }
    };

    for (const Block& b : blocks)
    {
        if (b.quote != quote || b.type != BlockType::ListItem) closeLists(0);
        for (; quote < b.quote; ++quote) out += "<blockquote>\n";
        for (; quote > b.quote; --quote) out += "</blockquote>\n";

        switch (b.type)
        {
        case BlockType::Paragraph:
            out += "<p>" + htmlSpans(b.spans) + "</p>\n";
            break;
        case BlockType::Heading:
        {
            const std::string h = "h" + std::to_string(b.level);
            out += "<" + h + ">" + htmlSpans(b.spans) + "</" + h + ">\n";
            break;
        }
        case BlockType::Code:
            out += "<pre><code>" + escapeHtml(b.code) + "</code></pre>\n";
            break;
        case BlockType::Rule:
            out += "<hr>\n";
            break;
        case BlockType::Table:
        {
            out += "<table>\n";
            for (std::size_t r = 0; r < b.rows.size(); ++r)
            {
                const std::string cell = r == 0 ? "th" : "td";
                out += "<tr>";
                for (const Spans& spans : b.rows[r])
                    out += "<" + cell + ">" + htmlSpans(spans) + "</" + cell + ">";
                out += "</tr>\n";
            }
            out += "</table>\n";
            break;
        }
        case BlockType::ListItem:
        {
            const std::size_t depth = static_cast<std::size_t>(b.level) + 1;
            closeLists(depth);
            if (lists.size() == depth && lists.back() != b.ordered) closeLists(depth - 1);
            if (lists.size() == depth) out += "</li>\n";
            while (lists.size() < depth)
            {
                if (!b.ordered) out += "<ul>\n";
                else if (b.number == 1) out += "<ol>\n";
                else out += "<ol start=\"" + std::to_string(b.number) + "\">\n";
                lists.push_back(b.ordered);
            }
            out += "<li>";
            if (b.task >= 0) out += b.task ? "<input type=\"checkbox\" disabled checked> "
                                           : "<input type=\"checkbox\" disabled> ";
            out += htmlSpans(b.spans);
            break;
        }
        }
    }
    closeLists(0);
    for (; quote > 0; --quote) out += "</blockquote>\n";
    out += "</body>\n</html>\n";
    return out;
}

std::string toRtf(const std::vector<Block>& blocks, const RtfColors& colors, int width)
{
    auto color = [](unsigned c) {
        return "\\red" + std::to_string((c >> 16) & 255) + "\\green" + std::to_string((c >> 8) & 255)
             + "\\blue" + std::to_string(c & 255) + ";";
    };
    // Colour table: 1 text, 2 background, 3 muted, 4 accent, 5 code background.
    std::string out = "{\\rtf1\\ansi\\deff0\\uc1"
                      "{\\fonttbl{\\f0 Georgia;}{\\f1 Consolas;}}{\\colortbl;"
        + color(colors.text) + color(colors.background) + color(colors.muted)
        + color(colors.accent) + color(colors.codeBackground) + "}\n";

    static const int headingSizes[] = { 44, 36, 30, 26, 24, 22 };  // half-points

    for (std::size_t n = 0; n < blocks.size(); ++n)
    {
        const Block& b = blocks[n];
        const int left = b.quote * 360;
        const std::string start = "\\pard\\sa160\\sl276\\slmult1\\li" + std::to_string(left);
        const std::string text = std::string("\\f0\\fs22") + (b.quote ? "\\cf3 " : "\\cf1 ");

        switch (b.type)
        {
        case BlockType::Paragraph:
            out += "{" + start + text + rtfSpans(b.spans) + "\\par}\n";
            break;
        case BlockType::Heading:
            out += "{" + start + "\\sb200\\f0\\b\\cf1\\fs" + std::to_string(headingSizes[b.level - 1]) + " "
                 + rtfSpans(b.spans) + "\\par}\n";
            break;
        case BlockType::Code:
            out += "{" + start + "\\sl240\\f1\\fs20\\cf1\\highlight5 " + rtfText(b.code) + "\\par}\n";
            break;
        case BlockType::Rule:
            out += "{" + start + "\\qc\\cf3\\fs22 " + rtfText("\xE2\x80\x94  \xE2\x80\x94  \xE2\x80\x94") + "\\par}\n";
            break;
        case BlockType::ListItem:
        {
            std::string marker = b.task == 1 ? "\xE2\x98\x91" : b.task == 0 ? "\xE2\x98\x90"
                : b.ordered ? std::to_string(b.number) + "." : "\xE2\x80\xA2";
            const bool more = n + 1 < blocks.size() && blocks[n + 1].type == BlockType::ListItem;
            out += "{\\pard\\sa" + std::string(more ? "40" : "160")
                 + "\\fi-360\\li" + std::to_string(left + 720 + b.level * 360)
                 + "\\tx" + std::to_string(left + 720 + b.level * 360) + text
                 + rtfText(marker) + "\\tab " + rtfSpans(b.spans) + "\\par}\n";
            break;
        }
        case BlockType::Table:
        {
            const std::size_t columns = b.rows.empty() ? 0 : b.rows[0].size();
            if (columns == 0) break;
            const int cellWidth = std::max(200, (width - left) / static_cast<int>(columns));
            for (std::size_t r = 0; r < b.rows.size(); ++r)
            {
                out += "\\trowd\\trgaph100\\trleft" + std::to_string(left);
                for (std::size_t c = 0; c < columns; ++c)
                    out += "\\clbrdrb\\brdrs\\brdrw10\\brdrcf3\\cellx"
                         + std::to_string(left + cellWidth * static_cast<int>(c + 1));
                out += "\n";
                for (const Spans& spans : b.rows[r])
                    out += std::string("{\\pard\\intbl") + (r == 0 ? "\\b" : "") + text
                         + rtfSpans(spans) + "\\cell}";
                out += "\\row\n";
            }
            out += "{\\pard\\sa80\\par}\n";
            break;
        }
        }
    }
    out += "}";
    return out;
}
}
