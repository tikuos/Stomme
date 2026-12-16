/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_split_paint.h - etched grip divider painter for tiku_split_t.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_SPLIT_PAINT_H_
#define TIKU_SPLIT_PAINT_H_

#include "tiku_gfx.h"
#include "tiku_split.h"

/** @brief Paint the divider bar @p bar of split controller @p sp. */
void tiku_split_draw(const tiku_split_t *sp, tiku_surface_t *s,
                     tiku_rect_t bar);

#endif /* TIKU_SPLIT_PAINT_H_ */
