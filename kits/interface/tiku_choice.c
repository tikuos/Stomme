/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_choice.c - the popup choice's behaviour: selection, keys, pointer,
 * touch-drag scrolling and scrollbar control.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_choice.h"
#include "tiku_measure.h"
#include <string.h>

#define CHOICE_SLOP 6

/** @brief Effective popup row height in pixels. */
static int choice_row_h(const tiku_choice_t *c)
{
    int rh = (c != NULL && c->row_h > 0) ? c->row_h : tiku_measure_row_h();
    return rh > 0 ? rh : 1;
}

/** @brief Effective scrollbar width in pixels. */
static int choice_bar_w(const tiku_choice_t *c)
{
    return (c != NULL && c->bar_w > 0) ? c->bar_w : 18;
}

/** @brief Number of full rows fitting in @p popup. */
static int choice_visible(const tiku_choice_t *c, tiku_rect_t popup)
{
    int rows = (popup.h - 4) / choice_row_h(c);
    return rows > 0 ? rows : 1;
}

/** @brief Keep @c c->scroll and @c c->top synchronized with @p popup. */
static void sync_scroll(tiku_choice_t *c, tiku_rect_t popup)
{
    int vis = choice_visible(c, popup);
    int max_top;

    tiku_scroll_set_range(&c->scroll, c->count, vis);
    max_top = tiku_scroll_max(&c->scroll);
    if (c->top < 0) c->top = 0;
    if (c->top > max_top) c->top = max_top;
    c->top = tiku_scroll_to(&c->scroll, c->top);
}

void tiku_choice_init(tiku_choice_t *c)
{
    memset(c, 0, sizeof *c);
    c->selected = c->hot = c->pressed = c->marked = -1;
    c->enabled = 1;
    c->bar_w = 18;
    tiku_scroll_init(&c->scroll, 1);
}

int tiku_choice_add(tiku_choice_t *c, const char *label, int enabled)
{
    if (!label || c->count == TIKU_CHOICE_MAX ||
        strlen(label) >= TIKU_CHOICE_LABEL) return -1;
    int at = c->count++;
    strcpy(c->item[at].label, label);
    c->item[at].detail[0] = '\0';
    c->item[at].enabled = !!enabled;
    if (c->selected < 0 && enabled) c->selected = at;
    return at;
}

int tiku_choice_set_detail(tiku_choice_t *c, int index, const char *detail)
{
    if (!c || index < 0 || index >= c->count) return -1;
    if (!detail) {
        c->item[index].detail[0] = '\0';
        return 0;
    }
    if (strlen(detail) >= TIKU_CHOICE_DETAIL) return -1;
    strcpy(c->item[index].detail, detail);
    return 0;
}

void tiku_choice_set_marked(tiku_choice_t *c, int index)
{
    if (!c) return;
    c->marked = (index >= 0 && index < c->count) ? index : -1;
}

void tiku_choice_set_row_h(tiku_choice_t *c, int row_h)
{
    if (!c) return;
    c->row_h = row_h > 0 ? row_h : 0;
}

void tiku_choice_close(tiku_choice_t *c)
{
    c->open = 0;
    c->pressed = -1;
    c->hot = c->selected;
    c->drag_mode = 0;
    tiku_scroll_release(&c->scroll);
}

int tiku_choice_select(tiku_choice_t *c, int index)
{
    if (index < 0 || index >= c->count || !c->item[index].enabled) return 0;
    c->selected = index;
    tiku_choice_close(c);
    return 1;
}

tiku_rect_t tiku_choice_popup(const tiku_choice_t *c, tiku_rect_t a,
                              tiku_rect_t s)
{
    int row = choice_row_h(c);
    int below = s.y + s.h - a.y - a.h, above = a.y - s.y;
    int vis = c->count < 8 ? c->count : 8;
    int h = vis * row + 4;
    int down = below >= h || below >= above;
    int room = down ? below : above;
    if (s.w <= 0 || s.h <= 0) return (tiku_rect_t){s.x, s.y, 0, 0};
    if (h > room) h = room;
    if (h < row + 4) h = s.h < row + 4 ? s.h : row + 4;
    if (h >= row + 4) h = (h - 4) / row * row + 4;
    tiku_rect_t r = {a.x, down ? a.y + a.h : a.y - h, a.w, h};
    if (r.w > s.w) r.w = s.w;
    if (r.x + r.w > s.x + s.w) r.x = s.x + s.w - r.w;
    if (r.x < s.x) r.x = s.x;
    if (r.y + r.h > s.y + s.h) r.y = s.y + s.h - r.h;
    if (r.y < s.y) r.y = s.y;
    return r;
}

void tiku_choice_popup_layout(const tiku_choice_t *c, tiku_rect_t popup,
                              tiku_rect_t *rows_out, tiku_rect_t *bar_out)
{
    tiku_rect_t rows = { popup.x + 2, popup.y + 2,
                         popup.w > 4 ? popup.w - 4 : 0,
                         popup.h > 4 ? popup.h - 4 : 0 };
    tiku_rect_t bar = { 0, 0, 0, 0 };
    int vis = choice_visible(c, popup);
    int bw = choice_bar_w(c);

    if (c && c->count > vis && popup.w > bw + 20 && popup.h > 4) {
        bar = (tiku_rect_t){ popup.x + popup.w - bw - 2, popup.y + 2,
                             bw, popup.h - 4 };
        rows.w = popup.w - bw - 4;
    }
    if (rows_out) *rows_out = rows;
    if (bar_out) *bar_out = bar;
}

/** @brief Scroll the popup so that the hot row shows. */
static void reveal(tiku_choice_t *c, tiku_rect_t popup)
{
    int rows = choice_visible(c, popup);
    if (c->hot < c->top) c->top = c->hot;
    if (c->hot >= c->top + rows) c->top = c->hot - rows + 1;
    if (c->top < 0) c->top = 0;
    sync_scroll(c, popup);
}

/** @brief Move the hot row by @p dir to the next enabled option,
 *         wrapping round; it stays put when none is enabled. */
static void step(tiku_choice_t *c, int dir)
{
    int at = c->hot;
    for (int i = 0; i < c->count; i++) {
        at = (at + dir + c->count) % c->count;
        if (c->item[at].enabled) { c->hot = at; return; }
    }
}

/** @brief Take the hot row as the selection when it is enabled, then
 *         close the popup. */
static tiku_choice_result_t accept(tiku_choice_t *c)
{
    int valid_hot = c->hot >= 0 && c->hot < c->count &&
                    c->item[c->hot].enabled;
    int changed = valid_hot && c->hot != c->selected;
    if (valid_hot) c->selected = c->hot;
    tiku_choice_close(c);
    return changed ? TIKU_CHOICE_CHANGED : TIKU_CHOICE_HANDLED;
}

tiku_choice_result_t tiku_choice_event(tiku_choice_t *c,
    const tiku_input_event_t *e, tiku_rect_t a, tiku_rect_t screen, int focused)
{
    tiku_rect_t popup = tiku_choice_popup(c, a, screen);
    tiku_rect_t rows, bar;
    int rh = choice_row_h(c);

    if (!c->enabled || e->type == TIKU_EVENT_DEACTIVATED) {
        tiku_choice_close(c); return TIKU_CHOICE_IGNORED;
    }
    if (!c->count) return TIKU_CHOICE_IGNORED;
    tiku_choice_popup_layout(c, popup, &rows, &bar);
    sync_scroll(c, popup);

    if (e->type == TIKU_EVENT_KEY_DOWN && (focused || c->open)) {
        if (c->open && (e->key == TIKU_KEY_ESCAPE || e->key == TIKU_KEY_TAB)) {
            tiku_choice_close(c);
            return e->key == TIKU_KEY_TAB ? TIKU_CHOICE_IGNORED : TIKU_CHOICE_HANDLED;
        }
        if (e->modifiers & (TIKU_MOD_CMD | TIKU_MOD_OPTION))
            return TIKU_CHOICE_IGNORED;
        if (e->key == ' ' || e->key == TIKU_KEY_RETURN) {
            if (e->repeat) return TIKU_CHOICE_HANDLED;
            if (c->open) return accept(c);
            c->open = 1; c->hot = c->selected;
        } else if (e->key == TIKU_KEY_UP || e->key == TIKU_KEY_DOWN ||
                   e->key == TIKU_KEY_HOME || e->key == TIKU_KEY_END) {
            if (!c->open) { c->open = 1; c->hot = c->selected; }
            if (e->key == TIKU_KEY_HOME) { c->hot = c->count - 1; step(c, 1); }
            else if (e->key == TIKU_KEY_END) { c->hot = 0; step(c, -1); }
            else step(c, e->key == TIKU_KEY_UP ? -1 : 1);
        } else return TIKU_CHOICE_IGNORED;
        reveal(c, popup);
        return TIKU_CHOICE_HANDLED;
    }

    if (e->type == TIKU_EVENT_POINTER_DOWN && e->button == 1 && !c->open &&
        tiku_rect_contains(a, e->x, e->y)) {
        c->open = 1; c->hot = c->selected; c->pressed = -1; c->drag_mode = 0;
        reveal(c, popup); return TIKU_CHOICE_HANDLED;
    }
    if (!c->open) return TIKU_CHOICE_IGNORED;

    if (e->type == TIKU_EVENT_WHEEL && tiku_rect_contains(popup, e->x, e->y)) {
        if (bar.w > 0 && e->dy != 0) {
            c->top = tiku_scroll_to(&c->scroll, c->top + e->dy);
        } else {
            step(c, e->dy < 0 ? -1 : 1);
            reveal(c, popup);
        }
        return TIKU_CHOICE_HANDLED;
    }

    if (e->type == TIKU_EVENT_POINTER_DOWN && e->button == 1) {
        if (!tiku_rect_contains(popup, e->x, e->y)) {
            tiku_choice_close(c);
            return TIKU_CHOICE_HANDLED;
        }
        if (tiku_rect_contains(bar, e->x, e->y)) {
            int bw = bar.w;
            c->drag_mode = 2;
            c->pressed = -1;
            if (e->y < bar.y + bw) {
                tiku_scroll_arrow_press(&c->scroll, -1);
                c->top = tiku_scroll_to(&c->scroll, c->top - 1);
            } else if (e->y >= bar.y + bar.h - bw) {
                tiku_scroll_arrow_press(&c->scroll, 1);
                c->top = tiku_scroll_to(&c->scroll, c->top + 1);
            } else {
                c->top = tiku_scroll_press(&c->scroll, bar.h - 2 * bw,
                                           e->y - bar.y - bw);
            }
            return TIKU_CHOICE_HANDLED;
        }
        {
            int at = tiku_rect_contains(rows, e->x, e->y)
                ? c->top + (e->y - rows.y) / rh : -1;
            if (at >= c->count || (at >= 0 && !c->item[at].enabled)) at = -1;
            if (at >= 0) c->hot = at;
            c->pressed = at;
            c->drag_mode = (bar.w > 0) ? 1 : 0;
            c->drag_y = e->y;
            c->drag_top = c->top;
        }
        return TIKU_CHOICE_HANDLED;
    }

    if (e->type == TIKU_EVENT_POINTER_MOVE) {
        if (c->drag_mode == 2 && c->scroll.tracking) {
            int bw = bar.w;
            c->top = tiku_scroll_drag(&c->scroll, bar.h - 2 * bw,
                                      e->y - bar.y - bw);
            return TIKU_CHOICE_HANDLED;
        }
        if (c->drag_mode == 1) {
            int dy = c->drag_y - e->y;
            if (dy > CHOICE_SLOP || dy < -CHOICE_SLOP) {
                c->pressed = -1;
                c->top = tiku_scroll_to(&c->scroll, c->drag_top + dy / rh);
                return TIKU_CHOICE_HANDLED;
            }
        }
        {
            int at = tiku_rect_contains(rows, e->x, e->y)
                ? c->top + (e->y - rows.y) / rh : -1;
            if (at >= c->count || (at >= 0 && !c->item[at].enabled)) at = -1;
            if (at >= 0) c->hot = at;
        }
        return TIKU_CHOICE_HANDLED;
    }

    if (e->type == TIKU_EVENT_POINTER_UP && e->button == 1) {
        if (c->drag_mode == 2) {
            c->drag_mode = 0;
            tiku_scroll_release(&c->scroll);
            return TIKU_CHOICE_HANDLED;
        }
        c->drag_mode = 0;
        {
            int at = tiku_rect_contains(rows, e->x, e->y)
                ? c->top + (e->y - rows.y) / rh : -1;
            if (at >= c->count || (at >= 0 && !c->item[at].enabled)) at = -1;
            if (at >= 0 && at == c->pressed) return accept(c);
            c->pressed = -1;
        }
        return TIKU_CHOICE_HANDLED;
    }

    return TIKU_CHOICE_IGNORED;
}
