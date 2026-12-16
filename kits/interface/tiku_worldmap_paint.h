/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_worldmap_paint.h - equirectangular world map renderer with fixed-point
 * solar day/night shading, longitude band highlight, city pins and callout.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_WORLDMAP_PAINT_H_
#define TIKU_WORLDMAP_PAINT_H_

#include "tiku_gfx.h"
#include "tiku_worldmap.h"

/** @brief Built-in Natural Earth 576x224 1-bit land mask (+80..-60 deg lat). */
extern const tiku_worldmap_bitmap_t tiku_worldmap_earth;

/** @brief Paint world map @p wm using land mask @p bm (or built-in Earth when
 *         NULL) inside @p frame, plotting @p count @p pins. */
void tiku_worldmap_draw(const tiku_worldmap_t *wm,
                        const tiku_worldmap_bitmap_t *bm,
                        tiku_surface_t *s, tiku_rect_t frame,
                        const tiku_worldmap_pin_t *pins, int count);

#endif /* TIKU_WORLDMAP_PAINT_H_ */
