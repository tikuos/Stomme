/*
 * TikuOS Interface Kit.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * test_doc_page_tables.c - pages arranged with tables: nesting, layout
 * tables, presentation attributes, placeholders and legible ink.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tiku_doc_paint.h"
#include "tiku_font.h"

static tiku_doc_t doc;
static int failures;

/** @brief Record an assertion while retaining subsequent checks. */
static void check(int condition, const char *message)
{
    printf("[%s] page tables %s\n", condition ? "PASS" : "FAIL", message);
    failures += !condition;
}

/** @brief Parse and lay out a page at the requested width. */
static void read_page(const char *source, int width)
{
    tiku_doc_read(&doc, source);
    tiku_doc_layout(&doc, width);
}

/** @brief The first laid piece whose words hold @p word, or -1. */
static int piece_of(const char *word)
{
    char text[128];

    for (int i = 0; i < doc.npiece; i++) {
        int n = doc.piece[i].len < 127 ? doc.piece[i].len : 127;

        memcpy(text, doc.text + doc.piece[i].off, (size_t)n);
        text[n] = 0;
        if (strstr(text, word)) return i;
    }
    return -1;
}

/** @brief Where @p word is laid; an empty rectangle when it is not. */
static tiku_rect_t at(const char *word)
{
    int p = piece_of(word);

    return p < 0 ? (tiku_rect_t){0, 0, 0, 0} : tiku_doc_piece_rect(&doc, p);
}

/** @brief The cell whose own words hold @p word, or -1. */
static int cell(const char *word)
{
    for (int i = 0; i < doc.nblock; i++) {
        const tiku_doc_block_t *b = &doc.block[i];

        if (b->kind != TIKU_DOC_BLOCK_CELL) continue;
        for (int k = 0; k < b->nrun; k++)
            if (strstr(doc.text + doc.run[b->run0 + k].off, word)) return i;
    }
    return -1;
}

/** @brief The @p n th table box of the page, or -1. */
static int table(int n)
{
    for (int i = 0; i < doc.nblock; i++)
        if (doc.block[i].kind == TIKU_DOC_BLOCK_BOX &&
            (doc.block[i].flags & TIKU_DOC_BLOCK_TABLE) && n-- == 0) return i;
    return -1;
}

/** @brief The colour drawn at (@p x, @p y) of the page on @p s, whose
 *         page begins at (10, 10). */
static uint32_t pixel(const tiku_surface_t *s, int x, int y)
{
    return s->px[(10 + y) * s->w + 10 + x] & 0xffffffu;
}

/** @brief How many pixels of @p r, drawn at (10, 10), are @p colour. */
static int count(const tiku_surface_t *s, tiku_rect_t r, uint32_t colour)
{
    int n = 0;

    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) n += pixel(s, x, y) == colour;
    return n;
}

/** @brief How many pixels of @p r are near white (@p light) or near
 *         black. */
static int shade(const tiku_surface_t *s, tiku_rect_t r, int light)
{
    int n = 0;

    for (int y = r.y; y < r.y + r.h; y++)
        for (int x = r.x; x < r.x + r.w; x++) {
            uint32_t p = pixel(s, x, y);
            unsigned red = (p >> 16) & 255u, green = (p >> 8) & 255u, blue = p & 255u;

            n += light ? red > 200u && green > 200u && blue > 200u
                       : red < 80u && green < 80u && blue < 80u;
        }
    return n;
}

/** @brief The first block of @p kind whose own words hold @p word, or -1. */
static int block_of(int kind, const char *word)
{
    for (int i = 0; i < doc.nblock; i++) {
        const tiku_doc_block_t *b = &doc.block[i];

        if (b->kind != kind) continue;
        for (int k = 0; k < b->nrun; k++)
            if (strstr(doc.text + doc.run[b->run0 + k].off, word)) return i;
    }
    return -1;
}

/** @brief How many cells the page holds. */
static int cells(void)
{
    int n = 0;

    for (int i = 0; i < doc.nblock; i++) n += doc.block[i].kind == TIKU_DOC_BLOCK_CELL;
    return n;
}

/** @brief A page in the shape of a link list: a centred table of a bar, a
 *         gap and a table of numbered entries. */
static const char *const site =
    "<body bgcolor='#ffffff'><center>"
    "<table id='main' border='0' cellpadding='0' cellspacing='0' width='80%' bgcolor='#f0f0e0'>"
    "<tr><td bgcolor='#cc2200'>"
    "<table border='0' cellpadding='0' cellspacing='0' width='100%' style='padding:2px'><tr>"
    "<td style='width:18px;padding-right:4px'><img src='mark.svg' width='18' height='18'></td>"
    "<td><b><a href='/'>Site</a></b> <a href='/new'>newest</a></td>"
    "<td style='text-align:right;padding-right:4px'><a href='/in'>enter</a></td>"
    "</tr></table></td></tr>"
    "<tr style='height:10px'></tr>"
    "<tr><td><table border='0' cellpadding='0' cellspacing='0'>"
    "<tr><td align='right' valign='top'>1.</td><td><a href='/a'>First entry</a></td></tr>"
    "<tr><td></td><td>ten points</td></tr>"
    "<tr style='height:5px'></tr>"
    "<tr><td align='right'>2.</td><td><a href='/b'>Second entry</a></td></tr>"
    "</table></td></tr></table></center></body>";

/** @brief Cells that hold tables, and tables that only arrange. */
static void nesting(void)
{
    read_page(site, 600);
    int main_box = table(0), bar = table(1), list = table(2);
    check(main_box >= 0 && bar >= 0 && list >= 0 && tiku_doc_check(&doc) &&
          !(tiku_doc_notices(&doc) & TIKU_DOC_TABLE_FALLBACK),
          "tables inside cells are kept as tables");
    if (main_box < 0 || bar < 0 || list < 0) return;
    tiku_rect_t m = tiku_doc_block_rect(&doc, main_box);
    tiku_rect_t b = tiku_doc_block_rect(&doc, bar);
    tiku_rect_t l = tiku_doc_block_rect(&doc, list);
    check(m.w == 480 && m.x == 60, "a table takes its width attribute and its centre");
    check(b.x == m.x && b.w == m.w && b.y == m.y,
          "a table as wide as its cell fills the cell");
    check(l.x == m.x && l.w < m.w / 2 && l.y >= b.y + b.h + 10,
          "a layout table without a width is as wide as its cells");
    tiku_rect_t one = at("1."), first = at("First"), ten = at("ten points");
    tiku_rect_t two = at("2."), second = at("Second");
    check(one.w && first.w && one.y == first.y && one.x + one.w <= first.x &&
          first.x >= l.x && first.x + first.w <= l.x + l.w,
          "the cells of one row of an inner table stand side by side");
    check(ten.x == first.x && ten.y == first.y + first.h,
          "a layout table leaves no room between its rows");
    check(two.y == ten.y + ten.h + 5 && second.y == two.y,
          "an empty row keeps the height it is told");
    check(one.x + one.w == two.x + two.w && one.x + one.w == first.x,
          "cells aligned right end where their column ends");
    tiku_rect_t site_word = at("Site"), enter = at("enter");
    check(site_word.x >= b.x + 2 + 18 + 4 && site_word.y >= b.y + 2 &&
          site_word.y < b.y + b.h,
          "a picture without pixels keeps the room its attributes tell");
    check(enter.x + enter.w == b.x + b.w - 2 - 4 && enter.y == site_word.y,
          "a cell told to align right puts its words at its right edge");
    check(first.y - (b.y + b.h) == 10, "a row with only a height is that tall");
    tiku_doc_hit_t hit = tiku_doc_hit(&doc, second.x + 3, second.y + 3);
    check(hit.kind == TIKU_DOC_HIT_LINK &&
          !strcmp(tiku_doc_link_href(&doc, hit.link), "/b"),
          "a link in an inner table is hit where it is laid");
    tiku_doc_layout(&doc, 90);
    check(tiku_doc_check(&doc), "nested tables stay valid on a narrow page");
    for (size_t n = 0; n <= strlen(site); n += 7) {
        static char prefix[2048];
        memcpy(prefix, site, n);
        prefix[n] = 0;
        tiku_doc_read(&doc, prefix);
        tiku_doc_layout(&doc, n % 3 ? 600 : 70);
        if (!tiku_doc_check(&doc)) { check(0, "every prefix of nested tables lays out"); return; }
    }
    check(1, "every prefix of nested tables lays out");
}

/** @brief The deepest nesting kept, and what is past it. */
static void depth(void)
{
    static char page[4096];
    size_t n = 0;

    for (int i = 0; i < 12; i++)
        n += (size_t)sprintf(page + n, "<table border='0'><tr><td>L%d ", i);
    n += (size_t)sprintf(page + n, "core");
    for (int i = 0; i < 12; i++) n += (size_t)sprintf(page + n, "</td></tr></table>");
    sprintf(page + n, "<p>After</p>");
    read_page(page, 500);
    tiku_rect_t core = at("core"), after = at("After");
    check(tiku_doc_check(&doc) && core.w && after.w && after.y >= core.y + core.h &&
          (tiku_doc_notices(&doc) & TIKU_DOC_TABLE_FALLBACK),
          "tables nested past the kept depth lay out and are reported");
    read_page("<table border='0'><tr><td>A<table border='0'><tr><td>B</td></tr></table>"
              "</td><td>C</td></tr></table><p>After</p>", 400);
    tiku_rect_t a = at("A"), b = at("B"), c = at("C");
    after = at("After");
    check(tiku_doc_check(&doc) && b.y >= a.y + a.h && c.y == a.y && c.x > b.x + b.w - 1 &&
          after.y >= b.y + b.h,
          "the cell after one that holds a table is beside it, in the outer row");
}

/** @brief Ruled tables keep their rules; layout tables have none. */
static void rules(void)
{
    static const char *const rows = "<tr><td>one</td></tr><tr><td>two</td></tr></table>";
    static char page[512];
    tiku_surface_t *s = tiku_surface_new(320, 200, 0);
    int ruled[3];
    static const char *const opening[3] = {
        "<table>", "<table border='1'>", "<table border='0'>"
    };

    if (!s) { check(0, "rule surface allocated"); return; }
    for (int i = 0; i < 3; i++) {
        snprintf(page, sizeof page, "<body bgcolor='#ffffff'>%s%s", opening[i], rows);
        read_page(page, 300);
        tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 180}, NULL);
        tiku_rect_t one = at("one"), two = at("two");
        tiku_rect_t between = {0, one.y + one.h, 300, two.y - (one.y + one.h)};
        ruled[i] = between.h > 0 &&
                   count(s, between, 0xffffffu) < between.w * between.h;
    }
    check(ruled[0] && ruled[1], "a table with no border attribute or a border keeps its row rules");
    check(!ruled[2], "a table with border 0 draws no rules");
    read_page("<table cellspacing='0' cellpadding='0'><tr><td>one</td><td>two</td></tr></table>", 300);
    check(table(0) >= 0 && (doc.block[table(0)].flags & TIKU_DOC_BLOCK_LAYOUT) &&
          at("two").x == at("one").x + at("one").w,
          "cellpadding and cellspacing of zero with no border leave no gap");
    read_page("<table border='0' cellspacing='7' cellpadding='3'><tr><td>one</td><td>two</td></tr></table>", 300);
    check(at("two").x - (at("one").x + at("one").w) == 3 + 7 + 3 && at("one").x == 3,
          "cellpadding is inside each cell and cellspacing between them");
    read_page("<table border='1' cellspacing='0'><tr><td>one</td></tr></table>", 300);
    check(table(0) >= 0 && !(doc.block[table(0)].flags & TIKU_DOC_BLOCK_LAYOUT),
          "a table with a border is not a layout table");
    tiku_surface_free(s);
}

/** @brief Grounds from attributes and the body, and words drawn legibly. */
static void grounds(void)
{
    tiku_surface_t *s = tiku_surface_new(320, 240, 0);

    if (!s) { check(0, "ground surface allocated"); return; }
    read_page("<body bgcolor='#102030'><table border='0' cellpadding='4' cellspacing='0' "
              "width='200' bgcolor='#f0f0e0'><tr><td bgcolor='cc2200'>Bar</td></tr>"
              "<tr bgcolor='#00aa00'><td>Row</td><td>Mate</td></tr>"
              "<tr><td>Plain</td><td>Other</td></tr></table></body>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    tiku_rect_t bar = at("Bar"), row = at("Row"), plain = at("Plain");
    check(doc.has_ground && doc.ground == 0x102030u &&
          pixel(s, 250, 5) == 0x102030u && pixel(s, 250, 200) == 0x102030u,
          "the body's ground fills the page, past its last line");
    check(pixel(s, bar.x - 2, bar.y + 1) == 0xcc2200u,
          "a cell takes a bgcolor written without its '#'");
    check(pixel(s, row.x - 2, row.y + 1) == 0x00aa00u &&
          pixel(s, at("Mate").x - 2, row.y + 1) == 0x00aa00u &&
          at("Mate").x == at("Other").x && at("Mate").y == row.y,
          "a row's bgcolor is the ground of its cells, which keep their columns");
    check(pixel(s, plain.x - 2, plain.y + 1) == 0xf0f0e0u && pixel(s, 199, plain.y + 1) == 0xf0f0e0u &&
          pixel(s, 201, plain.y + 1) == 0x102030u,
          "a table's bgcolor fills its width and no more");
    read_page("<p>Theme</p>", 300);
    check(!doc.has_ground, "a page that names no ground has none");

    /* White words on the white ground of a cell, and the same words
     * coloured so that they can be read. */
    read_page("<table border='0'><tr><td bgcolor='#ffffff'><font color='#fefefe'>Ghost</font> "
              "<font color='#cc0000'>Clear</font></td></tr></table>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    tiku_rect_t ghost = at("Ghost"), clear = at("Clear");
    int dark = 0, red = 0;
    for (int y = ghost.y; y < ghost.y + ghost.h; y++)
        for (int x = ghost.x; x < ghost.x + ghost.w; x++) {
            uint32_t p = pixel(s, x, y);
            dark += ((p >> 16) & 255u) < 80u && ((p >> 8) & 255u) < 80u && (p & 255u) < 80u;
        }
    for (int y = clear.y; y < clear.y + clear.h; y++)
        for (int x = clear.x; x < clear.x + clear.w; x++) {
            uint32_t p = pixel(s, x, y);
            red += ((p >> 16) & 255u) > 150u && ((p >> 8) & 255u) < 80u && (p & 255u) < 80u;
        }
    check(dark > 8, "words the colour of their ground are drawn dark on a light ground");
    check(red > 8, "words that can be told from their ground keep their colour");
    read_page("<table border='0'><tr><td bgcolor='#101010'><font color='#181818'>Night</font>"
              "</td></tr></table>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    tiku_rect_t night = at("Night");
    int light = 0;
    for (int y = night.y; y < night.y + night.h; y++)
        for (int x = night.x; x < night.x + night.w; x++) {
            uint32_t p = pixel(s, x, y);
            light += ((p >> 16) & 255u) > 200u && ((p >> 8) & 255u) > 200u && (p & 255u) > 200u;
        }
    check(light > 8, "words the colour of their ground are drawn light on a dark ground");

    /* Words of no colour of their own on a ground the page names. */
    read_page("<body bgcolor='#000090'><p>Dusk</p></body>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    check(shade(s, at("Dusk"), 1) > 8 && shade(s, at("Dusk"), 0) == 0,
          "plain words on the body's dark ground are drawn light");
    read_page("<table border='0'><tr><td bgcolor='#000090'><p>Deep</p><div><p>Deeper</p></div>"
              "</td><td>Day</td></tr></table>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    check(shade(s, at("Deep"), 1) > 8 && shade(s, at("Deeper"), 1) > 8 &&
          shade(s, at("Deep"), 0) == 0 && shade(s, at("Deeper"), 0) == 0,
          "plain words in blocks inside a dark cell are drawn light");
    check(shade(s, at("Day"), 0) > 8, "and those of the cell beside it stay dark");
    /* Words the page colours, on the ground the theme gives a page. */
    read_page("<p><font color='#ffffff'>Pale</font> <font color='#cc0000'>Rose</font></p>", 300);
    tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 220}, NULL);
    check(shade(s, at("Pale"), 0) > 8,
          "words the page colours as the theme's ground are drawn dark");
    red = 0;
    clear = at("Rose");
    for (int y = clear.y; y < clear.y + clear.h; y++)
        for (int x = clear.x; x < clear.x + clear.w; x++) {
            uint32_t p = pixel(s, x, y);
            red += ((p >> 16) & 255u) > 150u && ((p >> 8) & 255u) < 80u && (p & 255u) < 80u;
        }
    check(red > 8, "and those it colours apart from that ground keep their colour");
    tiku_surface_free(s);
}

/** @brief Pictures with no pixels, and words that share a line. */
static void placeholders(void)
{
    tiku_surface_t *s = tiku_surface_new(320, 200, 0);

    read_page("<body bgcolor='#ffffff'><p>Above</p><img src='a.svg' width='40' height='30'>"
              "<p>Below</p></body>", 300);
    tiku_rect_t above = at("Above"), below = at("Below");
    int image = -1;
    for (int i = 0; i < doc.nblock; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_IMAGE) image = i;
    check(image >= 0 && below.y - (above.y + above.h) >= 30 && tiku_doc_check(&doc),
          "a picture with no pixels and no words keeps its told height");
    if (s && image >= 0) {
        tiku_rect_t r = tiku_doc_block_rect(&doc, image);
        tiku_doc_draw(s, &doc, (tiku_rect_t){10, 10, 300, 180}, NULL);
        tiku_rect_t around = {r.x, r.y - 4, r.w + 4, r.h + 4};
        check(r.w == 40 && r.h >= 30 && count(s, around, 0xffffffu) == around.w * around.h,
              "its room is left empty, with no frame in it or around it");
    }
    read_page("<body bgcolor='#ffffff'><p>Above</p><p>Below</p></body>", 300);
    int bare = at("Below").y;
    read_page("<body bgcolor='#ffffff'><p>Above</p><img src='a.svg'><p>Below</p></body>", 300);
    check(at("Below").y == bare && below.y >= bare + 30 && tiku_doc_check(&doc),
          "a picture with no pixels, no words and no size takes no room");
    read_page("<body bgcolor='#ffffff'><p>Above</p><img src='a.svg' width='40'><p>Below</p></body>", 300);
    check(at("Below").y == bare, "nor does one told a width and no height");
    read_page("<p>Above</p><img src='a.svg' width='2000' height='10'><p>Below</p>", 300);
    image = -1;
    for (int i = 0; i < doc.nblock; i++) if (doc.block[i].kind == TIKU_DOC_BLOCK_IMAGE) image = i;
    check(image >= 0 && doc.block[image].nline == 1 &&
          doc.line[doc.block[image].line0].w == 300 && tiku_doc_check(&doc),
          "a told width past the page's is the page's");
    read_page("<table border='0' cellpadding='0' cellspacing='0'><tr>"
              "<td><img src='s.gif' width='40' height='1'></td><td>Beside</td></tr></table>", 300);
    check(at("Beside").x == 40 && tiku_doc_check(&doc),
          "a picture with no pixels keeps its told width as its column's");
    read_page("<p>Above</p><img src='a.svg' alt='A drawing'><p>Below</p>", 300);
    check(at("A drawing").w > 0, "a picture with no pixels shows its words");

    /* "(longsitename.example)" is one word of three runs: at each width
     * where it does not fit after the words before it, it moves whole. */
    static const char *const sentence =
        "<p>Some words before (<a href='#x'>longsitename.example</a>)</p>";
    int wrapped = 0, whole = 1;
    read_page(sentence, 2000);
    /* The word's width: its name between two brackets of one width. */
    int word = at("longsitename").w + 2 * at(")").w;
    for (int width = word; width < 400; width += 2) {
        read_page(sentence, width);
        tiku_rect_t open = at("("), name = at("longsitename"), close = at(")");
        if (name.y == at("Some").y) break;
        wrapped++;
        whole &= open.y == name.y && close.y == name.y && open.x == 0 &&
                 open.x + open.w == name.x && name.x + name.w == close.x;
    }
    check(wrapped > 5 && whole, "a word of several runs is not broken between them");
    read_page(sentence, word - 10);
    check(at("(").y == at("longsitename").y && at("longsitename").x == at("(").w &&
          tiku_doc_check(&doc),
          "a word wider than the line is cut after its first run, not before it");
    /* A line that is one word of two runs has no place to break before
     * the second: the second is cut where the line ends. */
    read_page("<p><b>aaaaaaaa</b><i>bbbbbbbb</i></p>", 2000);
    int half = at("aaaaaaaa").w;
    read_page("<p><b>aaaaaaaa</b><i>bbbbbbbb</i></p>", half + half / 2);
    check(doc.nline == 2 && at("b").y == at("aaaaaaaa").y && at("b").x == half &&
          tiku_doc_check(&doc), "a line of one unbroken word is filled before it is cut");
    /* A word of three runs moves whole when its last does not fit. */
    static const char *const triple = "<p>xx <b>aa</b><i>bb</i><u>cccccccccccc</u></p>";
    read_page(triple, 2000);
    int fits = at("cccccccccccc").x + at("cccccccccccc").w;
    read_page(triple, fits - 4);
    check(doc.nline == 2 && at("aa").x == 0 && at("aa").y == at("cccccccccccc").y &&
          at("bb").y == at("aa").y && at("bb").x == at("aa").w &&
          at("cccccccccccc").x == at("aa").w + at("bb").w &&
          at("xx").y < at("aa").y && tiku_doc_check(&doc),
          "a word of three runs is carried whole to the next line");
    /* The line the word left is as wide as the words that stay: a
     * centred line is centred on them. */
    read_page("<p align='center'>Some words before</p>", 200);
    int centred = at("Some").x;
    read_page("<p align='center'>Some words before (<a href='#x'>longsitename.example</a>)</p>", 200);
    check(centred > 0 && at("Some").x == centred && at("(").y > at("Some").y,
          "the line a word left is centred on the words that stay");
    /* More runs than a line carries: the word breaks before its last. */
    read_page("<p>xx <b>a</b><i>b</i><b>c</b><i>d</i><b>e</b><i>f</i><b>g</b><i>h</i><b>k</b>"
              "<u>mmmmmmmmmmmm</u></p>", 2000);
    fits = at("mmmmmmmmmmmm").x + at("mmmmmmmmmmmm").w;
    read_page("<p>xx <b>a</b><i>b</i><b>c</b><i>d</i><b>e</b><i>f</i><b>g</b><i>h</i><b>k</b>"
              "<u>mmmmmmmmmmmm</u></p>", fits - 4);
    check(doc.nline == 2 && at("k").y == at("xx").y && at("mmmmmmmmmmmm").y > at("xx").y &&
          at("mmmmmmmmmmmm").x == 0 && tiku_doc_check(&doc),
          "a word of more runs than a line carries breaks before its last");
    read_page("<p>aaaa <b>bb</b><i>cc</i><b>dd</b> eeee</p>", 300);
    check(at("bb").y == at("aaaa").y && at("eeee").y == at("aaaa").y && doc.nline == 1,
          "runs that fit stay on the line they began");
    if (s) tiku_surface_free(s);
}

/** @brief @p n layout tables, each in the cell of the one before it,
 *         with @p beside in the outermost row after them. */
static void nest(char *page, int n, const char *beside)
{
    size_t at = 0;

    for (int i = 0; i < n; i++)
        at += (size_t)sprintf(page + at, "<table border='0'><tr><td>L%d ", i);
    at += (size_t)sprintf(page + at, "core");
    for (int i = 0; i < n - 1; i++) at += (size_t)sprintf(page + at, "</td></tr></table>");
    sprintf(page + at, "</td><td>%s</td></tr></table><p>After</p>", beside);
}

/** @brief Heights, widths and places that attributes and rows tell. */
static void told(void)
{
    static char page[4096];
    int line;

    read_page("<p>One</p>", 300);
    line = doc.line[0].h;
#define TIGHT "<table border='0' cellpadding='0' cellspacing='0'"
    read_page(TIGHT "><tr><td>A</td></tr><tr><td></td></tr><tr><td>B</td></tr></table>", 300);
    check(at("B").y == at("A").y + line && cells() == 3,
          "an empty row of a layout table with no height takes none");
    read_page("<table border='1'><tr><td>A</td></tr><tr><td></td></tr><tr><td>B</td></tr></table>", 300);
    check(at("B").y >= at("A").y + 2 * line, "an empty row of a ruled table is a line tall");
    read_page(TIGHT "><tr><td height='60'>A</td></tr><tr><td>B</td></tr></table>", 300);
    check(at("B").y == at("A").y + 60, "a cell is as tall as its height attribute tells");
    read_page(TIGHT "><tr><td height='100%' width='200'>A</td></tr><tr><td>B</td></tr></table>", 300);
    check(at("B").y == at("A").y + line, "a height in percent is not read");
    read_page(TIGHT "><tr height='30'><td>A</td></tr><tr><td>B</td></tr></table>", 300);
    check(cells() == 2 && at("B").y == 30,
          "a row with a height and a cell is that tall, and is left no cell more");
    read_page(TIGHT "><tr height='30'></tr><tr></tr><tr><td>B</td></tr></table>", 300);
    check(cells() == 2 && at("B").y == 30, "an empty row after one with a height has none");
    read_page(TIGHT "><tr><td><p style='margin:0'>Short</p></td>"
              "<td>one<br>two<br>three<br>four</td></tr></table>", 300);
    int para = block_of(TIKU_DOC_BLOCK_P, "Short");
    check(para >= 0 && doc.block[para].h == line && at("four").y == 3 * line,
          "a block inside a cell keeps its own height in a taller row");

    read_page("<div style='height:100px'>In</div><p>After</p>", 300);
    check(at("After").y >= 100 && at("After").y < 100 + 2 * line,
          "a block is as tall as its height tells");
    read_page("<div style='height:5px'>a<br>b<br>c</div><p style='margin:0'>After</p>", 300);
    check(at("After").y == 3 * line, "and taller when its words need it");

    read_page(TIGHT " width='150%'><tr><td>A</td></tr></table>", 300);
    check(table(0) >= 0 && doc.block[table(0)].w == 300, "a width past 100% is 100%");
    read_page(TIGHT "><tr><td>Two words</td></tr></table>", 300);
    int fit = doc.block[table(0)].w;
    static const struct { const char *width; int w; } lengths[] = {
        {"120", 120}, {" 120 ", 120}, {"120px", 120}, {"120abc", 120}, {"120.7", 120},
        {"50%", 150}, {"50.5%", 150}, {"50 %", 50}, {"0", 0}, {"abc", 0}, {"", 0}, {"-40", 0},
        {"99999", 0}
    };
    for (size_t i = 0; i < sizeof lengths / sizeof lengths[0]; i++) {
        char message[96];

        sprintf(page, TIGHT " width='%s'><tr><td>Two words</td></tr></table>", lengths[i].width);
        read_page(page, 300);
        sprintf(message, "a table of width '%s' is %s", lengths[i].width,
                lengths[i].w ? "that wide" : "as wide as its cells");
        check(doc.block[table(0)].w == (lengths[i].w ? lengths[i].w : fit) && fit < 100 &&
              (lengths[i].w || doc.nline == 1), message);
    }

    read_page(TIGHT " width='100' align='center'><tr><td>A</td></tr></table>", 300);
    check(doc.block[table(0)].x == 100, "a table with align=center is centred");
    read_page("<center>" TIGHT " width='100'><tr><td>A</td></tr></table></center>", 300);
    check(doc.block[table(0)].x == 100 && at("A").x == 100,
          "a table inside <center> is centred, and its words begin at its left");
    read_page("<center>" TIGHT " width='100' style='margin-left:0'><tr><td>A</td></tr></table>"
              "</center>", 300);
    check(doc.block[table(0)].x == 0, "a margin the page's styles give a table is kept");
    read_page("<center><p align='bogus'>Mid</p><p align='left'>Left</p><p align='RIGHT'>Right</p>"
              "</center>", 300);
    check(at("Mid").x > 100 && at("Mid").x < 200 && at("Left").x == 0 &&
          at("Right").x + at("Right").w == 300,
          "align is read as left, center or right, and anything else is not read");

    /* A cell outside any table, and what follows it. */
    read_page("<td>Top</td>", 300);
    check(cell("Top") >= 0 && doc.block[cell("Top")].y == 0,
          "a cell that begins the page begins at its top");
    read_page("<td style='padding-left:30px'><p>Inside</p></td><p>After</p>", 300);
    check(at("Inside").x == 30 && at("After").x == 0 && at("After").y > at("Inside").y,
          "the block after a cell that holds blocks begins at the page's left");
    read_page("<table border='1'><tr><td style='padding-left:30px'><p>Aaaaaaaaaaaaaaaa</p></td>"
              "<td>Bbbbbbbbbbbbbbbb</td><td>Cccccccccccccccc</td></tr></table>", 30);
    check((tiku_doc_notices(&doc) & TIKU_DOC_TABLE_FALLBACK) && cell("Bbbb") >= 0 &&
          cell("Cccc") >= 0 && doc.block[cell("Bbbb")].x == doc.block[table(0) + 1].x &&
          doc.block[cell("Cccc")].x == doc.block[table(0) + 1].x &&
          doc.block[cell("Cccc")].y > doc.block[cell("Bbbb")].y,
          "cells stacked on a narrow page begin at one left edge");
#undef TIGHT

    /* Nine tables deep is kept; the tenth is laid in the ninth's cell. */
    nest(page, 9, "Beside");
    read_page(page, 600);
    check(!(tiku_doc_notices(&doc) & TIKU_DOC_TABLE_FALLBACK) && at("Beside").y == at("L0").y &&
          at("Beside").x > at("core").x && at("After").y > at("core").y && tiku_doc_check(&doc),
          "nine tables nest without a report");
    nest(page, 10, "Beside");
    read_page(page, 600);
    check((tiku_doc_notices(&doc) & TIKU_DOC_TABLE_FALLBACK) && at("Beside").y == at("L0").y &&
          at("Beside").x > at("core").x && at("After").y > at("core").y &&
          cell("Beside") >= 0 && doc.block[cell("Beside")].parent == table(0) &&
          tiku_doc_check(&doc),
          "a tenth is reported, and the cell after it is the outermost table's");
    nest(page, 14, "Beside");
    read_page(page, 900);
    check(at("Beside").y == at("L0").y && cell("Beside") >= 0 &&
          doc.block[cell("Beside")].parent == table(0) && tiku_doc_check(&doc),
          "five tables past the kept depth close back to the outermost");
}

int main(void)
{
    tiku_font_set_size(12);
    tiku_font_set_family(0);
    tiku_doc_init(&doc);
    nesting();
    depth();
    rules();
    grounds();
    placeholders();
    told();
    printf("Page tables: %d failure(s)\n", failures);
    return failures != 0;
}
