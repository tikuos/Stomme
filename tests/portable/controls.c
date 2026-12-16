/*
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * controls.c - zero-heap portable tests for promoted interface primitives,
 * dark-theme contrast, scrollview, scrollable choice and masked fields.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "tiku_choice.h"
#include "tiku_choice_paint.h"
#include "tiku_dialog.h"
#include "tiku_field.h"
#include "tiku_field_event.h"
#include "tiku_font.h"
#include "tiku_geom.h"
#include "tiku_gfx.h"
#include "tiku_scrollview.h"
#include "tiku_scrollview_paint.h"
#include "tiku_split.h"
#include "tiku_split_paint.h"
#include "tiku_tabs_paint.h"
#include "tiku_ui.h"
#include "tiku_worldmap.h"
#include "tiku_worldmap_paint.h"

static tiku_rgb_t fb[400 * 300];

static void
init_surface(tiku_surface_t *s)
{
    memset(s, 0, sizeof *s);
    memset(fb, 0, sizeof fb);
    s->px = fb;
    s->w = 400;
    s->h = 300;
    s->scale = 1;
    tiku_clip_reset(s);
}

static void
draw_sv_row(tiku_surface_t *s, tiku_rect_t r, int index, int selected, void *ctx)
{
    char label[24];
    (void)ctx;
    label[0] = 'R';
    label[1] = (char)('0' + (index / 10) % 10);
    label[2] = (char)('0' + (index % 10));
    label[3] = '\0';
    tiku_text(s, tiku_font_plain(), r.x + 6,
              r.y + (r.h - tiku_font_plain()->height) / 2 + tiku_font_plain()->ascent,
              label, selected ? TIKU_C_SELTEXT : TIKU_C_TEXT);
}

static void
test_geom_and_color(void)
{
    tiku_rect_t a = { 10, 20, 40, 30 };
    tiku_rect_t b = { 30, 35, 50, 40 };
    tiku_rect_t empty = { 0, 0, 0, 10 };
    tiku_rect_t inter = tiku_rect_intersect(a, b);

    assert(tiku_rect_empty(empty));
    assert(!tiku_rect_empty(a));
    assert(tiku_rect_contains(a, 10, 20));
    assert(tiku_rect_contains(a, 49, 49));
    assert(!tiku_rect_contains(a, 50, 20));
    assert(!tiku_rect_contains(empty, 0, 0));
    assert(inter.x == 30 && inter.y == 35 && inter.w == 20 && inter.h == 15);
    assert(tiku_rect_overlaps(a, b));
    assert(!tiku_rect_overlaps(a, (tiku_rect_t){ 60, 20, 10, 10 }));

    assert(tiku_rgb_mix(0x000000u, 0xffffffu, 0u) == 0x000000u);
    assert(tiku_rgb_mix(0x000000u, 0xffffffu, 255u) == 0xffffffu);
    assert(tiku_rgb_mix(TIKU_RGB(0, 100, 200), TIKU_RGB(100, 200, 100), 128u) ==
           TIKU_RGB(50, 150, 150));

    tiku_theme_set(NULL);
    assert(!tiku_theme_is_dark());
    assert(tiku_theme_color(TIKU_RGB(200, 40, 20)) == TIKU_RGB(200, 40, 20));
    tiku_theme_set(tiku_theme_dark());
    assert(tiku_theme_is_dark());
    tiku_theme_set(tiku_theme_mono());
    assert(!tiku_theme_is_dark());
    assert(tiku_theme_color(TIKU_RGB(200, 40, 20)) == tiku_grey(TIKU_RGB(200, 40, 20)));
    tiku_theme_set(NULL);
    assert(tiku_font_small() != NULL);
}

static void
test_primitives_and_dark_ui(void)
{
    tiku_surface_t s;
    tiku_rect_t art = { 0, 0, 0, 0 };
    const char *segs[3] = { "Auto", "Net", "Manual" };
    tiku_dialog_t dlg;
    int dark_bright = 0;

    init_surface(&s);
    tiku_fill_circle(&s, 50, 50, 10, TIKU_RGB(255, 0, 0));
    assert(tiku_peek(&s, 50, 50) == TIKU_RGB(255, 0, 0));
    assert(tiku_peek(&s, 60, 50) == TIKU_RGB(255, 0, 0));
    assert(tiku_peek(&s, 61, 50) == 0u);

    tiku_line(&s, 10, 10, 40, 25, 2, TIKU_RGB(0, 255, 0));
    assert(tiku_peek(&s, 10, 10) == TIKU_RGB(0, 255, 0));
    assert(tiku_peek(&s, 40, 25) == TIKU_RGB(0, 255, 0));

    /* Quarter-turn ring arc (0..250 permille -> top-right quadrant only). */
    init_surface(&s);
    tiku_ring_arc(&s, 100, 100, 20, 12, 250, TIKU_RGB(0, 128, 255));
    assert(tiku_peek(&s, 110, 88) == TIKU_RGB(0, 128, 255)); /* Q0 */
    assert(tiku_peek(&s, 110, 112) == 0u);                   /* Q1 */
    assert(tiku_peek(&s, 90, 88) == 0u);                     /* Q3 */
    assert(tiku_peek(&s, 100, 100) == 0u);                   /* hollow centre */

    /* Dark theme disabled button text must be brighter than panel face. */
    tiku_theme_set(tiku_theme_dark());
    init_surface(&s);
    tiku_ui_panel(&s, (tiku_rect_t){ 0, 0, 400, 300 });
    tiku_ui_button(&s, (tiku_rect_t){ 20, 20, 120, 32 }, "Disabled",
                   TIKU_S_DISABLED);
    for (int y = 24; y < 48; y++) {
        for (int x = 30; x < 130; x++) {
            tiku_rgb_t px = tiku_peek(&s, x, y);
            if ((px & 0xFFu) > (TIKU_C_PANEL & 0xFFu) + 30u) {
                dark_bright++;
            }
        }
    }
    assert(dark_bright > 10);

    /* Composite controls render cleanly across dark and light themes. */
    tiku_ui_card(&s, (tiku_rect_t){ 10, 60, 180, 50 }, 5, TIKU_C_DOC);
    assert(tiku_ui_chip_w(NULL, "UTC+8", 5) > 20);
    tiku_ui_chip(&s, (tiku_rect_t){ 20, 70, 64, 20 }, "UTC+8",
                 TIKU_C_DOC, TIKU_C_SELECT, TIKU_C_TEXT);
    tiku_ui_bar(&s, (tiku_rect_t){ 20, 96, 150, 8 }, 0.6f,
                TIKU_C_PANEL, TIKU_C_SELECT);
    tiku_ui_segmented(&s, (tiku_rect_t){ 10, 120, 240, 28 }, segs, 3,
                      1, -1, TIKU_S_NORMAL);
    assert(tiku_ui_segmented_hit((tiku_rect_t){ 10, 120, 240, 28 }, 3, 20, 130) == 0);
    assert(tiku_ui_segmented_hit((tiku_rect_t){ 10, 120, 240, 28 }, 3, 130, 130) == 1);
    assert(tiku_ui_segmented_hit((tiku_rect_t){ 10, 120, 240, 28 }, 3, 230, 130) == 2);
    assert(tiku_ui_segmented_hit((tiku_rect_t){ 10, 120, 240, 28 }, 3, 0, 130) == -1);
    tiku_ui_tile(&s, (tiku_rect_t){ 260, 60, 90, 70 }, "Small",
                 TIKU_S_ON | TIKU_S_FOCUS, &art);
    assert(art.w > 0 && art.h > 0);
    tiku_ui_step_button(&s, (tiku_rect_t){ 260, 140, 32, 32 }, 2, TIKU_S_NORMAL);
    tiku_ui_button(&s, (tiku_rect_t){ 300, 140, 80, 32 }, "Latched", TIKU_S_ON);

    /* Raised vs pressed buttons invert their 2-pixel BeOS 3D bevels. */
    {
        tiku_rect_t b = { 20, 220, 84, 26 };
        unsigned top_l, mid_l, bot_l;

        tiku_theme_set(NULL);
        tiku_ui_panel(&s, (tiku_rect_t){ 0, 210, 220, 50 });
        tiku_ui_button(&s, b, "Apply", TIKU_S_NORMAL);
        top_l = tiku_peek(&s, b.x + 10, b.y + 1) & 0xFFu;
        mid_l = tiku_peek(&s, b.x + 10, b.y + b.h / 2) & 0xFFu;
        bot_l = tiku_peek(&s, b.x + 10, b.y + b.h - 2) & 0xFFu;
        assert(top_l >= mid_l + 20u);
        assert(mid_l >= bot_l + 40u);
        assert((tiku_peek(&s, b.x + 10, b.y + 2) & 0xFFu) > mid_l);
        assert((tiku_peek(&s, b.x + 10, b.y + b.h - 3) & 0xFFu) < mid_l);
        assert((tiku_peek(&s, b.x + 10, b.y + b.h - 1) & 0xFFu) <
               (tiku_peek(&s, b.x + 10, b.y) & 0xFFu));

        tiku_ui_button(&s, b, "Apply", TIKU_S_PRESSED);
        top_l = tiku_peek(&s, b.x + 10, b.y + 1) & 0xFFu;
        mid_l = tiku_peek(&s, b.x + 10, b.y + b.h / 2) & 0xFFu;
        bot_l = tiku_peek(&s, b.x + 10, b.y + b.h - 2) & 0xFFu;
        assert(top_l + 40u <= mid_l);
        assert(bot_l > mid_l);
        tiku_theme_set(tiku_theme_dark());
    }

    tiku_dialog_init(&dlg);
    tiku_dialog_begin(&dlg, 1, -1);
    tiku_dialog_add(&dlg, 1, (tiku_rect_t){ 10, 180, 80, 28 },
                    TIKU_DIALOG_BUTTON, 1);
    tiku_dialog_end(&dlg);
    assert((tiku_ui_dialog_flags(&dlg, 1, 1) & TIKU_S_DEFAULT) != 0u);
    tiku_ui_dialog_button(&s, &dlg, 1, (tiku_rect_t){ 10, 180, 80, 28 }, "OK", 1);
    tiku_theme_set(NULL);
}

static void
test_scrollview(void)
{
    tiku_scrollview_t sv;
    tiku_rect_t well = { 10, 10, 220, 124 };
    tiku_rect_t rows, bar;
    tiku_input_event_t ev;
    tiku_scrollview_result_t r;
    tiku_surface_t s;

    tiku_scrollview_init(&sv, 24, 1);
    tiku_scrollview_set_count(&sv, 2, well);
    tiku_scrollview_layout(&sv, well, &rows, &bar);
    assert(bar.w == 0); /* fits without scrollbar */

    tiku_scrollview_set_count(&sv, 20, well);
    tiku_scrollview_layout(&sv, well, &rows, &bar);
    assert(bar.w == TIKU_SCROLLVIEW_DEFAULT_BAR_W);

    /* Scrollbar bottom arrow steps down cleanly. */
    memset(&ev, 0, sizeof ev);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = bar.x + 5;
    ev.y = bar.y + bar.h - 5;
    r = tiku_scrollview_event(&sv, &ev, well, 1);
    assert(r.handled && r.changed && sv.list.top == 1);
    ev.type = TIKU_EVENT_POINTER_UP;
    (void)tiku_scrollview_event(&sv, &ev, well, 1);

    /* Touch pan beyond slop scrolls without changing selection or activating. */
    tiku_scrollview_select(&sv, 0, well);
    sv.list.top = 1;
    tiku_scroll_to(&sv.scroll, 1);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.x = rows.x + 20;
    ev.y = rows.y + 60;
    ev.time_us = 1000000LL;
    (void)tiku_scrollview_event(&sv, &ev, well, 1);
    assert(tiku_scrollview_chosen(&sv) == 0);
    ev.type = TIKU_EVENT_POINTER_MOVE;
    ev.y = rows.y + 10; /* drag up by 50 px -> scroll down 2 rows */
    r = tiku_scrollview_event(&sv, &ev, well, 1);
    assert(r.handled && sv.list.top > 1 && sv.drag_press_row == -1);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.time_us = 1050000LL;
    r = tiku_scrollview_event(&sv, &ev, well, 1);
    assert(r.activated == -1 && tiku_scrollview_chosen(&sv) == 0);

    /* Clean double-tap on row activates it. */
    tiku_scrollview_select(&sv, 0, well);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.x = rows.x + 20;
    ev.y = rows.y + 30; /* row 1 */
    ev.time_us = 2000000LL;
    (void)tiku_scrollview_event(&sv, &ev, well, 1);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.time_us = 2020000LL;
    r = tiku_scrollview_event(&sv, &ev, well, 1);
    assert(r.activated == -1 && tiku_scrollview_chosen(&sv) == 1);

    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.time_us = 2150000LL;
    (void)tiku_scrollview_event(&sv, &ev, well, 1);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.time_us = 2170000LL;
    r = tiku_scrollview_event(&sv, &ev, well, 1);
    assert(r.activated == 1);

    init_surface(&s);
    tiku_scrollview_draw(&sv, &s, well, 1, draw_sv_row, NULL, "None");
    tiku_scrollview_set_count(&sv, 0, well);
    tiku_scrollview_draw(&sv, &s, well, 0, draw_sv_row, NULL, "Empty");
}

static void
test_scrollable_choice(void)
{
    tiku_choice_t c;
    tiku_rect_t anchor = { 20, 240, 260, 32 };
    tiku_rect_t screen = { 0, 0, 400, 300 };
    tiku_rect_t popup, rows, bar;
    tiku_input_event_t ev;
    tiku_surface_t s;
    char label[24];

    tiku_choice_init(&c);
    tiku_choice_set_row_h(&c, 26);
    for (int i = 0; i < 20; i++) {
        label[0] = 'Z';
        label[1] = (char)('0' + (i / 10));
        label[2] = (char)('0' + (i % 10));
        label[3] = '\0';
        assert(tiku_choice_add(&c, label, 1) == i);
        assert(tiku_choice_set_detail(&c, i, "12:00 UTC") == 0);
    }
    tiku_choice_set_marked(&c, 0);

    /* Open popup via pointer down on anchor. */
    memset(&ev, 0, sizeof ev);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = anchor.x + 20;
    ev.y = anchor.y + 10;
    assert(tiku_choice_event(&c, &ev, anchor, screen, 1) == TIKU_CHOICE_HANDLED);
    assert(c.open);

    popup = tiku_choice_popup(&c, anchor, screen);
    tiku_choice_popup_layout(&c, popup, &rows, &bar);
    assert(bar.w > 0); /* overflowing popup has scrollbar */

    /* Wheel scrolls popup top. */
    ev.type = TIKU_EVENT_WHEEL;
    ev.x = popup.x + 20;
    ev.y = popup.y + 20;
    ev.dy = 3;
    assert(tiku_choice_event(&c, &ev, anchor, screen, 1) == TIKU_CHOICE_HANDLED);
    assert(c.top == 3);

    init_surface(&s);
    tiku_choice_draw_rich(&c, &s, anchor, TIKU_S_FOCUS);
    tiku_choice_draw_rich_popup(&c, &s, anchor, screen);

    /* Tap first visible row (index 3) selects and closes. */
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = rows.x + 20;
    ev.y = rows.y + 5;
    (void)tiku_choice_event(&c, &ev, anchor, screen, 1);
    ev.type = TIKU_EVENT_POINTER_UP;
    assert(tiku_choice_event(&c, &ev, anchor, screen, 1) == TIKU_CHOICE_CHANGED);
    assert(!c.open && c.selected == 3);
}

static void
test_masked_field(void)
{
    tiku_field_t f_narrow, f_wide;
    tiku_field_input_t in_narrow, in_wide;
    tiku_rect_t rect = { 10, 10, 200, 26 };
    tiku_input_event_t ev;
    tiku_surface_t s;

    tiku_field_start(&f_narrow, "iiiiiiii");
    tiku_field_start(&f_wide, "WWWWWWWW");
    tiku_field_set_masked(&f_narrow, 1);
    tiku_field_set_masked(&f_wide, 1);
    tiku_field_input_init(&in_narrow);
    tiku_field_input_init(&in_wide);

    /* Masked fields refuse copy and cut. */
    assert(tiku_field_key(&f_narrow, TIKU_FIELD_COPY, 0, 0) == TIKU_FIELD_REJECTED);
    assert(tiku_field_key(&f_narrow, TIKU_FIELD_CUT, 0, 0) == TIKU_FIELD_REJECTED);

    /* Clicking same x in masked narrow vs wide text lands on same caret! */
    memset(&ev, 0, sizeof ev);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = rect.x + 3 + 22;
    ev.y = rect.y + 10;
    (void)tiku_field_event(&f_narrow, &in_narrow, &ev, rect, 1);
    (void)tiku_field_event(&f_wide, &in_wide, &ev, rect, 1);
    assert(f_narrow.caret == f_wide.caret && f_narrow.caret > 0 && f_narrow.caret < 8);

    init_surface(&s);
    tiku_ui_textfield_field(&s, rect, &f_narrow, &in_narrow, TIKU_S_FOCUS);

    /* Wipe scrubs text and undo buffers. */
    tiku_field_wipe(&f_narrow);
    tiku_field_input_wipe(&in_narrow);
    assert(f_narrow.len == 0 && f_narrow.text[0] == '\0' && !f_narrow.active);
}

static void
test_split_tabs_worldmap_sparkline(void)
{
    tiku_split_t vsp, hsp;
    tiku_rect_t bounds = { 10, 10, 380, 260 };
    tiku_rect_t a, bar, hit, b;
    tiku_input_event_t ev;
    tiku_split_result_t sr;
    tiku_worldmap_t wm;
    tiku_worldmap_pin_t pins[3] = {
        { 407, -740, "New York  07:00 EST", "UTC-5" },
        { 515,   -1, "London  12:00 UTC",   "UTC+0" },
        {  13, 1038, "Singapore  20:00 SGT", "UTC+8" }
    };
    tiku_worldmap_result_t wr;
    tiku_rect_t mframe = { 10, 10, 360, 180 };
    tiku_rect_t mmap = { 11, 11, 358, 178 };
    int spark[6] = { 10, 25, 18, 40, 35, 50 };
    int px = 0, py = 0;
    tiku_surface_t s;

    /* Vertical split layout + pointer drag clamping. */
    tiku_split_init(&vsp, 1, 400, 100, 120, 12, 3);
    tiku_split_layout(&vsp, bounds, &a, &bar, &hit, &b);
    assert(a.w + bar.w + b.w == bounds.w);
    assert(hit.w == bar.w + 6);
    memset(&ev, 0, sizeof ev);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = bar.x + 2;
    ev.y = bar.y + 40;
    sr = tiku_split_event(&vsp, &ev, bounds);
    assert(sr.handled && vsp.dragging);
    ev.type = TIKU_EVENT_POINTER_MOVE;
    ev.x = bounds.x + 220;
    sr = tiku_split_event(&vsp, &ev, bounds);
    assert(sr.handled && sr.changed && vsp.ratio_pm > 400);
    ev.type = TIKU_EVENT_POINTER_UP;
    sr = tiku_split_event(&vsp, &ev, bounds);
    assert(sr.handled && !vsp.dragging);

    tiku_split_init(&hsp, 0, 500, 60, 60, 10, 2);
    tiku_split_layout(&hsp, b, &a, &bar, &hit, &b);
    assert(a.h + bar.h + b.h == bounds.h);

    init_surface(&s);
    tiku_split_draw(&vsp, &s, (tiku_rect_t){ 160, 10, 12, 200 });
    tiku_split_draw(&hsp, &s, (tiku_rect_t){ 180, 100, 180, 10 });

    /* Folder tab pane + tabs in light and dark themes. */
    tiku_ui_tab_pane(&s, (tiku_rect_t){ 10, 40, 300, 180 });
    tiku_ui_tab_folder(&s, (tiku_rect_t){ 10, 15, 80, 26 }, "Wi-Fi", 1, 1);
    tiku_ui_tab_folder(&s, (tiku_rect_t){ 90, 15, 80, 26 }, "IP", 0, 0);
    tiku_theme_set(tiku_theme_dark());
    tiku_ui_tab_pane(&s, (tiku_rect_t){ 10, 40, 300, 180 });
    tiku_ui_tab_folder(&s, (tiku_rect_t){ 10, 15, 80, 26 }, "Wi-Fi", 1, 0);
    tiku_theme_set(NULL);

    /* World map pin projection, tap, double-tap and solstice/equinox paint. */
    tiku_worldmap_init(&wm);
    wm.selected = 1;
    wm.committed = 1;
    tiku_worldmap_geo_to_xy(&tiku_worldmap_earth, mmap,
                            pins[2].lat_deg10, pins[2].lon_deg10, &px, &py);
    memset(&ev, 0, sizeof ev);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.button = 1;
    ev.x = px;
    ev.y = py;
    ev.time_us = 1000000LL;
    wr = tiku_worldmap_event(&wm, &tiku_worldmap_earth, &ev, mmap, pins, 3);
    assert(wr.handled && wr.changed && wm.selected == 2);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.time_us = 1020000LL;
    wr = tiku_worldmap_event(&wm, &tiku_worldmap_earth, &ev, mmap, pins, 3);
    assert(wr.handled && wr.activated == -1);
    ev.type = TIKU_EVENT_POINTER_DOWN;
    ev.time_us = 1150000LL;
    (void)tiku_worldmap_event(&wm, &tiku_worldmap_earth, &ev, mmap, pins, 3);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.time_us = 1170000LL;
    wr = tiku_worldmap_event(&wm, &tiku_worldmap_earth, &ev, mmap, pins, 3);
    assert(wr.handled && wr.activated == 2);

    /* Render at winter solstice, exact vernal equinox, and dark theme. */
    init_surface(&s);
    tiku_worldmap_set_solar(&wm, 349, 750);
    tiku_worldmap_draw(&wm, NULL, &s, mframe, pins, 3);
    tiku_worldmap_set_solar(&wm, 80, 720); /* equinox (decl ~ 0) */
    tiku_worldmap_draw(&wm, NULL, &s, mframe, pins, 3);
    tiku_theme_set(tiku_theme_dark());
    tiku_worldmap_draw(&wm, NULL, &s, mframe, pins, 3);
    tiku_theme_set(NULL);

    /* Area sparkline renders cleanly with zero heap. */
    init_surface(&s);
    tiku_ui_sparkline(&s, (tiku_rect_t){ 20, 200, 140, 48 }, spark, 6,
                      TIKU_C_DOC, TIKU_C_SELECT, 48u, TIKU_C_PANEL);
}

int
main(void)
{
    test_geom_and_color();
    test_primitives_and_dark_ui();
    test_scrollview();
    test_scrollable_choice();
    test_masked_field();
    test_split_tabs_worldmap_sparkline();
    printf("Portable controls: primitives, dark theme, scrollview, choice, masked field, split, tabs, worldmap and sparkline passed\n");
    return 0;
}
