/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_pdf_pictures.c - a page of pictures and text, whole, in tiles and
 * with memory refused.
 *
 * The pictures' samples are where they belong; any tile of the page is
 * the page's own pixels; a JPEG's rows are the whole picture's; and when
 * memory is refused at any point the page is the same, or the document
 * says something is missing, and is whole again at the next drawing.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_jpeg.h"
#include "tiku_pdf.h"
#include "../../kits/translation/tiku_pdf_private.h"
#include "../fixtures/jpeg_bands.inc"
#include "pdf_fixture.h"

#include <limits.h>

#define PAGE_W 200
#define PAGE_H 260

static int fails;

static void
check(int cond, const char *what)
{
    printf("  [%s] PDF-002   %s\n", cond ? "PASS" : "FAIL", what);
    fails += !cond;
}

/* ------------------------------------------------- memory refused  */

#ifdef __linux__
static long asked;                  /* requests since refuse() was armed */
static long from = -1;              /* the request refusals begin at,    */
static long until;                  /* the last one they reach,          */
static size_t least;                /* and the smallest one refused      */

void *__real_malloc(size_t n);
void *__real_calloc(size_t n, size_t size);
void *__real_realloc(void *p, size_t n);

/** @brief Whether this request, of @p n bytes, is refused. */
static int
refused(size_t n)
{
    long at = asked++;

    return from >= 0 && at >= from && at <= until && n >= least;
}

/** @brief malloc() for the kits, refused when it is time. */
void *
__wrap_malloc(size_t n)
{
    return refused(n) ? NULL : __real_malloc(n);
}

/** @brief calloc() in the same way. */
void *
__wrap_calloc(size_t n, size_t size)
{
    return refused(n * size) ? NULL : __real_calloc(n, size);
}

/** @brief realloc() in the same way; the old block stays when refused. */
void *
__wrap_realloc(void *p, size_t n)
{
    return refused(n) ? NULL : __real_realloc(p, n);
}
#endif

/* ----------------------------------------------------------- the page  */

/** @brief Channel @p k of the test picture at (@p x, @p y). */
static int
sample(int x, int y, int k)
{
    return (x * (5 + k) + y * (9 - 2 * k) + x * y * (k + 1) / 7) & 255;
}

/** @brief Bytes of @p n samples a pixel, rows filtered by each of PNG's
 *         five filters in turn.  @return how many, in @p out. */
static long
png_rows(int wide, int high, int n, unsigned char *out)
{
    long k = 0;
    int x, y, c;

    for (y = 0; y < high; y++) {
        int kind = y % 5;

        out[k++] = (unsigned char)kind;
        for (x = 0; x < wide; x++) {
            for (c = 0; c < n; c++) {
                int v = sample(x, y, c), a = x ? sample(x - 1, y, c) : 0;
                int b = y ? sample(x, y - 1, c) : 0;
                int d = x && y ? sample(x - 1, y - 1, c) : 0;
                int p = a + b - d, pa = abs(p - a), pb = abs(p - b);
                int pd = abs(p - d);
                int by = kind == 1 ? a : kind == 2 ? b
                         : kind == 3 ? (a + b) / 2
                         : kind == 4 ? (pa <= pb && pa <= pd ? a
                                        : pb <= pd ? b : d) : 0;

                out[k++] = (unsigned char)(v - by);
            }
        }
    }
    return k;
}

/** @brief Picture @p num of @p n bytes @p data in a zlib wrapper, the rest
 *         of its dictionary @p dict. */
static void
picture(pdfw_t *b, int num, const char *dict, const unsigned char *data,
        long n)
{
    static char z[40000];
    char all[400];

    snprintf(all, sizeof all, "/Type /XObject /Subtype /Image %s", dict);
    stream(b, num, all, z, stored_zlib((const char *)data, n, z));
}

/** @brief The number @p v as a Type 1 charstring writes it, at @p p.
 *  @return where the next byte goes. */
static unsigned char *
number(unsigned char *p, int v)
{
    if (v >= -107 && v <= 107) {
        *p++ = (unsigned char)(v + 139);
    } else {
        int m = (v < 0 ? -v : v) - 108;

        *p++ = (unsigned char)((v < 0 ? 251 : 247) + (m >> 8));
        *p++ = (unsigned char)(m & 255);
    }
    return p;
}

/** @brief A Type 1 font of 101 glyphs whose A is a square as large as the
 *         em, drawn by its Subrs' number 70.  @return its bytes, in
 *         @p out. */
static long
square_type1(unsigned char out[4000])
{
    static const char head[] =
        "%!PS-AdobeFont-1.0: Square\n/FontMatrix [0.001 0 0 0.001 0 0] def\n"
        "/Encoding StandardEncoding def\ncurrentfile eexec\n";
    unsigned char code[32], *body = out + strlen(head), *p = body, *c = code;
    unsigned short key = 55665;
    int i;

    memcpy(out, head, strlen(head));
    c = number(c, 0);
    *c++ = 22;                      /* hmoveto, hlineto, vlineto, hlineto */
    c = number(c, 1000);
    *c++ = 6;
    c = number(c, 1000);
    *c++ = 7;
    c = number(c, -1000);
    *c++ = 6;
    *c++ = 9;                       /* closepath, return */
    *c++ = 11;
    p += sprintf((char *)p, "seed/lenIV -1 def /Subrs 71 array\ndup 70 %d RD ",
                 (int)(c - code));
    memcpy(p, code, (size_t)(c - code));
    p += c - code;
    p += sprintf((char *)p, " NP\n/CharStrings 101 dict dup begin\n");
    for (i = 0; i < 100; i++) {
        p += sprintf((char *)p, "/g%d 1 RD \016 ND\n", i);
    }
    c = number(code, 0);
    c = number(c, 1000);
    *c++ = 13;                      /* hsbw, callsubr, endchar */
    c = number(c, 70);
    *c++ = 10;
    *c++ = 14;
    p += sprintf((char *)p, "/A %d RD ", (int)(c - code));
    memcpy(p, code, (size_t)(c - code));
    p += c - code;
    p += sprintf((char *)p, " ND\nend\n");
    for (c = body; c < p; c++) {    /* as eexec reads it */
        *c = (unsigned char)(*c ^ key >> 8);
        key = (unsigned short)((*c + key) * 52845u + 22719u);
    }
    return (long)(p - out);
}

/** @brief Two pages.  The first: pictures, a layer that is off, and text in
 *         two fonts the program's own face stands in for and a Type 1 font
 *         of the file's.  The second: a fill and a stroke in a clip, and
 *         the layer. */
static pdfw_t
picture_file(void)
{
    static const char page[] =
        "q 40 0 0 30 10 220 cm /P1 Do Q "           /* sample for pixel */
        "q 24 0 0 20 60 230 cm /P2 Do Q "           /* four to one      */
        "q 64 0 0 40 100 215 cm /P3 Do Q "
        "q 90 0 0 70 10 140 cm /P4 Do Q "
        "q 37 0 0 29 110 150 cm /P4 Do Q "
        "q 37 0 0 29 150 150 cm /P5 Do Q "
        "q 37 0 0 29 150 181 cm /P6 Do Q "
        "0.8 0 0.2 rg q 32 0 0 32 10 100 cm /P7 Do Q "
        "q 40 0 0 30 50 100 cm /P8 Do Q "
        "q 30 18 -14 26 120 95 cm /P1 Do Q "        /* turned           */
        "q 55 0 0 -42 140 142 cm /P1 Do Q "         /* upside down      */
        "/OC /L1 BDC 0 1 0 rg 0 0 200 90 re f EMC "
        "0 g BT /F1 20 Tf 10 60 Td (AAA AA) Tj ET "
        "BT /F2 20 Tf 10 20 Td <418100014181> Tj ET "
        "BT /F3 10 Tf 150 20 Td (A) Tj ET";
    static const char shapes[] =
        "q 20 20 150 200 re W n 1 0 0 rg 10 10 m 190 100 l 60 250 l f "
        "0 0 1 RG 5 w 20 30 m 100 200 l 170 40 l S Q "
        "/OC /L1 BDC 0 1 0 rg 0 0 200 90 re f EMC";
    static const char map[] =
        "1 beginbfchar\n<4181> <0041>\nendbfchar\n";
    static unsigned char raw[40000];
    pdfw_t b = {0};
    long n;
    int x, y;

    ws(&b, "%PDF-1.5\n");
    obj(&b, 1, "<< /Type /Catalog /Pages 2 0 R /OCProperties << "
               "/OCGs [17 0 R] /D << /OFF [17 0 R] >> >> >>");
    obj(&b, 2, "<< /Type /Pages /Kids [3 0 R 18 0 R] /Count 2 "
               "/MediaBox [0 0 200 260] >>");
    obj(&b, 3, "<< /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << "
               "/XObject << /P1 5 0 R /P2 6 0 R /P3 7 0 R /P4 8 0 R "
               "/P5 9 0 R /P6 10 0 R /P7 11 0 R /P8 12 0 R >> "
               "/Properties << /L1 17 0 R >> "
               "/Font << /F1 14 0 R /F2 15 0 R /F3 20 0 R >> >> >>");
    stream(&b, 4, "", page, (long)strlen(page));
    n = png_rows(40, 30, 3, raw);
    picture(&b, 5, "/Width 40 /Height 30 /BitsPerComponent 8 /ColorSpace "
                   "/DeviceRGB /Filter /FlateDecode /DecodeParms << "
                   "/Predictor 15 /Colors 3 /Columns 40 >>", raw, n);
    for (y = 0; y < 80; y++) {      /* TIFF's predictor: less the left */
        for (x = 0; x < 96; x++) {
            raw[y * 96 + x] = (unsigned char)
                (sample(x, y, 0) - (x ? sample(x - 1, y, 0) : 0));
        }
    }
    picture(&b, 6, "/Width 96 /Height 80 /BitsPerComponent 8 /ColorSpace "
                   "/DeviceGray /Filter /FlateDecode /DecodeParms << "
                   "/Predictor 2 /Columns 96 >>", raw, 96 * 80);
    for (n = 0; n < 8 * 40; n++) {
        raw[n] = (unsigned char)(n * 37 + n / 8 * 11);
    }
    picture(&b, 7, "/Width 64 /Height 40 /BitsPerComponent 1 /ColorSpace "
                   "/DeviceGray /Filter /FlateDecode", raw, 8 * 40);
    picture(&b, 11, "/Width 32 /Height 32 /BitsPerComponent 1 /ImageMask "
                    "true /Filter /FlateDecode", raw, 4 * 32);
    stream(&b, 8, "/Type /XObject /Subtype /Image /Width 37 /Height 29 "
                  "/BitsPerComponent 8 /ColorSpace /DeviceRGB /Filter "
                  "/DCTDecode", (const char *)bands_420_seq,
           (long)sizeof bands_420_seq);
    stream(&b, 9, "/Type /XObject /Subtype /Image /Width 37 /Height 29 "
                  "/BitsPerComponent 8 /ColorSpace /DeviceRGB /Filter "
                  "/DCTDecode", (const char *)bands_420_prog,
           (long)sizeof bands_420_prog);
    stream(&b, 10, "/Type /XObject /Subtype /Image /Width 37 /Height 29 "
                   "/BitsPerComponent 8 /ColorSpace /DeviceGray /Filter "
                   "/DCTDecode", (const char *)bands_grey_seq,
           (long)sizeof bands_grey_seq);
    n = png_rows(40, 30, 3, raw);
    picture(&b, 12, "/Width 40 /Height 30 /BitsPerComponent 8 /ColorSpace "
                    "/DeviceRGB /SMask 13 0 R /Filter /FlateDecode "
                    "/DecodeParms << /Predictor 15 /Colors 3 /Columns 40 >>",
            raw, n);
    for (n = 0; n < 20 * 15; n++) {
        raw[n] = (unsigned char)(n % 20 * 12);
    }
    picture(&b, 13, "/Width 20 /Height 15 /BitsPerComponent 8 /ColorSpace "
                    "/DeviceGray /Filter /FlateDecode", raw, 20 * 15);
    obj(&b, 14, "<< /Type /Font /Subtype /Type1 /BaseFont /Times-Roman "
                "/Encoding << /BaseEncoding /WinAnsiEncoding /Differences "
                "[66 /A] >> >>");
    obj(&b, 15, "<< /Type /Font /Subtype /Type0 /BaseFont /Times-Roman "
                "/Encoding /Identity-H /ToUnicode 16 0 R /DescendantFonts "
                "[<< /Type /Font /Subtype /CIDFontType2 /BaseFont "
                "/Times-Roman /W [16769 [500]] /FontDescriptor << /Type "
                "/FontDescriptor /FontName /Times-Roman /Flags 2 >> >>] >>");
    stream(&b, 16, "", map, (long)strlen(map));
    obj(&b, 17, "<< /Type /OCG /Name (Off) >>");
    obj(&b, 18, "<< /Type /Page /Parent 2 0 R /Contents 19 0 R /Resources "
                "<< /Properties << /L1 17 0 R >> >> >>");
    stream(&b, 19, "", shapes, (long)strlen(shapes));
    obj(&b, 20, "<< /Type /Font /Subtype /Type1 /BaseFont /Square /Encoding "
                "/WinAnsiEncoding /FirstChar 65 /LastChar 65 /Widths [1000] "
                "/FontDescriptor << /Type /FontDescriptor /FontName /Square "
                "/Flags 32 /FontFile 21 0 R >> >>");
    stream(&b, 21, "", (const char *)raw, square_type1(raw));
    xref(&b, 1, 0);
    return b;
}

/** @brief The page @p b holds, opened from memory. */
static tiku_pdf_t *
opened(const pdfw_t *b, tiku_pdf_err_t *err)
{
    tiku_pdf_t *doc = NULL;

    *err = tiku_pdf_decode(b->p, (size_t)b->n, &doc);
    return doc;
}

/** @brief The pixel at (@p x, @p y), without its alpha. */
static uint32_t
at(const tiku_pdf_pixmap_t *pm, int x, int y)
{
    return pm->px[y * pm->w + x] & 0xffffffu;
}

/* ------------------------------------------------------------- checks  */

/** @brief The samples are where the page puts them, one for each pixel
 *         and four to one each way. */
static void
samples_test(const tiku_pdf_pixmap_t *pm)
{
    int x, y, i, j, one = 1, means = 1, bits = 1, scans = 1, grey = 1;

    for (y = 0; y < 30; y++) {
        for (x = 0; x < 40; x++) {
            uint32_t v = (uint32_t)(sample(x, y, 0) << 16 |
                                    sample(x, y, 1) << 8 | sample(x, y, 2));

            one &= at(pm, 10 + x, 10 + y) == v;
        }
    }
    for (y = 0; y < 20; y++) {
        for (x = 0; x < 24; x++) {
            int sum = 0, got = (int)(at(pm, 60 + x, 10 + y) & 255);

            for (i = 0; i < 16; i++) {
                sum += sample(4 * x + i % 4, 4 * y + i / 4, 0);
            }
            means &= abs(got - (sum + 8) / 16) <= 1;
        }
    }
    for (y = 0; y < 40; y++) {
        for (x = 0; x < 64; x++) {
            int n = y * 8 + x / 8, b = (n * 37 + n / 8 * 11) & 255;

            bits &= at(pm, 100 + x, 5 + y) ==
                    ((b >> (7 - x % 8) & 1) ? 0xffffffu : 0u);
        }
    }
    for (j = 0; j < 29; j++) {
        for (i = 0; i < 37; i++) {
            uint32_t g = at(pm, 150 + i, 50 + j);

            scans &= i > 35 || at(pm, 110 + i, 81 + j) ==
                               at(pm, 150 + i, 81 + j);
            grey &= (g & 255) == (g >> 8 & 255) && (g & 255) == g >> 16;
        }
    }
    check(one, "a packed picture's samples under all five PNG filters");
    check(means, "a grey one four to one, each pixel the mean of sixteen");
    check(bits, "one bit a sample, black and white");
    check(scans && grey, "a sequential and a progressive JPEG alike, and a "
                         "grey one");
}

/** @brief Text in the program's own face: a composite font's glyph found
 *         by its ToUnicode and squeezed to the width the file gives. */
static void
words_test(const tiku_pdf_pixmap_t *pm)
{
    int y = PAGE_H - 30;

    check(at(pm, 12, y) == 0 && at(pm, 17, y) == 0 &&
          at(pm, 25, y) == 0xffffffu && at(pm, 36, y) == 0xffffffu &&
          at(pm, 42, y) == 0 && at(pm, 48, y) == 0 &&
          at(pm, 52, y) == 0xffffffu,
          "a composite font's widths and characters, by code and glyph");
    check(at(pm, 147, y) == 0xffffffu && at(pm, 152, PAGE_H - 25) == 0 &&
          at(pm, 158, PAGE_H - 25) == 0 &&
          at(pm, 163, PAGE_H - 25) == 0xffffffu,
          "a Type 1 font's hundred and first glyph, drawn by a subroutine");
    check(at(pm, 100, PAGE_H - 45) == 0xffffffu, "a layer that is off");
}

/** @brief The page at @p scale and @p turn put together from tiles is the
 *         page drawn whole. */
static int
tiles_same(tiku_pdf_t *doc, double scale, int turn)
{
    tiku_pdf_pixmap_t all, tile;
    int x, y, j, same = 1;

    if (tiku_pdf_render(doc, 0, scale, turn, &all) != 0) {
        return 0;
    }
    for (y = 0; y < all.h; y += 17) {
        for (x = 0; x < all.w; x += 61) {
            int tw = all.w - x < 61 ? all.w - x : 61;
            int th = all.h - y < 17 ? all.h - y : 17;

            if (tiku_pdf_render_rect(doc, 0, scale, turn, x, y, tw, th,
                                     &tile) != 0) {
                tiku_pdf_pixmap_free(&all);
                return 0;
            }
            for (j = 0; j < th; j++) {
                same &= memcmp(tile.px + (size_t)j * (size_t)tw,
                               all.px + (size_t)(y + j) * (size_t)all.w + x,
                               (size_t)tw * sizeof *tile.px) == 0;
            }
            tiku_pdf_pixmap_free(&tile);
        }
    }
    tiku_pdf_pixmap_free(&all);
    return same;
}

/** @brief Drawing the page again draws no glyph again. */
static void
glyphs_test(tiku_pdf_t *doc)
{
    tiku_pdf_pixmap_t pm;
    int before = doc->nmemo, after = 0;

    if (tiku_pdf_render(doc, 0, 1, 0, &pm) == 0) {
        after = doc->nmemo;
        tiku_pdf_pixmap_free(&pm);
    }
    check(before > 0 && after == before, "glyphs drawn once are kept");
}

/** @brief Rows as they come, for rows_test(). */
typedef struct {
    const uint32_t *px;             /* the picture decoded whole          */
    int w, next, stop, same;
} rows_t;

/** @brief A row handed out: the next one, and the whole picture's. */
static int
row_in(void *ctx, int y, const uint32_t *px, int wide)
{
    rows_t *r = ctx;

    r->same &= y == r->next++ && wide == r->w &&
               memcmp(px, r->px + (size_t)y * (size_t)wide,
                      (size_t)wide * sizeof *px) == 0;
    return y == r->stop;
}

/** @brief Any run of a JPEG's rows is the whole picture's, and one asked
 *         to stop does. */
static void
rows_test(void)
{
    static const struct { const unsigned char *p; size_t n; int parts; }
    jpeg[] = {{bands_420_seq, sizeof bands_420_seq, 3},
              {bands_420_prog, sizeof bands_420_prog, 3},
              {bands_grey_seq, sizeof bands_grey_seq, 1},
              {bands_grey_prog, sizeof bands_grey_prog, 1},
              {bands_grey2_seq, sizeof bands_grey2_seq, 1}};
    int same = 1, sizes = 1, stops = 1;
    size_t i;

    for (i = 0; i < sizeof jpeg / sizeof jpeg[0]; i++) {
        const unsigned char *p = jpeg[i].p;
        long n = (long)jpeg[i].n;
        int width, high, w2 = 0, h2 = 0, parts = 0, a, b;
        uint32_t *px;
        rows_t r;

        if (tiku_jpeg_decode(p, n, &width, &high, &px) != 0) {
            same = 0;
            continue;
        }
        sizes &= tiku_jpeg_size(p, n, &w2, &h2, &parts) == 0 &&
                 w2 == width && h2 == high && parts == jpeg[i].parts;
        for (a = 0; a < high; a += 5) {
            for (b = a + 1; b <= high; b += 7) {
                r = (rows_t){px, width, a, -1, 1};
                same &= tiku_jpeg_rows(p, n, a, b, row_in, &r) == 0 &&
                        r.same && r.next == b;
            }
        }
        r = (rows_t){px, width, 0, 11, 1};
        stops &= tiku_jpeg_rows(p, n, 0, high, row_in, &r) == 0 &&
                 r.next == 12;
        free(px);
    }
    check(same, "any run of a JPEG's rows is the whole picture's");
    check(sizes, "a JPEG's size and components, nothing decoded");
    check(stops, "a JPEG no further than asked");
}

#ifdef __linux__
/** @brief Requests @p first to @p last, those of @p size bytes or more,
 *         refused while @p b is opened and its page @p page drawn.
 *  @return 0 when what came of it was right: the page @p want, or word
 *         that memory was short, and the page once it is not; else 1 for
 *         the first and 2 for the second, or both. */
static int
short_of(const pdfw_t *b, int page, const tiku_pdf_pixmap_t *want, long first,
         long last, size_t size)
{
    size_t bytes = (size_t)want->w * (size_t)want->h * sizeof *want->px;
    tiku_pdf_pixmap_t pm;
    tiku_pdf_err_t err;
    tiku_pdf_t *doc;
    int rc, wrong;

    asked = 0;
    least = size;
    until = last;
    from = first;
    doc = opened(b, &err);
    if (doc == NULL) {
        from = -1;
        return err != TIKU_PDF_MEMORY && first > 0;
    }
    rc = tiku_pdf_render(doc, page, 1, 0, &pm);
    from = -1;
    wrong = !tiku_pdf_lacking(doc) &&
            (rc != 0 || memcmp(pm.px, want->px, bytes) != 0);
    if (rc == 0) {
        tiku_pdf_pixmap_free(&pm);
    }
    if (tiku_pdf_render(doc, page, 1, 0, &pm) == 0) {
        wrong |= tiku_pdf_lacking(doc) ||
                 memcmp(pm.px, want->px, bytes) != 0 ? 2 : 0;
        tiku_pdf_pixmap_free(&pm);
    } else {
        wrong |= 2;
    }
    tiku_pdf_close(doc);
    return wrong;
}

/** @brief Memory refused while page @p page is opened and drawn: from many
 *         of its requests on, all of it and only the larger pieces, or with
 *         @p once at each request alone. */
static void
memory_test(const pdfw_t *b, int page, int once)
{
    static const struct { size_t least; int step; } sizes[] = {
        {1, 13}, {300, 17}, {3000, 7}, {30000, 19}};
    tiku_pdf_pixmap_t want;
    tiku_pdf_err_t err;
    tiku_pdf_t *doc;
    long all, first;
    int silent = 0, stays = 0, i;

    asked = 0;
    doc = opened(b, &err);
    if (doc == NULL || tiku_pdf_render(doc, page, 1, 0, &want) != 0) {
        check(0, "the page to be short of memory for");
        tiku_pdf_close(doc);
        return;
    }
    all = asked;
    tiku_pdf_close(doc);
    for (i = 0; i < (once ? 1 : 4); i++) {
        for (first = 0; first < all; first += once ? 1 : sizes[i].step) {
            int wrong = short_of(b, page, &want, first,
                                 once ? first : LONG_MAX,
                                 sizes[i].least);

            silent += (wrong & 1) != 0;
            stays += (wrong & 2) != 0;
        }
    }
    tiku_pdf_pixmap_free(&want);
    printf("  page %d, memory refused %s requests 1 to %ld\n", page + 1,
           once ? "at" : "from", all);
    check(all > 50 && silent == 0, "a page short of memory says so");
    check(stays == 0, "and is whole once there is memory");
}
#endif

int
main(void)
{
    static const struct { double scale; int turn; } looks[] = {
        {1, 0}, {2.3, 0}, {0.37, 0}, {1.4, 90}, {3, 180}};
    static unsigned char font[600];
    tiku_pdf_face_t faces[6] = {{0}};
    pdfw_t b = picture_file();
    tiku_pdf_pixmap_t pm;
    tiku_pdf_err_t err;
    tiku_pdf_t *doc;
    int i, same = 1;

    puts("Pictures and text, whole, in tiles and short of memory");
    faces[2].data = font;           /* serif, which both fonts are */
    faces[2].n = square_face(font);
    tiku_pdf_faces(faces);
    doc = opened(&b, &err);
    if (doc == NULL || tiku_pdf_render(doc, 0, 1, 0, &pm) != 0) {
        puts("FAIL: the page did not draw");
        return 1;
    }
    samples_test(&pm);
    words_test(&pm);
    glyphs_test(doc);
    for (i = 0; i < 5; i++) {
        same &= tiles_same(doc, looks[i].scale, looks[i].turn);
    }
    check(same, "a page's tiles are the page, at five sizes and turns");
    tiku_pdf_close(doc);
#ifdef __linux__
    memory_test(&b, 0, 0);
    memory_test(&b, 1, 1);
#endif
    tiku_pdf_pixmap_free(&pm);
    tiku_pdf_faces(NULL);
    free(b.p);
    rows_test();
    if (fails) {
        printf("%d FAILED\n", fails);
        return 1;
    }
    puts("PASS: pictures, tiles, rows and memory");
    return 0;
}
