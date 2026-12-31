/*
 * TikuOS Interface Kit.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * test_symbol_button.c - a button with a symbol is the plain button with the
 * symbol's pixels in the middle, in its label's ink, within the clip.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_gfx.h"
#include "tiku_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(t) do{if(!(t)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#t);exit(1);}}while(0)
#define W 50
#define H 40

static const tiku_rect_t at = { 7, 5, 36, 26 };

/* '#' is a pixel with at least half of the ink. */
static const char *const art[3][16] = {
    {
        "................",
        "..........#.....",
        ".......#####....",
        ".....#######....",
        "....##...####...",
        "...##....#......",
        "..##............",
        "..##............",
        "..##.........#..",
        "..##........##..",
        "..##........##..",
        "...##......##...",
        "....##....##....",
        ".....######.....",
        ".......##.......",
        "................"
    },
    {
        "................",
        ".........######.",
        "............###.",
        "...........####.",
        "..........###.#.",
        ".........###..#.",
        "........###...#.",
        "........##......",
        "......##........",
        ".#...###........",
        ".#..###.........",
        ".#.###..........",
        ".####...........",
        ".###............",
        ".######.........",
        "................"
    },
    {
        "................",
        ".........#...##.",
        ".........#..###.",
        ".........#.###..",
        ".........####...",
        ".........###....",
        ".........######.",
        "................",
        "................",
        ".######.........",
        "....###.........",
        "...####.........",
        "..###.#.........",
        ".###..#.........",
        ".##...#.........",
        "................"
    }
};

/** @brief A new surface at @p scale, on which @p symbol, or the plain button
 *         for a negative one, is drawn within @p clip. */
static tiku_surface_t *drawn(int symbol, unsigned state, int scale, tiku_rect_t clip)
{
    tiku_surface_t *s = tiku_surface_new(W, H, TIKU_RGB(90, 20, 160));

    CHECK(s != NULL && tiku_surface_rescale(s, scale, TIKU_RGB(90, 20, 160)) == 0);
    tiku_clip_set(s, clip);
    if (symbol < 0) tiku_ui_button(s, at, "", state);
    else tiku_ui_symbol_button(s, at, (tiku_symbol_t)symbol, state);
    return s;
}

/** @brief The distance between two colours, over the three parts. */
static int apart(tiku_rgb_t a, tiku_rgb_t b)
{
    int sum = 0;

    for (int shift = 0; shift < 24; shift += 8)
        sum += abs((int)(a >> shift & 255u) - (int)(b >> shift & 255u));
    return sum;
}

int main(void)
{
    static const unsigned states[] = { 0u, TIKU_S_PRESSED, TIKU_S_DISABLED };
    const tiku_rect_t all = { 0, 0, W, H }, half = { 0, 0, 25, 18 };

    for (int theme = 0; theme < 2; theme++) {
        tiku_theme_set(theme ? tiku_theme_dark() : NULL);
        for (int k = 0; k < 3 * 3 * 2; k++) {
            int symbol = k % 3, scale = 1 + k / 9;
            unsigned state = states[k / 3 % 3];
            tiku_surface_t *plain = drawn(-1, state, scale, all);
            tiku_surface_t *s = drawn(symbol, state, scale, all);
            tiku_surface_t *cut = drawn(symbol, state, scale, half);
            tiku_surface_t *bare = drawn(-1, state, scale, half);
            int wrong = 0, outside = 0, ink = 0;

            for (int y = 0; y < H * scale; y++) {
                for (int x = 0; x < W * scale; x++) {
                    long i = (long)y * W * scale + x;
                    int u = x / scale - at.x - 10, v = y / scale - at.y - 5;
                    int most = apart(plain->px[i], TIKU_C_TEXT);
                    int far = apart(plain->px[i], s->px[i]);

                    if (u < 0 || v < 0 || u >= 16 || v >= 16) {
                        outside += far != 0;
                    } else if (state != TIKU_S_DISABLED) {
                        /* The ink comes in sixteenths. */
                        wrong += (far * 32 >= most * 15) != (art[symbol][v][u] == '#');
                    }
                    ink += far != 0;
                    outside += cut->px[i] != (x < 25 * scale && y < 18 * scale
                                                  ? s->px[i] : bare->px[i]);
                }
            }
            CHECK(wrong == 0);
            CHECK(outside == 0);
            CHECK(ink > 40 * scale * scale);
            tiku_surface_free(plain);
            tiku_surface_free(s);
            tiku_surface_free(cut);
            tiku_surface_free(bare);
        }
    }

    /* Ink of a button that cannot be pressed is lighter than the label's. */
    tiku_theme_set(NULL);
    {
        tiku_surface_t *on = drawn(TIKU_SYMBOL_REFRESH, 0u, 1, all);
        tiku_surface_t *off = drawn(TIKU_SYMBOL_REFRESH, TIKU_S_DISABLED, 1, all);
        int darkest[2] = { 765, 765 };

        for (int v = 0; v < 16; v++) {
            for (int u = 0; u < 16; u++) {
                long i = (long)(at.y + 5 + v) * W + at.x + 10 + u;
                int a = apart(on->px[i], 0u), b = apart(off->px[i], 0u);

                if (a < darkest[0]) darkest[0] = a;
                if (b < darkest[1]) darkest[1] = b;
            }
        }
        CHECK(darkest[1] > darkest[0] + 200);
        tiku_surface_free(on);
        tiku_surface_free(off);
    }
    /* A button across an edge reads no pixel outside the surface. */
    {
        tiku_surface_t *s = drawn(-1, 0u, 1, all);

        tiku_ui_symbol_button(s, (tiku_rect_t){ -18, -13, 36, 26 }, TIKU_SYMBOL_REFRESH, 0u);
        tiku_ui_symbol_button(s, (tiku_rect_t){ W - 18, H - 13, 36, 26 }, TIKU_SYMBOL_REFRESH, 0u);
        CHECK(s->clip.w == W && s->clip.h == H);
        tiku_surface_free(s);
    }
    tiku_ui_symbol_button(NULL, at, TIKU_SYMBOL_EXPAND, 0u);
    puts("Symbol button: the symbols, their ink and the clip passed");
    return 0;
}
