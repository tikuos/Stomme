/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_split.h - draggable vertical or horizontal split-pane controller.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_SPLIT_H_
#define TIKU_SPLIT_H_

#include "tiku_event.h"
#include "tiku_geom.h"
#include "tiku_input.h"

/** @brief State for a two-pane split container with a draggable divider. */
typedef struct {
    int vertical;   /* 1 = left/right split, 0 = top/bottom split */
    int ratio_pm;   /* divider position in 0..1000 permille of span */
    int min_a;      /* minimum pixel size of the first pane */
    int min_b;      /* minimum pixel size of the second pane */
    int thick;      /* visible divider thickness in pixels */
    int hit_pad;    /* extra touch hit padding on each side of the bar */
    int dragging;   /* nonzero while pointer holds the divider */
} tiku_split_t;

/** @brief Outcome of feeding one input event to tiku_split_event(). */
typedef struct {
    int handled;    /* nonzero when the split consumed the event */
    int changed;    /* nonzero when divider ratio or drag state changed */
} tiku_split_result_t;

/** @brief Initialize @p sp with orientation, ratio in 0..1000 and minimums. */
void tiku_split_init(tiku_split_t *sp, int vertical, int ratio_pm,
                     int min_a, int min_b, int thick, int hit_pad);

/** @brief Partition @p bounds into first pane, divider bar, touch hit rect
 *         and second pane.  Any output pointer may be NULL. */
void tiku_split_layout(const tiku_split_t *sp, tiku_rect_t bounds,
                       tiku_rect_t *pane_a, tiku_rect_t *bar,
                       tiku_rect_t *hit, tiku_rect_t *pane_b);

/** @brief Handle pointer drag events on the divider inside @p bounds. */
tiku_split_result_t tiku_split_event(tiku_split_t *sp,
                                     const tiku_input_event_t *ev,
                                     tiku_rect_t bounds);

#endif /* TIKU_SPLIT_H_ */
