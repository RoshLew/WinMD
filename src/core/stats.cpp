#include "stats.hpp"

#include <cctype>

namespace md
{
namespace
{
    void count(const std::string& text, Stats& stats)
    {
        bool inWord = false;
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if ((c & 0xC0) == 0x80) continue;  // UTF-8 continuation byte
            ++stats.characters;
            // En and em dashes (E2 80 93/94) separate words.
            const bool dash = c == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x80
                && (static_cast<unsigned char>(text[i + 2]) == 0x93 || static_cast<unsigned char>(text[i + 2]) == 0x94);
            if (std::isspace(c) || dash) inWord = false;
            else if (!inWord && (c >= 0x80 || std::isalnum(c)))
            {
                inWord = true;
                ++stats.words;
            }
        }
    }
}

Stats measure(const std::vector<Block>& blocks)
{
    Stats stats;
    for (const Block& b : blocks)
    {
        if (b.type == BlockType::Code) continue;
        count(plainText(b.spans), stats);
        for (const auto& row : b.rows)
            for (const Spans& cell : row) count(plainText(cell), stats);
    }
    stats.readingMinutes = static_cast<int>((stats.words + 224) / 225);
    return stats;
}
}
