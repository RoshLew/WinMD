#include "../src/core/markdown.hpp"
#include "../src/core/stats.hpp"

#include <iostream>
#include <string>

namespace
{
    int failures = 0;
    int checks = 0;

    std::string body(const std::string& source)
    {
        const std::string html = md::toHtml(md::parse(source), "t");
        const std::size_t a = html.find("<body>\n") + 7;
        return html.substr(a, html.find("</body>") - a);
    }

    void expect(const std::string& source, const std::string& wanted)
    {
        ++checks;
        const std::string got = body(source);
        if (got == wanted) return;
        ++failures;
        std::cout << "FAIL: " << source << "\n  wanted: " << wanted << "\n  got:    " << got << '\n';
    }

    void check(bool ok, const char* what)
    {
        ++checks;
        if (ok) return;
        ++failures;
        std::cout << "FAIL: " << what << '\n';
    }
}

int main()
{
    expect("# Title", "<h1>Title</h1>\n");
    expect("## Title ##", "<h2>Title</h2>\n");
    expect("# C#", "<h1>C#</h1>\n");
    expect("#nospace", "<p>#nospace</p>\n");
    expect("Title\n===", "<h1>Title</h1>\n");
    expect("one\ntwo\n\nthree", "<p>one two</p>\n<p>three</p>\n");
    expect("**b** *i* ~~s~~ `c`", "<p><strong>b</strong> <em>i</em> <del>s</del> <code>c</code></p>\n");
    expect("*a **b** c*", "<p><em>a </em><strong><em>b</em></strong><em> c</em></p>\n");
    expect("**a *b***", "<p><strong>a </strong><strong><em>b</em></strong></p>\n");
    expect("***x***", "<p><strong><em>x</em></strong></p>\n");
    expect("snake_case_name and 2 * 3 * 4", "<p>snake_case_name and 2 * 3 * 4</p>\n");
    expect("\\*not italic\\*", "<p>*not italic*</p>\n");
    expect("unclosed **bold", "<p>unclosed **bold</p>\n");
    expect("[x](https://a.example)", "<p><a href=\"https://a.example\">x</a></p>\n");
    expect("[x](javascript:alert(1))", "<p><a href=\"#\">x</a></p>\n");
    expect("[w](https://a.example/A_(b))", "<p><a href=\"https://a.example/A_(b)\">w</a></p>\n");
    expect("![alt](pic.png)", "<p><img src=\"pic.png\" alt=\"alt\"></p>\n");
    expect("<script>", "<p>&lt;script&gt;</p>\n");
    expect("```\n# no\n<b>\n```", "<pre><code># no\n&lt;b&gt;</code></pre>\n");
    expect("```\nunterminated", "<pre><code>unterminated</code></pre>\n");
    expect("> q", "<blockquote>\n<p>q</p>\n</blockquote>\n");
    expect("---", "<hr>\n");
    expect("- a\n- b", "<ul>\n<li>a</li>\n<li>b</li>\n</ul>\n");
    expect("- a\n  - b\n- c", "<ul>\n<li>a<ul>\n<li>b</li>\n</ul>\n</li>\n<li>c</li>\n</ul>\n");
    expect("3. a", "<ol start=\"3\">\n<li>a</li>\n</ol>\n");
    expect("- [x] done", "<ul>\n<li><input type=\"checkbox\" disabled checked> done</li>\n</ul>\n");
    expect("|a|b|\n|-|-|\n|1|2|", "<table>\n<tr><th>a</th><th>b</th></tr>\n<tr><td>1</td><td>2</td></tr>\n</table>\n");
    expect("> |a|\n> |-|\n> |1|", "<blockquote>\n<table>\n<tr><th>a</th></tr>\n<tr><td>1</td></tr>\n</table>\n</blockquote>\n");
    expect("a | b\n> |-|-|", "<p>a | b</p>\n<blockquote>\n<p>|-|-|</p>\n</blockquote>\n");

    const auto blocks = md::parse("# Head\n\nSome **bold** words - here.\n\n```\nnot counted\n```");
    check(blocks.size() == 3 && blocks[1].line == 2, "block source lines");
    check(md::measure(blocks).words == 5, "word count");
    check(md::measure(md::parse("")).readingMinutes == 0, "empty document");

    const std::string rtf = md::toRtf(md::parse("caf\xC3\xA9 {x} \xF0\x9F\x99\x82"), { 0, 0xFFFFFF, 0, 0, 0 });
    check(rtf.find("caf\\u233?") != std::string::npos, "RTF non-ASCII");
    check(rtf.find("\\{x\\}") != std::string::npos, "RTF braces");
    check(rtf.find("\\u-10179?\\u-8638?") != std::string::npos, "RTF surrogate pair");

    std::cout << (checks - failures) << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
