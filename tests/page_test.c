// Show notes as runs of text.
#include "../src/page/page.h"
#include <stdio.h>
#include <string.h>

static int checks, wrong;

// The page as one line: text, | for the end of a line, --- for a rule, and marks for bold, italic and links.
static void reads(int line, const char *html, const char *expected)
{
    Page page;
    char text[2000] = "";
    page_read(&page, html);
    for (int i = 0; i < page.count; i++) {
        const Run *r = &page.runs[i];
        size_t n = strlen(text);
        if (r->kind != RUN_TEXT) snprintf(text + n, sizeof text - n, "%s", r->kind == RUN_BREAK ? "|" : "---");
        else snprintf(text + n, sizeof text - n, "%s%s%s%s", r->bold ? "*" : "", r->italic ? "_" : "", r->underline ? "@" : "", r->text);
    }
    page_free(&page);
    checks++;
    if (strcmp(text, expected)) { wrong++; printf("page_test.c:%d:\n  is     %s\n  should %s\n", line, text, expected); }
}
#define READS(html, expected) reads(__LINE__, html, expected)

int main(void)
{
    READS("", "");
    READS("One line", "One line");
    READS("Plain text\nof two lines\n\nand a gap", "Plain text|of two lines||and a gap");
    READS("5 < 6 & 7", "5 < 6 & 7");
    READS("<p>One</p><p>Two</p>", "One||Two");
    READS("<p>One\n   still one</p>\n\n<p>Two</p>\n", "One still one||Two");
    READS("a<br>b<br/>c<br><br>d", "a|b|c||d");
    READS("<p>A <b>bold</b> and <i>slanted</i> word</p>", "A *bold and _slanted word");
    READS("<p>See <a href=\"https://example.org/?a=1&amp;b=2\">the page</a>.</p>", "See @the page.");
    READS("<ul><li>one</li><li>two</li></ul>", "\xE2\x80\xA2 one|\xE2\x80\xA2 two");
    READS("<ol><li>one<li>two</ol>", "1. one|2. two");
    READS("<p>before</p><hr><p>after</p>", "before|---after");
    READS("<p>Tom &amp; Jerry &#8217; &#x2014; &eacute; &unknown;</p>", "Tom & Jerry \xE2\x80\x99 \xE2\x80\x94 \xC3\xA9 &unknown;");
    READS("<p>x</p><script>if (a < b) document.write('<p>no</p>')</script><style>p{}</style><p>y</p>", "x||y");
    READS("<p>x<img src=\"tracker.gif\" width=1>y</p>", "xy");
    READS("<p>\xD8\xA3\xD9\x87\xD9\x84\xD8\xA7 <b>\xD8\xA8\xD9\x83\xD9\x85</b></p>", "\xD8\xA3\xD9\x87\xD9\x84\xD8\xA7 *\xD8\xA8\xD9\x83\xD9\x85");
    READS("<p>bad \xFF byte", "bad \xEF\xBF\xBD byte");
    READS("<p", "");
    READS("<p>a<!-- never closed", "a");
    READS("</p></div>text<br>", "text");
    static char deep[40000]; // more tags inside each other than the stack holds
    for (int i = 0; i < 5000; i++) strcpy(deep + i * 5, "<div>");
    strcat(deep, "end");
    READS(deep, "end");
    printf("page: %d checks, %d wrong\n", checks, wrong);
    return wrong > 0;
}
