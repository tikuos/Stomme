/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_rowpack.c - packed pictures read back exactly, whole rows and any
 * part of one, and take the memory the header says.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tiku_rowpack.h"

#define CHECK(x) do { if (!(x)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

/** @brief A number from a fixed sequence, so a failure repeats. */
static unsigned
next(void)
{
    static unsigned v = 12345;

    v = v * 1103515245u + 12345u;
    return v >> 16;
}

/** @brief Every row of @p px, whole and in parts, as packed. */
static int
same(const uint32_t *px, int w, int h, size_t *bytes)
{
    tiku_rowpack_t *p = tiku_rowpack_new(px, w, h);
    uint32_t *out = malloc((size_t)(w + 8) * sizeof *out);

    CHECK(p != NULL && out != NULL && p->w == w && p->h == h);
    for (int y = 0; y < h; y++) {
        for (int turn = 0; turn < 6; turn++) {
            int x = turn == 0 ? 0 : (int)(next() % (unsigned)w);
            int n = turn == 0 ? w : 1 + (int)(next() % (unsigned)(w - x));

            memset(out, 0x5a, (size_t)(w + 8) * sizeof *out);
            tiku_rowpack_row(p, y, x, n, out + 4);
            for (int i = 0; i < n; i++) {
                CHECK(out[4 + i] ==
                      (px[(size_t)y * (size_t)w + x + i] & 0xffffffu));
            }
            CHECK(out[3] == 0x5a5a5a5au && out[4 + n] == 0x5a5a5a5au);
        }
    }
    *bytes = p->bytes;
    free(p);
    free(out);
    return 0;
}

int
main(void)
{
    static uint32_t px[40000 * 3];
    size_t bytes, raw;
    tiku_rowpack_t *p;
    uint32_t out[4] = { 1, 2, 3, 4 };

    /* Noise: grey, coloured, and the two mixed pixel by pixel. */
    for (int kind = 0; kind < 3; kind++) {
        for (int i = 0; i < 300 * 20; i++) {
            unsigned g = next() & 255u;
            px[i] = 0xff000000u;    /* as a renderer leaves them */
            px[i] |= kind == 0 || (kind == 2 && next() % 2u) ? g * 0x10101u
                    : ((uint32_t)next() << 8 ^ next()) & 0xffffffu;
        }
        CHECK(same(px, 300, 20, &bytes) == 0);
        /* At most three bytes and a two-byte head a pixel. */
        CHECK(bytes < 300u * 20u * 5u + 1000u);
    }
    /* Stretches of every length about the shortest one counted. */
    for (int i = 0, k = 0; i < 300 * 20; k++) {
        uint32_t v = k % 3 ? (next() & 255u) * 0x10101u : next() & 0xffffffu;
        for (int n = 1 + (int)(next() % 14u); n > 0 && i < 300 * 20; n--) {
            px[i++] = v;
        }
    }
    CHECK(same(px, 300, 20, &bytes) == 0);
    /* Rows longer than one piece holds: a stretch, greys, colours. */
    for (int i = 0; i < 40000; i++) {
        px[i] = 0xffffffu;
        px[40000 + i] = (unsigned)(i % 251) * 0x10101u;
        px[80000 + i] = (unsigned)(i * 7) & 0xffffffu;
    }
    CHECK(same(px, 40000, 3, &bytes) == 0);
    /* A page of text: words of dark greys on white. */
    raw = 1000u * 120u * 4u;
    for (int i = 0; i < 1000 * 120; i++) {
        int line = i / 1000 % 18, x = i % 1000;
        px[i] = line > 4 && line < 14 && x % 7 < 3 ? (next() & 255u) * 0x10101u
                                                   : 0xffffffu;
    }
    CHECK(same(px, 1000, 120, &bytes) == 0);
    CHECK(bytes < raw / 6);
    /* One pixel; nothing; and what is outside the picture. */
    CHECK(same(px, 1, 1, &bytes) == 0);
    CHECK(tiku_rowpack_new(px, 0, 4) == NULL);
    CHECK(tiku_rowpack_new(NULL, 4, 4) == NULL);
    px[0] = 0x112233u;
    px[1] = 0x445566u;
    CHECK((p = tiku_rowpack_new(px, 2, 1)) != NULL);
    tiku_rowpack_row(p, 1, 0, 2, out);
    tiku_rowpack_row(p, -1, 0, 2, out);
    tiku_rowpack_row(p, 0, 2, 2, out);
    CHECK(out[0] == 1 && out[1] == 2 && out[2] == 3 && out[3] == 4);
    tiku_rowpack_row(p, 0, -1, 4, out);
    CHECK(out[0] == 1 && out[1] == 0x112233u && out[2] == 0x445566u &&
          out[3] == 4);
    free(p);
    puts("PASS: packed pictures read back exactly");
    return 0;
}
