/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_worldmap_paint.c - zero-heap, zero-libm equirectangular world map
 * renderer with fixed-point solar day/night shading and city callout.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_worldmap_paint.h"
#include "tiku_font.h"
#include "tiku_ui.h"

#define WORLDMAP_MAX_W 640

typedef struct {
    tiku_rgb_t ocean_day, ocean_night, ocean_band;
    tiku_rgb_t grid_day, grid_night;
    tiku_rgb_t land_day, land_night, land_band;
    tiku_rgb_t coast_day, coast_night, coast_band;
    tiku_rgb_t pin_dot, pin_halo, pin_sel, pin_cur;
} wm_palette_t;

/* Quarter-turn sine table sin(i * pi / 128) * 16384 for i = 0..64. */
static const int16_t wm_qsin14[65] = {
        0,   402,   804,  1205,  1606,  2006,  2404,  2801,
     3196,  3590,  3981,  4370,  4756,  5139,  5520,  5897,
     6270,  6639,  7005,  7366,  7723,  8076,  8423,  8765,
     9102,  9434,  9760, 10080, 10394, 10702, 11003, 11297,
    11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395,
    13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978,
    15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986,
    16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379,
    16384
};

static int
sin14_deg10(int deg10)
{
    int sign = 1;
    int q, t, idx, rem, v;

    deg10 %= 3600;
    if (deg10 < 0) { deg10 += 3600; }
    if (deg10 <= 900) {
        q = deg10;
    } else if (deg10 <= 1800) {
        q = 1800 - deg10;
    } else if (deg10 <= 2700) {
        q = deg10 - 1800;
        sign = -1;
    } else {
        q = 3600 - deg10;
        sign = -1;
    }
    t = q * 64;
    idx = t / 900;
    rem = t % 900;
    if (idx >= 64) {
        v = 16384;
    } else {
        v = wm_qsin14[idx] + ((wm_qsin14[idx + 1] - wm_qsin14[idx]) * rem) / 900;
    }
    return sign * v;
}

static int
cos14_deg10(int deg10)
{
    return sin14_deg10(deg10 + 900);
}

static int
map_bit(const tiku_worldmap_bitmap_t *bm, int mx, int my)
{
    if (bm == NULL || bm->bits == NULL || mx < 0 || mx >= bm->w ||
        my < 0 || my >= bm->h) {
        return 0;
    }
    return (bm->bits[my * bm->row_bytes + (mx >> 3)] >> (7 - (mx & 7))) & 1;
}

static void
build_palette(wm_palette_t *p)
{
    int mono = tiku_theme_achromatic();

    if (tiku_theme_is_dark()) {
        p->ocean_day   = tiku_theme_color(TIKU_RGB(30, 42, 58));
        p->ocean_night = tiku_theme_color(TIKU_RGB(20, 28, 40));
        p->ocean_band  = tiku_theme_color(TIKU_RGB(40, 64, 94));
        p->grid_day    = tiku_theme_color(TIKU_RGB(42, 56, 74));
        p->grid_night  = tiku_theme_color(TIKU_RGB(30, 40, 54));
        p->land_day    = tiku_theme_color(TIKU_RGB(72, 92, 82));
        p->land_night  = tiku_theme_color(TIKU_RGB(50, 64, 58));
        p->land_band   = tiku_theme_color(TIKU_RGB(82, 134, 184));
        p->coast_day   = tiku_theme_color(TIKU_RGB(106, 130, 118));
        p->coast_night = tiku_theme_color(TIKU_RGB(74, 92, 84));
        p->coast_band  = tiku_theme_color(TIKU_RGB(128, 182, 232));
        p->pin_dot     = tiku_theme_color(TIKU_RGB(186, 214, 246));
        p->pin_halo    = tiku_theme_color(TIKU_RGB(18, 24, 34));
        p->pin_sel     = mono ? TIKU_C_TEXT : TIKU_RGB(238, 92, 78);
        p->pin_cur     = mono ? TIKU_C_SELECT : TIKU_C_SUCCESS;
    } else {
        p->ocean_day   = tiku_theme_color(TIKU_RGB(220, 234, 246));
        p->ocean_night = tiku_theme_color(TIKU_RGB(192, 208, 226));
        p->ocean_band  = tiku_theme_color(TIKU_RGB(192, 218, 244));
        p->grid_day    = tiku_theme_color(TIKU_RGB(202, 220, 238));
        p->grid_night  = tiku_theme_color(TIKU_RGB(178, 196, 216));
        p->land_day    = tiku_theme_color(TIKU_RGB(174, 198, 174));
        p->land_night  = tiku_theme_color(TIKU_RGB(142, 166, 148));
        p->land_band   = tiku_theme_color(TIKU_RGB(122, 174, 222));
        p->coast_day   = tiku_theme_color(TIKU_RGB(118, 144, 122));
        p->coast_night = tiku_theme_color(TIKU_RGB(96, 120, 104));
        p->coast_band  = tiku_theme_color(TIKU_RGB(66, 120, 178));
        p->pin_dot     = tiku_theme_color(TIKU_RGB(46, 82, 146));
        p->pin_halo    = tiku_theme_color(TIKU_RGB(252, 254, 255));
        p->pin_sel     = mono ? TIKU_C_TEXT : TIKU_RGB(218, 62, 52);
        p->pin_cur     = mono ? TIKU_C_SELECT : TIKU_C_SUCCESS;
    }
}

void
tiku_worldmap_draw(const tiku_worldmap_t *wm,
                   const tiku_worldmap_bitmap_t *bm,
                   tiku_surface_t *s, tiku_rect_t frame,
                   const tiku_worldmap_pin_t *pins, int count)
{
    wm_palette_t pal;
    int16_t col_b[WORLDMAP_MAX_W];
    tiku_rect_t map, saved;
    tiku_rgb_t frame_col;
    int has_solar, sin_d = 0, band_x0 = -1, band_x1 = -1;
    int lat_span, eq_y, bw, bh, y, h, i;
    const tiku_worldmap_pin_t *sel_p = NULL;

    if (wm == NULL || s == NULL || frame.w <= 4 || frame.h <= 4) {
        return;
    }
    if (bm == NULL) {
        bm = &tiku_worldmap_earth;
    }
    bw = bm->w;
    bh = bm->h;
    if (bw <= 0 || bh <= 0 || bw > WORLDMAP_MAX_W) {
        return;
    }
    lat_span = bm->lat_max_deg10 - bm->lat_min_deg10;
    if (lat_span <= 0) {
        lat_span = 1400;
    }

    build_palette(&pal);
    frame_col = tiku_theme_is_dark()
              ? tiku_rgb_mix(TIKU_C_PANEL, TIKU_C_TEXT, 54u)
              : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
    map = (tiku_rect_t){ frame.x + 1, frame.y + 1, frame.w - 2, frame.h - 2 };

    has_solar = (wm->solar_yday >= 0);
    if (has_solar) {
        int decl_deg10 = (-234 * cos14_deg10(((wm->solar_yday + 10) * 3600) / 365)) / 16384;
        int cos_d = cos14_deg10(decl_deg10);
        int sun_lon = ((720 - wm->solar_utc_min) * 5) / 2;
        int mx;

        sin_d = sin14_deg10(decl_deg10);
        for (mx = 0; mx < bw; mx++) {
            int lon = -1800 + ((mx * 2 + 1) * 1800) / bw;
            col_b[mx] = (int16_t)((cos_d * cos14_deg10(lon - sun_lon)) >> 14);
        }
    }

    if (pins != NULL && wm->selected >= 0 && wm->selected < count) {
        sel_p = &pins[wm->selected];
        if (wm->show_band) {
            int sel_mx = ((sel_p->lon_deg10 + 1800) * bw + 1800) / 3600;
            int half_band = bw / 40;
            if (half_band < 8) { half_band = 8; }
            band_x0 = sel_mx - half_band;
            band_x1 = sel_mx + half_band;
            if (band_x0 < 0) { band_x0 = 0; }
            if (band_x1 > bw) { band_x1 = bw; }
        }
    }

    tiku_frame(s, frame, frame_col);
    saved = s->clip;
    tiku_clip_set(s, tiku_rect_intersect(saved, map));

    /* 1. Ocean fill with fixed-point solar night shading and selected band. */
    tiku_fill(s, map, pal.ocean_day);
    for (y = 0; y < map.h; y++) {
        int my = (y * bh) / map.h;
        int lat = bm->lat_max_deg10 - ((my * 2 + 1) * lat_span) / (2 * bh);
        int32_t row_term = has_solar ? (int32_t)sin14_deg10(lat) * sin_d : 0;
        int32_t c_lat = has_solar ? (int32_t)cos14_deg10(lat) : 0;
        int x = 0;

        while (x < map.w) {
            int mx = (x * bw) / map.w;
            int is_band = (mx >= band_x0 && mx < band_x1);
            int is_night = (!is_band && has_solar)
                         ? ((row_term + c_lat * (int32_t)col_b[mx]) < 0) : 0;
            int x0;
            tiku_rgb_t col;

            if (!is_band && !is_night) {
                x++;
                continue;
            }
            col = is_band ? pal.ocean_band : pal.ocean_night;
            x0 = x++;
            while (x < map.w) {
                int mx2 = (x * bw) / map.w;
                int b2 = (mx2 >= band_x0 && mx2 < band_x1);
                int n2 = (!b2 && has_solar)
                       ? ((row_term + c_lat * (int32_t)col_b[mx2]) < 0) : 0;
                if (b2 != is_band || n2 != is_night) {
                    break;
                }
                x++;
            }
            tiku_hline(s, map.x + x0, map.y + y, x - x0, col);
        }
    }

    /* 2. Meridian gridlines (every 15 deg / 1 hour) and equator on ocean. */
    for (h = 1; h < 24; h++) {
        int gx = map.x + (h * map.w) / 24;
        int mx = ((gx - map.x) * bw) / map.w;
        if (mx >= band_x0 && mx < band_x1) {
            continue;
        }
        if (!has_solar) {
            tiku_vline(s, gx, map.y, map.h, pal.grid_day);
        } else {
            int gy = 0;
            while (gy < map.h) {
                int my = (gy * bh) / map.h;
                int lat = bm->lat_max_deg10 - ((my * 2 + 1) * lat_span) / (2 * bh);
                int night = ((int32_t)sin14_deg10(lat) * sin_d +
                             (int32_t)cos14_deg10(lat) * col_b[mx]) < 0;
                int y0 = gy++;
                while (gy < map.h) {
                    int my2 = (gy * bh) / map.h;
                    int lat2 = bm->lat_max_deg10 - ((my2 * 2 + 1) * lat_span) / (2 * bh);
                    int n2 = ((int32_t)sin14_deg10(lat2) * sin_d +
                              (int32_t)cos14_deg10(lat2) * col_b[mx]) < 0;
                    if (n2 != night) {
                        break;
                    }
                    gy++;
                }
                tiku_vline(s, gx, map.y + y0, gy - y0,
                           night ? pal.grid_night : pal.grid_day);
            }
        }
    }
    eq_y = map.y + (bm->lat_max_deg10 * map.h) / lat_span;
    if (eq_y >= map.y && eq_y < map.y + map.h) {
        tiku_hline(s, map.x, eq_y, map.w, pal.grid_day);
    }

    /* 3. Continents + 1-pixel coastline edge via horizontal span runs. */
    for (y = 0; y < map.h; y++) {
        int my = (y * bh) / map.h;
        int lat = bm->lat_max_deg10 - ((my * 2 + 1) * lat_span) / (2 * bh);
        int32_t row_term = has_solar ? (int32_t)sin14_deg10(lat) * sin_d : 0;
        int32_t c_lat = has_solar ? (int32_t)cos14_deg10(lat) : 0;
        int x = 0;

        while (x < map.w) {
            int mx = (x * bw) / map.w;
            int is_band, is_night, is_edge, x0;
            tiku_rgb_t col;

            if (!map_bit(bm, mx, my)) {
                x++;
                continue;
            }
            is_band = (mx >= band_x0 && mx < band_x1);
            is_night = (!is_band && has_solar)
                     ? ((row_term + c_lat * (int32_t)col_b[mx]) < 0) : 0;
            is_edge = !(map_bit(bm, mx - 1, my) && map_bit(bm, mx + 1, my) &&
                        map_bit(bm, mx, my - 1) && map_bit(bm, mx, my + 1));
            if (is_band) {
                col = is_edge ? pal.coast_band : pal.land_band;
            } else if (is_night) {
                col = is_edge ? pal.coast_night : pal.land_night;
            } else {
                col = is_edge ? pal.coast_day : pal.land_day;
            }
            x0 = x++;
            while (x < map.w) {
                int mx2 = (x * bw) / map.w;
                int b2, n2, e2;
                if (!map_bit(bm, mx2, my)) {
                    break;
                }
                b2 = (mx2 >= band_x0 && mx2 < band_x1);
                n2 = (!b2 && has_solar)
                   ? ((row_term + c_lat * (int32_t)col_b[mx2]) < 0) : 0;
                e2 = !(map_bit(bm, mx2 - 1, my) && map_bit(bm, mx2 + 1, my) &&
                       map_bit(bm, mx2, my - 1) && map_bit(bm, mx2, my + 1));
                if (b2 != is_band || n2 != is_night || e2 != is_edge) {
                    break;
                }
                x++;
            }
            tiku_hline(s, map.x + x0, map.y + y, x - x0, col);
        }
    }

    /* 4. Unselected and committed city pins. */
    if (pins != NULL && count > 0) {
        for (i = 0; i < count; i++) {
            int px, py;
            if (i == wm->selected) {
                continue;
            }
            tiku_worldmap_geo_to_xy(bm, map, pins[i].lat_deg10,
                                    pins[i].lon_deg10, &px, &py);
            if (i == wm->committed) {
                tiku_fill_circle(s, px, py, 4, pal.pin_halo);
                tiku_fill_circle(s, px, py, 3, pal.pin_cur);
            } else {
                tiku_fill_circle(s, px, py, 3, pal.pin_halo);
                tiku_fill_circle(s, px, py, 2, pal.pin_dot);
            }
        }
    }

    /* 5. Selected target pin, longitude-band chip and floating callout. */
    if (sel_p != NULL) {
        const tiku_font_t *font = tiku_font_plain();
        const tiku_font_t *bold = tiku_font_bold();
        int px, py;

        tiku_worldmap_geo_to_xy(bm, map, sel_p->lat_deg10, sel_p->lon_deg10,
                                &px, &py);
        if (wm->show_band && sel_p->band_tag != NULL && sel_p->band_tag[0] != '\0') {
            int ow = tiku_ui_chip_w(font, sel_p->band_tag, 5);
            int bx = px - ow / 2;
            int by = map.y + map.h - font->height - 6;
            if (bx < map.x + 4) { bx = map.x + 4; }
            if (bx + ow > map.x + map.w - 4) { bx = map.x + map.w - 4 - ow; }
            tiku_ui_chip(s, (tiku_rect_t){ bx, by, ow, font->height + 3 },
                         sel_p->band_tag, TIKU_C_DOC, pal.coast_band,
                         TIKU_C_TEXT);
        }

        tiku_fill_circle(s, px, py, 6, pal.pin_halo);
        tiku_fill_circle(s, px, py, 4, pal.pin_sel);
        tiku_fill_circle(s, px, py, 1, pal.pin_halo);

        if (wm->show_callout && sel_p->callout != NULL && sel_p->callout[0] != '\0') {
            int pw = tiku_ui_chip_w(bold, sel_p->callout, 7);
            int ph = bold->height + 8;
            int cx = px + 11;
            int cy = py - ph / 2;
            tiku_rect_t pill;

            if (cx + pw > map.x + map.w - 6) { cx = px - 11 - pw; }
            if (cx < map.x + 6) { cx = map.x + 6; }
            if (cy < map.y + 6) { cy = map.y + 6; }
            if (cy + ph > map.y + map.h - font->height - 10) {
                cy = map.y + map.h - font->height - 10 - ph;
            }
            pill = (tiku_rect_t){ cx, cy, pw, ph };
            tiku_fill_round(s, pill, 4, TIKU_CORNER_ALL, TIKU_C_DOC);
            tiku_frame_round(s, pill, 4, TIKU_CORNER_ALL, pal.pin_sel);
            tiku_text(s, bold, pill.x + 7,
                      pill.y + (pill.h - bold->height) / 2 + bold->ascent,
                      sel_p->callout, TIKU_C_TEXT);
        }
    }

    tiku_clip_set(s, saved);
}
