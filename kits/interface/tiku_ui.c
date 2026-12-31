/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_ui.c - the R5 control set, drawn.
 *
 * Raised and sunken controls are bevel pairs around a flat face, in tints
 * named as the BeOS constants (TIKU_LIGHTEN_*, TIKU_DARKEN_*); push
 * buttons, pills and the scrollbar thumb are rounded fills.  A control
 * drawn while recording is recorded as one command.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_dl.h"
#include "tiku_ui.h"

#include <string.h>

/*---------------------------------------------------------------------------*/
/* Control sizes.  At the default 12 px they are a 22-pixel row and a        */
/* 26-pixel button, which the shell suite's pixel tests depend on.           */
/*---------------------------------------------------------------------------*/

int
tiku_ui_row_h(void)
{
    return tiku_font_plain()->height + 7;      /* 22 at 12 px */
}

int
tiku_ui_button_h(void)
{
    return tiku_font_plain()->height + 11;     /* 26 at 12 px */
}

int
tiku_ui_button_w(const char *label, int least)
{
    int want = tiku_text_width(tiku_font_plain(), label) +
               2 * tiku_font_plain()->height;

    return (want > least) ? want : least;
}

int
tiku_ui_step_w(void)
{
    return tiku_ui_button_h();                 /* square: 26 at 12 px */
}

#define PANEL   TIKU_C_PANEL

/* The shades the controls are built from, all tints of the panel. */
#define WHITE()   tiku_tint(PANEL, TIKU_LIGHTEN_MAX)
#define LIGHT()   tiku_tint(PANEL, TIKU_LIGHTEN_1)
#define SHADOW()  tiku_tint(PANEL, TIKU_DARKEN_2)
#define FRAME()   tiku_tint(PANEL, TIKU_DARKEN_4)
#define DARK()    tiku_tint(PANEL, 1.40f)

/** @brief Disabled label ink, preserving R5 light shades and dark legibility. */
static tiku_rgb_t
disabled_ink(void)
{
    return tiku_theme_is_dark()
        ? tiku_dim(TIKU_C_TEXT, PANEL)
        : tiku_tint(PANEL, 1.30f);
}

/** @brief Theme-aware hairline border around cards and rounded controls. */
static tiku_rgb_t
subtle_border(void)
{
    return tiku_theme_is_dark()
        ? tiku_rgb_mix(PANEL, TIKU_C_TEXT, 54u)
        : tiku_tint(PANEL, TIKU_DARKEN_2);
}

void
tiku_ui_panel(tiku_surface_t *s, tiku_rect_t r)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_panel(s->record, r);
    }
    tiku_fill(s, r, PANEL);
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_raised(tiku_surface_t *s, tiku_rect_t r)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_raised(s->record, r);
    }
    tiku_fill(s, r, PANEL);
    tiku_bevel(s, r, WHITE(), SHADOW());
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_popup_border(tiku_surface_t *s, tiku_rect_t r)
{
    /* Three parts text to one part panel: dark in the light and no-hue
     * themes, light in the dark one. */
    tiku_rgb_t edge = tiku_dim(TIKU_C_TEXT, tiku_dim(TIKU_C_TEXT, PANEL));

    tiku_frame(s, r, edge);
    tiku_frame(s, tiku_inset(r, 1), edge);
}

void
tiku_ui_sunken(tiku_surface_t *s, tiku_rect_t r,
                    tiku_rgb_t face)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_sunken(s->record, r, face);
    }
    tiku_fill(s, r, face);
    /* Sunken is the raised bevel inverted: shadow above, light below. */
    tiku_bevel(s, r, tiku_tint(PANEL, TIKU_DARKEN_3), WHITE());
    tiku_bevel(s, tiku_inset(r, 1), DARK(), PANEL);
    tiku_gfx_rec_leave(s, rec);
}

/** @brief Paint the four corner pixels of @p r in @p bg: a square
 *         control's corners, clipped by one pixel. */
static void
clip_corners(tiku_surface_t *s, tiku_rect_t r, tiku_rgb_t bg)
{
    tiku_pixel(s, r.x, r.y, bg);
    tiku_pixel(s, r.x + r.w - 1, r.y, bg);
    tiku_pixel(s, r.x, r.y + r.h - 1, bg);
    tiku_pixel(s, r.x + r.w - 1, r.y + r.h - 1, bg);
}

void
tiku_ui_button(tiku_surface_t *s, tiku_rect_t r,
                    const char *label, unsigned state)
{
    int rec = tiku_gfx_rec_enter(s);
    int dark = tiku_theme_is_dark();
    int disabled = (state & TIKU_S_DISABLED) != 0u;
    int sunken = ((state & TIKU_S_PRESSED) != 0u ||
                  ((state & TIKU_S_ON) != 0u && !(state & TIKU_S_DEFAULT))) &&
                 !disabled;
    tiku_rect_t f = r;
    tiku_rgb_t text = disabled ? disabled_ink() : TIKU_C_TEXT;
    const tiku_font_t *font = tiku_font_plain();
    tiku_rgb_t face, border_tl, border_br;

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_button(s->record, r, label, state);
    }
    if (state & TIKU_S_ICON) {      /* the face only; the caller's icon */
        if (state & TIKU_S_PRESSED) {
            tiku_ui_sunken(s, r, PANEL);
        } else if ((state & TIKU_S_HOT) && !disabled) {
            tiku_ui_raised(s, r);
        }
        if (state & TIKU_S_FOCUS) {
            tiku_frame(s, tiku_inset(r, 1), TIKU_C_FOCUS);
        }
        tiku_gfx_rec_leave(s, rec);
        return;
    }

    if (disabled) {
        face = PANEL;
        border_tl = subtle_border();
        border_br = border_tl;
    } else if (state & TIKU_S_DEFAULT) {
        /* Default button takes the selection colour with a deep outer rim. */
        face = TIKU_C_SELECT;
        border_tl = tiku_tint(face, 1.44f);
        border_br = tiku_tint(face, 1.74f);
        text = TIKU_C_SELTEXT;
    } else if (state & TIKU_S_ON) {
        /* Latched toggle button takes a tinted recessed cap and accent rim. */
        face = tiku_rgb_mix(PANEL, TIKU_C_SELECT, dark ? 116u : 78u);
        border_tl = tiku_tint(TIKU_C_SELECT, 1.38f);
        border_br = TIKU_C_SELECT;
    } else {
        face = dark ? tiku_rgb_mix(PANEL, TIKU_C_TEXT, 32u)
                    : tiku_tint(PANEL, 0.96f);
        border_tl = dark ? tiku_tint(PANEL, 1.52f) : tiku_tint(PANEL, 1.54f);
        border_br = dark ? tiku_tint(PANEL, 1.86f) : tiku_tint(PANEL, 1.78f);
    }
    if ((state & TIKU_S_PRESSED) && !disabled) {
        face = tiku_tint(face, 1.14f);
    }
    if (sunken && !(state & TIKU_S_ON)) {
        tiku_rgb_t tmp = border_tl;
        border_tl = border_br;
        border_br = tmp;
    }

    tiku_fill_round(s, f, 3, TIKU_CORNER_ALL, face);

    if (!disabled && f.w >= 6 && f.h >= 6) {
        tiku_rgb_t top_c, bot_c, hi_top, hi_side, lo_bot, lo_side;
        int dy, span = f.h - 3;

        if (dark && !(state & TIKU_S_DEFAULT)) {
            top_c = tiku_rgb_mix(face, TIKU_C_TEXT, 22u);
            bot_c = tiku_tint(face, 1.18f);
            hi_top = tiku_rgb_mix(face, TIKU_C_TEXT, 108u);
            hi_side = tiku_rgb_mix(face, TIKU_C_TEXT, 82u);
            lo_bot = tiku_tint(face, 1.66f);
            lo_side = tiku_tint(face, 1.54f);
        } else if (state & TIKU_S_DEFAULT) {
            top_c = tiku_tint(face, 0.84f);
            bot_c = tiku_tint(face, 1.12f);
            hi_top = tiku_tint(face, 0.34f);
            hi_side = tiku_tint(face, 0.50f);
            lo_bot = tiku_tint(face, 1.48f);
            lo_side = tiku_tint(face, 1.36f);
        } else if (state & TIKU_S_ON) {
            top_c = tiku_tint(face, 0.90f);
            bot_c = tiku_tint(face, 1.10f);
            hi_top = tiku_tint(face, 0.48f);
            hi_side = tiku_tint(face, 0.56f);
            lo_bot = tiku_tint(face, 1.46f);
            lo_side = tiku_tint(face, 1.34f);
        } else {
            top_c = tiku_tint(face, 0.72f);
            bot_c = tiku_tint(face, 1.07f);
            hi_top = tiku_tint(face, 0.0f);
            hi_side = tiku_tint(face, 0.08f);
            lo_bot = tiku_tint(face, 1.44f);
            lo_side = tiku_tint(face, 1.34f);
        }

        if (sunken) {
            tiku_rgb_t tmp = top_c;
            top_c = bot_c;
            bot_c = tmp;
        }
        if (span < 1) {
            span = 1;
        }
        for (dy = 1; dy <= f.h - 2; dy++) {
            int inset = (dy == 1 || dy == f.h - 2) ? 2 : 1;
            int lw = f.w - 2 * inset;
            unsigned mix = (unsigned)(((dy - 1) * 255) / span);
            if (lw > 0) {
                tiku_hline(s, f.x + inset, f.y + dy, lw,
                           tiku_rgb_mix(top_c, bot_c, mix));
            }
        }
        if (sunken) {
            /* Recessed 2 px BeOS bevel: deep shadow top/left, catchlight bottom/right. */
            tiku_rgb_t sh2_t = tiku_rgb_mix(top_c, lo_bot, 140u);
            tiku_rgb_t sh2_l = tiku_rgb_mix(top_c, lo_side, 120u);
            tiku_rgb_t gl1 = tiku_rgb_mix(bot_c, hi_side, 180u);
            tiku_rgb_t gl2 = tiku_rgb_mix(bot_c, hi_side, 96u);

            tiku_hline(s, f.x + 2, f.y + 1, f.w - 4, lo_bot);
            tiku_vline(s, f.x + 1, f.y + 2, f.h - 4, lo_side);
            tiku_hline(s, f.x + 2, f.y + f.h - 2, f.w - 4, gl1);
            tiku_vline(s, f.x + f.w - 2, f.y + 2, f.h - 4, gl1);
            if (f.w >= 12 && f.h >= 12) {
                tiku_hline(s, f.x + 2, f.y + 2, f.w - 5, sh2_t);
                tiku_vline(s, f.x + 2, f.y + 3, f.h - 6, sh2_l);
                tiku_hline(s, f.x + 3, f.y + f.h - 3, f.w - 5, gl2);
                tiku_vline(s, f.x + f.w - 3, f.y + 3, f.h - 6, gl2);
            }
        } else {
            /* Raised 2 px BeOS bevel: highlight top/left, sculpted shadow bottom/right. */
            tiku_rgb_t hi2_t = tiku_rgb_mix(top_c, hi_top, 140u);
            tiku_rgb_t hi2_l = tiku_rgb_mix(top_c, hi_side, 120u);
            tiku_rgb_t lo2_b = tiku_rgb_mix(bot_c, lo_bot, 140u);
            tiku_rgb_t lo2_r = tiku_rgb_mix(bot_c, lo_side, 120u);

            tiku_hline(s, f.x + 2, f.y + 1, f.w - 4, hi_top);
            tiku_vline(s, f.x + 1, f.y + 2, f.h - 4, hi_side);
            tiku_hline(s, f.x + 2, f.y + f.h - 2, f.w - 4, lo_bot);
            tiku_vline(s, f.x + f.w - 2, f.y + 2, f.h - 4, lo_side);
            if (f.w >= 12 && f.h >= 12) {
                tiku_hline(s, f.x + 2, f.y + 2, f.w - 5, hi2_t);
                tiku_vline(s, f.x + 2, f.y + 3, f.h - 6, hi2_l);
                tiku_hline(s, f.x + 3, f.y + f.h - 3, f.w - 5, lo2_b);
                tiku_vline(s, f.x + f.w - 3, f.y + 3, f.h - 6, lo2_r);
            }
        }
    }

    tiku_frame_round(s, f, 3, TIKU_CORNER_ALL, border_tl);
    if (!disabled && border_br != border_tl && f.w >= 8 && f.h >= 8) {
        tiku_hline(s, f.x + 3, f.y + f.h - 1, f.w - 6, border_br);
        tiku_vline(s, f.x + f.w - 1, f.y + 3, f.h - 6, border_br);
        tiku_pixel(s, f.x + f.w - 2, f.y + f.h - 2, border_br);
        if (sunken) {
            tiku_pixel(s, f.x + 1, f.y + 1, border_tl);
        }
    }
    if (state & TIKU_S_FOCUS) {
        tiku_frame_round(s, tiku_inset(f, 2), 2, TIKU_CORNER_ALL,
                         TIKU_C_FOCUS);
    }
    {
        tiku_rect_t t = f;
        if (sunken) {
            t.x += 1;
            t.y += 1;
        }
        (void)tiku_text_centered(s, font, t, label, text);
    }
    tiku_gfx_rec_leave(s, rec);
}

/** @brief The 13x13 well shared by checkbox and radio. */
static tiku_rect_t
box_rect(tiku_rect_t r)
{
    tiku_rect_t b;

    b.w = 13;
    b.h = 13;
    b.x = r.x;
    b.y = r.y + (r.h - 13) / 2;
    return b;
}

/**
 * @brief One square of a tab widget: a gradient from its top-left corner
 *        to its bottom-right inside a darker outline, light to @p face, or
 *        darker to lighter while @p down.
 */
static void
blended_rect(tiku_surface_t *s, tiku_rect_t r, tiku_rgb_t face,
             int down)
{
    if (s == NULL || (!s->record &&
        (r.x >= s->clip.x + s->clip.w || r.y >= s->clip.y + s->clip.h ||
         r.x + r.w <= s->clip.x || r.y + r.h <= s->clip.y))) {
        return;
    }
    tiku_rgb_t start = down ? tiku_tint(face, TIKU_DARKEN_1)
                                 : tiku_tint(face,
                                                  TIKU_LIGHTEN_MAX);
    tiku_rgb_t end = down ? tiku_tint(face, TIKU_LIGHTEN_1)
                               : face;
    tiku_rect_t fill = tiku_inset(r, 1);
    int x, y, span, x0 = 0, y0 = 0, x1 = fill.w, y1 = fill.h;

    if (r.w < 2 || r.h < 2) {
        return;
    }
    span = (fill.w - 1) + (fill.h - 1);
    if (span <= 0) {
        span = 1;
    }
    if (!s->record) {
        if (fill.x < s->clip.x) { x0 = s->clip.x - fill.x; }
        if (fill.y < s->clip.y) { y0 = s->clip.y - fill.y; }
        if (fill.x + x1 > s->clip.x + s->clip.w) {
            x1 = s->clip.x + s->clip.w - fill.x;
        }
        if (fill.y + y1 > s->clip.y + s->clip.h) {
            y1 = s->clip.y + s->clip.h - fill.y;
        }
    }
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            int t = ((x + y) * 255) / span;
            unsigned cr = (((start >> 16) & 0xFFu) * (255 - t) +
                           ((end >> 16) & 0xFFu) * t) / 255u;
            unsigned cg = (((start >> 8) & 0xFFu) * (255 - t) +
                           ((end >> 8) & 0xFFu) * t) / 255u;
            unsigned cb = ((start & 0xFFu) * (255 - t) +
                           (end & 0xFFu) * t) / 255u;

            tiku_pixel(s, fill.x + x, fill.y + y,
                            TIKU_RGB(cr, cg, cb));
        }
    }
    tiku_frame(s, r, tiku_tint(face, TIKU_DARKEN_2));
}

void
tiku_ui_tab_widget(tiku_surface_t *s, tiku_rect_t r,
                        int which, tiku_rgb_t face, int down)
{
    if (which == TIKU_TAB_ZOOM) {
        /* Two squares from the same painter: the big one pushed down and
         * right by a quarter, the small one cut back by nearly a half. */
        int inset = r.w / 4;
        tiku_rect_t big = { r.x + inset, r.y + inset, r.w - inset,
                                 r.h - inset };
        int cut = (int)((float)r.w / 2.1f);
        tiku_rect_t small = { r.x, r.y, r.w - cut, r.h - cut };

        blended_rect(s, big, face, down);
        blended_rect(s, small, face, down);
        return;
    }
    blended_rect(s, r, face, down);
}

void
tiku_ui_menufield(tiku_surface_t *s, tiku_rect_t r,
                       const char *label, unsigned state)
{
    int rec = tiku_gfx_rec_enter(s);
    const tiku_font_t *font = tiku_font_plain();
    tiku_rgb_t text = (state & TIKU_S_DISABLED)
                           ? disabled_ink()
                           : TIKU_C_TEXT;
    tiku_rgb_t mark = (state & TIKU_S_DISABLED)
                           ? disabled_ink()
                           : (tiku_theme_is_dark() ? TIKU_C_TEXT : DARK());
    int size, ax, ay, hin, vin, pen, i, y;

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_menufield(s->record, r, label, state);
    }
    tiku_fill(s, r, PANEL);
    tiku_frame(s, r, DARK());
    clip_corners(s, r, PANEL);
    if (state & TIKU_S_PRESSED) {
        tiku_bevel(s, tiku_inset(r, 1), SHADOW(), WHITE());
    } else {
        tiku_bevel(s, tiku_inset(r, 1), WHITE(), SHADOW());
        tiku_bevel(s, tiku_inset(r, 2), LIGHT(), PANEL);
    }
    if (state & TIKU_S_FOCUS) {
        tiku_frame(s, tiku_inset(r, 3), TIKU_C_FOCUS);
    }

    /* The label is clipped short of the marker. */
    size = (r.h * 2) / 3;
    ax = r.x + r.w - size - 5;
    tiku_clip_set(s, (tiku_rect_t){ r.x + 3, r.y, ax - r.x - 6,
                                              r.h });
    tiku_text(s, font, r.x + 8,
                   r.y + (r.h - font->height) / 2 + font->ascent,
                   (label != NULL) ? label : "", text);
    tiku_clip_reset(s);

    /* The marker: a V of two strokes, pen pixels thick. */
    ay = r.y + (r.h - size) / 2;
    hin = size / 3;
    vin = size / 3;
    pen = (vin / 2 > 0) ? vin / 2 : 1;
    for (i = 0; i < pen; i++) {
        for (y = 0; y <= (size - 2 * hin) / 2; y++) {
            tiku_pixel(s, ax + hin + y, ay + vin + y + i, mark);
            tiku_pixel(s, ax + size - hin - y, ay + vin + y + i, mark);
        }
    }
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_checkbox(tiku_surface_t *s, tiku_rect_t r,
                      const char *label, unsigned state)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_checkbox(s->record, r, label, state);
    }
    tiku_rect_t b = box_rect(r);
    tiku_rgb_t text = (state & TIKU_S_DISABLED)
                           ? disabled_ink() : TIKU_C_TEXT;

    tiku_fill(s, b, (state & TIKU_S_PRESSED)
                         ? tiku_tint(PANEL, TIKU_DARKEN_1)
                         : TIKU_C_DOC);
    tiku_bevel(s, b, DARK(), WHITE());
    tiku_bevel(s, tiku_inset(b, 1), SHADOW(), PANEL);

    if (state & TIKU_S_ON) {
        /* The mark is a solid square. */
        tiku_rect_t m = tiku_inset(b, 3);
        tiku_fill(s, m, (state & TIKU_S_DISABLED)
                             ? disabled_ink()
                             : TIKU_C_TEXT);
    }
    if (state & TIKU_S_FOCUS) {
        tiku_frame(s, (tiku_rect_t){ b.x - 2, b.y - 2, b.w + 4,
                                               b.h + 4 }, TIKU_C_FOCUS);
    }
    if (label != NULL) {
        const tiku_font_t *f = tiku_font_plain();
        tiku_text(s, f, b.x + b.w + 4,
                       r.y + (r.h - f->height) / 2 + f->ascent, label, text);
    }
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_radio(tiku_surface_t *s, tiku_rect_t r,
                   const char *label, unsigned state)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_radio(s->record, r, label, state);
    }
    tiku_rect_t b = box_rect(r);
    tiku_rgb_t text = (state & TIKU_S_DISABLED)
                           ? disabled_ink() : TIKU_C_TEXT;
    int cx = b.x + b.w / 2, cy = b.y + b.h / 2, rad = b.w / 2;
    int y;

    /* A 13 px circle drawn as horizontal spans, each with a shaded pixel
     * at either end for the bevel. */
    for (y = -rad; y <= rad; y++) {
        int half = (y * y >= rad * rad) ? 0
                 : (int)((rad * rad - y * y) / (rad * 0.9f) + 0.5f);
        int len = 2 * half + 1;
        tiku_hline(s, cx - half, cy + y, len,
                        (state & TIKU_S_PRESSED)
                        ? tiku_tint(PANEL, 1.16f)
                        : ((state & TIKU_S_DISABLED)
                           ? tiku_tint(PANEL, TIKU_LIGHTEN_1)
                           : TIKU_C_DOC));
        if (y == -rad || y == rad) {
            tiku_hline(s, cx - half, cy + y, len, DARK());
        } else {
            tiku_pixel(s, cx - half - 1, cy + y, (y < 0) ? DARK()
                                                              : SHADOW());
            tiku_pixel(s, cx + half + 1, cy + y, (y < 0) ? SHADOW()
                                                              : WHITE());
        }
    }
    if (state & TIKU_S_ON) {
        for (y = -2; y <= 2; y++) {
            int half = (y * y >= 4) ? 1 : 2;
            tiku_hline(s, cx - half, cy + y, 2 * half + 1,
                            (state & TIKU_S_DISABLED)
                            ? disabled_ink()
                            : TIKU_C_TEXT);
        }
    }
    if (state & TIKU_S_FOCUS) {
        tiku_frame(s, (tiku_rect_t){ b.x - 2, b.y - 2, b.w + 4,
                                               b.h + 4 }, TIKU_C_FOCUS);
    }
    if (label != NULL) {
        const tiku_font_t *f = tiku_font_plain();
        tiku_text(s, f, b.x + b.w + 4,
                       r.y + (r.h - f->height) / 2 + f->ascent, label, text);
    }
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_textfield(tiku_surface_t *s, tiku_rect_t r,
                       const char *text, int caret, unsigned state)
{
    tiku_ui_textfield_sel(s, r, text, caret, 0, 0, state);
}

/** @brief Width of the first @p at bytes of @p text, at most 255. */
static int
text_offset(const tiku_font_t *f, const char *text, int at)
{
    char head[256];
    int n = (at < (int)sizeof head - 1) ? at : (int)sizeof head - 1;

    if (n <= 0) {
        return 0;
    }
    memcpy(head, text, (size_t)n);
    head[n] = '\0';
    return tiku_text_width(f, head);
}

void
tiku_ui_textfield_sel(tiku_surface_t *s, tiku_rect_t r,
                           const char *text, int caret, int sel_a, int sel_b,
                           unsigned state)
{
    tiku_ui_textfield_scroll(s, r, text, caret, sel_a, sel_b, state,
                                  0);
}

void
tiku_ui_textfield_scroll(tiku_surface_t *s, tiku_rect_t r,
                              const char *text, int caret, int sel_a,
                              int sel_b, unsigned state, int scroll_px)
{
    int rec = tiku_gfx_rec_enter(s);
    tiku_rect_t saved_clip = s->clip;

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        /* Recorded with its text and state; the caret, the selection
         * and the slide are not recorded. */
        (void)tiku_dl_textfield(s->record, r, text, state);
    }
    const tiku_font_t *f = tiku_font_plain();
    tiku_rgb_t face = (state & TIKU_S_DISABLED)
                           ? PANEL : TIKU_C_DOC;
    int ty = r.y + (r.h - f->height) / 2 + f->ascent;

    tiku_ui_sunken(s, r, face);
    if (state & TIKU_S_FOCUS) {
        tiku_frame(s, r, TIKU_C_FOCUS);
    }
    /* The text is clipped to the field's inside, within whatever clip the
     * caller set; that clip is put back when the field is drawn. */
    tiku_rect_t inner = tiku_inset(r, 2);
    int right = inner.x + inner.w < saved_clip.x + saved_clip.w
                    ? inner.x + inner.w : saved_clip.x + saved_clip.w;
    int bottom = inner.y + inner.h < saved_clip.y + saved_clip.h
                    ? inner.y + inner.h : saved_clip.y + saved_clip.h;

    if (inner.x < saved_clip.x) {
        inner.x = saved_clip.x;
    }
    if (inner.y < saved_clip.y) {
        inner.y = saved_clip.y;
    }
    inner.w = right > inner.x ? right - inner.x : 0;
    inner.h = bottom > inner.y ? bottom - inner.y : 0;
    tiku_clip_set(s, inner);
    if (text != NULL) {
        int lo = (sel_a < sel_b) ? sel_a : sel_b;
        int hi = (sel_a < sel_b) ? sel_b : sel_a;

        tiku_text(s, f, r.x + 3 - scroll_px, ty, text,
                  (state & TIKU_S_DISABLED)
                  ? disabled_ink() : TIKU_C_TEXT);
        if (hi > lo) {
            tiku_rect_t hl;

            hl.x = r.x + 3 - scroll_px + text_offset(f, text, lo);
            hl.y = r.y + 2;
            hl.w = text_offset(f, text, hi) - text_offset(f, text, lo);
            hl.h = r.h - 4;
            tiku_fill(s, hl, TIKU_C_SELECT);
            right = hl.x + hl.w < inner.x + inner.w
                      ? hl.x + hl.w : inner.x + inner.w;
            hl.x = hl.x > inner.x ? hl.x : inner.x;
            hl.w = right > hl.x ? right - hl.x : 0;
            hl.y = inner.y;
            hl.h = inner.h;
            tiku_clip_set(s, hl);
            tiku_text(s, f, r.x + 3 - scroll_px, ty, text, TIKU_C_SELTEXT);
            tiku_clip_set(s, inner);
        }
        if (caret >= 0) {
            tiku_vline(s, r.x + 3 - scroll_px + text_offset(f, text, caret),
                            r.y + 3, r.h - 6, TIKU_C_TEXT);
        }
    }
    tiku_clip_set(s, saved_clip);
    tiku_gfx_rec_leave(s, rec);
}

/**
 * @brief A scrollbar arrow button with its triangle, dimmed unless @p can;
 *        a held one (@p down) has a darker face.
 */
static void
arrow_button(tiku_surface_t *s, tiku_rect_t r, int dir, int can, int down)
{
    tiku_fill(s, r, down ? tiku_tint(PANEL, 1.16f) : tiku_tint(PANEL, 1.10f));
    tiku_frame(s, r, FRAME());
    tiku_ui_arrow(s, r, dir, can);
}

tiku_rect_t
tiku_ui_tip_size(const char *text)
{
    const tiku_font_t *f = tiku_font_plain();
    tiku_rect_t r = { 0, 0, 0, 0 };

    if (text == NULL || text[0] == '\0') {
        return r;
    }
    r.w = tiku_text_width(f, text) + 12;
    r.h = f->height + 6;
    return r;
}

void
tiku_ui_tip(tiku_surface_t *s, tiku_rect_t r, const char *text)
{
    const tiku_font_t *f = tiku_font_plain();
    int rec;

    if (s == NULL || text == NULL || text[0] == '\0' ||
        r.w <= 0 || r.h <= 0) {
        return;
    }
    rec = tiku_gfx_rec_enter(s);
    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_tip(s->record, r, text);
    }
    tiku_fill(s, r, TIKU_C_NOTE);
    tiku_frame(s, r, TIKU_C_TEXT);
    tiku_text(s, f, r.x + 6, r.y + 3 + f->ascent, text, TIKU_C_TEXT);
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_arrow(tiku_surface_t *s, tiku_rect_t r, int dir, int enabled)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, i;
    /* A disabled arrow is dimmed; dark themes use text ink for contrast. */
    tiku_rgb_t ink = tiku_theme_is_dark()
        ? (enabled ? TIKU_C_TEXT : tiku_dim(TIKU_C_TEXT, PANEL))
        : (enabled ? DARK() : tiku_tint(DARK(), TIKU_LIGHTEN_2));

    if (s == NULL) {
        return;
    }
    for (i = 0; i < 4; i++) {
        int len = 2 * i + 1;

        switch (dir) {
        case 0: tiku_hline(s, cx - i, cy - 2 + i, len, ink); break;
        case 1: tiku_hline(s, cx - i, cy + 2 - i, len, ink); break;
        case 2: tiku_vline(s, cx - 2 + i, cy - i, len, ink); break;
        default: tiku_vline(s, cx + 2 - i, cy - i, len, ink); break;
        }
    }
}

void
tiku_ui_gauge(tiku_surface_t *s, tiku_rect_t r, float fraction)
{
    int rec = tiku_gfx_rec_enter(s);
    tiku_rect_t fill;

    if (!(fraction >= 0.0f)) { fraction = 0.0f; }
    if (fraction > 1.0f) { fraction = 1.0f; }
    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        /* Recorded as its value in thousandths; the frame and the bar
         * below are drawn without being recorded. */
        (void)tiku_dl_gauge(s->record, r, (int)(fraction * 1000.0f));
    }

    tiku_fill(s, r, TIKU_C_DOC);
    tiku_frame(s, r, tiku_tint(PANEL, 1.40f));
    fill = (tiku_rect_t){ r.x + 1, r.y + 1,
                          (int)((float)(r.w - 2) * fraction), r.h - 2 };
    if (fill.w > 0 && fill.h > 0) {
        tiku_fill(s, fill, TIKU_C_SELECT);
    }
    tiku_gfx_rec_leave(s, rec);
}

int
tiku_ui_pill_w(const char *label)
{
    return tiku_text_width(tiku_font_bold(), label) + 20;
}

void
tiku_ui_pill(tiku_surface_t *s, tiku_rect_t r, const char *label, int tone)
{
    const tiku_font_t *f = tiku_font_bold();
    tiku_rgb_t ground;
    int tw;

    if (s == NULL || r.w <= 0 || r.h <= 0) {
        return;
    }
    switch (tone) {
    case TIKU_TONE_PASS: ground = TIKU_C_SUCCESS; break;
    case TIKU_TONE_FAIL: ground = TIKU_C_DANGER; break;
    case TIKU_TONE_WARN: ground = TIKU_C_WARN; break;
    default:             ground = tiku_tint(PANEL, 1.60f); break;
    }
    tiku_fill_round(s, r, r.h / 2, TIKU_CORNER_ALL, ground);
    if (label == NULL || label[0] == '\0') {
        return;
    }
    tw = tiku_text_width(f, label);
    tiku_text(s, f, r.x + (r.w - tw) / 2,
              r.y + (r.h - f->height) / 2 + f->ascent, label,
              TIKU_C_SELTEXT);
}

/* A switch's track, in pixels; tiku_ui_switch() lowers it to fit a
 * shorter rectangle. */
#define SWITCH_H  18
#define SWITCH_W  34

int
tiku_ui_switch_w(const char *label)
{
    return tiku_text_width(tiku_font_plain(), label != NULL ? label : "") +
           8 + SWITCH_W;
}

void
tiku_ui_switch(tiku_surface_t *s, tiku_rect_t r, const char *label,
               unsigned state)
{
    const tiku_font_t *f = tiku_font_plain();
    int h = r.h < SWITCH_H ? r.h : SWITCH_H;
    tiku_rect_t t = { r.x + r.w - SWITCH_W, r.y + (r.h - h) / 2, SWITCH_W,
                      h };
    tiku_rect_t k = { 0, t.y + 2, h - 4, h - 4 };
    int dim = (state & TIKU_S_DISABLED) != 0;
    tiku_rgb_t ground = (state & TIKU_S_ON) ? TIKU_C_SELECT : DARK();

    if (s == NULL || r.w <= 0 || r.h <= 0) {
        return;
    }
    if (state & TIKU_S_PRESSED) {
        ground = tiku_tint(ground, TIKU_DARKEN_4);
    }
    if (dim) {
        ground = tiku_tint(PANEL, 1.20f);
    }
    tiku_fill_round(s, t, h / 2, TIKU_CORNER_ALL, ground);
    k.x = (state & TIKU_S_ON) ? t.x + t.w - 2 - k.w : t.x + 2;
    tiku_fill_round(s, k, k.w / 2, TIKU_CORNER_ALL,
                    dim ? LIGHT() : WHITE());
    if (state & TIKU_S_FOCUS) {
        tiku_frame_round(s, (tiku_rect_t){ t.x - 2, t.y - 2, t.w + 4,
                                           t.h + 4 }, h / 2 + 2,
                         TIKU_CORNER_ALL, TIKU_C_FOCUS);
    }
    if (label != NULL && label[0] != '\0') {
        tiku_text(s, f, r.x, r.y + (r.h - f->height) / 2 + f->ascent, label,
                  dim ? disabled_ink() : TIKU_C_TEXT);
    }
}

void
tiku_ui_scrollbar_held(tiku_surface_t *s, tiku_rect_t r,
                       float pos, float frac, int horiz, int held)
{
    int rec = tiku_gfx_rec_enter(s);
    int btn = horiz ? r.h : r.w;
    tiku_rect_t thumb;

    /* The track and its frame, darker than the panel. */
    tiku_fill(s, r, tiku_tint(PANEL, 1.10f));
    tiku_frame(s, r, tiku_tint(PANEL, 1.22f));

    {
        /* An arrow dims at its end of the track, and both dim when
         * everything fits. */
        int can_back = frac < 1.0f && pos > 0.0f;
        int can_on = frac < 1.0f && pos < 1.0f;

        if (horiz) {
            arrow_button(s, (tiku_rect_t){ r.x, r.y, btn, btn }, 2,
                         can_back, held < 0);
            arrow_button(s, (tiku_rect_t){ r.x + r.w - btn, r.y, btn,
                                                btn }, 3, can_on, held > 0);
        } else {
            arrow_button(s, (tiku_rect_t){ r.x, r.y, btn, btn }, 0,
                         can_back, held < 0);
            arrow_button(s, (tiku_rect_t){ r.x, r.y + r.h - btn, btn,
                                                btn }, 1, can_on, held > 0);
        }
    }
    if (frac > 1.0f) { frac = 1.0f; }
    if (frac < 0.05f) { frac = 0.05f; }
    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        /* Recorded as the position and length in thousandths, rounded,
         * so thousandths handed in come back exactly. */
        (void)tiku_dl_scrollbar(s->record, r, (int)(pos * 1000.0f + 0.5f),
                                (int)(frac * 1000.0f + 0.5f), horiz);
    }
    thumb = tiku_ui_scrollbar_thumb(r, pos, frac, horiz);

    {
        /* A pill, a pixel in from the track on each side. */
        tiku_rect_t pill = horiz
            ? (tiku_rect_t){ thumb.x + 1, thumb.y + 2, thumb.w - 2,
                             thumb.h - 4 }
            : (tiku_rect_t){ thumb.x + 2, thumb.y + 1, thumb.w - 4,
                             thumb.h - 2 };
        int radius = ((horiz ? pill.h : pill.w) - 1) / 2;

        tiku_fill_round(s, pill, radius, TIKU_CORNER_ALL,
                        tiku_tint(PANEL, 1.42f));
    }

    tiku_gfx_rec_leave(s, rec);
}

tiku_rect_t
tiku_ui_scrollbar_thumb(tiku_rect_t r, float pos, float frac, int horiz)
{
    int btn = horiz ? r.h : r.w;
    int span = horiz ? r.w - 2 * btn : r.h - 2 * btn;
    int tlen, toff;

    if (frac > 1.0f) { frac = 1.0f; }
    if (frac < 0.05f) { frac = 0.05f; }
    tlen = (int)((float)span * frac);
    toff = (int)((float)(span - tlen) * pos);
    return horiz ? (tiku_rect_t){ r.x + btn + toff, r.y, tlen, r.h }
                 : (tiku_rect_t){ r.x, r.y + btn + toff, r.w, tlen };
}

void
tiku_ui_scrollbar(tiku_surface_t *s, tiku_rect_t r,
                  float pos, float frac, int horiz)
{
    tiku_ui_scrollbar_held(s, r, pos, frac, horiz, 0);
}

void
tiku_ui_menubar(tiku_surface_t *s, tiku_rect_t r,
                     const char *const *items, int n, int active)
{
    const tiku_font_t *f = tiku_font_plain();
    int x = r.x + 6, i;

    tiku_fill(s, r, PANEL);
    tiku_hline(s, r.x, r.y + r.h - 1, r.w, SHADOW());
    for (i = 0; i < n; i++) {
        int w = tiku_text_width(f, items[i]) + 16;
        tiku_rect_t it = { x, r.y, w, r.h - 1 };
        int on = (i == active);

        if (on) {
            tiku_fill(s, it, TIKU_C_SELECT);
        }
        (void)tiku_text_centered(s, f, it, items[i],
                                      on ? TIKU_C_SELTEXT
                                         : TIKU_C_TEXT);
        x += w;
    }
}

void
tiku_ui_menu_icons(tiku_surface_t *s, tiku_rect_t r,
                        const char *const *items, int n, int hot,
                        tiku_ui_menu_icon_fn icon, void *context)
{
    const tiku_font_t *f = tiku_font_plain();
    int rowh = f->height + 6;
    int indent = (icon != NULL) ? 20 : 0;
    int i;

    tiku_fill(s, r, PANEL);
    tiku_ui_popup_border(s, r);
    for (i = 0; i < n; i++) {
        tiku_rect_t row = { r.x + 2, r.y + 2 + i * rowh, r.w - 4, rowh };
        int on = (i == hot);

        if (items[i][0] == '-') {          /* separator */
            int y = row.y + rowh / 2;
            tiku_hline(s, row.x + 1, y, row.w - 2, DARK());
            tiku_hline(s, row.x + 1, y + 1, row.w - 2, WHITE());
            continue;
        }
        if (on) {
            tiku_fill(s, row, TIKU_C_SELECT);
        }
        if (icon != NULL) {
            icon(s, i, row.x + 4, row.y + (rowh - 16) / 2, 16, context);
        }
        /* A long label is clipped to its row. */
        tiku_clip_set(s, row);
        tiku_text(s, f, row.x + 8 + indent,
                       row.y + (rowh - f->height) / 2 + f->ascent, items[i],
                       on ? TIKU_C_SELTEXT : TIKU_C_TEXT);
        tiku_clip_reset(s);
    }
}

void
tiku_ui_menu(tiku_surface_t *s, tiku_rect_t r,
                  const char *const *items, int n, int hot)
{
    tiku_ui_menu_icons(s, r, items, n, hot, NULL, NULL);
}

void
tiku_ui_submenu_arrow(tiku_surface_t *s, tiku_rect_t item, tiku_rgb_t c)
{
    int th, tw, mid, x, y, i;

    if (s == NULL || item.h <= 0) {
        return;
    }
    /* Half the row's height, made odd so the point is a single pixel
     * row, and at least 5. */
    th = item.h / 2;
    if ((th & 1) == 0) {
        th--;
    }
    if (th < 5) {
        th = 5;
    }
    tw = th / 2 + 1;
    mid = th / 2;

    /* Set 8 pixels in from the right edge. */
    x = item.x + item.w - 8 - tw;
    y = item.y + (item.h - th) / 2;

    for (i = 0; i < th; i++) {
        int d = (i > mid) ? i - mid : mid - i;
        int len = tw - (d * (tw - 1)) / mid;

        tiku_hline(s, x, y + i, len, c);
    }
}

void
tiku_ui_list_row(tiku_surface_t *s, tiku_rect_t r,
                      const char *text, int selected)
{
    int rec = tiku_gfx_rec_enter(s);

    if (TIKU_GFX_RECORDING_ENABLED && rec) {
        (void)tiku_dl_list_row(s->record, r, text, selected);
    }
    const tiku_font_t *f = tiku_font_plain();

    tiku_fill(s, r, selected ? TIKU_C_SELECT : TIKU_C_DOC);
    tiku_text(s, f, r.x + 4, r.y + (r.h - f->height) / 2 + f->ascent,
                   text, selected ? TIKU_C_SELTEXT : TIKU_C_TEXT);
    tiku_gfx_rec_leave(s, rec);
}

void
tiku_ui_list_header(tiku_surface_t *s, tiku_rect_t r,
                         const char *const *cols, const int *widths, int n,
                         int sort_col)
{
    const tiku_font_t *f = tiku_font_plain();
    int x = r.x, i;

    for (i = 0; i < n; i++) {
        tiku_rect_t c = { x, r.y, widths[i], r.h };

        tiku_fill(s, c, PANEL);
        tiku_bevel(s, c, WHITE(), SHADOW());
        tiku_text(s, f, c.x + 5, c.y + (c.h - f->height) / 2 + f->ascent,
                       cols[i], TIKU_C_TEXT);
        if (i == sort_col) {
            /* Sort marker: a small downward triangle. */
            int cx = c.x + c.w - 10, cy = c.y + c.h / 2, k;
            for (k = 0; k < 3; k++) {
                tiku_hline(s, cx - k, cy + 1 - k, 2 * k + 1, DARK());
            }
        }
        x += widths[i];
    }
}

tiku_rect_t
tiku_ui_window(tiku_surface_t *s, tiku_rect_t r,
                    const char *title, int active)
{
    const tiku_font_t *f = tiku_font_bold();
    const int tabh = 21, border = 5;
    int tabw = tiku_text_width(f, title) + 24;
    tiku_rect_t tab = { r.x + 4, r.y, tabw, tabh };
    tiku_rect_t body = { r.x, r.y + tabh - 1, r.w, r.h - tabh + 1 };
    tiku_rect_t content;
    tiku_rgb_t tabc = active ? TIKU_C_TAB : TIKU_C_TAB_IDLE;

    if (tabw > r.w - 8) {
        tabw = r.w - 8;
        tab.w = tabw;
    }

    /* The body frame first, so the tab overlaps its top edge. */
    tiku_fill(s, body, PANEL);
    tiku_frame(s, body, DARK());
    tiku_bevel(s, tiku_inset(body, 1), WHITE(), SHADOW());

    tiku_fill(s, tab, tabc);
    tiku_frame(s, tab, DARK());
    tiku_bevel(s, tiku_inset(tab, 1),
                    tiku_tint(tabc, TIKU_LIGHTEN_1),
                    tiku_tint(tabc, TIKU_DARKEN_2));
    /* The tab's bottom edge is the body's top: erase the line between. */
    tiku_hline(s, tab.x + 1, tab.y + tab.h - 1, tab.w - 2, tabc);
    tiku_hline(s, tab.x + 1, tab.y + tab.h, tab.w - 2, PANEL);
    tiku_text(s, f, tab.x + 12,
                   tab.y + (tabh - f->height) / 2 + f->ascent, title,
                   TIKU_C_TEXT);

    content.x = body.x + border;
    content.y = body.y + border;
    content.w = body.w - 2 * border;
    content.h = body.h - 2 * border;
    return content;
}

int
tiku_ui_text_spans(tiku_surface_t *s, const tiku_font_t *f, int x, int y,
                        const char *text, const tiku_span_t *span, int n)
{
    /* Each run is copied out and terminated, since tiku_text() draws a
     * whole string; a run longer than the buffer is drawn in pieces. */
    char run[256];
    int at = 0, start = x;
    int i = 0;

    if (s == NULL || f == NULL || text == NULL) {
        return 0;
    }
    for (;;) {
        tiku_ink_t ink = TIKU_INK_PLAIN;
        int len;

        if (text[at] == '\0') {
            break;
        }
        if (span != NULL && i < n) {
            ink = span[i].ink;
            len = span[i].len;
            i++;
        } else {
            /* Past the table, the rest of the line is plain. */
            len = (int)strlen(text + at);
        }
        if (len <= 0) {
            continue;
        }
        while (len > 0 && text[at] != '\0') {
            int take = len;
            int k;

            if (take > (int)sizeof run - 1) {
                int back = (int)sizeof run - 1;

                /* A piece ends on a code point boundary: the halves of a
                 * split UTF-8 sequence draw as two fallback glyphs of the
                 * wrong width. */
                while (back > 0 &&
                       ((unsigned char)text[at + back] & 0xC0u) == 0x80u) {
                    back--;
                }
                take = (back > 0) ? back : (int)sizeof run - 1;
            }
            for (k = 0; k < take && text[at + k] != '\0'; k++) {
                run[k] = text[at + k];
            }
            run[k] = '\0';
            if (k == 0) {
                break;
            }
            tiku_text(s, f, x, y, run, tiku_ink(ink));
            x += tiku_text_width(f, run);
            at += k;
            len -= k;
        }
    }
    return x - start;
}

tiku_rect_t
tiku_ui_group(tiku_surface_t *s, tiku_rect_t r, const char *label)
{
    const tiku_font_t *f = tiku_font_plain();
    tiku_rect_t in = r;
    int top, gap = 0, lx;

    if (s == NULL) {
        return in;
    }
    /* The top line sits at the label's mid-height, so the label
     * straddles it. */
    top = r.y + f->height / 2;
    lx = r.x + 10;
    if (label != NULL && label[0] != '\0') {
        gap = tiku_text_width(f, label) + 8;
    }
    /*
     * Each side is a dark line with a light line beside it, drawn one
     * side at a time because the top has a gap for the label.
     */
    if (gap > 0) {
        tiku_hline(s, r.x, top, lx - r.x - 4, DARK());
        tiku_hline(s, r.x, top + 1, lx - r.x - 4, WHITE());
        tiku_hline(s, lx + gap - 4, top, r.x + r.w - (lx + gap - 4),
                        DARK());
        tiku_hline(s, lx + gap - 4, top + 1,
                        r.x + r.w - (lx + gap - 4), WHITE());
    } else {
        tiku_hline(s, r.x, top, r.w, DARK());
        tiku_hline(s, r.x, top + 1, r.w, WHITE());
    }
    tiku_hline(s, r.x, r.y + r.h - 2, r.w, DARK());
    tiku_hline(s, r.x, r.y + r.h - 1, r.w, WHITE());
    tiku_vline(s, r.x, top, r.y + r.h - top - 1, DARK());
    tiku_vline(s, r.x + 1, top, r.y + r.h - top - 1, WHITE());
    tiku_vline(s, r.x + r.w - 2, top, r.y + r.h - top - 1, DARK());
    tiku_vline(s, r.x + r.w - 1, top, r.y + r.h - top - 1, WHITE());
    if (gap > 0) {
        tiku_text(s, f, lx, r.y + f->ascent, label, TIKU_C_TEXT);
    }
    in.x = r.x + 8;
    in.y = r.y + f->height + 4;
    in.w = r.w - 16;
    in.h = r.h - (in.y - r.y) - 8;
    if (in.w < 0) {
        in.w = 0;
    }
    if (in.h < 0) {
        in.h = 0;
    }
    return in;
}

void
tiku_ui_textfield_field(tiku_surface_t *s, tiku_rect_t r,
                        const tiku_field_t *field,
                        const tiku_field_input_t *input, unsigned state)
{
    int scroll = (input != NULL) ? input->scroll : 0;
    int focused = (state & TIKU_S_FOCUS) != 0u;
    int caret, sel_a, sel_b;

    if (field == NULL) {
        tiku_ui_textfield_scroll(s, r, "", -1, 0, 0, state, 0);
        return;
    }
    caret = (focused && field->active) ? field->caret : -1;
    sel_a = focused ? field->sel_a : 0;
    sel_b = focused ? field->sel_b : 0;

    if (field->masked) {
        char mask[TIKU_FIELD_MAX];
        int n = 0, mc = -1, ma = 0, mb = 0;

        for (int i = 0; i < field->len && n + 1 < TIKU_FIELD_MAX; i++) {
            if (i == caret) { mc = n; }
            if (i == sel_a) { ma = n; }
            if (i == sel_b) { mb = n; }
            if (((unsigned char)field->text[i] & 0xc0u) != 0x80u) {
                mask[n++] = '*';
            }
        }
        if (caret == field->len) { mc = n; }
        if (sel_a == field->len) { ma = n; }
        if (sel_b == field->len) { mb = n; }
        mask[n] = '\0';
        tiku_ui_textfield_scroll(s, r, mask, mc, ma, mb, state, scroll);
        return;
    }
    tiku_ui_textfield_scroll(s, r, field->text, caret, sel_a, sel_b,
                             state, scroll);
}

void
tiku_ui_card(tiku_surface_t *s, tiku_rect_t r, int radius, tiku_rgb_t face)
{
    if (s == NULL || r.w <= 0 || r.h <= 0) {
        return;
    }
    if (radius < 0) { radius = 0; }
    tiku_fill_round(s, r, radius, TIKU_CORNER_ALL, face);
    tiku_frame_round(s, r, radius, TIKU_CORNER_ALL, subtle_border());
}

int
tiku_ui_chip_w(const tiku_font_t *f, const char *label, int pad_x)
{
    const tiku_font_t *font = (f != NULL) ? f : tiku_font_plain();

    if (pad_x < 0) { pad_x = 0; }
    return tiku_text_width(font, (label != NULL) ? label : "") + 2 * pad_x;
}

void
tiku_ui_chip(tiku_surface_t *s, tiku_rect_t r, const char *label,
             tiku_rgb_t bg, tiku_rgb_t border, tiku_rgb_t text)
{
    const tiku_font_t *f = tiku_font_plain();
    int rad;
    tiku_rect_t saved;

    if (s == NULL || r.w <= 0 || r.h <= 0) {
        return;
    }
    rad = (r.h >= 12) ? 4 : r.h / 2;
    tiku_fill_round(s, r, rad, TIKU_CORNER_ALL, bg);
    if (border != bg) {
        tiku_frame_round(s, r, rad, TIKU_CORNER_ALL, border);
    }
    if (label != NULL && label[0] != '\0') {
        saved = s->clip;
        tiku_clip_set(s, tiku_rect_intersect(saved, tiku_inset(r, 2)));
        (void)tiku_text_centered(s, f, r, label, text);
        tiku_clip_set(s, saved);
    }
}

void
tiku_ui_bar(tiku_surface_t *s, tiku_rect_t r, float fraction,
            tiku_rgb_t track, tiku_rgb_t fill)
{
    int rad, fw;

    if (s == NULL || r.w <= 0 || r.h <= 0) {
        return;
    }
    if (!(fraction >= 0.0f)) { fraction = 0.0f; }
    if (fraction > 1.0f) { fraction = 1.0f; }
    rad = r.h / 2;
    tiku_fill_round(s, r, rad, TIKU_CORNER_ALL, track);
    fw = (int)((float)r.w * fraction + 0.5f);
    if (fw > 0) {
        if (fw > r.w) { fw = r.w; }
        tiku_fill_round(s, (tiku_rect_t){ r.x, r.y, fw, r.h },
                        rad, TIKU_CORNER_ALL, fill);
    }
}

int
tiku_ui_segmented_hit(tiku_rect_t r, int count, int x, int y)
{
    int idx;

    if (count <= 0 || !tiku_rect_contains(r, x, y)) {
        return -1;
    }
    idx = ((x - r.x) * count) / r.w;
    if (idx < 0) { idx = 0; }
    if (idx >= count) { idx = count - 1; }
    return idx;
}

void
tiku_ui_segmented(tiku_surface_t *s, tiku_rect_t r,
                  const char *const *labels, int count,
                  int active, int pressed, unsigned state)
{
    const tiku_font_t *f = tiku_font_plain();
    int dis = (state & TIKU_S_DISABLED) != 0u;
    tiku_rgb_t border = subtle_border();
    tiku_rect_t saved;
    int i;

    if (s == NULL || r.w <= 0 || r.h <= 0 || count <= 0) {
        return;
    }
    tiku_fill_round(s, r, 4, TIKU_CORNER_ALL, PANEL);
    saved = s->clip;
    for (i = 0; i < count; i++) {
        int x0 = r.x + (i * r.w) / count;
        int x1 = r.x + ((i + 1) * r.w) / count;
        tiku_rect_t seg = { x0, r.y, x1 - x0, r.h };
        unsigned corners = 0u;
        tiku_rgb_t fg = dis ? disabled_ink() : TIKU_C_TEXT;
        tiku_rgb_t bg = PANEL;

        if (i == 0) { corners |= TIKU_CORNER_TL | TIKU_CORNER_BL; }
        if (i == count - 1) { corners |= TIKU_CORNER_TR | TIKU_CORNER_BR; }
        if (i == active && !dis) {
            bg = TIKU_C_SELECT;
            fg = TIKU_C_SELTEXT;
        } else if (i == active && dis) {
            bg = tiku_rgb_mix(PANEL, TIKU_C_SELECT, 72u);
        }
        if (i == pressed && !dis) {
            bg = tiku_tint(bg, 1.16f);
        }
        if (bg != PANEL) {
            tiku_fill_round(s, seg, 4, corners, bg);
        }
        if (i > 0 && i != active && i - 1 != active) {
            tiku_vline(s, x0, r.y + 4, r.h - 8, border);
        }
        if (labels != NULL && labels[i] != NULL) {
            tiku_clip_set(s, tiku_rect_intersect(saved, tiku_inset(seg, 2)));
            (void)tiku_text_centered(s, f, seg, labels[i], fg);
            tiku_clip_set(s, saved);
        }
    }
    tiku_frame_round(s, r, 4, TIKU_CORNER_ALL, border);
    if (state & TIKU_S_FOCUS) {
        tiku_frame_round(s, tiku_inset(r, 2), 3, TIKU_CORNER_ALL,
                         TIKU_C_FOCUS);
    }
}

void
tiku_ui_tile(tiku_surface_t *s, tiku_rect_t r, const char *label,
             unsigned state, tiku_rect_t *art_out)
{
    const tiku_font_t *f = tiku_font_plain();
    int dis = (state & TIKU_S_DISABLED) != 0u;
    int selected = (state & TIKU_S_ON) != 0u;
    int focused = (state & TIKU_S_FOCUS) != 0u;
    int held = (state & TIKU_S_PRESSED) != 0u;
    tiku_rgb_t outer = selected ? TIKU_C_SELECT
                     : (focused ? TIKU_C_FOCUS : subtle_border());
    tiku_rgb_t face = held ? PANEL : TIKU_C_DOC;
    tiku_rect_t inner = tiku_inset(r, 3);
    int label_h = (label != NULL && label[0] != '\0') ? f->height + 6 : 0;

    if (s == NULL || r.w <= 0 || r.h <= 0) {
        if (art_out != NULL) { *art_out = (tiku_rect_t){ 0, 0, 0, 0 }; }
        return;
    }
    tiku_fill_round(s, r, 5, TIKU_CORNER_ALL, outer);
    tiku_fill_round(s, inner, 3, TIKU_CORNER_ALL, face);
    if (selected && focused) {
        tiku_frame_round(s, tiku_inset(r, 1), 4, TIKU_CORNER_ALL,
                         TIKU_C_FOCUS);
    }
    if (label_h > 0) {
        tiku_rect_t tr = { inner.x + 2, inner.y + inner.h - label_h,
                           inner.w - 4, label_h };
        tiku_rect_t saved = s->clip;
        tiku_clip_set(s, tiku_rect_intersect(saved, tr));
        (void)tiku_text_centered(s, f, tr, label,
                                 dis ? disabled_ink() : TIKU_C_TEXT);
        tiku_clip_set(s, saved);
    }
    if (art_out != NULL) {
        int ah = inner.h - label_h - 4;
        *art_out = (tiku_rect_t){
            inner.x + 4, inner.y + 4,
            inner.w > 8 ? inner.w - 8 : 0,
            ah > 0 ? ah : 0
        };
    }
}

void
tiku_ui_step_button(tiku_surface_t *s, tiku_rect_t r, int dir, unsigned state)
{
    int enabled = (state & TIKU_S_DISABLED) == 0u;

    tiku_ui_button(s, r, "", state);
    tiku_ui_arrow(s, r, dir, enabled);
}

/*---------------------------------------------------------------------------*/
/* Symbols, in eighths of a pixel: x to the right and y down from the top    */
/* left corner of a square of SYMBOL_PX pixels.                              */
/*---------------------------------------------------------------------------*/

#define SYMBOL_PX 16
#define SYMBOL_HALF_STROKE 6

typedef struct { short x0, y0, x1, y1; } symbol_line_t;

/* Each arrow is its shaft and the two sides of its head. */
static const symbol_line_t symbol_expand[] = {
    { 72, 56, 116, 12 }, { 76, 12, 116, 12 }, { 116, 12, 116, 52 },
    { 56, 72, 12, 116 }, { 12, 76, 12, 116 }, { 12, 116, 52, 116 },
};
static const symbol_line_t symbol_shrink[] = {
    { 118, 10, 76, 52 }, { 76, 12, 76, 52 }, { 76, 52, 116, 52 },
    { 10, 118, 52, 76 }, { 12, 76, 52, 76 }, { 52, 76, 52, 116 },
};

/** @brief Whether (@p x, @p y) is within half a stroke of @p l. */
static int
symbol_on_line(const symbol_line_t *l, int x, int y)
{
    int dx = l->x1 - l->x0, dy = l->y1 - l->y0;
    int px = x - l->x0, py = y - l->y0;
    int along = px * dx + py * dy, whole = dx * dx + dy * dy, off;

    if (along <= 0) {
        return px * px + py * py <= SYMBOL_HALF_STROKE * SYMBOL_HALF_STROKE;
    }
    if (along >= whole) {
        px = x - l->x1;
        py = y - l->y1;
        return px * px + py * py <= SYMBOL_HALF_STROKE * SYMBOL_HALF_STROKE;
    }
    off = px * dy - py * dx;
    return off * off <= SYMBOL_HALF_STROKE * SYMBOL_HALF_STROKE * whole;
}

/** @brief Whether (@p x, @p y) is on the refresh symbol: a ring that is open
 *         from 15 degrees after 12 o'clock to 3 o'clock, and the head at 15. */
static int
symbol_on_refresh(int x, int y)
{
    static const short head[3][2] = { { 81, 5 }, { 105, 35 }, { 69, 49 } };
    int px = x - 64, py = y - 68, d2 = px * px + py * py, i;

    if (d2 >= 36 * 36 && d2 <= 48 * 48 && !(26 * py + 97 * px > 0 && py < 0)) {
        return 1;
    }
    for (i = 0; i < 3; i++) {
        const short *a = head[i], *b = head[(i + 1) % 3];

        if ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]) < 0) {
            return 0;
        }
    }
    return 1;
}

/** @brief Whether (@p x, @p y) is on @p symbol. */
static int
symbol_on(tiku_symbol_t symbol, int x, int y)
{
    const symbol_line_t *line =
        symbol == TIKU_SYMBOL_EXPAND ? symbol_expand : symbol_shrink;
    unsigned i;

    if (symbol == TIKU_SYMBOL_REFRESH) {
        return symbol_on_refresh(x, y);
    }
    for (i = 0; i < sizeof symbol_expand / sizeof symbol_expand[0]; i++) {
        if (symbol_on_line(&line[i], x, y)) {
            return 1;
        }
    }
    return 0;
}

void
tiku_ui_symbol_button(tiku_surface_t *s, tiku_rect_t r, tiku_symbol_t symbol,
                      unsigned state)
{
    tiku_rgb_t ink = (state & TIKU_S_DISABLED) ? disabled_ink() : TIKU_C_TEXT;
    int left = r.x + (r.w - SYMBOL_PX) / 2, top = r.y + (r.h - SYMBOL_PX) / 2;
    int sc, x, y, i;

    if (s == NULL) {
        return;
    }
    tiku_ui_button(s, r, "", state);
    sc = s->scale > 1 ? s->scale : 1;
    for (y = top; y < top + SYMBOL_PX; y++) {
        for (x = left; x < left + SYMBOL_PX; x++) {
            int on = 0;

            if (!tiku_rect_contains(s->clip, x, y)) {
                continue;
            }
            /* Each pixel is tested at 16 points. */
            for (i = 0; i < 16; i++) {
                on += symbol_on(symbol, (x - left) * 8 + i % 4 * 2 + 1,
                                (y - top) * 8 + i / 4 * 2 + 1);
            }
            if (on > 0) {
                tiku_rgb_t under = s->px[(long)y * sc *
                                         tiku_surface_stride(s) +
                                         (long)x * sc];

                tiku_pixel(s, x, y,
                           tiku_rgb_mix(under, ink, (unsigned)on * 255u / 16u));
            }
        }
    }
}

unsigned
tiku_ui_dialog_flags(const tiku_dialog_t *d, int id, int enabled)
{
    unsigned flags = enabled ? TIKU_S_NORMAL : TIKU_S_DISABLED;

    if (d == NULL) {
        return flags;
    }
    if (enabled && d->dflt == id) {
        flags |= TIKU_S_DEFAULT;
    }
    if (tiku_dialog_pressed(d, id)) {
        flags |= TIKU_S_PRESSED;
    }
    if (tiku_dialog_focused(d, id)) {
        flags |= TIKU_S_FOCUS;
    }
    return flags;
}

void
tiku_ui_dialog_button(tiku_surface_t *s, const tiku_dialog_t *d, int id,
                      tiku_rect_t r, const char *label, int enabled)
{
    if (r.w <= 0 || r.h <= 0) {
        return;
    }
    tiku_ui_button(s, r, label, tiku_ui_dialog_flags(d, id, enabled));
}

void
tiku_ui_sparkline(tiku_surface_t *s, tiku_rect_t r, const int *values,
                  int count, tiku_rgb_t bg, tiku_rgb_t stroke,
                  unsigned area_alpha, tiku_rgb_t grid_col)
{
    int vmin, vmax, span, i, prev_x = 0, prev_y = 0;
    tiku_rgb_t fill_col;
    tiku_rect_t saved;

    if (s == NULL || values == NULL || count < 2 || r.w < 4 || r.h < 4) {
        return;
    }
    vmin = vmax = values[0];
    for (i = 1; i < count; i++) {
        if (values[i] < vmin) { vmin = values[i]; }
        if (values[i] > vmax) { vmax = values[i]; }
    }
    span = vmax - vmin;
    if (span <= 0) {
        span = 1;
    }

    saved = s->clip;
    tiku_clip_set(s, tiku_rect_intersect(saved, r));
    if (grid_col != bg) {
        tiku_hline(s, r.x, r.y + r.h / 2, r.w, grid_col);
    }
    fill_col = tiku_rgb_mix(bg, stroke, area_alpha > 255u ? 255u : area_alpha);

    for (i = 0; i < count; i++) {
        int x = r.x + (i * (r.w - 1)) / (count - 1);
        int y = r.y + r.h - 2 - (((values[i] - vmin) * (r.h - 3)) / span);
        if (i > 0) {
            if (area_alpha > 0u && x > prev_x) {
                int dx = x - prev_x;
                int px;
                for (px = prev_x; px <= x; px++) {
                    int py = prev_y + ((y - prev_y) * (px - prev_x)) / dx;
                    int fh = (r.y + r.h) - py;
                    if (fh > 0) {
                        tiku_vline(s, px, py, fh, fill_col);
                    }
                }
            }
            tiku_line(s, prev_x, prev_y, x, y, 2, stroke);
        }
        prev_x = x;
        prev_y = y;
    }
    tiku_clip_set(s, saved);
}
