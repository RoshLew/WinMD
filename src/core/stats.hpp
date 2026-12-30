// Document statistics, counted on the rendered words rather than the Markdown marks.
#pragma once

#include "markdown.hpp"

namespace md
{
    struct Stats
    {
        std::size_t words = 0;
        std::size_t characters = 0;  // code points, without markup
        int readingMinutes = 0;      // at 225 words a minute, rounded up
    };

    Stats measure(const std::vector<Block>& blocks);
}
