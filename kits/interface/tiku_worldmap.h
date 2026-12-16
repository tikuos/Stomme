/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_worldmap.h - interactive equirectangular world map controller:
 * pin projection, tap/drag picking and double-tap activation.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_WORLDMAP_H_
#define TIKU_WORLDMAP_H_

#include <stdint.h>

#include "tiku_event.h"
#include "tiku_geom.h"
#include "tiku_input.h"

#define TIKU_WORLDMAP_DEFAULT_HIT_R      18
#define TIKU_WORLDMAP_DEFAULT_DBLTAP_US  500000LL

/** @brief 1-bit MSB-first equirectangular land mask descriptor. */
typedef struct {
    const uint8_t *bits;
    int            w;
    int            h;
    int            row_bytes;
    int            lat_max_deg10;  /* northern edge in 0.1 deg (e.g. +800) */
    int            lat_min_deg10;  /* southern edge in 0.1 deg (e.g. -600) */
} tiku_worldmap_bitmap_t;

/** @brief One selectable pin rendered on the world map. */
typedef struct {
    int         lat_deg10;  /* latitude in 0.1 deg (-900..+900) */
    int         lon_deg10;  /* longitude in 0.1 deg (-1800..+1800) */
    const char *callout;    /* floating callout badge text, or NULL */
    const char *band_tag;   /* bottom longitude-band chip text, or NULL */
} tiku_worldmap_pin_t;

/** @brief Interactive world map selection, drag and solar-shading state. */
typedef struct {
    int     selected;       /* selected pin index, or -1 */
    int     committed;      /* applied/active pin index, or -1 */
    int     dragging;       /* nonzero while pointer scrubs the map */
    int     hit_r;          /* direct pin hit radius in pixels */
    int     show_band;      /* highlight selected longitude band */
    int     show_callout;   /* paint floating callout beside selected pin */
    int     solar_yday;     /* 0..365 UTC day of year, or <0 to hide shading */
    int     solar_utc_min;  /* 0..1439 UTC minutes since midnight */
    int     last_tap_idx;
    int64_t last_tap_us;
    int64_t dbltap_us;
} tiku_worldmap_t;

/** @brief Outcome of feeding one input event to tiku_worldmap_event(). */
typedef struct {
    int handled;    /* nonzero when the map consumed the event */
    int changed;    /* nonzero when selected pin changed */
    int activated;  /* pin index on double-tap, else -1 */
} tiku_worldmap_result_t;

/** @brief Initialize @p wm with default hit radius, band and callout on. */
void tiku_worldmap_init(tiku_worldmap_t *wm);

/** @brief Configure UTC day-of-year (0..365) and minutes (0..1439) for solar
 *         day/night shading; pass @p yday < 0 to disable shading. */
void tiku_worldmap_set_solar(tiku_worldmap_t *wm, int yday, int utc_min);

/** @brief Project (@p lat_deg10, @p lon_deg10) onto pixel coordinates in @p map. */
void tiku_worldmap_geo_to_xy(const tiku_worldmap_bitmap_t *bm, tiku_rect_t map,
                             int lat_deg10, int lon_deg10,
                             int *out_x, int *out_y);

/** @brief Pick the closest pin to (@p x, @p y) inside @p map, or -1 if empty. */
int tiku_worldmap_pick(const tiku_worldmap_t *wm,
                       const tiku_worldmap_bitmap_t *bm, tiku_rect_t map,
                       const tiku_worldmap_pin_t *pins, int count,
                       int x, int y);

/** @brief Route pointer tap, drag-scrub and double-tap events through @p wm. */
tiku_worldmap_result_t tiku_worldmap_event(tiku_worldmap_t *wm,
                                           const tiku_worldmap_bitmap_t *bm,
                                           const tiku_input_event_t *ev,
                                           tiku_rect_t map,
                                           const tiku_worldmap_pin_t *pins,
                                           int count);

#endif /* TIKU_WORLDMAP_H_ */
