// Portable Markdown parser and renderers. All text is UTF-8. No Windows code here.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace md
{
    struct Span
    {
        std::string text;
        bool bold = false;
        bool italic = false;
        bool strike = false;
        bool code = false;
        bool image = false;   // text is the alt text, link is the source
        std::string link;
    };

    using Spans = std::vector<Span>;

    enum class BlockType { Paragraph, Heading, Code, ListItem, Rule, Table };

    struct Block
    {
        BlockType type = BlockType::Paragraph;
        int level = 0;          // heading level 1-6, or list nesting depth from 0
        int quote = 0;          // blockquote depth
        bool ordered = false;   // ListItem
        int number = 1;         // ListItem, when ordered
        int task = -1;          // ListItem: -1 not a task, 0 open, 1 done
        std::size_t line = 0;   // zero-based source line where the block starts
        Spans spans;
        std::string code;                      // Code
        std::string language;                  // Code
        std::vector<std::vector<Spans>> rows;  // Table; the first row is the header
    };

    Spans parseInline(const std::string& text);
    std::vector<Block> parse(const std::string& source);
    std::string plainText(const Spans& spans);

    // A complete, standalone HTML document.
    std::string toHtml(const std::vector<Block>& blocks, const std::string& title);

    struct RtfColors
    {
        unsigned text, background, muted, accent, codeBackground;  // 0xRRGGBB
    };

    // `width` is the room available to tables, in twips.
    std::string toRtf(const std::vector<Block>& blocks, const RtfColors& colors, int width = 7200);
}
