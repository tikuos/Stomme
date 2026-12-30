/*
 * KintsugiOS v0.01 kits -- the foundation KintsugiDesktop and KintsugiTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@kinstugi-os.org>
 *
 * tiku_pdf_image.c - a picture on the page: its samples decoded, its
 * soft mask or stencil made an alpha, and the image laid over the unit
 * square the CTM places.
 *
 * ISO 32000 8.9: samples of 1 to 16 bits in a colour space, or a
 * one-bit stencil that paints the fill colour.  JPEGs and JPEG 2000s go
 * through the kit's decoders; what they cannot read becomes a grey box.
 * Samples are read a row at a time and only those drawing will use are
 * kept, already shrunk by whole factors when they are drawn smaller.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_pdf_private.h"
#include "tiku_jpeg.h"
#include "tiku_jpx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define IMG_MAX_PIXELS  (24L * 1024L * 1024L)
#define GREY            0xc0
#define JPX_WORK        16          /* bytes a pixel decoding one takes   */

/** @brief @p key of @p d, or its inline-image short name @p alt. */
static pdf_obj_t *
key(tiku_pdf_t *doc, pdf_obj_t *d, const char *k, const char *alt)
{
    pdf_obj_t *o = pdf_get(doc, d, k);

    return o != NULL ? o : pdf_get(doc, d, alt);
}

/** @brief A Decode array's numbers into @p v, @return how many. */
static int
decode_array(tiku_pdf_t *doc, pdf_obj_t *d, double *v, int max)
{
    pdf_obj_t *a = key(doc, d, "Decode", "D");
    int i, n = 0;

    if (a == NULL || a->kind != PDF_ARRAY) {
        return 0;
    }
    for (i = 0; i < a->u.a.n && n < max; i++) {
        v[n++] = pdf_number(pdf_resolve(doc, a->u.a.item[i]), 0);
    }
    return n;
}

/** @brief The bytes a row of @p w samples of @p n by @p bpc bits takes, or
 *         -1 when no stream holds one. */
static long
row_bytes(long w, int n, int bpc)
{
    long long b = ((long long)w * n * bpc + 7) / 8;

    return b <= PDF_STREAM_MAX ? (long)b : -1;
}

/** @brief Whether @p w by @p h is more than is decoded whole. */
static int
too_big(int w, int h)
{
    return (long long)w * h > IMG_MAX_PIXELS;
}

/* ------------------------------------------------- the part that is kept  */

/** @brief @p v held to 0..@p hi, as an int; a NaN is 0. */
static int
within(double v, int hi)
{
    return v > 0 ? (v < hi ? (int)v : hi) : 0;
}

/** @brief The matrix taking device points back to the unit square. */
static pdf_mat_t
inverse(const pdf_mat_t *m)
{
    double det = m->a * m->d - m->b * m->c;

    return pdf_mat(m->d / det, -m->b / det, -m->c / det, m->a / det,
                   (m->c * m->f - m->d * m->e) / det,
                   (m->b * m->e - m->a * m->f) / det);
}

/** @brief How many samples of @p w by @p h land on one device pixel each
 *        way: the whole factors the image is shrunk by. */
static void
shrink_factors(const pdf_mat_t *ctm, int w, int h, int *fx, int *fy)
{
    double dw = sqrt(ctm->a * ctm->a + ctm->b * ctm->b);
    double dh = sqrt(ctm->c * ctm->c + ctm->d * ctm->d);

    *fx = (int)(w / (dw > 1 ? dw : 1));     /* a NaN is 1 */
    *fy = (int)(h / (dh > 1 ? dh : 1));
    if (*fx < 1) *fx = 1;
    if (*fy < 1) *fy = 1;
}

/** @brief @p img made @p w by @p h samples as coded, shrunk to about the
 *        size @p at draws it, with the part held that its box shows: a
 *        sample to spare each side, for the ones drawing mixes. */
static void
part_of(pdf_img_t *img, const pdf_img_place_t *at, int w, int h)
{
    pdf_mat_t inv = inverse(&at->ctm);
    double x[2] = {0, 0}, y[2] = {0, 0};
    int k, right, bottom;

    shrink_factors(&at->ctm, w, h, &img->fx, &img->fy);
    img->sw = w;
    img->sh = h;
    img->w = (int)(((long long)w + img->fx - 1) / img->fx);
    img->h = (int)(((long long)h + img->fy - 1) / img->fy);
    for (k = 0; k < 4; k++) {
        double u, v;

        pdf_mat_apply(&inv, at->box[k & 1 ? 2 : 0], at->box[k & 2 ? 3 : 1],
                      &u, &v);
        u *= img->w;
        v = (1 - v) * img->h;       /* the first row is the top */
        if (k == 0 || u < x[0]) x[0] = u;
        if (k == 0 || u > x[1]) x[1] = u;
        if (k == 0 || v < y[0]) y[0] = v;
        if (k == 0 || v > y[1]) y[1] = v;
    }
    img->x0 = within(x[0] - 1.5, img->w - 1);
    img->y0 = within(y[0] - 1.5, img->h - 1);
    right = within(x[1] + 2.5, img->w);
    bottom = within(y[1] + 2.5, img->h);
    img->cw = right > img->x0 ? right - img->x0 : 1;
    img->ch = bottom > img->y0 ? bottom - img->y0 : 1;
}

/** @brief The columns of the picture as coded that @p img's part is made
 *         of: from *@p from to *@p to, that one not in. */
static void
columns_of(const pdf_img_t *img, int *from, int *to)
{
    long long end = (long long)(img->x0 + img->cw) * img->fx;

    *from = img->x0 * img->fx;
    *to = end < img->sw ? (int)end : img->sw;
}

/** @brief Whether row @p y of the picture as coded is in @p img's part. */
static int
row_kept(const pdf_img_t *img, int y)
{
    int at = y / img->fy - img->y0;

    return at >= 0 && at < img->ch;
}

/** @brief The first row of the picture as coded past @p img's part. */
static int
rows_end(const pdf_img_t *img)
{
    long long end = (long long)(img->y0 + img->ch) * img->fy;

    return end < img->sh ? (int)end : img->sh;
}

/** @brief Rows of the picture as coded, taken in order into a part. */
typedef struct {
    const pdf_img_t *img;
    unsigned char   *to;            /* rgb, or alpha                      */
    int              n;             /* bytes a sample                     */
    uint64_t        *sum;           /* over the boxes of the row begun    */
} taker_t;

/** @brief A taker of rows for the part of @p img, @p n bytes a sample, all
 *         @p dflt until they come, its bytes put at @p into.
 *  @return 0, or -1 out of memory. */
static int
take_new(tiku_pdf_t *doc, taker_t *t, const pdf_img_t *img, int n, int dflt,
         unsigned char **into)
{
    size_t size = (size_t)img->cw * (size_t)img->ch * (size_t)n;
    unsigned char *to = pdf_room(doc, size);

    memset(t, 0, sizeof *t);
    t->img = img;
    t->n = n;
    t->to = to;
    if (to != NULL && (img->fx > 1 || img->fy > 1)) {
        t->sum = pdf_room(doc, (size_t)img->cw * (size_t)n * sizeof *t->sum);
        if (t->sum == NULL) {
            free(to);
            return -1;
        }
        memset(t->sum, 0, (size_t)img->cw * (size_t)n * sizeof *t->sum);
    }
    if (to == NULL) {
        return -1;
    }
    memset(to, dflt, size);
    *into = to;
    return 0;
}

/** @brief A taker of rows for @p img's colours, @p n bytes each, or with 0
 *         its alpha, all @p dflt until they come.  @return 0, or -1 out of
 *         memory. */
static int
take_into(tiku_pdf_t *doc, taker_t *t, pdf_img_t *img, int n, int dflt)
{
    unsigned char **into = n > 0 ? &img->rgb : &img->alpha;

    img->parts = n > 0 ? n : img->parts;
    n = n > 0 ? n : 1;
    return take_new(doc, t, img, n, dflt, into);
}

/** @brief Row @p y as coded, its columns_of() samples at @p px: kept, or
 *         added to its boxes, whose means are kept at their last row. */
static void
take_row(taker_t *t, int y, const unsigned char *px)
{
    const pdf_img_t *img = t->img;
    int from, end, x, i, k, in = y % img->fy;
    unsigned char *out;

    if (!row_kept(img, y)) {
        return;
    }
    out = t->to + (size_t)(y / img->fy - img->y0) * (size_t)img->cw * (size_t)t->n;
    columns_of(img, &from, &end);
    if (t->sum == NULL) {
        memcpy(out, px, (size_t)img->cw * (size_t)t->n);
        return;
    }
    for (x = from, i = 0; x < end; x++) {
        for (k = 0; k < t->n; k++) {
            t->sum[i + k] += *px++;
        }
        if ((x + 1) % img->fx == 0) {
            i += t->n;
        }
    }
    if (in != img->fy - 1 && y != img->sh - 1) {
        return;
    }
    for (x = 0; x < img->cw; x++) {
        int left = (img->x0 + x) * img->fx;
        int wide = end - left < img->fx ? end - left : img->fx;
        uint64_t count = (uint64_t)wide * (uint64_t)(in + 1);

        for (k = 0; k < t->n; k++, out++) {
            *out = (unsigned char)(t->sum[x * t->n + k] / count);
            t->sum[x * t->n + k] = 0;
        }
    }
}

/** @brief The end of a taker's rows. */
static void
take_end(taker_t *t)
{
    free(t->sum);
    t->sum = NULL;
}

/** @brief The part of a picture of @p w by @p h all the one grey, opaque. */
static int
grey_box(tiku_pdf_t *doc, pdf_img_t *img, const pdf_img_place_t *at, int w, int h)
{
    taker_t t;

    pdf_image_free(img);
    part_of(img, at, w, h);
    if (take_into(doc, &t, img, 1, GREY) != 0) {
        return -1;
    }
    take_end(&t);
    return 0;
}

/** @brief A JPEG's rows on their way into a part. */
typedef struct {
    taker_t        t;
    unsigned char *line;            /* the columns of one row             */
    unsigned       flip;            /* 255 to invert them, or 0           */
} jpeg_t;

/** @brief A decoded row's columns, given on. */
static int
jpeg_row(void *ctx, int y, const uint32_t *px, int w)
{
    jpeg_t *j = ctx;
    unsigned char *p = j->line;
    int x, end;

    (void)w;
    columns_of(j->t.img, &x, &end);
    for (; j->t.n == 1 && x < end; x++) {
        *p++ = (unsigned char)(px[x] ^ j->flip);
    }
    for (; x < end; x++, p += 3) {
        p[0] = (unsigned char)((px[x] >> 16) ^ j->flip);
        p[1] = (unsigned char)((px[x] >> 8) ^ j->flip);
        p[2] = (unsigned char)(px[x] ^ j->flip);
    }
    take_row(&j->t, y, j->line);
    return 0;
}

/** @brief A JPEG's pixels into @p img, at the size its frame gives; a kind
 *        the decoder refuses is a grey box of the size it was @p img's. */
static int
from_jpeg(tiku_pdf_t *doc, pdf_img_t *img, const pdf_img_place_t *at,
          const unsigned char *data, long n, int invert)
{
    jpeg_t j;
    int w = 0, h = 0, from, end, rc, parts;

    if (tiku_jpeg_size(data, n, &w, &h, &parts) != 0) {
        return grey_box(doc, img, at, img->sw, img->sh);
    }
    memset(&j, 0, sizeof j);
    part_of(img, at, w, h);
    columns_of(img, &from, &end);
    j.flip = invert ? 255 : 0;
    j.line = pdf_room(doc, (size_t)(end - from) * 3);
    if (j.line == NULL ||
        take_into(doc, &j.t, img, parts == 1 ? 1 : 3, GREY) != 0) {
        free(j.line);
        return -1;
    }
    rc = tiku_jpeg_rows(data, n, img->y0 * img->fy, rows_end(img), jpeg_row, &j);
    take_end(&j.t);
    free(j.line);
    if (rc == -2) {
        doc->lacking = 1;
        return -1;
    }
    if (rc != 0) {                  /* cut short: no picture */
        memset(img->rgb, GREY,
               (size_t)img->cw * (size_t)img->ch * (size_t)img->parts);
    }
    return 0;
}

/** @brief The most samples a JPEG 2000 of @p w by @p h may decode to: fewer,
 *         by whole resolutions, while there is no memory for the work. */
static long
jpx_most(tiku_pdf_t *doc, int w, int h)
{
    long most = IMG_MAX_PIXELS;
    int was = doc->lacking;

    for (; most > 65536; most /= 4) {
        long long n = (long long)w * h < most ? (long long)w * h : most;
        void *p = pdf_room(doc, (size_t)n * JPX_WORK);

        free(p);
        if (p != NULL) {
            break;
        }
    }
    doc->lacking = was;
    return most;
}

/** @brief Channel @p k of @p j at eight bits: as coded when it has
 *         fewer, stretched, unless @p raw keeps them as indices. */
static unsigned
jpx_eight(const tiku_jpx_t *j, int k, long i, int raw)
{
    unsigned v = j->comp[k][i];

    return j->prec[k] < 8 && !raw ? v * 255u / ((1u << j->prec[k]) - 1u) : v;
}

/* --------------------------------------------- samples as they are coded  */

/** @brief How a row's bytes become colours, tabled where a colour comes from
 *         one sample, or each of its parts from one. */
typedef struct {
    pdf_cs_t     *cs;
    int           comps, bpc;
    double        decode[16];
    const double *dec;              /* decode, or NULL as coded           */
    int           tables;           /* 0, 1, or 3: one for each part      */
    int           grey;             /* every colour of the one is a grey  */
    unsigned char is[3][256][3];    /* a sample's colour                  */
} sampler_t;

/** @brief The sampler @p dict's bits, colour space and Decode ask for; a
 *         mask reads two numbers of it.  @return it, or NULL. */
static sampler_t *
sampler_new(tiku_pdf_t *doc, pdf_obj_t *dict, pdf_obj_t *res, int mask)
{
    sampler_t *s = pdf_room(doc, sizeof *s);
    int ndec, i, k;

    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof *s);
    s->bpc = pdf_int(key(doc, dict, "BitsPerComponent", "BPC"), 8);
    s->cs = pdf_cs_load(doc, key(doc, dict, "ColorSpace", "CS"), res);
    s->comps = s->cs != NULL ? s->cs->n : 1;
    ndec = decode_array(doc, dict, s->decode, mask ? 2 : 16);
    s->dec = ndec >= (mask ? 2 : 2 * s->comps) ? s->decode : NULL;
    if (s->bpc != 1 && s->bpc != 2 && s->bpc != 4 && s->bpc != 8 &&
        s->bpc != 16) {
        pdf_cs_free(s->cs);
        free(s);
        return NULL;
    }
    if (s->comps == 1 && s->bpc <= 8) {
        s->tables = 1;
        for (i = 0; i < 1 << s->bpc; i++) {
            unsigned char one = (unsigned char)(i << (8 - s->bpc));

            pdf_cs_sample(s->cs, &one, s->bpc, 0, s->dec, s->is[0][i]);
        }
        s->grey = 1;
        for (i = 0; i < 1 << s->bpc; i++) {
            const unsigned char *is = s->is[0][i];

            s->grey &= is[0] == is[1] && is[1] == is[2];
        }
    } else if (s->comps == 3 && s->bpc == 8 && s->cs->kind == CS_RGB && !mask) {
        s->tables = 3;
        for (k = 0; k < 3; k++) {
            for (i = 0; i < 256; i++) {
                unsigned char three[3] = {0, 0, 0};

                three[k] = (unsigned char)i;
                pdf_cs_sample(s->cs, three, 8, 0, s->dec, s->is[k][i]);
            }
        }
    }
    return s;
}

/** @brief A sampler given back; NULL is ignored. */
static void
sampler_free(sampler_t *s)
{
    if (s != NULL) {
        pdf_cs_free(s->cs);
        free(s);
    }
}

/** @brief Sample @p x of @p row, three bytes at @p rgb. */
static void
sample_at(const sampler_t *s, const unsigned char *row, int x, unsigned char *rgb)
{
    if (s->tables == 1) {
        unsigned bit = (unsigned)x * (unsigned)s->bpc;
        unsigned v = ((unsigned)row[bit >> 3] >> (8 - s->bpc - (int)(bit & 7))) &
                     ((1u << s->bpc) - 1);

        memcpy(rgb, s->is[0][v], 3);
    } else if (s->tables == 3) {
        rgb[0] = s->is[0][row[(size_t)x * 3]][0];
        rgb[1] = s->is[1][row[(size_t)x * 3 + 1]][1];
        rgb[2] = s->is[2][row[(size_t)x * 3 + 2]][2];
    } else {
        pdf_cs_sample(s->cs, row, s->bpc, x, s->dec, rgb);
    }
}

/** @brief Samples of any depth in any colour space into @p img. */
static int
from_samples(tiku_pdf_t *doc, pdf_obj_t *dict, pdf_img_t *img,
             const pdf_img_place_t *at, pdf_rows_t *rows, pdf_obj_t *res)
{
    sampler_t *s = sampler_new(doc, dict, res, 0);
    unsigned char *line;
    taker_t t;
    int from, end, x, y;
    long rb = s != NULL ? row_bytes(img->sw, s->comps, s->bpc) : -1;

    if (rb < 0) {
        sampler_free(s);
        return doc->lacking ? -1 : grey_box(doc, img, at, img->sw, img->sh);
    }
    part_of(img, at, img->sw, img->sh);
    columns_of(img, &from, &end);
    line = pdf_room(doc, (size_t)(end - from) * 3);
    if (line == NULL || take_into(doc, &t, img, s->grey ? 1 : 3, GREY) != 0) {
        free(line);
        sampler_free(s);
        return -1;
    }
    for (y = 0; y < rows_end(img); y++) {
        long got;
        const unsigned char *row = pdf_rows_next(doc, rows, rb, &got);

        if (!row_kept(img, y)) {
            continue;
        }
        if (got < rb) {
            memset(line, GREY, (size_t)(end - from) * 3);   /* short data */
        }
        for (x = from; got == rb && x < end; x++) {
            unsigned char *px = line + (size_t)(x - from) * (size_t)t.n, one[3];

            sample_at(s, row, x, t.n == 1 ? one : px);
            if (t.n == 1) {
                *px = one[0];
            }
        }
        take_row(&t, y, line);
    }
    take_end(&t);
    free(line);
    sampler_free(s);
    return doc->lacking ? -1 : 0;
}

/* ----------------------------------------------------- masks, one byte   */

/** @brief A mask's rows on their way into an image's alpha, each spread or
 *         thinned to the image as coded. */
typedef struct {
    taker_t        t;
    int            w, h;            /* the mask's own size                */
    int            next;            /* the image's row to be made next    */
    unsigned char *line;            /* it, the columns the part wants     */
} mask_t;

/** @brief Whether the mask's row @p y shows in the next row to be made. */
static int
mask_wants(const mask_t *m, int y)
{
    return m->next < rows_end(m->t.img) &&
           (long long)m->next * m->h / m->t.img->sh == y;
}

/** @brief The mask's row @p y, made every row of the image it shows in. */
static void
mask_row(mask_t *m, int y, const unsigned char *row)
{
    const pdf_img_t *img = m->t.img;
    int from, end, x;

    if (!mask_wants(m, y)) {
        return;
    }
    columns_of(img, &from, &end);
    if (m->w == img->sw) {
        memcpy(m->line, row + from, (size_t)(end - from));
    } else {
        for (x = from; x < end; x++) {
            m->line[x - from] = row[(long long)x * m->w / img->sw];
        }
    }
    for (; mask_wants(m, y); m->next++) {
        take_row(&m->t, m->next, m->line);
    }
}

/** @brief A JPEG mask's row: its red. */
static int
mask_jpeg_row(void *ctx, int y, const uint32_t *px, int w)
{
    mask_t *m = ctx;
    unsigned char *row = m->line + m->t.img->sw;
    int x;

    if (mask_wants(m, y)) {
        for (x = 0; x < w; x++) {
            row[x] = (unsigned char)(px[x] >> 16);
        }
        mask_row(m, y, row);
    }
    return m->next >= rows_end(m->t.img);
}

/** @brief A JPEG 2000 mask's first channel, spread or thinned to the size
 *         the mask's dictionary gives.  @return 0, or -1. */
static int
mask_jpx(tiku_pdf_t *doc, mask_t *m, const unsigned char *data, long n)
{
    unsigned char *row = m->line + m->t.img->sw;
    tiku_jpx_t j;
    int x, y;

    if (tiku_jpx_decode(data, n, jpx_most(doc, m->w, m->h), &j) != 0) {
        return -1;
    }
    for (y = 0; y < m->h; y++) {
        long at = (long)((long long)y * j.h / m->h) * j.w;

        if (mask_wants(m, y)) {
            for (x = 0; x < m->w; x++) {
                row[x] = (unsigned char)jpx_eight(
                    &j, 0, at + (long)((long long)x * j.w / m->w), 0);
            }
            mask_row(m, y, row);
        }
    }
    tiku_jpx_free(&j);
    return 0;
}

/** @brief A mask's or a stencil's samples, a row at a time; what the data
 *         is short of is opaque. */
static int
mask_samples(tiku_pdf_t *doc, pdf_obj_t *dict, mask_t *m, pdf_rows_t *rows,
             int stencil, pdf_obj_t *res)
{
    sampler_t *s = sampler_new(doc, dict, res, 1);
    unsigned char *row = m->line + m->t.img->sw, rgb[3];
    double dec[2];
    int x, y, bpc = stencil ? 1 : s != NULL ? s->bpc : 8;
    int comps = !stencil && s != NULL ? s->comps : 1;
    int invert = decode_array(doc, dict, dec, 2) == 2 && dec[0] > dec[1];
    long rb = row_bytes(m->w, comps, bpc);

    if (rb < 0 || (s == NULL && !stencil)) {
        sampler_free(s);
        return doc->lacking ? -1 : 0;
    }
    for (y = 0; y < m->h && m->next < rows_end(m->t.img); y++) {
        long got;
        const unsigned char *in = pdf_rows_next(doc, rows, rb, &got);
        int whole = (int)(got >= rb ? m->w : got * 8 / (comps * bpc));

        if (!mask_wants(m, y)) {
            continue;
        }
        memset(row, stencil && invert ? 0 : 255, (size_t)m->w);
        for (x = 0; x < whole && x < m->w; x++) {
            if (stencil) {          /* a 0 paints */
                int b = (in[x >> 3] >> (7 - (x & 7))) & 1;

                row[x] = (unsigned char)((b ^ invert) ? 0 : 255);
            } else {
                sample_at(s, in, x, rgb);
                row[x] = rgb[0];
            }
        }
        mask_row(m, y, row);
    }
    sampler_free(s);
    return doc->lacking ? -1 : 0;
}

/** @brief The alpha of @p img, whose part is set, from the grey image or
 *         with @p stencil the one-bit mask @p dict.  @return 0, or -1 with
 *         none made. */
static int
load_mask(tiku_pdf_t *doc, pdf_obj_t *dict, const unsigned char *raw,
          long rawn, pdf_img_t *img, int stencil, pdf_obj_t *res)
{
    mask_t m;
    pdf_rows_t rows;
    const char *filter;
    int w = 0, h = 0, rc, parts;

    memset(&m, 0, sizeof m);
    m.w = pdf_int(key(doc, dict, "Width", "W"), 0);
    m.h = pdf_int(key(doc, dict, "Height", "H"), 0);
    if (m.w <= 0 || m.h <= 0 || too_big(m.w, m.h) ||
        pdf_rows_open(doc, dict, raw, rawn, &rows, &filter) != 0) {
        return -1;
    }
    m.next = img->y0 * img->fy;
    m.line = pdf_room(doc, (size_t)img->sw + (size_t)m.w);
    if (m.line == NULL || take_into(doc, &m.t, img, 0, 255) != 0) {
        free(m.line);
        pdf_rows_close(&rows);
        return -1;
    }
    if (filter == NULL) {
        rc = mask_samples(doc, dict, &m, &rows, stencil, res);
    } else if (!strcmp(filter, "JPXDecode")) {
        rc = mask_jpx(doc, &m, rows.data, rows.n);
    } else {
        rc = -1;
        if (!strcmp(filter, "DCTDecode") &&
            tiku_jpeg_size(rows.data, rows.n, &w, &h, &parts) == 0 && w == m.w &&
            h == m.h) {
            rc = tiku_jpeg_rows(rows.data, rows.n, 0, m.h, mask_jpeg_row, &m);
            doc->lacking |= rc == -2;
        }
    }
    take_end(&m.t);
    free(m.line);
    pdf_rows_close(&rows);
    if (rc != 0 && !doc->lacking) {     /* unreadable: no mask */
        memset(img->alpha, 255, (size_t)img->cw * (size_t)img->ch);
    }
    return doc->lacking ? -1 : 0;
}

/** @brief The image's alpha from its SMask, or its Mask when a stencil. */
static int
load_alpha(tiku_pdf_t *doc, pdf_obj_t *dict, pdf_img_t *img, pdf_obj_t *res)
{
    pdf_obj_t *sm = pdf_get(doc, dict, "SMask");
    pdf_obj_t *mk = pdf_get(doc, dict, "Mask");

    if (img->alpha != NULL) {       /* the picture's own, as it asked */
        return 0;
    }
    if (sm != NULL && sm->kind == PDF_STREAM) {
        (void)load_mask(doc, sm, NULL, 0, img, 0, res);
    } else if (mk != NULL && mk->kind == PDF_STREAM) {
        /* A stencil mask: a 0 shows the image, a 1 hides it, which is
         * the stencil's own sense of painted. */
        (void)load_mask(doc, mk, NULL, 0, img, 1, res);
    }
    return doc->lacking ? -1 : 0;
}

/** @brief The device space a JPEG 2000's @p ncol colour channels are
 *         in, as the file says or by how many there are. */
static pdf_cs_t *
jpx_space(tiku_pdf_t *doc, const tiku_jpx_t *j, int ncol)
{
    int parts = j->space == TIKU_JPX_GRAY ? 1 :
                j->space == TIKU_JPX_CMYK ? 4 :
                j->space == TIKU_JPX_SRGB || j->space == TIKU_JPX_SYCC ? 3 :
                ncol >= 4 ? 4 : ncol >= 3 ? 3 : 1;

    return ncol < 1 ? NULL : pdf_cs_device(doc, parts <= ncol ? parts : 1);
}

/** @brief @p j's opacity when SMaskInData asks for it and no SMask overrides
 *         it (8.9.5.3): the channel, or -1.  *@p times is whether the
 *         colours were multiplied by it. */
static int
jpx_opacity(tiku_pdf_t *doc, pdf_obj_t *dict, const tiku_jpx_t *j, int *times)
{
    int in = pdf_int(pdf_get(doc, dict, "SMaskInData"), 0);

    *times = in == 2 || j->premultiplied;
    return in == 0 || j->alpha < 0 || pdf_get(doc, dict, "SMask") != NULL
           ? -1 : j->alpha;
}

/** @brief @p j's first colour channels through @p cs into @p img, whose part
 *         is set, taken back out of the opacity they were multiplied by;
 *         that made the alpha when asked.  @return 0, or -1. */
static int
jpx_into(tiku_pdf_t *doc, pdf_obj_t *dict, const tiku_jpx_t *j,
         const pdf_cs_t *cs, pdf_img_t *img)
{
    taker_t t, ta;
    unsigned char *line, *a, s[TIKU_JPX_COMPS];
    int from, end, x, y, k, times, alpha = jpx_opacity(doc, dict, j, &times);

    columns_of(img, &from, &end);
    line = pdf_room(doc, (size_t)(end - from) * 4);
    a = line != NULL ? line + (size_t)(end - from) * 3 : NULL;
    memset(&ta, 0, sizeof ta);
    if (line == NULL || take_into(doc, &t, img, 3, GREY) != 0) {
        free(line);
        return -1;
    }
    if (alpha >= 0 && take_into(doc, &ta, img, 0, 255) != 0) {
        take_end(&t);
        free(line);
        return -1;
    }
    for (y = img->y0 * img->fy; y < rows_end(img); y++) {
        for (x = from; x < end; x++) {
            long i = (long)y * j->w + x;
            unsigned char *px = line + (size_t)(x - from) * 3;

            for (k = 0; k < cs->n && k < TIKU_JPX_COMPS; k++) {
                s[k] = (unsigned char)jpx_eight(j, k, i, cs->kind == CS_INDEXED);
            }
            pdf_cs_sample(cs, s, 8, 0, NULL, px);
            if (alpha < 0) {
                continue;
            }
            a[x - from] = (unsigned char)jpx_eight(j, alpha, i, 0);
            for (k = 0; times && a[x - from] > 0 && k < 3; k++) {
                unsigned c = px[k] * 255u / a[x - from];

                px[k] = (unsigned char)(c > 255 ? 255 : c);
            }
        }
        take_row(&t, y, line);
        if (alpha >= 0) {
            take_row(&ta, y, a);
        }
    }
    take_end(&t);
    take_end(&ta);
    free(line);
    return 0;
}

/**
 * @brief A JPEG 2000's pixels into @p img, at the size it decodes to: in
 *        the dictionary's colour space when the channels can fill it,
 *        else the file's own, its opacity the alpha when asked (7.4.9).
 *        One the decoder refuses is a grey box.
 */
static int
from_jpx(tiku_pdf_t *doc, pdf_obj_t *dict, pdf_img_t *img,
         const pdf_img_place_t *at, const unsigned char *data, long n,
         pdf_obj_t *res)
{
    tiku_jpx_t j;
    pdf_cs_t *cs;
    int ncol, rc;

    if (tiku_jpx_decode(data, n, jpx_most(doc, img->sw, img->sh), &j) != 0) {
        return too_big(img->sw, img->sh) ? -1
               : grey_box(doc, img, at, img->sw, img->sh);
    }
    ncol = j.alpha >= 0 ? j.alpha : j.ncomp;
    cs = pdf_cs_load(doc, key(doc, dict, "ColorSpace", "CS"), res);
    if (cs == NULL || cs->kind == CS_PATTERN || cs->n > ncol) {
        pdf_cs_free(cs);
        cs = jpx_space(doc, &j, ncol);
    }
    part_of(img, at, j.w, j.h);
    rc = cs == NULL ? grey_box(doc, img, at, j.w, j.h)
                    : jpx_into(doc, dict, &j, cs, img);
    pdf_cs_free(cs);
    tiku_jpx_free(&j);
    return rc;
}

int
pdf_image_decode(tiku_pdf_t *doc, pdf_obj_t *dict, const unsigned char *raw,
                 long rawn, pdf_obj_t *res, const pdf_img_place_t *at,
                 pdf_img_t *out)
{
    pdf_rows_t rows;
    const char *filter = NULL;
    pdf_obj_t *im = key(doc, dict, "ImageMask", "IM");
    pdf_obj_t *interpolation = key(doc, dict, "Interpolate", "I");
    int rc, big, was = doc->lacking;

    memset(out, 0, sizeof *out);
    out->interpolate =
        interpolation && interpolation->kind == PDF_BOOL && interpolation->u.b;
    out->sw = pdf_int(key(doc, dict, "Width", "W"), 0);
    out->sh = pdf_int(key(doc, dict, "Height", "H"), 0);
    if (out->sw <= 0 || out->sh <= 0) {
        return -1;
    }
    doc->lacking = 0;               /* of this picture alone, until done */
    big = too_big(out->sw, out->sh);    /* JPX alone copes */
    if (im != NULL && im->kind == PDF_BOOL && im->u.b) {
        out->stencil = 1;
        part_of(out, at, out->sw, out->sh);
        rc = load_mask(doc, dict, raw, rawn, out, 1, res);
    } else if (pdf_rows_open(doc, dict, raw, rawn, &rows, &filter) != 0) {
        rc = big || doc->lacking ? -1
             : grey_box(doc, out, at, out->sw, out->sh);
    } else {
        if (filter != NULL && !strcmp(filter, "JPXDecode")) {
            rc = from_jpx(doc, dict, out, at, rows.data, rows.n, res);
        } else if (big) {
            rc = -1;
        } else if (filter == NULL) {
            rc = from_samples(doc, dict, out, at, &rows, res);
        } else if (!strcmp(filter, "DCTDecode")) {
            double dec[8];
            int ndec = decode_array(doc, dict, dec, 8);

            rc = from_jpeg(doc, out, at, rows.data, rows.n,
                           ndec >= 2 && dec[0] > dec[1]);
        } else {
            rc = grey_box(doc, out, at, out->sw, out->sh);
        }
        pdf_rows_close(&rows);
        if (rc == 0 && raw == NULL) {
            rc = load_alpha(doc, dict, out, res);
        }
    }
    if (rc != 0) {
        pdf_image_free(out);
    }
    doc->lacking |= was;
    return rc;
}

void
pdf_image_free(pdf_img_t *img)
{
    if (img != NULL) {
        free(img->rgb);
        free(img->alpha);
        img->rgb = img->alpha = NULL;
    }
}

/* --------------------------------------------------------------- drawing  */

/** @brief The device pixels the unit square covers under @p ctm,
 *        clipped to @p pw by @p ph.  @return 0 when none. */
static int
device_box(const pdf_mat_t *ctm, int pw, int ph, int *box)
{
    double minx = 0, maxx = 0, miny = 0, maxy = 0;
    int k;

    for (k = 0; k < 4; k++) {
        double x, y;

        pdf_mat_apply(ctm, (k == 1 || k == 2) ? 1 : 0, (k >= 2) ? 1 : 0,
                      &x, &y);
        if (k == 0 || x < minx) minx = x;
        if (k == 0 || x > maxx) maxx = x;
        if (k == 0 || y < miny) miny = y;
        if (k == 0 || y > maxy) maxy = y;
    }
    box[0] = within(minx, pw);
    box[1] = within(miny, ph);
    box[2] = within(maxx + 0.9999, pw);
    box[3] = within(maxy + 0.9999, ph);
    return box[0] < box[2] && box[1] < box[3];
}

/* Added to a pixel's place across the image and down it, both 0 to 1: a
 * pixel whose middle is on the line between two samples takes the further
 * one, whatever the rounding of the part of the page that is drawn. */
#define HAIR 1e-9

/** @brief Where the image is sampled for one device column or row: a sample,
 *         and the two either side of the point with the second's share. */
typedef struct {
    int      at;                    /* in the part, or -1 for none        */
    int      a, b;                  /* the pair, in the part              */
    unsigned share;                 /* of b, out of 256                   */
} spot_t;

/** @brief The spot at @p u of the image's @p n samples one way, of which
 *         the part has @p held from @p first; none unless @p on. */
static spot_t
spot(double u, int on, int n, int first, int held)
{
    spot_t s = {-1, 0, 0, 0};
    double x = u * n - 0.5;
    int left, right;

    if (!on) {
        return s;
    }
    s.at = (int)(u * n);
    s.at = (s.at >= n ? n - 1 : s.at) - first;
    if (s.at < 0 || s.at >= held) {
        s.at = -1;
        return s;
    }
    left = (int)floor(x);
    s.share = (unsigned)((x - left) * 256 + 0.5);
    right = left + 1 >= n ? n - 1 : left + 1;
    left = left < 0 ? 0 : left;
    s.a = left < first ? 0 : left - first;
    s.b = right - first >= held ? held - 1 : right - first;
    return s;
}

/** @brief Sample @p at of the image's part, 0xffRRGGBB: a stencil's is the
 *         colour @p fill. */
static uint32_t
colour_at(const pdf_img_t *image, size_t at, uint32_t fill)
{
    const unsigned char *c;

    if (image->rgb == NULL) {
        return fill;
    }
    if (image->parts == 1) {
        return 0xff000000u | image->rgb[at] * 0x10101u;
    }
    c = image->rgb + at * 3;
    return 0xff000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2];
}

/** @brief The four samples about a point mixed by their shares, colours by
 *         their alpha too: 0xAARRGGBB, a stencil's colour @p fill. */
static uint32_t
smooth_sample(const pdf_img_t *image, const spot_t *x, const spot_t *y,
              uint32_t fill)
{
    unsigned weight[4] = {(256 - x->share) * (256 - y->share),
                          x->share * (256 - y->share),
                          (256 - x->share) * y->share, x->share * y->share};
    uint64_t alpha = 0, colour[3] = {0, 0, 0};
    uint32_t result;

    for (unsigned i = 0; i < 4; i++) {
        size_t at = (size_t)(i & 2 ? y->b : y->a) * (size_t)image->cw +
                    (size_t)(i & 1 ? x->b : x->a);
        uint32_t w = weight[i] * (image->alpha ? image->alpha[at] : 255u);

        alpha += w;
        for (unsigned k = 0; k < 3; k++) {
            colour[k] += (uint64_t)w * ((colour_at(image, at, fill) >>
                                         (16 - 8 * k)) & 255);
        }
    }
    result = (uint32_t)((alpha + 32768) >> 16) << 24;
    for (unsigned k = 0; k < 3; k++) {
        result |= (uint32_t)(alpha > 0 ? (colour[k] + alpha / 2) / alpha : 0)
                  << (16 - 8 * k);
    }
    return result;
}

/** @brief One device pixel of the image: sampled, masked, clipped, laid. */
static void
image_pixel(pdf_pix_t *pix, const pdf_img_t *src, const spot_t *sx,
            const spot_t *sy, const pdf_mask_t *clip, uint32_t fill, int ca,
            int x, int y)
{
    int a = ca, shape = 255;
    uint32_t color;
    size_t i;

    if (sx->at < 0 || sy->at < 0) {
        return;
    }
    i = (size_t)sy->at * (size_t)src->cw + (size_t)sx->at;
    if (src->interpolate) {
        color = smooth_sample(src, sx, sy, fill);
        a = (a * (int)(color >> 24) + 127) / 255;
    } else {
        color = colour_at(src, i, fill);
        if (src->alpha != NULL) {
            a = (a * src->alpha[i] + 127) / 255;
        }
    }
    if (clip != NULL && clip->a != NULL) {
        int kx = x - clip->x0, ky = y - clip->y0;

        if (kx < 0 || kx >= clip->w || ky < 0 || ky >= clip->h) {
            return;
        }
        shape = clip->a[(size_t)ky * clip->w + kx];
        a = (a * shape + 127) / 255;
    }
    if (a > 0) {
        pdf_blend(pix, pix->px + (size_t)y * pix->w + x, color, a, shape);
    }
}

int
pdf_image_place(const pdf_pix_t *pix, const pdf_mat_t *ctm,
                const pdf_mask_t *clip, pdf_img_place_t *out)
{
    out->ctm = *ctm;
    if (ctm->a * ctm->d == ctm->b * ctm->c ||
        !device_box(ctm, pix->w, pix->h, out->box)) {
        return 0;
    }
    if (clip != NULL && clip->a != NULL) {
        if (out->box[0] < clip->x0) out->box[0] = clip->x0;
        if (out->box[1] < clip->y0) out->box[1] = clip->y0;
        if (out->box[2] > clip->x0 + clip->w) out->box[2] = clip->x0 + clip->w;
        if (out->box[3] > clip->y0 + clip->h) out->box[3] = clip->y0 + clip->h;
    }
    return out->box[0] < out->box[2] && out->box[1] < out->box[3];
}

void
pdf_image_draw(tiku_pdf_t *doc, pdf_pix_t *pix, const pdf_img_t *img,
               const pdf_img_place_t *at, const pdf_mask_t *clip,
               uint32_t fill, double alpha)
{
    pdf_mat_t inv = inverse(&at->ctm);
    int upright = inv.b == 0 && inv.c == 0, x, y;
    int ca = (int)(alpha * 255 + 0.5);
    spot_t *across, down = {-1, 0, 0, 0};   /* none, off it or for a NaN */
    double u, v;

    if (ca <= 0 || (img->rgb == NULL && img->alpha == NULL)) {
        return;
    }
    if (ca > 255) ca = 255;
    across = pdf_room(doc, (size_t)(at->box[2] - at->box[0]) * sizeof *across);
    if (across == NULL) {
        return;
    }
    /* Upright, a column's place in the image is every row's, and a row's
     * every column's. */
    for (y = at->box[1]; y < at->box[3]; y++) {
        for (x = at->box[0]; x < at->box[2]; x++) {
            spot_t *s = &across[x - at->box[0]];

            if (!upright || y == at->box[1] || x == at->box[0]) {
                pdf_mat_apply(&inv, x + 0.5, y + 0.5, &u, &v);
                u += HAIR;
                v -= HAIR;
                if (!upright || y == at->box[1]) {
                    *s = spot(u, u >= 0 && u < 1, img->w, img->x0, img->cw);
                }
                if (!upright || x == at->box[0]) {
                    down = spot(1 - v, v >= 0 && v < 1, img->h, img->y0, img->ch);
                }
            }
            image_pixel(pix, img, s, &down, clip, fill, ca, x, y);
        }
    }
    free(across);
}
