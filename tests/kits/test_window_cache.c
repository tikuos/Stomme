/*
 * TikuOS Interface Kit.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * test_window_cache.c - window content caches when memory is short: none is
 * made without the reserve free, and all are given back when asked.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>

#define RESERVE (1u << 20)
#define TIKU_WINDOW_CACHE_RESERVE RESERVE

static int short_of_memory;         /* no block as large as the reserve */

static void *
test_malloc(size_t bytes)
{
    return short_of_memory && bytes >= RESERVE ? NULL : malloc(bytes);
}

#define malloc test_malloc
#include "../../kits/interface/tiku_window_alloc.c"
#undef malloc

#define CHECK(x) do { if (!(x)) { \
    printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static int draws;

static void
paint(tiku_window_t *w, tiku_surface_t *s, tiku_rect_t r, void *context)
{
    (void)w;
    draws++;
    tiku_fill(s, r, *(tiku_rgb_t *)context);
}

int
main(void)
{
    tiku_surface_t *s = tiku_surface_new(320, 240, 0);
    tiku_workspace_t *ws = tiku_workspace_new(s);
    tiku_rgb_t red = 0xff0000;
    tiku_window_t *w;
    tiku_rect_t r;
    size_t bytes, whole;

    CHECK(s != NULL && ws != NULL);
    w = tiku_workspace_open(ws, "Page", (tiku_rect_t){40, 40, 200, 120},
                            paint, &red, NULL);
    CHECK(w != NULL);
    r = tiku_window_content(w);
    whole = (size_t)r.w * (size_t)r.h * sizeof *s->px;
    tiku_workspace_cache_mode(ws, TIKU_CACHE_REUSE);

    /* No block of the reserve's size: the content is drawn each time. */
    short_of_memory = 1;
    tiku_workspace_draw(ws);
    tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, NULL, NULL, &bytes);
    CHECK(draws == 2 && bytes == 0);

    short_of_memory = 0;
    tiku_workspace_draw(ws);
    tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, NULL, NULL, &bytes);
    CHECK(draws == 3 && bytes == whole);

    /* Released: the window is drawn again, right, and cached again. */
    CHECK(tiku_workspace_cache_release(ws) == whole);
    tiku_workspace_cache_stats(ws, NULL, NULL, &bytes);
    CHECK(bytes == 0 && tiku_workspace_cache_release(ws) == 0);
    red = 0x00ff00;
    tiku_workspace_draw(ws);
    CHECK(draws == 4);
    CHECK((s->px[(r.y + 5) * s->w + r.x + 5] & 0xffffffu) == red);
    tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, NULL, NULL, &bytes);
    CHECK(draws == 4 && bytes == whole);
    CHECK(tiku_workspace_cache_release(NULL) == 0);

    tiku_workspace_free(ws);
    tiku_surface_free(s);
    puts("[PASS] window caches when memory is short");
    return 0;
}
