/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_scrollview.h - touch-scrollable list controller over tiku_list_t and
 * tiku_scroll_t: drag slop, scrollbar arrows/thumb, wheel, keys, double-tap.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_SCROLLVIEW_H_
#define TIKU_SCROLLVIEW_H_

#include <stdint.h>

#include "tiku_event.h"
#include "tiku_geom.h"
#include "tiku_input.h"
#include "tiku_list.h"
#include "tiku_scroll.h"

#define TIKU_SCROLLVIEW_DEFAULT_BAR_W      18
#define TIKU_SCROLLVIEW_DEFAULT_SLOP       6
#define TIKU_SCROLLVIEW_DEFAULT_DBLTAP_US  500000LL

/** @brief Scrollable list state combining selection, scrollbar and drag. */
typedef struct {
    tiku_list_t   list;
    tiku_scroll_t scroll;
    int           bar_w;
    int           slop_px;
    int           drag_mode;      /* 0=none, 1=press, 2=scrollbar, 3=pan */
    int           drag_press_y;
    int           drag_press_top;
    int           drag_press_row;
    int           last_tap_row;
    int64_t       last_tap_us;
    int64_t       dbltap_us;
} tiku_scrollview_t;

/** @brief Outcome of feeding one input event to tiku_scrollview_event(). */
typedef struct {
    int handled;    /* nonzero when the scrollview consumed the event */
    int changed;    /* nonzero when selection or scroll position moved */
    int activated;  /* row index on Return or double-tap, else -1 */
} tiku_scrollview_result_t;

/** @brief Initialize @p sv with @p row_h pixels per row (0 uses default). */
void tiku_scrollview_init(tiku_scrollview_t *sv, int row_h, int single_select);

/** @brief Split @p well into the inner rows rect and optional scrollbar rect. */
void tiku_scrollview_layout(const tiku_scrollview_t *sv, tiku_rect_t well,
                            tiku_rect_t *rows_out, tiku_rect_t *bar_out);

/** @brief Reconcile scroll bounds and visible top row against @p well. */
void tiku_scrollview_sync(tiku_scrollview_t *sv, tiku_rect_t well);

/** @brief Set row count and keep scroll bounds and selection valid. */
void tiku_scrollview_set_count(tiku_scrollview_t *sv, int count,
                               tiku_rect_t well);

/** @brief Select @p row exclusively and scroll it into view inside @p well. */
void tiku_scrollview_select(tiku_scrollview_t *sv, int row, tiku_rect_t well);

/** @brief Scroll @p sv so @p row is visible inside @p well. */
void tiku_scrollview_reveal(tiku_scrollview_t *sv, int row, tiku_rect_t well);

/** @brief Return the chosen row index, or -1 when nothing is selected. */
int tiku_scrollview_chosen(const tiku_scrollview_t *sv);

/** @brief Advance held scrollbar arrow repeat; returns nonzero if scrolled. */
int tiku_scrollview_tick(tiku_scrollview_t *sv, tiku_rect_t well);

/** @brief Route one input event through @p sv inside @p well. */
tiku_scrollview_result_t tiku_scrollview_event(tiku_scrollview_t *sv,
                                               const tiku_input_event_t *ev,
                                               tiku_rect_t well, int focused);

#endif /* TIKU_SCROLLVIEW_H_ */
