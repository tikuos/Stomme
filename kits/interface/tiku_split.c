/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_split.c - draggable split-pane geometry and pointer tracking.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_split.h"

#include <string.h>

static int
clamp_ratio(int pm)
{
    if (pm < 50) { return 50; }
    if (pm > 950) { return 950; }
    return pm;
}

static int
clamp_first_size(const tiku_split_t *sp, int avail, int want)
{
    int min_a = sp->min_a > 0 ? sp->min_a : 0;
    int min_b = sp->min_b > 0 ? sp->min_b : 0;
    int max_a;

    if (avail <= 0) {
        return 0;
    }
    if (min_a + min_b > avail) {
        int s = (avail * sp->ratio_pm) / 1000;
        if (s < 0) { s = 0; }
        if (s > avail) { s = avail; }
        return s;
    }
    max_a = avail - min_b;
    if (want < min_a) { want = min_a; }
    if (want > max_a) { want = max_a; }
    return want;
}

void
tiku_split_init(tiku_split_t *sp, int vertical, int ratio_pm,
                int min_a, int min_b, int thick, int hit_pad)
{
    if (sp == NULL) {
        return;
    }
    memset(sp, 0, sizeof *sp);
    sp->vertical = vertical ? 1 : 0;
    sp->ratio_pm = clamp_ratio(ratio_pm);
    sp->min_a = min_a > 0 ? min_a : 0;
    sp->min_b = min_b > 0 ? min_b : 0;
    sp->thick = thick > 0 ? thick : 10;
    sp->hit_pad = hit_pad >= 0 ? hit_pad : 0;
}

void
tiku_split_layout(const tiku_split_t *sp, tiku_rect_t bounds,
                  tiku_rect_t *pane_a, tiku_rect_t *bar,
                  tiku_rect_t *hit, tiku_rect_t *pane_b)
{
    tiku_rect_t a = { 0, 0, 0, 0 };
    tiku_rect_t b = { 0, 0, 0, 0 };
    tiku_rect_t div = { 0, 0, 0, 0 };
    tiku_rect_t dh = { 0, 0, 0, 0 };
    int thick, span, avail, first, pad;

    if (sp == NULL || tiku_rect_empty(bounds)) {
        if (pane_a != NULL) { *pane_a = a; }
        if (bar != NULL)    { *bar = div; }
        if (hit != NULL)    { *hit = dh; }
        if (pane_b != NULL) { *pane_b = b; }
        return;
    }
    thick = sp->thick > 0 ? sp->thick : 10;
    pad = sp->hit_pad >= 0 ? sp->hit_pad : 0;
    span = sp->vertical ? bounds.w : bounds.h;
    if (thick > span) {
        thick = span;
    }
    avail = span - thick;
    first = clamp_first_size(sp, avail, (avail * sp->ratio_pm) / 1000);

    if (sp->vertical) {
        a = (tiku_rect_t){ bounds.x, bounds.y, first, bounds.h };
        div = (tiku_rect_t){ bounds.x + first, bounds.y, thick, bounds.h };
        dh = (tiku_rect_t){ div.x - pad, div.y, div.w + 2 * pad, div.h };
        b = (tiku_rect_t){ div.x + div.w, bounds.y, avail - first, bounds.h };
    } else {
        a = (tiku_rect_t){ bounds.x, bounds.y, bounds.w, first };
        div = (tiku_rect_t){ bounds.x, bounds.y + first, bounds.w, thick };
        dh = (tiku_rect_t){ div.x, div.y - pad, div.w, div.h + 2 * pad };
        b = (tiku_rect_t){ bounds.x, div.y + div.h, bounds.w, avail - first };
    }

    if (pane_a != NULL) { *pane_a = a; }
    if (bar != NULL)    { *bar = div; }
    if (hit != NULL)    { *hit = dh; }
    if (pane_b != NULL) { *pane_b = b; }
}

tiku_split_result_t
tiku_split_event(tiku_split_t *sp, const tiku_input_event_t *ev,
                 tiku_rect_t bounds)
{
    tiku_split_result_t res = { 0, 0 };
    tiku_rect_t hit;

    if (sp == NULL || ev == NULL || tiku_rect_empty(bounds)) {
        return res;
    }
    if (ev->type == TIKU_EVENT_DEACTIVATED) {
        if (sp->dragging) {
            sp->dragging = 0;
            res.changed = 1;
        }
        return res;
    }

    tiku_split_layout(sp, bounds, NULL, NULL, &hit, NULL);

    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1 &&
        tiku_rect_contains(hit, ev->x, ev->y)) {
        sp->dragging = 1;
        res.handled = 1;
        res.changed = 1;
        return res;
    }

    if (sp->dragging && ev->type == TIKU_EVENT_POINTER_MOVE) {
        int thick = sp->thick > 0 ? sp->thick : 10;
        int span = sp->vertical ? bounds.w : bounds.h;
        int avail = span - thick;
        int pos = sp->vertical ? (ev->x - bounds.x - thick / 2)
                               : (ev->y - bounds.y - thick / 2);

        res.handled = 1;
        if (avail > 0) {
            int clamped = clamp_first_size(sp, avail, pos);
            int next_pm = clamp_ratio((clamped * 1000) / avail);
            if (next_pm != sp->ratio_pm) {
                sp->ratio_pm = next_pm;
                res.changed = 1;
            }
        }
        return res;
    }

    if (sp->dragging && ev->type == TIKU_EVENT_POINTER_UP && ev->button == 1) {
        sp->dragging = 0;
        res.handled = 1;
        res.changed = 1;
        return res;
    }

    return res;
}
