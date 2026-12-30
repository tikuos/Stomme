/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_rowpack.c - pixels packed a row at a time.
 *
 * A row is a list of pieces, each two bytes of kind and count and then its
 * colours: one for a stretch, one a pixel for the rest.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_rowpack.h"

#include <stdlib.h>
#include <string.h>

#define COUNT_MAX 16384             /* the most pixels a piece holds      */
#define RUN_MIN   6                 /* a shorter stretch is no smaller    */

/* A piece's kind, the top two bits of its head. */
enum { SAME_GREY, SAME_COLOUR, GREYS, COLOURS };

/** @brief Whether @p v is a grey. */
static int
is_grey(uint32_t v)
{
    return ((v >> 8) & 0xffffu) == (v & 0xffffu);
}

/** @brief How many pixels from @p i on are @p px[i]'s colour, counted no
 *         further than @p most. */
static int
alike(const uint32_t *px, int i, int w, int most)
{
    uint32_t v = px[i] & 0xffffffu;
    int n = 1;

    while (n < most && i + n < w && (px[i + n] & 0xffffffu) == v) {
        n++;
    }
    return n;
}

/** @brief @p v at @p out, a byte for a grey and three otherwise.
 *  @return how many bytes. */
static size_t
put_pixel(unsigned char *out, uint32_t v, int grey)
{
    if (out != NULL) {
        out[0] = (unsigned char)v;
        if (!grey) {
            out[1] = (unsigned char)(v >> 8);
            out[2] = (unsigned char)(v >> 16);
        }
    }
    return grey ? 1u : 3u;
}

/** @brief Row @p px of @p w pixels packed at @p out, or only measured when
 *         that is NULL.  @return its bytes. */
static size_t
pack_row(const uint32_t *px, int w, unsigned char *out)
{
    size_t at = 0;
    int i = 0;

    while (i < w) {
        int n = alike(px, i, w, COUNT_MAX), grey = is_grey(px[i]), kind, k;
        size_t head = at;

        at += 2;
        if (n >= RUN_MIN) {
            kind = grey ? SAME_GREY : SAME_COLOUR;
            at += put_pixel(out != NULL ? out + at : NULL, px[i], grey);
        } else {
            /* To the next stretch, or to where greys start or end. */
            kind = grey ? GREYS : COLOURS;
            for (n = 0; n < COUNT_MAX && i + n < w; n++) {
                if (is_grey(px[i + n]) != grey ||
                    (n > 0 && alike(px, i + n, w, RUN_MIN) >= RUN_MIN)) {
                    break;
                }
            }
            for (k = 0; k < n; k++) {
                at += put_pixel(out != NULL ? out + at : NULL, px[i + k],
                                grey);
            }
        }
        if (out != NULL) {
            out[head] = (unsigned char)(n - 1);
            out[head + 1] = (unsigned char)(kind << 6 | (n - 1) >> 8);
        }
        i += n;
    }
    return at;
}

tiku_rowpack_t *
tiku_rowpack_new(const uint32_t *px, int w, int h)
{
    size_t bytes, at;
    tiku_rowpack_t *p;
    int y;

    if (px == NULL || w <= 0 || h <= 0) {
        return NULL;
    }
    at = bytes = sizeof *p + (size_t)h * sizeof p->row[0];
    for (y = 0; y < h; y++) {
        bytes += pack_row(px + (size_t)y * (size_t)w, w, NULL);
    }
    if (bytes > UINT32_MAX || (p = malloc(bytes)) == NULL) {
        return NULL;
    }
    p->w = w;
    p->h = h;
    p->bytes = bytes;
    for (y = 0; y < h; y++) {
        p->row[y] = (uint32_t)at;
        at += pack_row(px + (size_t)y * (size_t)w, w,
                       (unsigned char *)p + at);
    }
    return p;
}

void
tiku_rowpack_row(const tiku_rowpack_t *p, int y, int x, int n, uint32_t *out)
{
    const unsigned char *s;
    int at = 0;                     /* the column the piece at s starts at */

    if (p == NULL || y < 0 || y >= p->h) {
        return;
    }
    if (x < 0) {
        out -= x;
        n += x;
        x = 0;
    }
    if (n > p->w - x) {
        n = p->w - x;
    }
    s = (const unsigned char *)p + p->row[y];
    while (n > 0) {
        int kind = s[1] >> 6, count = ((s[1] & 0x3f) << 8 | s[0]) + 1;
        int size = kind == SAME_GREY || kind == GREYS ? 1 : 3;
        int skip = x - at, take = count - skip, i;
        const unsigned char *c = s + 2;

        s = c + (kind >= GREYS ? (size_t)count * (size_t)size : (size_t)size);
        at += count;
        if (take <= 0) {
            continue;
        }
        if (take > n) {
            take = n;
        }
        if (kind == GREYS) {
            for (c += skip, i = 0; i < take; i++) {
                out[i] = c[i] * 0x10101u;
            }
        } else if (kind == COLOURS) {
            for (c += (size_t)skip * 3, i = 0; i < take; i++, c += 3) {
                out[i] = (uint32_t)c[2] << 16 | (uint32_t)c[1] << 8 | c[0];
            }
        } else {
            uint32_t v = size == 1 ? c[0] * 0x10101u
                         : (uint32_t)c[2] << 16 | (uint32_t)c[1] << 8 | c[0];

            for (i = 0; i < take; i++) {
                out[i] = v;
            }
        }
        out += take;
        x += take;
        n -= take;
    }
}
