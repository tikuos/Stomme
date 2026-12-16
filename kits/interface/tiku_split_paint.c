/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_split_paint.c - etched grip divider renderer for tiku_split_t.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_split_paint.h"

void
tiku_split_draw(const tiku_split_t *sp, tiku_surface_t *s, tiku_rect_t bar)
{
    int dark_theme, active;
    tiku_rgb_t bg, hi, sh;
    int cx, cy, i;

    if (sp == NULL || s == NULL || tiku_rect_empty(bar)) {
        return;
    }
    dark_theme = tiku_theme_is_dark();
    active = sp->dragging != 0;
    if (active) {
        bg = tiku_rgb_mix(TIKU_C_PANEL, TIKU_C_SELECT, 72u);
    } else {
        bg = TIKU_C_PANEL;
    }
    hi = dark_theme
       ? tiku_rgb_mix(TIKU_C_PANEL, TIKU_C_TEXT, 44u)
       : tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_MAX);
    sh = dark_theme
       ? tiku_tint(TIKU_C_PANEL, 1.40f)
       : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_3);

    tiku_fill(s, bar, bg);
    cx = bar.x + bar.w / 2;
    cy = bar.y + bar.h / 2;

    if (sp->vertical) {
        if (bar.h > 8) {
            tiku_vline(s, cx - 2, bar.y + 4, bar.h - 8, hi);
            tiku_vline(s, cx + 2, bar.y + 4, bar.h - 8, sh);
        }
        for (i = -2; i <= 2; i++) {
            int dy = cy + i * 6;
            if (dy - 1 >= bar.y && dy + 1 < bar.y + bar.h) {
                tiku_fill(s, (tiku_rect_t){ cx - 1, dy - 1, 2, 2 }, sh);
                tiku_fill(s, (tiku_rect_t){ cx, dy, 1, 1 }, hi);
            }
        }
    } else {
        if (bar.w > 8) {
            tiku_hline(s, bar.x + 4, cy - 2, bar.w - 8, hi);
            tiku_hline(s, bar.x + 4, cy + 2, bar.w - 8, sh);
        }
        for (i = -2; i <= 2; i++) {
            int dx = cx + i * 6;
            if (dx - 1 >= bar.x && dx + 1 < bar.x + bar.w) {
                tiku_fill(s, (tiku_rect_t){ dx - 1, cy - 1, 2, 2 }, sh);
                tiku_fill(s, (tiku_rect_t){ dx, cy, 1, 1 }, hi);
            }
        }
    }
}
