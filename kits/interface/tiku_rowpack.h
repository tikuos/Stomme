/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_rowpack.h - a picture kept in less memory than its pixels take and
 * read back a row at a time, exactly.
 *
 * A stretch of one colour is counted, greys take a byte a pixel and other
 * colours three.  A page of black text on white takes about a tenth of
 * its pixels' memory; a photograph takes three quarters.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_ROWPACK_H_
#define TIKU_ROWPACK_H_

#include <stddef.h>
#include <stdint.h>

/** @brief A packed picture; its rows are read with tiku_rowpack_row(). */
typedef struct {
    int           w, h;
    size_t        bytes;            /**< what it takes, all told          */
    uint32_t      row[];            /**< where each row starts, from here */
} tiku_rowpack_t;

/** @brief The colours of @p w by @p h pixels at @p px packed, the top byte
 *         of each left out.
 *  @return it, or NULL for no size or no memory.
 *  @note The caller frees it with free(). */
tiku_rowpack_t *tiku_rowpack_new(const uint32_t *px, int w, int h);

/**
 * @brief @p n colours of row @p y from column @p x, into @p out, the top
 *        byte of each 0 as a surface's are.
 *
 * What lies outside the picture is left as it was in @p out.
 */
void tiku_rowpack_row(const tiku_rowpack_t *p, int y, int x, int n,
                      uint32_t *out);

#endif
