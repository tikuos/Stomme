/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_choice_paint.c - the dropdown, drawn.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_choice_paint.h"
#include "tiku_font.h"
#include "tiku_measure.h"
#include "tiku_ui.h"

/** @brief Effective row height matching tiku_choice.c. */
static int paint_row_h(const tiku_choice_t *c)
{
    int rh = (c != NULL && c->row_h > 0) ? c->row_h : tiku_measure_row_h();
    return rh > 0 ? rh : 1;
}

void tiku_choice_draw(const tiku_choice_t *c, tiku_surface_t *s,
                      tiku_rect_t anchor, const char *label, unsigned state)
{
    if (!label) label = c->selected >= 0 && c->selected < c->count
                        ? c->item[c->selected].label : "";
    tiku_ui_menufield(s, anchor, label, state |
        (!c->enabled || c->selected < 0 ? TIKU_S_DISABLED : 0));
}

void tiku_choice_draw_popup(const tiku_choice_t *c, tiku_surface_t *s,
                            tiku_rect_t anchor, tiku_rect_t screen)
{
    if (!c->open || !c->enabled) return;
    tiku_rect_t r = tiku_choice_popup(c, anchor, screen);
    tiku_rect_t rows, bar;
    int row = paint_row_h(c);
#ifdef TIKU_DISPLAYLESS
    tiku_rect_t old = screen;
#else
    tiku_rect_t old = s->clip;
#endif
    tiku_choice_popup_layout(c, r, &rows, &bar);
    tiku_ui_sunken(s, r, TIKU_C_DOC);
    tiku_clip_set(s, rows);
    for (int i = c->top; i < c->count; i++) {
        tiku_rect_t line = {rows.x, rows.y + (i - c->top) * row, rows.w, row};
        if (line.y >= rows.y + rows.h) break;
        tiku_ui_list_row(s, line, c->item[i].label, i == c->hot);
        if (!c->item[i].enabled) {
            tiku_fill(s, line, TIKU_C_DOC);
            tiku_text(s, tiku_font_plain(), line.x + 6,
                line.y + (row - tiku_font_plain()->height) / 2 +
                tiku_font_plain()->ascent, c->item[i].label,
                tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        }
    }
    tiku_clip_set(s, old);
    if (bar.w > 0 && tiku_scroll_max(&c->scroll) > 0) {
        tiku_ui_scrollbar_held(s, bar,
            (float)c->scroll.value / (float)tiku_scroll_max(&c->scroll),
            (float)c->scroll.visible / (float)c->scroll.total,
            0, c->scroll.arrow_dir);
    }
}

void tiku_choice_draw_rich(const tiku_choice_t *c, tiku_surface_t *s,
                           tiku_rect_t anchor, unsigned state)
{
    const tiku_font_t *font = tiku_font_plain();
    const tiku_font_t *bold = tiku_font_bold();
    int dis = (!c || !c->enabled || (state & TIKU_S_DISABLED) != 0u);
    tiku_rgb_t border;
    tiku_rgb_t face;
    tiku_rgb_t muted = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rect_t arrow_r;
    int text_left, text_right;
    tiku_rect_t saved;

    if (!c || !s || tiku_rect_empty(anchor)) return;
    border = c->open ? TIKU_C_SELECT
           : ((state & TIKU_S_FOCUS) ? TIKU_C_FOCUS
              : (tiku_theme_is_dark()
                 ? tiku_rgb_mix(TIKU_C_PANEL, TIKU_C_TEXT, 54u)
                 : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2)));
    face = ((state & TIKU_S_PRESSED) && !dis)
         ? tiku_tint(TIKU_C_DOC, TIKU_DARKEN_1)
         : TIKU_C_DOC;

    tiku_fill_round(s, anchor, 4, TIKU_CORNER_ALL, face);
    tiku_frame_round(s, anchor, 4, TIKU_CORNER_ALL, border);

    arrow_r = (tiku_rect_t){ anchor.x + anchor.w - 28, anchor.y, 26, anchor.h };
    tiku_vline(s, arrow_r.x - 1, anchor.y + 6, anchor.h - 12,
               tiku_theme_is_dark()
               ? tiku_rgb_mix(TIKU_C_PANEL, TIKU_C_TEXT, 36u)
               : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_1));
    {
        int cx = arrow_r.x + arrow_r.w / 2;
        int cy = arrow_r.y + arrow_r.h / 2;
        tiku_rgb_t ac = dis ? tiku_dim(muted, face) : tiku_dim(TIKU_C_TEXT, face);
        for (int row = 0; row < 4; row++) {
            int half = c->open ? row : (3 - row);
            tiku_hline(s, cx - half, cy - 2 + row, half * 2 + 1, ac);
        }
    }

    text_left = anchor.x + 10;
    if (c->marked >= 0) {
        tiku_rect_t dot = { anchor.x + 10, anchor.y + anchor.h / 2 - 4, 8, 8 };
        if (c->selected == c->marked) {
            tiku_fill_round(s, dot, 4, TIKU_CORNER_ALL, TIKU_C_SELECT);
        } else {
            tiku_frame_round(s, dot, 4, TIKU_CORNER_ALL, TIKU_C_SELECT);
        }
        text_left = anchor.x + 24;
    }

    text_right = arrow_r.x - 8;
    if (c->selected >= 0 && c->selected < c->count) {
        const tiku_choice_item_t *it = &c->item[c->selected];
        int is_marked = (c->marked >= 0 && c->selected == c->marked);
        if (it->detail[0] != '\0') {
            int dw = tiku_text_width(font, it->detail);
            if (text_right - dw > text_left + 80) {
                tiku_text(s, font, text_right - dw,
                          anchor.y + (anchor.h - font->height) / 2 + font->ascent,
                          it->detail, muted);
                text_right -= dw + 10;
            }
        }
#ifdef TIKU_DISPLAYLESS
        saved = anchor;
#else
        saved = s->clip;
#endif
        tiku_clip_set(s, tiku_rect_intersect(saved,
            (tiku_rect_t){ text_left, anchor.y + 1,
                           text_right > text_left ? text_right - text_left : 0,
                           anchor.h - 2 }));
        tiku_text(s, is_marked ? bold : font, text_left,
                  anchor.y + (anchor.h - font->height) / 2 + font->ascent,
                  it->label, dis ? muted : TIKU_C_TEXT);
        tiku_clip_set(s, saved);
    }
}

void tiku_choice_draw_rich_popup(const tiku_choice_t *c, tiku_surface_t *s,
                                 tiku_rect_t anchor, tiku_rect_t screen)
{
    const tiku_font_t *font = tiku_font_plain();
    const tiku_font_t *bold = tiku_font_bold();
    tiku_rect_t popup, rows, bar, saved;
    tiku_rgb_t doc_muted = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rgb_t stripe, sep;
    int rh, left_pad;

    if (!c || !s || !c->open || !c->enabled) return;
    popup = tiku_choice_popup(c, anchor, screen);
    if (tiku_rect_empty(popup)) return;
    tiku_choice_popup_layout(c, popup, &rows, &bar);
    rh = paint_row_h(c);
    left_pad = (c->marked >= 0) ? 22 : 10;

    stripe = tiku_theme_is_dark()
           ? tiku_rgb_mix(TIKU_C_DOC, TIKU_C_TEXT, 10u)
           : tiku_tint(TIKU_C_DOC, TIKU_DARKEN_1);
    sep = tiku_theme_is_dark()
        ? tiku_rgb_mix(TIKU_C_DOC, TIKU_C_TEXT, 22u)
        : tiku_tint(TIKU_C_DOC, TIKU_DARKEN_1);

    tiku_shadow(s, popup, 8, 3, 0.28f);
    tiku_fill(s, popup, TIKU_C_DOC);
    tiku_ui_popup_border(s, popup);

#ifdef TIKU_DISPLAYLESS
    saved = screen;
#else
    saved = s->clip;
#endif
    tiku_clip_set(s, tiku_rect_intersect(saved, rows));
    for (int i = c->top; i < c->count; i++) {
        tiku_rect_t rr = { rows.x, rows.y + (i - c->top) * rh, rows.w, rh };
        const tiku_choice_item_t *it = &c->item[i];
        int is_hot = (i == c->hot);
        int is_marked = (i == c->marked);
        tiku_rgb_t fg = !it->enabled ? doc_muted
                      : (is_hot ? TIKU_C_SELTEXT : TIKU_C_TEXT);
        tiku_rgb_t sub = is_hot ? TIKU_C_SELTEXT : doc_muted;
        int dw = 0;

        if (rr.y >= rows.y + rows.h) break;
        if (is_hot && it->enabled) {
            tiku_fill(s, rr, TIKU_C_SELECT);
        } else if ((i & 1) != 0) {
            tiku_fill(s, rr, stripe);
        }
        if (is_marked) {
            tiku_fill_round(s, (tiku_rect_t){ rr.x + 8, rr.y + rr.h / 2 - 4, 8, 8 },
                            4, TIKU_CORNER_ALL,
                            is_hot ? TIKU_C_SELTEXT : TIKU_C_SELECT);
        }
        if (it->detail[0] != '\0') {
            dw = tiku_text_width(font, it->detail);
            tiku_text(s, font, rr.x + rr.w - 10 - dw,
                      rr.y + (rr.h - font->height) / 2 + font->ascent,
                      it->detail, sub);
            dw += 16;
        }
        tiku_clip_set(s, tiku_rect_intersect(
            tiku_rect_intersect(saved, rows),
            (tiku_rect_t){ rr.x + left_pad, rr.y,
                           rr.w > left_pad + dw + 4 ? rr.w - left_pad - dw - 4 : 0,
                           rr.h }));
        tiku_text(s, is_marked ? bold : font, rr.x + left_pad,
                  rr.y + (rr.h - font->height) / 2 + font->ascent,
                  it->label, fg);
        tiku_clip_set(s, tiku_rect_intersect(saved, rows));
        if (!is_hot) {
            tiku_hline(s, rr.x, rr.y + rr.h - 1, rr.w, sep);
        }
    }
    tiku_clip_set(s, saved);

    if (bar.w > 0 && tiku_scroll_max(&c->scroll) > 0) {
        tiku_ui_scrollbar_held(s, bar,
            (float)c->scroll.value / (float)tiku_scroll_max(&c->scroll),
            (float)c->scroll.visible / (float)c->scroll.total,
            0, c->scroll.arrow_dir);
    }
}
