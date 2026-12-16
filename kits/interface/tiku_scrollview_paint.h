/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_scrollview_paint.h - painter for tiku_scrollview_t: framed well,
 * zebra/selection fill, custom row callback, empty state and scrollbar.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_SCROLLVIEW_PAINT_H_
#define TIKU_SCROLLVIEW_PAINT_H_

#include "tiku_gfx.h"
#include "tiku_scrollview.h"

/** @brief Caller row painter called inside each clipped row rectangle @p r. */
typedef void (*tiku_scrollview_row_fn)(tiku_surface_t *s, tiku_rect_t r,
                                       int index, int selected, void *ctx);

/** @brief Paint @p sv inside @p well with @p draw_row, optional @p empty_text
 *         when empty, and a focus frame when @p focused is nonzero. */
void tiku_scrollview_draw(tiku_scrollview_t *sv, tiku_surface_t *s,
                          tiku_rect_t well, int focused,
                          tiku_scrollview_row_fn draw_row, void *ctx,
                          const char *empty_text);

#endif /* TIKU_SCROLLVIEW_PAINT_H_ */
