/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * pdf_fixture.h - what the PDF tests write their files with: objects,
 * streams and the table that finds them, bytes in a zlib wrapper, and a
 * TrueType face whose letter A is a square.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PDF_FIXTURE_H
#define PDF_FIXTURE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** @brief A file being written, and where its objects are. */
typedef struct {
    char *p;
    long  n, cap;
    long  off[64];
    int   nobj;
} pdfw_t;

/** @brief @p n bytes at @p s, written next. */
static void
w(pdfw_t *b, const char *s, long n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->p = realloc(b->p, (size_t)b->cap);
    }
    memcpy(b->p + b->n, s, (size_t)n);
    b->n += n;
    b->p[b->n] = '\0';
}

/** @brief The words @p s, written next. */
static void
ws(pdfw_t *b, const char *s)
{
    w(b, s, (long)strlen(s));
}

/** @brief "N 0 obj" at the current offset, remembered for the table. */
static void
obj(pdfw_t *b, int num, const char *body)
{
    char head[32];

    b->off[num] = b->n;
    if (num >= b->nobj) {
        b->nobj = num + 1;
    }
    snprintf(head, sizeof head, "%d 0 obj\n", num);
    ws(b, head);
    ws(b, body);
    ws(b, "\nendobj\n");
}

/** @brief A stream object with the length it really has. */
static void
stream(pdfw_t *b, int num, const char *dict_inner, const char *data, long n)
{
    char head[512];

    b->off[num] = b->n;
    if (num >= b->nobj) {
        b->nobj = num + 1;
    }
    snprintf(head, sizeof head, "%d 0 obj\n<< %s /Length %ld >>\nstream\n",
             num, dict_inner, n);
    ws(b, head);
    w(b, data, n);
    ws(b, "\nendstream\nendobj\n");
}

/** @brief The table and trailer, with @p lie added to every offset. */
static void
xref(pdfw_t *b, int root, long lie)
{
    char line[64];
    long start = b->n;
    int i;

    snprintf(line, sizeof line, "xref\n0 %d\n", b->nobj);
    ws(b, line);
    ws(b, "0000000000 65535 f \n");
    for (i = 1; i < b->nobj; i++) {
        snprintf(line, sizeof line, "%010ld 00000 n \n", b->off[i] + lie);
        ws(b, line);
    }
    snprintf(line, sizeof line, "trailer\n<< /Size %d /Root %d 0 R >>\n"
             "startxref\n%ld\n%%%%EOF\n", b->nobj, root, start);
    ws(b, line);
}

/** @brief A zlib stream holding @p n bytes stored, not compressed. */
static long
stored_zlib(const char *in, long n, char *out)
{
    long k = 0;

    out[k++] = 0x78;
    out[k++] = 0x01;
    out[k++] = 0x01;                /* last block, stored */
    out[k++] = (char)(n & 0xff);
    out[k++] = (char)((n >> 8) & 0xff);
    out[k++] = (char)(~n & 0xff);
    out[k++] = (char)((~n >> 8) & 0xff);
    memcpy(out + k, in, (size_t)n);
    k += n;
    out[k++] = 0;                   /* an Adler-32 nobody checks */
    out[k++] = 0;
    out[k++] = 0;
    out[k++] = 1;
    return k;
}

/** @brief @p n bytes of a big-endian number at @p p. */
static void
be(unsigned char *p, int n, long v)
{
    while (n-- > 0) {
        p[n] = (unsigned char)v;
        v >>= 8;
    }
}

/** @brief A TrueType face of two glyphs, the second, for "A", a square
 *         as large as the em.  @return its bytes, in @p font. */
static size_t
square_face(unsigned char font[600])
{
    static const struct { const char *tag; int n; } table[] = {
        {"cmap", 44}, {"glyf", 34}, {"head", 54}, {"hhea", 36},
        {"hmtx", 8}, {"loca", 12}, {"maxp", 32} };
    unsigned char *t[7];
    int i, at = 12 + 16 * 7;

    memset(font, 0, 600);
    be(font, 4, 0x10000);
    be(font + 4, 2, 7);
    for (i = 0; i < 7; i++) {
        memcpy(font + 12 + 16 * i, table[i].tag, 4);
        be(font + 20 + 16 * i, 4, at);
        be(font + 24 + 16 * i, 4, table[i].n);
        t[i] = font + at;
        at += (table[i].n + 3) & ~3;
    }
    be(t[0] + 2, 2, 1);             /* cmap: Windows, format 4, A to 1 */
    be(t[0] + 4, 2, 3);
    be(t[0] + 6, 2, 1);
    be(t[0] + 8, 4, 12);
    be(t[0] + 12, 2, 4);
    be(t[0] + 14, 2, 32);
    be(t[0] + 18, 2, 4);
    be(t[0] + 26, 2, 'A');
    be(t[0] + 28, 2, 0xffff);
    be(t[0] + 32, 2, 'A');
    be(t[0] + 34, 2, 0xffff);
    be(t[0] + 36, 2, 1 - 'A');
    be(t[0] + 38, 2, 1);
    be(t[1], 2, 1);                 /* glyf: one contour, four corners */
    be(t[1] + 6, 2, 1000);
    be(t[1] + 8, 2, 1000);
    be(t[1] + 10, 2, 3);
    memset(t[1] + 14, 1, 4);
    be(t[1] + 20, 2, 1000);         /* across: 0, 1000, 1000, 0 */
    be(t[1] + 24, 2, -1000);
    be(t[1] + 30, 2, 1000);         /* up: 0, 0, 1000, 1000 */
    be(t[2], 4, 0x10000);
    be(t[2] + 12, 4, 0x5f0f3cf5);
    be(t[2] + 18, 2, 1000);         /* units to the em */
    be(t[2] + 50, 2, 1);
    be(t[3], 4, 0x10000);
    be(t[3] + 4, 2, 1000);
    be(t[3] + 34, 2, 2);
    be(t[4], 2, 1000);
    be(t[4] + 4, 2, 1000);
    be(t[5] + 8, 4, 34);            /* loca: nothing, then the square */
    be(t[6], 4, 0x10000);
    be(t[6] + 4, 2, 2);
    return (size_t)at;
}

#endif /* PDF_FIXTURE_H */
