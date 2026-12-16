/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_scrollview.c - touch-scrollable list controller behaviour.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_scrollview.h"
#include "tiku_measure.h"

#include <string.h>

void
tiku_scrollview_init(tiku_scrollview_t *sv, int row_h, int single_select)
{
    if (sv == NULL) {
        return;
    }
    memset(sv, 0, sizeof *sv);
    tiku_list_init(&sv->list, single_select);
    tiku_list_set_row_h(&sv->list, row_h > 0 ? row_h : tiku_measure_row_h());
    tiku_scroll_init(&sv->scroll, 1);
    sv->bar_w = TIKU_SCROLLVIEW_DEFAULT_BAR_W;
    sv->slop_px = TIKU_SCROLLVIEW_DEFAULT_SLOP;
    sv->drag_press_row = -1;
    sv->last_tap_row = -1;
    sv->dbltap_us = TIKU_SCROLLVIEW_DEFAULT_DBLTAP_US;
}

void
tiku_scrollview_layout(const tiku_scrollview_t *sv, tiku_rect_t well,
                       tiku_rect_t *rows_out, tiku_rect_t *bar_out)
{
    tiku_rect_t full_rows;
    tiku_rect_t bar = { 0, 0, 0, 0 };
    int vis, bw;

    if (well.w <= 4 || well.h <= 4) {
        if (rows_out != NULL) { *rows_out = (tiku_rect_t){ 0, 0, 0, 0 }; }
        if (bar_out != NULL)  { *bar_out = bar; }
        return;
    }
    full_rows = (tiku_rect_t){ well.x + 2, well.y + 2, well.w - 4, well.h - 4 };
    bw = (sv != NULL && sv->bar_w > 0) ? sv->bar_w : TIKU_SCROLLVIEW_DEFAULT_BAR_W;
    vis = (sv != NULL) ? tiku_list_visible_rows(&sv->list, full_rows) : 1;
    if (sv != NULL && sv->list.count > vis && well.w > bw + 20) {
        bar = (tiku_rect_t){ well.x + well.w - bw - 2, well.y + 2,
                             bw, well.h - 4 };
        full_rows.w = well.w - bw - 4;
    }
    if (rows_out != NULL) { *rows_out = full_rows; }
    if (bar_out != NULL)  { *bar_out = bar; }
}

void
tiku_scrollview_sync(tiku_scrollview_t *sv, tiku_rect_t well)
{
    tiku_rect_t rows;
    int vis;

    if (sv == NULL) {
        return;
    }
    tiku_scrollview_layout(sv, well, &rows, NULL);
    vis = tiku_list_visible_rows(&sv->list, rows);
    tiku_scroll_set_range(&sv->scroll, sv->list.count, vis);
    tiku_list_scroll_to(&sv->list, sv->scroll.value, rows);
}

void
tiku_scrollview_set_count(tiku_scrollview_t *sv, int count, tiku_rect_t well)
{
    if (sv == NULL) {
        return;
    }
    tiku_list_set_count(&sv->list, count);
    tiku_scrollview_sync(sv, well);
}

void
tiku_scrollview_reveal(tiku_scrollview_t *sv, int row, tiku_rect_t well)
{
    tiku_rect_t rows;
    int vis, top, next;

    if (sv == NULL || row < 0 || row >= sv->list.count) {
        return;
    }
    tiku_scrollview_layout(sv, well, &rows, NULL);
    vis = tiku_list_visible_rows(&sv->list, rows);
    if (vis < 1) { vis = 1; }
    tiku_scroll_set_range(&sv->scroll, sv->list.count, vis);
    top = sv->list.top;
    if (row < top) {
        top = row;
    } else if (row >= top + vis) {
        top = row - vis + 1;
    }
    next = tiku_scroll_to(&sv->scroll, top);
    tiku_list_scroll_to(&sv->list, next, rows);
}

void
tiku_scrollview_select(tiku_scrollview_t *sv, int row, tiku_rect_t well)
{
    if (sv == NULL || row < 0 || row >= sv->list.count) {
        return;
    }
    tiku_list_select_only(&sv->list, row);
    tiku_scrollview_reveal(sv, row, well);
}

int
tiku_scrollview_chosen(const tiku_scrollview_t *sv)
{
    return (sv != NULL) ? tiku_list_chosen(&sv->list) : -1;
}

int
tiku_scrollview_tick(tiku_scrollview_t *sv, tiku_rect_t well)
{
    tiku_rect_t rows;
    int dir, prev, next;

    if (sv == NULL || sv->scroll.arrow_dir == 0) {
        return 0;
    }
    dir = tiku_scroll_arrow_repeat(&sv->scroll);
    if (dir == 0) {
        return 0;
    }
    prev = sv->scroll.value;
    next = tiku_scroll_to(&sv->scroll, prev + dir);
    if (next == prev) {
        return 0;
    }
    tiku_scrollview_layout(sv, well, &rows, NULL);
    tiku_list_scroll_to(&sv->list, next, rows);
    return 1;
}

tiku_scrollview_result_t
tiku_scrollview_event(tiku_scrollview_t *sv, const tiku_input_event_t *ev,
                      tiku_rect_t well, int focused)
{
    tiku_scrollview_result_t res = { 0, 0, -1 };
    tiku_rect_t rows, bar;

    if (sv == NULL || ev == NULL) {
        return res;
    }
    tiku_scrollview_sync(sv, well);
    tiku_scrollview_layout(sv, well, &rows, &bar);

    if (ev->type == TIKU_EVENT_DEACTIVATED) {
        if (sv->drag_mode != 0 || sv->scroll.tracking || sv->scroll.arrow_dir) {
            sv->drag_mode = 0;
            sv->drag_press_row = -1;
            tiku_scroll_release(&sv->scroll);
            res.changed = 1;
        }
        return res;
    }

    if (ev->type == TIKU_EVENT_KEY_DOWN && focused) {
        if (ev->key == TIKU_KEY_RETURN) {
            int chosen = tiku_list_chosen(&sv->list);
            if (chosen >= 0) {
                res.handled = 1;
                res.activated = chosen;
            }
            return res;
        }
        if (tiku_list_key(&sv->list, (unsigned)ev->key,
                          (unsigned)ev->modifiers, rows)) {
            int chosen = tiku_list_chosen(&sv->list);
            if (chosen >= 0) {
                tiku_scrollview_reveal(sv, chosen, well);
            }
            res.handled = 1;
            res.changed = 1;
            return res;
        }
        return res;
    }

    if (ev->type == TIKU_EVENT_WHEEL &&
        tiku_rect_contains(well, ev->x, ev->y) && ev->dy != 0) {
        int prev = sv->list.top;
        int next = tiku_scroll_to(&sv->scroll, sv->list.top + ev->dy);
        tiku_list_scroll_to(&sv->list, next, rows);
        res.handled = 1;
        res.changed = (next != prev);
        return res;
    }

    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1) {
        if (!tiku_rect_contains(well, ev->x, ev->y)) {
            return res;
        }
        res.handled = 1;
        if (tiku_rect_contains(bar, ev->x, ev->y)) {
            int bw = bar.w;
            int next;
            sv->drag_mode = 2;
            if (ev->y < bar.y + bw) {
                tiku_scroll_arrow_press(&sv->scroll, -1);
                next = tiku_scroll_to(&sv->scroll, sv->scroll.value - 1);
            } else if (ev->y >= bar.y + bar.h - bw) {
                tiku_scroll_arrow_press(&sv->scroll, 1);
                next = tiku_scroll_to(&sv->scroll, sv->scroll.value + 1);
            } else {
                int track = bar.h - 2 * bw;
                next = tiku_scroll_press(&sv->scroll, track,
                                         ev->y - bar.y - bw);
            }
            tiku_list_scroll_to(&sv->list, next, rows);
            res.changed = 1;
            return res;
        }
        sv->drag_mode = 1;
        sv->drag_press_y = ev->y;
        sv->drag_press_top = sv->list.top;
        sv->drag_press_row = tiku_list_at(&sv->list, rows, ev->x, ev->y);
        return res;
    }

    if (ev->type == TIKU_EVENT_POINTER_MOVE && sv->drag_mode != 0) {
        res.handled = 1;
        if (sv->drag_mode == 2 && sv->scroll.tracking) {
            int bw = bar.w;
            int track = bar.h - 2 * bw;
            int prev = sv->list.top;
            int next = tiku_scroll_drag(&sv->scroll, track,
                                        ev->y - bar.y - bw);
            tiku_list_scroll_to(&sv->list, next, rows);
            res.changed = (next != prev);
        } else if (sv->drag_mode == 1 || sv->drag_mode == 3) {
            int dy = sv->drag_press_y - ev->y;
            int slop = sv->slop_px > 0 ? sv->slop_px : TIKU_SCROLLVIEW_DEFAULT_SLOP;
            if (sv->drag_mode == 1 && (dy > slop || dy < -slop)) {
                sv->drag_mode = 3;
                sv->drag_press_row = -1;
            }
            if (sv->drag_mode == 3) {
                int rh = sv->list.row_h > 0 ? sv->list.row_h : 1;
                int prev = sv->list.top;
                int next = tiku_scroll_to(&sv->scroll,
                                          sv->drag_press_top + dy / rh);
                tiku_list_scroll_to(&sv->list, next, rows);
                res.changed = (next != prev);
            }
        }
        return res;
    }

    if (ev->type == TIKU_EVENT_POINTER_UP && ev->button == 1 &&
        sv->drag_mode != 0) {
        res.handled = 1;
        if (sv->drag_mode == 1) {
            int row = tiku_list_at(&sv->list, rows, ev->x, ev->y);
            if (sv->drag_press_row >= 0 && row == sv->drag_press_row &&
                row < sv->list.count) {
                tiku_list_select_only(&sv->list, row);
                res.changed = 1;
                if (sv->dbltap_us > 0 && row == sv->last_tap_row &&
                    ev->time_us > sv->last_tap_us &&
                    ev->time_us - sv->last_tap_us <= sv->dbltap_us) {
                    sv->last_tap_row = -1;
                    sv->last_tap_us = 0;
                    res.activated = row;
                } else {
                    sv->last_tap_row = row;
                    sv->last_tap_us = ev->time_us;
                }
            } else if (sv->drag_press_row < 0 && row < 0) {
                tiku_list_select_none(&sv->list);
                res.changed = 1;
            }
        }
        sv->drag_mode = 0;
        sv->drag_press_row = -1;
        tiku_scroll_release(&sv->scroll);
        res.changed = 1;
        return res;
    }

    return res;
}
