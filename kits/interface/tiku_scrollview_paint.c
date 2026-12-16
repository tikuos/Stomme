/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_scrollview_paint.c - framed scrollable list renderer.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_scrollview_paint.h"
#include "tiku_font.h"
#include "tiku_ui.h"

void
tiku_scrollview_draw(tiku_scrollview_t *sv, tiku_surface_t *s,
                     tiku_rect_t well, int focused,
                     tiku_scrollview_row_fn draw_row, void *ctx,
                     const char *empty_text)
{
    tiku_rect_t rows, bar, saved;
    tiku_rgb_t stripe, sep;
    int vis, end, i;

    if (sv == NULL || s == NULL || tiku_rect_empty(well)) {
        return;
    }
    tiku_scrollview_sync(sv, well);
    tiku_scrollview_layout(sv, well, &rows, &bar);

    stripe = tiku_theme_is_dark()
           ? tiku_rgb_mix(TIKU_C_DOC, TIKU_C_TEXT, 10u)
           : tiku_tint(TIKU_C_DOC, TIKU_DARKEN_1);
    sep = tiku_theme_is_dark()
        ? tiku_rgb_mix(TIKU_C_DOC, TIKU_C_TEXT, 22u)
        : tiku_tint(TIKU_C_DOC, TIKU_DARKEN_1);

    tiku_ui_sunken(s, well, TIKU_C_DOC);

    saved = s->clip;
    tiku_clip_set(s, tiku_rect_intersect(saved, rows));

    if (sv->list.count == 0) {
        if (empty_text != NULL && empty_text[0] != '\0') {
            (void)tiku_text_centered(s, tiku_font_plain(), rows, empty_text,
                                     tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        }
    } else {
        vis = tiku_list_visible_rows(&sv->list, rows);
        end = sv->list.top + vis;
        if (end > sv->list.count) {
            end = sv->list.count;
        }
        for (i = sv->list.top; i < end; i++) {
            tiku_rect_t rr = tiku_list_row_rect(&sv->list, rows, i);
            int is_sel = tiku_list_selected(&sv->list, i);

            if (is_sel) {
                tiku_fill(s, rr, TIKU_C_SELECT);
            } else if ((i & 1) != 0) {
                tiku_fill(s, rr, stripe);
            }
            if (draw_row != NULL) {
                tiku_clip_set(s, tiku_rect_intersect(
                    tiku_rect_intersect(saved, rows), rr));
                draw_row(s, rr, i, is_sel, ctx);
                tiku_clip_set(s, tiku_rect_intersect(saved, rows));
            }
            if (!is_sel) {
                tiku_hline(s, rr.x, rr.y + rr.h - 1, rr.w, sep);
            }
        }
    }
    tiku_clip_set(s, saved);

    if (bar.w > 0 && tiku_scroll_max(&sv->scroll) > 0) {
        tiku_ui_scrollbar_held(s, bar,
                               (float)sv->scroll.value /
                                   (float)tiku_scroll_max(&sv->scroll),
                               (float)sv->scroll.visible /
                                   (float)sv->scroll.total,
                               0, sv->scroll.arrow_dir);
    }
    if (focused) {
        tiku_frame(s, well, TIKU_C_FOCUS);
    }
}
