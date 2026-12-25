/*
 * TikuOS Interface Kit.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * test_doc_css.c - CSS text cascade, inheritance and painted decorations.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tiku_doc.h"
#include "tiku_doc_paint.h"
#include "tiku_font.h"
#include "tiku_measure.h"

static tiku_doc_t doc;
static int failures;

/** @brief Record an assertion and retain subsequent checks. */
static void check(int condition, const char *message)
{
    printf("[%s] css %s\n", condition ? "PASS" : "FAIL", message);
    failures += !condition;
}

/** @brief Find a run containing the requested word. */
static const tiku_doc_run_t *word(const char *text)
{
    for (int i = 0; i < doc.nrun; i++)
        if (strstr(doc.text + doc.run[i].off, text)) return &doc.run[i];
    return NULL;
}

/** @brief Whether a word has the explicit expected foreground. */
static int colored(const char *text, uint32_t color)
{
    const tiku_doc_run_t *run = word(text);
    return run && (run->flags & TIKU_DOC_RUN_COLOR) && run->color == color;
}

/** @brief Parse and reflow a page. */
static void read_css(const char *html)
{
    tiku_doc_read(&doc, html);
    tiku_doc_layout(&doc, 400);
}

/** @brief Check stylesheet matching and property precedence. */
static void cascade(void)
{
    read_css("<style>p{color:red}.note{color:#123}#target{color:#123456}"
             "p.note#target{color:blue}</style><p id='target' class='note'>Combined</p>");
    check(colored("Combined", 0x0000ff), "compound selector matches tag, ID and class");
    read_css("<style>p{color:red}#target{color:blue}.note{color:green}</style>"
             "<p id='target' class='note'>Specific</p>");
    check(colored("Specific", 0x0000ff), "ID specificity wins over a later class");
    read_css("<style>.note{color:red}.note{color:blue}</style>"
             "<p class='other note active'>Later</p><p class='noteworthy'>Plain</p>");
    check(colored("Later", 0x0000ff), "equal specificity follows source order");
    check(word("Plain") && !(word("Plain")->flags & TIKU_DOC_RUN_COLOR),
          "class selectors match complete class names");
    read_css("<style>p{color:red!important}#target{color:blue}</style>"
             "<p id='target' style='color:green'>Important</p>"
             "<p style='color:orange !IMPORTANT'>Inline</p>");
    check(colored("Important", 0xff0000), "important stylesheet declaration beats normal inline");
    check(colored("Inline", 0xffa500), "important inline declaration wins its cascade");
    read_css("<style>h2, .note {color:#abc; text-decoration:underline}</style>"
             "<h2>Heading</h2><p class='note'>Paragraph</p>");
    check(colored("Heading", 0xaabbcc) && colored("Paragraph", 0xaabbcc),
          "selector lists share declarations and expand short hex colors");
    check(word("Heading") && (word("Heading")->flags & TIKU_DOC_RUN_UNDERLINE),
          "color and decoration cascade independently");
    read_css("<p>Earlier</p><style>p {color: #123456;}</style>");
    check(colored("Earlier", 0x123456), "later stylesheets affect earlier content");
    read_css("<STYLE>/* lead */ P { COLOR: red; /* middle */ COLOR: blue; }</STYLE>"
             "<P>Comments</P>");
    check(colored("Comments", 0x0000ff), "CSS comments and case-insensitive property names parse");
}

/** @brief Verify nested restoration and implicit list/paragraph boundaries. */
static void inheritance(void)
{
    read_css("<body style='color:red'><div>Outer <span style='color:blue'>Inner</span>"
             " After</div><p>Sibling</p></body><p>Default</p>");
    check(colored("Outer", 0xff0000) && colored("Inner", 0x0000ff) &&
          colored("After", 0xff0000) && colored("Sibling", 0xff0000),
          "foreground inherits and restores through nested containers");
    check(word("Default") && !(word("Default")->flags & TIKU_DOC_RUN_COLOR),
          "closed body does not color subsequent content");
    read_css("<div style='color:red'><p style='color:inherit'>Inherited</p>"
             "<p style='color:initial'>Theme</p></div>");
    check(colored("Inherited", 0xff0000) && word("Theme") &&
          !(word("Theme")->flags & TIKU_DOC_RUN_COLOR),
          "inherit and initial retain explicit and theme foreground semantics");
    read_css("<p style='color:red'>One<p>Two<ul><li style='color:blue'>Three<li>Four</ul>");
    check(colored("One", 0xff0000) && word("Two") &&
          !(word("Two")->flags & TIKU_DOC_RUN_COLOR) &&
          colored("Three", 0x0000ff) && word("Four") &&
          !(word("Four")->flags & TIKU_DOC_RUN_COLOR),
          "omitted paragraph and item closes restore parent styles");
    read_css("<script>var s = '<style>p{color:red}</style>';</script>"
             "<!-- <style>p{color:blue}</style> --><p>Unstyled</p>");
    check(word("Unstyled") && !(word("Unstyled")->flags & TIKU_DOC_RUN_COLOR),
          "styles inside scripts and HTML comments do not enter the cascade");
    read_css("<h2 style='color:red'>First<h3>Second</h3>");
    check(colored("First", 0xff0000) && word("Second") &&
          !(word("Second")->flags & TIKU_DOC_RUN_COLOR),
          "an omitted heading close restores the parent style");
    read_css("<meta style='color:red'><p>After metadata</p>");
    check(word("After metadata") && !(word("After metadata")->flags & TIKU_DOC_RUN_COLOR),
          "void elements cannot retain an inherited style scope");
}

/** @brief Verify decorations reach both flags and raster output. */
static void painting(void)
{
    read_css("<p style='color:#123456;text-decoration:underline line-through'>Painted</p>");
    check(word("Painted") && (word("Painted")->flags & TIKU_DOC_RUN_UNDERLINE) &&
          (word("Painted")->flags & TIKU_DOC_RUN_STRIKE),
          "underline and line-through resolve together");
    tiku_surface_t *s = tiku_surface_new(440, 140, TIKU_C_DOC);
    check(s != NULL, "paint surface allocated");
    if (!s) return;
    tiku_doc_draw(s, &doc, (tiku_rect_t){10,10,400,120}, NULL);
    int n = 0;
    for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++)
        n += (s->px[(size_t)y*s->w+x] & 0xffffffu) == 0x123456;
    check(n > 0, "explicit RGB foreground reaches the surface");
    if (doc.nline && doc.npiece) {
        tiku_rect_t r = tiku_doc_piece_rect(&doc, 0);
        int x = 10+r.x+r.w/2, y = 10+r.y+doc.line[0].ascent+2;
        check((s->px[(size_t)y*s->w+x] & 0xffffffu) == 0x123456,
              "underline follows the laid-out piece and foreground");
        y = 10+r.y+doc.line[0].ascent/2;
        check((s->px[(size_t)y*s->w+x] & 0xffffffu) == 0x123456,
              "strikethrough follows the laid-out baseline");
    }
    tiku_surface_free(s);
    read_css("<u>Underline</u><s>Strike</s><del>Deleted</del> Plain");
    check(word("Underline") && (word("Underline")->flags & TIKU_DOC_RUN_UNDERLINE) &&
          word("Strike") && (word("Strike")->flags & TIKU_DOC_RUN_STRIKE) &&
          word("Deleted") && (word("Deleted")->flags & TIKU_DOC_RUN_STRIKE) &&
          word("Plain") && !(word("Plain")->flags &
          (TIKU_DOC_RUN_UNDERLINE | TIKU_DOC_RUN_STRIKE)),
          "semantic decoration tags restore after closing");
    read_css("<a href='next.html' style='color:#123456;text-decoration:none'>Quiet link</a>");
    check(!tiku_doc_notices(&doc), "link underline removal is a supported text style");
    s = tiku_surface_new(440,140,TIKU_C_DOC);
    if (s && doc.nline && doc.npiece) {
        tiku_doc_draw(s,&doc,(tiku_rect_t){10,10,400,120},NULL);
        tiku_rect_t r = tiku_doc_piece_rect(&doc,0);
        int x = 10+r.x+r.w/2, y = 10+r.y+doc.line[0].ascent+2;
        check((s->px[(size_t)y*s->w+x] & 0xffffffu) == TIKU_C_DOC,
              "CSS none removes the automatic link underline");
        tiku_doc_paint_t how = {.focus_link=0};
        tiku_doc_draw(s,&doc,(tiku_rect_t){10,10,400,120},&how);
        x = 10+r.x+r.w+1; y = 10+r.y+1;
        check((s->px[(size_t)y*s->w+x] & 0xffffffu) == TIKU_C_FOCUS,
              "links without underline retain their keyboard focus frame");
    }
    tiku_surface_free(s);
}

/** @brief Decode HTML references in inline CSS before CSS tokenization. */
static void attribute_references(void)
{
    read_css("<p style='font-size:14&#112;x;color&#58;#123456;"
             "text-decoration:under&#108;ine'>Encoded</p>");
    const tiku_doc_run_t *run = word("Encoded");
    check(colored("Encoded",0x123456) && run &&
          (run->flags & TIKU_DOC_RUN_UNDERLINE) &&
          tiku_measure_width(run->face,"Encoded") == tiku_text_width(tiku_font_at(14),"Encoded"),
          "HTML references decode in CSS property names, units and values");
    read_css("<p style='font-family:&#34;Mono&#34;;font-size:15px'>Quoted</p>");
    run = word("Quoted");
    check(run && tiku_measure_width(run->face,"Quoted") ==
          tiku_text_width(tiku_font_mono_at(15,0),"Quoted"),
          "encoded quotes preserve CSS family strings");
    read_css("<p style='color:red!important&#59;color:blue'>Priority</p>");
    check(colored("Priority",0xff0000), "decoded declaration separators retain important precedence");
}

/** @brief Whether a word is in the document and has no colour of its own. */
static int plain(const char *text)
{
    const tiku_doc_run_t *run = word(text);
    return run && !(run->flags & TIKU_DOC_RUN_COLOR);
}

/** @brief Where the first piece holding @p text is laid. */
static tiku_rect_t placed(const char *text)
{
    char buffer[128];
    for (int i = 0; i < doc.npiece; i++) {
        int n = doc.piece[i].len < 127 ? doc.piece[i].len : 127;
        memcpy(buffer, doc.text + doc.piece[i].off, (size_t)n);
        buffer[n] = 0;
        if (strstr(buffer, text)) return tiku_doc_piece_rect(&doc, i);
    }
    return (tiku_rect_t){0, 0, 0, 0};
}

/** @brief Selectors of several compounds, links and attributes. */
static void selectors(void)
{
    read_css("<style>.sub td{color:red} td{color:blue}</style><table>"
             "<tr class='sub'><td>Inside</td></tr><tr><td>Outside</td></tr></table>");
    check(colored("Inside", 0xff0000) && colored("Outside", 0x0000ff),
          "a descendant selector matches under its ancestor and outweighs a tag");
    read_css("<style>div > p{color:red}</style>"
             "<div><p>Child</p><section><p>Deep</p></section></div><p>Free</p>");
    check(colored("Child", 0xff0000) && plain("Deep") && plain("Free"),
          "a child selector matches the parent's own children alone");
    read_css("<style>div>p{color:red}</style><div><p>Tight</p></div>");
    check(colored("Tight", 0xff0000), "a child combinator needs no blanks");
    read_css("<style>.a > .b .c{color:red}</style><div class='a'><div class='b'>"
             "<div class='q'><div class='b'><p class='c'>Chain</p></div></div></div></div>"
             "<div class='q'><div class='b'><p class='c'>Loose</p></div></div>");
    check(colored("Chain", 0xff0000) && plain("Loose"),
          "a chain is tried against every ancestor that could begin it");
    read_css("<style>.a .b .c .d .e .f{color:red} .a .b .c .d .e .f .g{color:blue}</style>"
             "<i class='a'><i class='b'><i class='c'><i class='d'><i class='e'><i class='f'>Six"
             "<i class='g'>Seven</i></i></i></i></i></i></i>");
    check(colored("Six", 0xff0000) && colored("Seven", 0xff0000) &&
          (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "a selector of six compounds is read; one of seven is reported");
    read_css("<style>p p{color:red} li li{color:red}</style><p>One<p>Two</p>"
             "<ul><li>First<li>Second<ul><li>Nested</ul></ul>");
    check(plain("Two") && plain("Second") && colored("Nested", 0xff0000),
          "an element another ends by beginning is not its ancestor");
    read_css("<style>a:link{color:red} a{color:blue}</style>"
             "<p><a href='x'>Linked</a> <a name='y'>Named</a></p>");
    check(colored("Linked", 0xff0000) && colored("Named", 0x0000ff),
          ":link matches an anchor with an address and outweighs the tag");
    read_css("<style>.top a:link{color:red} p:link{color:green}</style>"
             "<p class='top'><a href='x'>Under</a></p><p><a href='x'>Apart</a></p>");
    check(colored("Under", 0xff0000) && plain("Apart"),
          ":link is read inside a descendant selector, and on an anchor alone");
    read_css("<style>a:visited{color:red} a:hover{color:red} a:active,a:focus{color:red}"
             "p::before{color:red} p::first-line{color:red}</style>"
             "<p>Text <a href='x'>Quiet</a></p>");
    check(plain("Quiet") && plain("Text") && !(doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "states no element is in match nothing and are not reported");
    read_css("<style>[lang]{color:red} a[href='x']{color:blue} a[href=y]{color:green}"
             "p[lang=en]{text-decoration:underline}</style>"
             "<p lang='en'>Tongue</p><p><a href='x'>Ex</a> <a href='y'>Why</a> <a href='z'>Zed</a></p>");
    check(colored("Tongue", 0xff0000) && (word("Tongue")->flags & TIKU_DOC_RUN_UNDERLINE) &&
          colored("Ex", 0x0000ff) && colored("Why", 0x008000) && plain("Zed"),
          "attribute selectors match a present attribute and its exact value");
    read_css("<style>.button:link{color:black;border:2px solid black;text-decoration:none}"
             ".quiet:link{text-decoration:none}</style><p><a class='button' href='x'>Framed</a> "
             "<a class='quiet' href='y'>Quiet</a> <a href='z'>Usual</a></p>");
    check(word("Framed") && !(word("Framed")->flags & TIKU_DOC_RUN_LINK_PLAIN) &&
          colored("Framed", 0x000000) && (word("Quiet")->flags & TIKU_DOC_RUN_LINK_PLAIN) &&
          !(word("Usual")->flags & TIKU_DOC_RUN_LINK_PLAIN),
          "a link styled as a framed button keeps its underline; one told to lose it does");
    read_css("<style>a:any-link{color:red}span:link{color:blue}</style>"
             "<p><a href='x'>Linked</a> <a name='y'>Named</a> <span href='z'>Spanned</span></p>");
    check(colored("Linked", 0xff0000) && plain("Named") && plain("Spanned") &&
          !(doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          ":any-link is :link, and both ask for an anchor with an address");
    {
        static const char *const never[] = {
            "visited", "hover", "active", "focus", "focus-visible", "focus-within", "target",
            "checked", "disabled", "before", "after", "first-line", "first-letter", "selection",
            "placeholder", "marker"
        };
        int quiet = 1;

        for (size_t i = 0; i < sizeof never / sizeof never[0]; i++) {
            char page[160];

            sprintf(page, "<style>p:%s{color:red}p::%s{color:red}</style><p>State</p>",
                    never[i], never[i]);
            read_css(page);
            quiet &= plain("State") && !(doc.notices & TIKU_DOC_CSS_UNSUPPORTED);
        }
        check(quiet, "each state no element is in here matches nothing, without a report");
    }
    read_css("<style>div p > span{color:red}</style>"
             "<section><p><span>Loose</span></p></section>"
             "<div><p><span>Held</span></p></div><div><p><b><span>Deep</span></b></p></div>");
    check(plain("Loose") && colored("Held", 0xff0000) && plain("Deep"),
          "a child's parent is itself held to the selector before it");
    read_css("<style>div > p span{color:red}</style>"
             "<div><section><p><span>Far</span></p></section></div>"
             "<div><p><b><span>Near</span></b></p></div>");
    check(plain("Far") && colored("Near", 0xff0000),
          "a child combinator before a descendant one is still a child's");
    read_css("<style>ul li p span{color:red}</style>"
             "<ol><li><p><span>Ordered</span></p></li></ol>"
             "<ul><li><p><span>Listed</span></p></li></ul>");
    check(plain("Ordered") && colored("Listed", 0xff0000),
          "four compounds are each held to an ancestor");
    {
        static char page[8192];
        size_t n = (size_t)sprintf(page, "<style>");

        for (int i = 0; i < 200; i++) n += (size_t)sprintf(page + n, "%s.c%d", i ? "," : "", i);
        sprintf(page + n, "{color:red}.last{color:blue}</style>"
                          "<p class='c0'>First</p><p class='c199'>Shared</p><p class='last'>Own</p>");
        read_css(page);
        check(colored("First", 0xff0000) && colored("Shared", 0xff0000) &&
              colored("Own", 0x0000ff) && !(doc.notices & TIKU_DOC_CSS_LIMIT),
              "the selectors of one rule share its declarations");
    }
    read_css("<style>p:nth-child(2){color:red} p ~ p{color:red} p::unknown{color:red}"
             "a[href^='x']{color:red} p{color:blue}</style><p>Kept</p>");
    check(colored("Kept", 0x0000ff) && (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "selectors this profile does not read are reported and skipped");

    char html[40000]; size_t at = 0;
    at += (size_t)snprintf(html+at, sizeof html-at, "<style>");
    for (int i = 0; i < TIKU_DOC_CSS_RULES_MAX; i++)
        at += (size_t)snprintf(html+at, sizeof html-at, "%s.n%d", i ? "," : "", i);
    at += (size_t)snprintf(html+at, sizeof html-at, "{color:red}</style>"
                           "<p class='n%d'>Last</p>", TIKU_DOC_CSS_RULES_MAX-1);
    read_css(html);
    check(colored("Last", 0xff0000) && !(doc.notices & TIKU_DOC_CSS_LIMIT),
          "the selectors of one rule share its declarations");
    at = (size_t)snprintf(html, sizeof html, "<style>");
    for (int i = 0; i <= TIKU_DOC_CSS_RULES_MAX; i++)
        at += (size_t)snprintf(html+at, sizeof html-at, "%s.n%d", i ? "," : "", i);
    at += (size_t)snprintf(html+at, sizeof html-at, "{color:red}</style>"
                           "<p class='n%d'>Over</p><p class='n0'>Zero</p>", TIKU_DOC_CSS_RULES_MAX);
    read_css(html);
    check(plain("Over") && colored("Zero", 0xff0000) && (doc.notices & TIKU_DOC_CSS_LIMIT),
          "a selector past the rule capacity is left out and reported");
    at = (size_t)snprintf(html, sizeof html, "<style>");
    for (int i = 0; i <= TIKU_DOC_CSS_DECLS_MAX; i++)
        at += (size_t)snprintf(html+at, sizeof html-at, ".d%d{color:red}", i);
    at += (size_t)snprintf(html+at, sizeof html-at, "</style><p class='d%d'>Held</p>"
                           "<p class='d%d'>Spilt</p>", TIKU_DOC_CSS_DECLS_MAX-1, TIKU_DOC_CSS_DECLS_MAX);
    read_css(html);
    check(colored("Held", 0xff0000) && plain("Spilt") && (doc.notices & TIKU_DOC_CSS_LIMIT),
          "a rule past the declaration capacity is left out and reported");
    at = (size_t)snprintf(html, sizeof html, "<style>");
    for (int i = 0; i < TIKU_DOC_CSS_RULES_MAX+TIKU_DOC_CSS_DECLS_MAX; i++)
        at += (size_t)snprintf(html+at, sizeof html-at, "a.h%d:hover{color:red}.e%d{}", i, i);
    at += (size_t)snprintf(html+at, sizeof html-at, "p{color:blue}</style><p>Room</p>");
    read_css(html);
    check(colored("Room", 0x0000ff) && !(doc.notices & TIKU_DOC_CSS_LIMIT),
          "rules that can match nothing or set nothing take no capacity");
}

/** @brief Point units, colour functions and the background shorthand. */
static void units(void)
{
    read_css("<p style='font-size:9pt'>Points</p><p style='font-size:12px'>Pixels</p>"
             "<p style='font-size:18pt'>Large</p><p style='font-size:24px'>Wide</p>");
    check(word("Points") && word("Pixels") && word("Points")->face == word("Pixels")->face &&
          word("Large")->face == word("Wide")->face && word("Large")->face != word("Points")->face,
          "a point is four thirds of a pixel in font sizes");
    read_css("<div style='width:75pt;background:#eee'><p>Boxed</p></div>"
             "<div style='width:100px;background:#eee'><p>Peer</p></div>");
    int first = -1, second = -1;
    for (int i = 0; i < doc.nblock; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) {
        if (first < 0) first = i; else if (second < 0) second = i;
    }
    check(first >= 0 && second >= 0 && doc.block[first].w == 100 && doc.block[second].w == 100,
          "a point is four thirds of a pixel in box lengths");
    read_css("<p style='color:rgb(255,0,0)'>Commas</p><p style='color:rgb(0 128 0)'>Blanks</p>"
             "<p style='color:rgba(0, 0, 255, 0.5)'>Alpha</p><p style='color:rgb(100%,0%,50%)'>Share</p>"
             "<p style='color:RGB(300,0,0)'>Clamped</p><p style='color:rgb(1 2 3 / 40%)'>Slash</p>");
    check(colored("Commas", 0xff0000) && colored("Blanks", 0x008000) && colored("Alpha", 0x0000ff) &&
          colored("Share", 0xff007f) && colored("Clamped", 0xff0000) && colored("Slash", 0x010203) &&
          !doc.notices, "rgb() and rgba() are read with commas, blanks and percentages");
    read_css("<p style='color:rgba(255,0,0,0)'>Clear</p><p style='color:rgb(1,2)'>Short</p>"
             "<p style='color:rgb(1,2,3,4,5)'>Long</p><p style='color:rgb(a,b,c)'>Words</p>");
    check(plain("Clear") && plain("Short") && plain("Long") && plain("Words") &&
          (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "a clear colour and a malformed rgb() are not colours");
    read_css("<p style='color:crimson'>One</p><p style='color:DarkGreen'>Two</p>"
             "<p style='color:whitesmoke'>Three</p>");
    check(colored("One", 0xdc143c) && colored("Two", 0x006400) && colored("Three", 0xf5f5f5),
          "the added colour names are read in any case");
    read_css("<div style='background:url(a.png) #123456 no-repeat'><p>Layered</p></div>"
             "<div style='background:url(\"b (1).png\")'><p>Picture</p></div>");
    first = second = -1;
    for (int i = 0; i < doc.nblock; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) {
        if (first < 0) first = i; else if (second < 0) second = i;
    }
    check(first >= 0 && doc.block[first].box.has_background &&
          doc.block[first].box.background == 0x123456 &&
          (second < 0 || !doc.block[second].box.has_background) &&
          (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "the background shorthand keeps its colour and reports a picture alone");
    read_css("<p style='font-size:small'>Small</p><p>Usual</p><p style='font-size:x-large'>Big</p>");
    check(word("Small") && word("Usual") && word("Big") &&
          tiku_measure_height(word("Small")->face) <= tiku_measure_height(word("Usual")->face) &&
          tiku_measure_height(word("Big")->face) > tiku_measure_height(word("Usual")->face) &&
          !(doc.notices & TIKU_DOC_CSS_UNSUPPORTED), "font size keywords are read");
    read_css("<p style='font-size:small'>Small</p><p style='font-size:xx-small'>Least</p>"
             "<p style='font-size:x-small'>Less</p><p style='font-size:large'>Large</p>"
             "<p style='font-size:x-large'>Larger</p><p style='font-size:xx-large'>Most</p>"
             "<div style='font-size:32px'><p style='font-size:smaller'>Down</p>"
             "<p style='font-size:larger'>Up</p><p style='font-size:small'>Root</p></div>");
    check(word("Small")->font.scale == 13 * 65536 / 16 && word("Least")->font.scale == 9 * 65536 / 16 &&
          word("Less")->font.scale == 10 * 65536 / 16 && word("Large")->font.scale == 18 * 65536 / 16 &&
          word("Larger")->font.scale == 24 * 65536 / 16 && word("Most")->font.scale == 32 * 65536 / 16,
          "each size keyword is its share of the root size");
    check(word("Down")->font.scale == 0 && word("Down")->font.offset == 26 * 65536 &&
          word("Up")->font.offset == 38 * 65536 && word("Root")->font.scale == 13 * 65536 / 16,
          "smaller and larger are shares of the size in force");
    read_css("<div style='background:url(x.png) rgb(10, 20, 30)'><p>Spaced</p></div>");
    first = -1;
    for (int i = 0; i < doc.nblock && first < 0; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) first = i;
    check(first >= 0 && doc.block[first].box.has_background &&
          doc.block[first].box.background == 0x0a141e,
          "the background shorthand reads a colour written with blanks inside");
    read_css("<div style='background:linear-gradient(red , blue)'><p>Blend</p></div>"
             "<p>Next</p>");
    first = -1;
    for (int i = 0; i < doc.nblock && first < 0; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) first = i;
    check((first < 0 || !doc.block[first].box.has_background) &&
          (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "a colour inside a gradient is not the background's colour");
    read_css("<style>.a{background:red}.b{background:none}</style>"
             "<div class='a'><p>Kept</p></div><div class='a b'><p>Bare</p></div>");
    first = second = -1;
    for (int i = 0; i < doc.nblock; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) {
        if (first < 0) first = i; else if (second < 0) second = i;
    }
    check(first >= 0 && doc.block[first].box.has_background &&
          (second < 0 || !doc.block[second].box.has_background) &&
          !(doc.notices & TIKU_DOC_CSS_UNSUPPORTED), "background:none takes a background away");
    read_css("<div style='background-color:url(x.png) red'><p>Strict</p></div>");
    first = -1;
    for (int i = 0; i < doc.nblock && first < 0; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) first = i;
    check((first < 0 || !doc.block[first].box.has_background) &&
          (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "background-color reads one colour and no layers");
    read_css("<p style='font-size:smallish'>Odd</p>");
    check((doc.notices & TIKU_DOC_CSS_UNSUPPORTED) != 0, "an unknown size keyword is reported");
}

/** @brief Presentation attributes, which any rule of a sheet overrides. */
static void hints(void)
{
    read_css("<p><font color='#ff0000'>Hash</font> <font color='00ff00'>Bare</font> "
             "<font color='blue'>Name</font> <font color='nonsense'>None</font></p>");
    check(colored("Hash", 0xff0000) && colored("Bare", 0x00ff00) && colored("Name", 0x0000ff) &&
          plain("None") && !doc.notices, "font takes a colour with or without its '#'");
    read_css("<style>font{color:blue}</style><p><font color='red'>Ruled</font> "
             "<font color='red' style='color:green'>Styled</font></p>");
    check(colored("Ruled", 0x0000ff) && colored("Styled", 0x008000),
          "a sheet's rule and a style attribute override a presentation attribute");
    read_css("<body text='#00ff00'><p>Body</p></body>");
    check(colored("Body", 0x00ff00), "the body's text attribute colours the page's words");
    read_css("<p><font size='1'>Tiny</font> <font size='3'>Middle</font> "
             "<font size='6'>Huge</font> <font size='+2'>Up</font> <font size='-9'>Down</font></p>");
    check(tiku_measure_height(word("Tiny")->face) < tiku_measure_height(word("Huge")->face) &&
          tiku_measure_height(word("Middle")->face) < tiku_measure_height(word("Huge")->face) &&
          tiku_measure_height(word("Up")->face) > tiku_measure_height(word("Middle")->face) &&
          word("Down")->face == word("Tiny")->face,
          "font sizes one to seven, and those told from three, choose a face");
    tiku_doc_read(&doc, "<center>Middle</center><p align='right'>Right</p>"
                        "<div align='center'><p>Held</p></div><p align='left'>Left</p>"
                        "<h2 align='center'>Head</h2>");
    tiku_doc_layout(&doc, 400);
    tiku_rect_t middle = placed("Middle"), right = placed("Right"), held = placed("Held");
    tiku_rect_t left = placed("Left"), head = placed("Head");
    check(middle.x == (400-middle.w)/2 && right.x+right.w == 400 && held.x == (400-held.w)/2 &&
          left.x == 0 && head.x == (400-head.w)/2,
          "center and the align attribute place the words of their element");
    read_css("<style>p{text-align:left}</style><center><p>Sheet</p></center>");
    check(placed("Sheet").x == 0, "a rule's alignment overrides center");
    read_css("<table><tr><td width='120'>Told</td><td>Rest</td></tr></table>"
             "<table width='50%'><tr><td>Half</td></tr></table>");
    int told = -1, half = -1;
    for (int i = 0; i < doc.nblock; i++) {
        if (doc.block[i].kind == TIKU_DOC_BLOCK_CELL && told < 0) told = i;
        if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX) half = i;
    }
    check(told >= 0 && doc.block[told].box.width.unit == TIKU_DOC_PX && half >= 0 &&
          doc.block[half].w == 200, "width on a cell and on a table is a length");
    read_css("<table><tr><td height='40'>Tall</td></tr><tr><td>Next</td></tr></table>"
             "<p height='40'>Not</p>");
    check(placed("Next").y - placed("Tall").y >= 40 && !doc.notices,
          "height on a cell is the least it is tall, and is read nowhere else");
    read_css("<p><b style='margin-right:5px'>Site</b><a href='x'>new</a></p>"
             "<p><b>Tight</b><a href='x'>join</a></p>"
             "<p><a href='x'>lead</a><b style='margin-left:5px'>Trail</b></p>");
    int space = tiku_measure_width(word("Site")->face, " ");
    check(space > 0 &&
          placed("new").x == tiku_measure_width(word("Site")->face, "Site")+space &&
          placed("join").x == tiku_measure_width(word("Tight")->face, "Tight") &&
          placed("Trail").x+placed("Trail").w ==
              tiku_measure_width(word("lead")->face, "lead")+space+
              tiku_measure_width(word("Trail")->face, "Trail"),
          "an inline element's side margin is a space beside its words");
    read_css("<p><b style='margin-right:5px'>Solo</b></p><p><b style='margin-left:5px'>Lead</b></p>");
    check(placed("Solo").w == tiku_measure_width(word("Solo")->face, "Solo") &&
          placed("Lead").x == 0,
          "a side margin at a line's edge adds no space");
}

/** @brief Unsupported CSS and limits leave document text available. */
static void limits(void)
{
    read_css("<style>@import url('https://invalid/remote.css');"
             "p { unknown-property: value; color:red; }</style><p>Retained</p>");
    check(colored("Retained", 0xff0000) && (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "unsupported rules and declarations report loss without dropping text");
    read_css("<style>p + span {color:red} p {color:blue}</style><p>Kept</p>");
    check(colored("Kept", 0x0000ff) && (doc.notices & TIKU_DOC_CSS_UNSUPPORTED),
          "unsupported selectors do not prevent following rules");
    read_css("<p style='color:not-a-color;text-decoration:blink'>Visible</p>");
    check(word("Visible") && doc.notices && tiku_doc_check(&doc),
          "unsupported values retain consistent document text");
    char html[12000]; size_t at = 0;
    at += (size_t)snprintf(html+at, sizeof html-at, "<style>");
    for (int i = 0; i < TIKU_DOC_CSS_RULES_MAX+5; i++)
        at += (size_t)snprintf(html+at, sizeof html-at, ".n%d{color:red}", i);
    snprintf(html+at, sizeof html-at, "</style><p>Tail</p>");
    read_css(html);
    check(word("Tail") && (doc.notices & TIKU_DOC_CSS_LIMIT) && !doc.full,
          "CSS rule limits report style loss separately from text capacity");
    char *large = malloc(60000);
    check(large != NULL, "inline budget fixture allocated");
    if (large) {
        at = 0;
        for (int i = 0; i < 200; i++)
            at += (size_t)snprintf(large+at, 60000-at,
                    "<p style='color:red;%0190d'>X</p>", i);
        read_css(large);
        check(doc.nblock == 200 && !doc.full && (doc.notices & TIKU_DOC_CSS_LIMIT),
              "inline CSS byte limits preserve document text");
        free(large);
    }
    read_css("<p>Reset</p>");
    check(!tiku_doc_notices(&doc), "rereading clears earlier conversion notices");
}

/** @brief Exercise exact-length truncated CSS and HTML buffers. */
static void truncated(void)
{
    static const char *samples[] = {
        "<style>/*comment*/p{color:red!important;text-decoration:underline}</style><p>x</p>",
        "<style>@media x {p{color:red}} p {color:blue}</style><p>x</p>",
        "<style>p{unknown:'a;{x}';color:red;/*unterminated",
        "<p style='color:#12;text-decoration:underline line-through'>x</p>",
        "<style>p,,.x{color:blue}#x {color:inherit}</style>"
    };
    int consistent = 1;
    for (size_t i = 0; i < sizeof samples/sizeof samples[0]; i++) {
        size_t length = strlen(samples[i]);
        for (size_t n = 0; n <= length; n++) {
            char *prefix = malloc(n+1);
            if (!prefix) { consistent = 0; break; }
            memcpy(prefix,samples[i],n); prefix[n] = 0;
            read_css(prefix); consistent &= tiku_doc_check(&doc);
            free(prefix);
        }
    }
    check(consistent, "truncated CSS and quoted values preserve table invariants");
}

int main(void)
{
    tiku_doc_init(&doc); tiku_font_set_size(12);
    cascade(); inheritance(); painting(); attribute_references(); limits(); truncated();
    selectors(); units(); hints();
    printf("CSS: %d failure(s)\n", failures);
    return failures != 0;
}
