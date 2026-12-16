/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_worldmap.c - world map projection, pin hit testing and gesture input.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_worldmap.h"

#include <string.h>

void
tiku_worldmap_init(tiku_worldmap_t *wm)
{
    if (wm == NULL) {
        return;
    }
    memset(wm, 0, sizeof *wm);
    wm->selected = -1;
    wm->committed = -1;
    wm->hit_r = TIKU_WORLDMAP_DEFAULT_HIT_R;
    wm->show_band = 1;
    wm->show_callout = 1;
    wm->solar_yday = -1;
    wm->last_tap_idx = -1;
    wm->dbltap_us = TIKU_WORLDMAP_DEFAULT_DBLTAP_US;
}

void
tiku_worldmap_set_solar(tiku_worldmap_t *wm, int yday, int utc_min)
{
    if (wm == NULL) {
        return;
    }
    wm->solar_yday = yday;
    wm->solar_utc_min = utc_min;
}

void
tiku_worldmap_geo_to_xy(const tiku_worldmap_bitmap_t *bm, tiku_rect_t map,
                        int lat_deg10, int lon_deg10, int *out_x, int *out_y)
{
    int lat_max = (bm != NULL) ? bm->lat_max_deg10 : 800;
    int lat_min = (bm != NULL) ? bm->lat_min_deg10 : -600;
    int lat_span = lat_max - lat_min;
    int x, y;

    if (lat_span <= 0) {
        lat_span = 1400;
    }
    if (map.w <= 0 || map.h <= 0) {
        if (out_x != NULL) { *out_x = map.x; }
        if (out_y != NULL) { *out_y = map.y; }
        return;
    }
    x = map.x + ((lon_deg10 + 1800) * map.w + 1800) / 3600;
    y = map.y + ((lat_max - lat_deg10) * map.h + lat_span / 2) / lat_span;
    if (x < map.x) { x = map.x; }
    if (x >= map.x + map.w) { x = map.x + map.w - 1; }
    if (y < map.y) { y = map.y; }
    if (y >= map.y + map.h) { y = map.y + map.h - 1; }
    if (out_x != NULL) { *out_x = x; }
    if (out_y != NULL) { *out_y = y; }
}

int
tiku_worldmap_pick(const tiku_worldmap_t *wm,
                   const tiku_worldmap_bitmap_t *bm, tiku_rect_t map,
                   const tiku_worldmap_pin_t *pins, int count, int x, int y)
{
    int hit_r = (wm != NULL && wm->hit_r > 0)
              ? wm->hit_r : TIKU_WORLDMAP_DEFAULT_HIT_R;
    int best_pin = -1;
    int best_d2 = hit_r * hit_r + 1;
    int i;

    if (pins == NULL || count <= 0 || tiku_rect_empty(map)) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        int px, py, dx, dy, d2;
        tiku_worldmap_geo_to_xy(bm, map, pins[i].lat_deg10, pins[i].lon_deg10,
                                &px, &py);
        dx = x - px;
        dy = y - py;
        d2 = dx * dx + dy * dy;
        if (d2 < best_d2) {
            best_d2 = d2;
            best_pin = i;
        }
    }
    if (best_pin >= 0) {
        return best_pin;
    }

    /* Fall back to the closest longitude band, breaking ties by latitude. */
    {
        int lat_max = (bm != NULL) ? bm->lat_max_deg10 : 800;
        int lat_min = (bm != NULL) ? bm->lat_min_deg10 : -600;
        int lat_span = lat_max - lat_min;
        int tap_lon = -1800 + ((x - map.x) * 3600 + map.w / 2) / map.w;
        int tap_lat = lat_max - ((y - map.y) * lat_span + map.h / 2) / map.h;
        int best_idx = 0;
        int best_score = 0x7fffffff;

        for (i = 0; i < count; i++) {
            int dlon = tap_lon - pins[i].lon_deg10;
            int dlat = tap_lat - pins[i].lat_deg10;
            int score;

            if (dlon < 0) { dlon = -dlon; }
            if (dlon > 1800) { dlon = 3600 - dlon; }
            if (dlat < 0) { dlat = -dlat; }
            score = dlon * 4 + dlat;
            if (score < best_score) {
                best_score = score;
                best_idx = i;
            }
        }
        return best_idx;
    }
}

tiku_worldmap_result_t
tiku_worldmap_event(tiku_worldmap_t *wm, const tiku_worldmap_bitmap_t *bm,
                    const tiku_input_event_t *ev, tiku_rect_t map,
                    const tiku_worldmap_pin_t *pins, int count)
{
    tiku_worldmap_result_t res = { 0, 0, -1 };

    if (wm == NULL || ev == NULL || pins == NULL || count <= 0) {
        return res;
    }
    if (ev->type == TIKU_EVENT_DEACTIVATED) {
        if (wm->dragging) {
            wm->dragging = 0;
        }
        return res;
    }
    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1 &&
        tiku_rect_contains(map, ev->x, ev->y)) {
        int picked = tiku_worldmap_pick(wm, bm, map, pins, count, ev->x, ev->y);
        wm->dragging = 1;
        res.handled = 1;
        if (picked >= 0 && picked != wm->selected) {
            wm->selected = picked;
            res.changed = 1;
        }
        return res;
    }
    if (wm->dragging && ev->type == TIKU_EVENT_POINTER_MOVE) {
        int picked = tiku_worldmap_pick(wm, bm, map, pins, count, ev->x, ev->y);
        res.handled = 1;
        if (picked >= 0 && picked != wm->selected) {
            wm->selected = picked;
            res.changed = 1;
        }
        return res;
    }
    if (wm->dragging && ev->type == TIKU_EVENT_POINTER_UP && ev->button == 1) {
        int picked = tiku_worldmap_pick(wm, bm, map, pins, count, ev->x, ev->y);
        wm->dragging = 0;
        res.handled = 1;
        if (picked >= 0) {
            if (picked != wm->selected) {
                wm->selected = picked;
                res.changed = 1;
            }
            if (wm->dbltap_us > 0 && picked == wm->last_tap_idx &&
                ev->time_us > wm->last_tap_us &&
                ev->time_us - wm->last_tap_us <= wm->dbltap_us) {
                wm->last_tap_idx = -1;
                wm->last_tap_us = 0;
                res.activated = picked;
            } else {
                wm->last_tap_idx = picked;
                wm->last_tap_us = ev->time_us;
            }
        }
        return res;
    }
    return res;
}
