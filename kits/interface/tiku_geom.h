/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_geom.h - a rectangle and a colour, and nothing that draws.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_GEOM_H_
#define TIKU_GEOM_H_

#include <stdint.h>

/** @brief A colour packed 0x00RRGGBB; the top byte is unused. */
typedef uint32_t tiku_rgb_t;
/** @brief Pack @p r, @p g and @p b, each 0 to 255, into a tiku_rgb_t. */
#define TIKU_RGB(r, g, b) \
    (((tiku_rgb_t)(r) << 16) | ((tiku_rgb_t)(g) << 8) | \
     (tiku_rgb_t)(b))

/** @brief A rectangle: its top-left corner and its size. */
typedef struct {
    int x, y, w, h;
} tiku_rect_t;

/** @brief Nonzero when @p r has no interior pixels. */
static inline int tiku_rect_empty(tiku_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

/** @brief Nonzero when (@p x, @p y) falls inside @p r. */
static inline int tiku_rect_contains(tiku_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 &&
           x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/** @brief Overlap of @p a and @p b, or an empty rectangle when disjoint. */
static inline tiku_rect_t tiku_rect_intersect(tiku_rect_t a, tiku_rect_t b)
{
    int x0, y0, x1, y1;

    if (tiku_rect_empty(a) || tiku_rect_empty(b)) {
        return (tiku_rect_t){ 0, 0, 0, 0 };
    }
    x0 = a.x > b.x ? a.x : b.x;
    y0 = a.y > b.y ? a.y : b.y;
    x1 = (a.x + a.w < b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    y1 = (a.y + a.h < b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if (x1 <= x0 || y1 <= y0) {
        return (tiku_rect_t){ 0, 0, 0, 0 };
    }
    return (tiku_rect_t){ x0, y0, x1 - x0, y1 - y0 };
}

/** @brief Nonzero when @p a and @p b share at least one pixel. */
static inline int tiku_rect_overlaps(tiku_rect_t a, tiku_rect_t b)
{
    return !tiku_rect_empty(tiku_rect_intersect(a, b));
}

#endif /* TIKU_GEOM_H_ */
