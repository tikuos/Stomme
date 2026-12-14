/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_deskbar_prefs_window.c - the Deskbar preferences window:
 * dock placement, icon size and visibility tiles.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_font.h"
#include "tiku_gfx.h"
#include "tiku_iconpaint.h"
#include "tiku_strings.h"
#include "tiku_text_layout_paint.h"
#include "tiku_trk_deskbar_prefs_window.h"
#include "tiku_ui.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PAD 12
#define GAP 6
#define COL_GAP 12
#define DOCK_COUNT 6
#define SIZE_COUNT 3
#define MENU_FONT_COUNT 4
#define TOGGLE_COUNT 3

enum {
    DOCK_TILE = 1,
    SIZE_TILE = DOCK_TILE + DOCK_COUNT,
    MENU_ICON_TILE = SIZE_TILE + SIZE_COUNT,
    MENU_FONT_TILE = MENU_ICON_TILE + SIZE_COUNT,
    TOGGLE_TILE = MENU_FONT_TILE + MENU_FONT_COUNT,
    DEFAULTS = TOGGLE_TILE + TOGGLE_COUNT,
    REVERT
};

static const tiku_trk_db_dock_t dock_order[DOCK_COUNT] = {
    TIKU_TRK_DB_LEFT_EXPANDED,
    TIKU_TRK_DB_LEFT_MINI,
    TIKU_TRK_DB_TOP,
    TIKU_TRK_DB_BOTTOM,
    TIKU_TRK_DB_RIGHT_MINI,
    TIKU_TRK_DB_RIGHT_EXPANDED
};

static const int icon_sizes[SIZE_COUNT] = { 16, 24, 32 };
static const int menu_font_sizes[MENU_FONT_COUNT] = { 10, 12, 14, 16 };

static const struct {
    const char *key;
    const char *fallback;
} toggle_labels[TOGGLE_COUNT] = {
    { "prefs.deskbar.on_top", "On top" },
    { "prefs.deskbar.auto_hide", "Auto-hide" },
    { "prefs.deskbar.clock", "Clock" }
};

typedef struct {
    tiku_rect_t docks, bar_icons, menu_icons, menu_fonts, toggles;
    tiku_rect_t status, defaults, revert;
} bar_layout_t;

/** @brief Look up @p key in the string table, falling back to @p fallback. */
static const char *
label_str(const char *key, const char *fallback)
{
    const char *v = tiku_str(key);

    return (v != NULL && strcmp(v, key) != 0) ? v : fallback;
}

/** @brief Effective menu face size in px: explicit choice or active UI size. */
static int
effective_menu_font(const tiku_trk_deskbar_settings_t *v)
{
    return (v->menu_font_size >= TIKU_TRK_DB_MENU_FONT_MIN)
               ? v->menu_font_size : tiku_font_size();
}

/** @brief Lay out the dock, icon, menu font and option rows above the buttons. */
static bar_layout_t
panel_layout(tiku_rect_t content)
{
    bar_layout_t r;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int h = tiku_ui_button_h();
    int x = content.x + PAD;
    int width = content.w - 2 * PAD;
    int half_w = (width - COL_GAP) / 2;
    int right_w = width - COL_GAP - half_w;
    int y = content.y + PAD + bold + 4;

    r.docks = (tiku_rect_t){ x, y, width, 46 };
    y += r.docks.h + 10 + bold + 4;
    r.bar_icons = (tiku_rect_t){ x, y, half_w, 46 };
    r.menu_icons = (tiku_rect_t){ x + half_w + COL_GAP, y, right_w, 46 };
    y += r.bar_icons.h + 10 + bold + 4;
    r.menu_fonts = (tiku_rect_t){ x, y, width, 30 + plain + 6 };
    y += r.menu_fonts.h + 10 + bold + 4;
    r.toggles = (tiku_rect_t){ x, y, width, 34 + plain + 8 };
    r.status = (tiku_rect_t){ x, y + r.toggles.h + 2, width, plain };
    y = r.status.y + r.status.h + 2;
    r.defaults = (tiku_rect_t){
        x, y, tiku_ui_button_w(tiku_str("button.defaults"), 95), h
    };
    r.revert = (tiku_rect_t){
        x + r.defaults.w + GAP, y,
        tiku_ui_button_w(tiku_str("button.revert"), 90), h
    };
    return r;
}

/** @brief Divide a row into equal hit targets separated by gutters. */
static tiku_rect_t
cell(tiku_rect_t row, int i, int count)
{
    int stride = row.w + GAP;
    int x = stride * i / count;

    return (tiku_rect_t){
        row.x + x, row.y, stride * (i + 1) / count - x - GAP, row.h
    };
}

/** @brief Centre a rectangle of the requested dimensions inside @p box. */
static tiku_rect_t
center(tiku_rect_t box, int w, int h)
{
    return (tiku_rect_t){
        box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h
    };
}

/** @brief Whether the point lies within @p r. */
static int
inside(tiku_rect_t r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/** @brief Request a desktop repaint when a dirty flag is bound. */
static void
redraw(tiku_trk_deskbar_prefs_window_t *c)
{
    if (c->dirty != NULL) {
        *c->dirty = 1;
    }
}

/** @brief Keep the leading edge reachable when a frame exceeds the space. */
static int
fit_origin(int position, int start, int space, int size)
{
    if (position > start + space - size) {
        position = start + space - size;
    }
    return position < start ? start : position;
}

/** @brief Compute the frame that fits the current controls and work area. */
static tiku_rect_t
fitted_frame(const tiku_trk_deskbar_prefs_window_t *c,
             const tiku_rect_t *previous)
{
    tiku_rect_t area = tiku_trk_deskbar_work_area(
        c->deskbar, c->screen_w, c->screen_h);
    bar_layout_t r = panel_layout(
        (tiku_rect_t){ 0, 0, TIKU_TRK_DB_PREFS_W - TIKU_WINDOW_BORDER * 2, 0 });
    tiku_rect_t frame;

    if (area.w <= 0 || area.h <= 0) {
        area = (tiku_rect_t){ 0, 0, c->screen_w, c->screen_h };
    }
    frame.h = r.defaults.y + r.defaults.h + PAD + tiku_window_tab_h() +
              TIKU_WINDOW_BORDER;
    frame.w = area.w < TIKU_TRK_DB_PREFS_W ? area.w : TIKU_TRK_DB_PREFS_W;
    if (frame.h > area.h) {
        frame.h = area.h;
    }
    frame.x = previous != NULL ? previous->x : area.x + (area.w - frame.w) / 2;
    frame.y = previous != NULL ? previous->y : area.y + (area.h - frame.h) / 3;
    frame.x = fit_origin(frame.x, area.x, area.w, frame.w);
    frame.y = fit_origin(frame.y, area.y, area.h, frame.h);
    return frame;
}

/** @brief Refit after the work area, dock or font size changes. */
static void
refit(tiku_trk_deskbar_prefs_window_t *c)
{
    tiku_rect_t old = c->window->frame;
    tiku_rect_t frame = fitted_frame(c, &old);

    if (old.x != frame.x || old.y != frame.y ||
        old.w != frame.w || old.h != frame.h) {
        c->window->frame = frame;
        redraw(c);
    }
}

/** @brief Whether any setting controlled by this window differs from defaults. */
static int
can_default(const tiku_trk_deskbar_prefs_window_t *c)
{
    tiku_trk_deskbar_settings_t def;
    const tiku_trk_deskbar_settings_t *v = &c->model.value;

    tiku_trk_deskbar_settings_default(&def);
    return tiku_trk_deskbar_dock(c->deskbar) != TIKU_TRK_DB_RIGHT_EXPANDED ||
           v->icon_size != def.icon_size ||
           v->menu_icon_size != def.menu_icon_size ||
           v->menu_font_size != def.menu_font_size ||
           v->always_on_top != def.always_on_top ||
           v->auto_hide != def.auto_hide ||
           v->show_clock != def.show_clock;
}

/** @brief Whether any controlled setting differs from the opened snapshot. */
static int
can_revert(const tiku_trk_deskbar_prefs_window_t *c)
{
    const tiku_trk_deskbar_settings_t *v = &c->model.value;
    const tiku_trk_deskbar_settings_t *o = &c->model.opened;

    return tiku_trk_deskbar_dock(c->deskbar) != c->opened_dock ||
           v->icon_size != o->icon_size ||
           v->menu_icon_size != o->menu_icon_size ||
           v->menu_font_size != o->menu_font_size ||
           v->always_on_top != o->always_on_top ||
           v->auto_hide != o->auto_hide ||
           v->show_clock != o->show_clock;
}

/** @brief Persist the current dock location and width in the session store. */
static void
save_dock(tiku_trk_deskbar_prefs_window_t *c)
{
    int32_t record[2];

    if (c->store == NULL || c->deskbar == NULL) {
        return;
    }
    record[0] = (int32_t)tiku_trk_deskbar_dock(c->deskbar);
    record[1] = (int32_t)tiku_trk_deskbar_width(c->deskbar);
    (void)tiku_state_write(c->store, TIKU_KEY_SESSION, TIKU_ATTR_DOCK,
                           record, sizeof record);
    (void)tiku_store_flush(c->store);
}

/** @brief Normalise, apply to the bar, save, and ask for a redraw. */
static void
apply(tiku_trk_deskbar_prefs_window_t *c)
{
    if (c->submit_save != NULL) {
        (void)c->submit_save(c->save_context);
        redraw(c);
        return;
    }
    tiku_trk_deskbar_settings_normalize(&c->model.value);
    tiku_trk_deskbar_apply_settings(c->deskbar, &c->model.value);
    (void)tiku_trk_deskbar_prefs_save(&c->model, c->store);
    (void)tiku_store_flush(c->store);
    redraw(c);
}

/** @brief Place the section heading directly above its control row. */
static void
heading(tiku_surface_t *s, tiku_rect_t row, const char *label)
{
    const tiku_font_t *bold = tiku_font_bold();

    tiku_text(s, bold, row.x, row.y - 4 - bold->height + bold->ascent,
              label, TIKU_C_TEXT);
}

/** @brief Draw the selection border and pressed face of a choice tile. */
static void
tile(tiku_surface_t *s, tiku_rect_t r, int selected, int held)
{
    tiku_fill(s, r, selected ? TIKU_C_SELECT : TIKU_C_PANEL);
    tiku_frame(s, r, selected ? TIKU_C_FOCUS
                              : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    tiku_fill(s, tiku_inset(r, 3), held ? TIKU_C_PANEL : TIKU_C_DOC);
}

/** @brief Draw a mini screen showing the Deskbar at @p dock. */
static void
draw_dock_glyph(tiku_surface_t *s, tiku_rect_t box, tiku_trk_db_dock_t dock)
{
    int sw = box.w < 54 ? box.w - 10 : 46;
    tiku_rect_t screen = center(box, sw, 30);
    tiku_rect_t in = tiku_inset(screen, 1);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL);
    int top = in.y + 3;

    tiku_fill(s, screen, TIKU_C_BACKDROP);
    tiku_frame(s, screen, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ in.x, in.y, in.w, 2 }, TIKU_C_PANEL);
    tiku_hline(s, in.x, in.y + 2, in.w,
               tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));

    if (dock == TIKU_TRK_DB_TOP || dock == TIKU_TRK_DB_BOTTOM) {
        int bh = 7;
        int by = (dock == TIKU_TRK_DB_TOP) ? top : in.y + in.h - bh;
        tiku_rect_t bar = { in.x, by, in.w, bh };

        tiku_fill(s, bar, TIKU_C_PANEL);
        tiku_frame(s, bar, TIKU_C_TEXT);
        tiku_fill(s, (tiku_rect_t){ in.x + 1, by + 1, 10, bh - 2 },
                  TIKU_C_TAB);
        tiku_vline(s, in.x + 11, by + 1, bh - 2, TIKU_C_TEXT);
        tiku_fill(s, (tiku_rect_t){ in.x + 14, by + 3, 7, 2 }, row_ink);
        tiku_fill(s, (tiku_rect_t){ in.x + 24, by + 3, 7, 2 }, row_ink);
        return;
    }

    {
        int bw = 12;
        int mini = (dock == TIKU_TRK_DB_LEFT_MINI ||
                    dock == TIKU_TRK_DB_RIGHT_MINI);
        int bh = mini ? 11 : 22;
        int left = (dock == TIKU_TRK_DB_LEFT_EXPANDED ||
                    dock == TIKU_TRK_DB_LEFT_MINI);
        int bx = left ? in.x : in.x + in.w - bw;
        tiku_rect_t bar = { bx, top, bw, bh };

        tiku_fill(s, bar, TIKU_C_PANEL);
        tiku_frame(s, bar, TIKU_C_TEXT);
        tiku_fill(s, (tiku_rect_t){ bx + 1, top + 1, bw - 2, 4 }, TIKU_C_TAB);
        tiku_hline(s, bx + 1, top + 5, bw - 2, TIKU_C_TEXT);
        if (mini) {
            tiku_fill(s, (tiku_rect_t){ bx + 4, top + 7, 4, 2 }, row_ink);
        } else {
            tiku_fill(s, (tiku_rect_t){ bx + 2, top + 8, bw - 4, 2 }, row_ink);
            tiku_fill(s, (tiku_rect_t){ bx + 2, top + 12, bw - 4, 2 }, row_ink);
            tiku_fill(s, (tiku_rect_t){ bx + 2, top + 16, bw - 4, 2 }, row_ink);
        }
    }
}

/** @brief Draw the icon illustrating an overlapping Deskbar above a window. */
static void
draw_ontop_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 38, 26);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL);
    tiku_rect_t tab = { g.x, g.y + 2, 15, 5 };
    tiku_rect_t win = { g.x, g.y + 6, 30, 19 };
    tiku_rect_t bar = { g.x + 24, g.y + 1, 14, 24 };

    tiku_fill(s, tab, TIKU_C_TAB_IDLE);
    tiku_frame(s, tab, TIKU_C_TEXT);
    tiku_fill(s, win, TIKU_C_DOC);
    tiku_frame(s, win, TIKU_C_TEXT);
    tiku_hline(s, win.x + 4, win.y + 6, 14, row_ink);
    tiku_hline(s, win.x + 4, win.y + 10, 14, row_ink);
    tiku_hline(s, win.x + 4, win.y + 14, 10, row_ink);

    tiku_vline(s, bar.x - 1, bar.y + 2, bar.h - 1,
               tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_4));
    tiku_fill(s, bar, TIKU_C_PANEL);
    tiku_frame(s, bar, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ bar.x + 1, bar.y + 1, bar.w - 2, 5 },
              TIKU_C_TAB);
    tiku_hline(s, bar.x + 1, bar.y + 6, bar.w - 2, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ bar.x + 3, bar.y + 9, bar.w - 6, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ bar.x + 3, bar.y + 13, bar.w - 6, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ bar.x + 3, bar.y + 17, bar.w - 6, 2 }, row_ink);
}

/** @brief Draw the icon illustrating the Deskbar sliding to a screen edge. */
static void
draw_autohide_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t screen = center(art, 42, 26);
    tiku_rect_t in = tiku_inset(screen, 1);
    int cy = in.y + in.h / 2;

    tiku_fill(s, screen, TIKU_C_BACKDROP);
    tiku_frame(s, screen, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ in.x + in.w - 4, in.y, 4, in.h },
              TIKU_C_PANEL);
    tiku_fill(s, (tiku_rect_t){ in.x + in.w - 4, in.y, 4, 6 }, TIKU_C_TAB);
    tiku_vline(s, in.x + in.w - 5, in.y, in.h, TIKU_C_TEXT);

    /* Right-pointing arrow indicating retraction to the edge sliver. */
    tiku_fill(s, (tiku_rect_t){ in.x + 8, cy - 1, 16, 2 }, TIKU_C_SELTEXT);
    for (int k = 0; k < 5; k++) {
        tiku_vline(s, in.x + 24 + k, cy - (4 - k), 2 * (4 - k) + 1,
                   TIKU_C_SELTEXT);
    }
}

/** @brief Draw an analog clock dial inside @p art. */
static void
draw_clock_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t dial = center(art, 26, 26);
    tiku_rgb_t tick = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    int cx = dial.x + dial.w / 2;
    int cy = dial.y + dial.h / 2;

    tiku_fill_round(s, dial, 13, TIKU_CORNER_ALL, TIKU_C_PANEL);
    tiku_frame_round(s, dial, 13, TIKU_CORNER_ALL, TIKU_C_TEXT);
    tiku_fill_round(s, tiku_inset(dial, 2), 11, TIKU_CORNER_ALL, TIKU_C_DOC);

    tiku_vline(s, cx, dial.y + 4, 2, tick);
    tiku_vline(s, cx, dial.y + dial.h - 6, 2, tick);
    tiku_hline(s, dial.x + 4, cy, 2, tick);
    tiku_hline(s, dial.x + dial.w - 6, cy, 2, tick);

    tiku_fill(s, (tiku_rect_t){ cx - 1, cy - 7, 2, 8 }, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ cx, cy - 1, 6, 2 }, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ cx - 1, cy - 1, 3, 3 }, TIKU_C_TEXT);
}

/** @brief Return the boolean state of option tile @p which. */
static int
toggle_state(const tiku_trk_deskbar_settings_t *s, int which)
{
    if (which == 0) {
        return s->always_on_top;
    }
    if (which == 1) {
        return s->auto_hide;
    }
    return s->show_clock;
}

/** @brief Draw the dock tiles, icon-size tiles, option tiles and buttons. */
static void
draw(tiku_window_t *window, tiku_surface_t *s, tiku_rect_t content,
     void *context)
{
    tiku_trk_deskbar_prefs_window_t *c = context;
    const tiku_trk_deskbar_settings_t *v = &c->model.value;
    tiku_trk_db_dock_t dock = tiku_trk_deskbar_dock(c->deskbar);
    const tiku_font_t *plain = tiku_font_plain();
    char size_label[80], num[16];
    int mfont = effective_menu_font(v);
    bar_layout_t r;

    refit(c);
    content = tiku_window_content(window);
    r = panel_layout(content);
    tiku_fill(s, content, TIKU_C_PANEL);

    heading(s, r.docks, label_str("prefs.deskbar.location", "Location"));
    for (int i = 0; i < DOCK_COUNT; i++) {
        tiku_rect_t box = cell(r.docks, i, DOCK_COUNT);

        tile(s, box, dock == dock_order[i],
             tiku_press_held(&c->press, DOCK_TILE + i));
        draw_dock_glyph(s, box, dock_order[i]);
    }

    snprintf(size_label, sizeof size_label, "%s  %d px",
             label_str("prefs.deskbar.bar_icons", "Bar icons"), v->icon_size);
    heading(s, r.bar_icons, size_label);
    for (int i = 0; i < SIZE_COUNT; i++) {
        tiku_rect_t box = cell(r.bar_icons, i, SIZE_COUNT);
        int side = icon_sizes[i];
        tiku_rect_t icon = center(box, side, side);

        tile(s, box, v->icon_size == side,
             tiku_press_held(&c->press, SIZE_TILE + i));
        if (!tiku_icon_paint(s, "application", icon.x, icon.y, side)) {
            (void)tiku_icon_paint(s, "folder", icon.x, icon.y, side);
        }
    }

    snprintf(size_label, sizeof size_label, "%s  %d px",
             label_str("prefs.deskbar.menu_icons", "Menu icons"),
             v->menu_icon_size);
    heading(s, r.menu_icons, size_label);
    for (int i = 0; i < SIZE_COUNT; i++) {
        tiku_rect_t box = cell(r.menu_icons, i, SIZE_COUNT);
        int side = icon_sizes[i];
        tiku_rect_t icon = center(box, side, side);

        tile(s, box, v->menu_icon_size == side,
             tiku_press_held(&c->press, MENU_ICON_TILE + i));
        if (!tiku_icon_paint(s, "folder", icon.x, icon.y, side)) {
            (void)tiku_icon_paint(s, "application", icon.x, icon.y, side);
        }
    }

    snprintf(size_label, sizeof size_label, "%s  %d px",
             label_str("prefs.deskbar.menu_font", "Menu font"), mfont);
    heading(s, r.menu_fonts, size_label);
    for (int i = 0; i < MENU_FONT_COUNT; i++) {
        tiku_rect_t box = cell(r.menu_fonts, i, MENU_FONT_COUNT);
        tiku_rect_t in = tiku_inset(box, 3);
        tiku_rect_t art = { in.x, in.y + 2, in.w, 24 };
        tiku_rect_t text = { in.x + 2, in.y + 27, in.w - 4, plain->height + 2 };

        tile(s, box, mfont == menu_font_sizes[i],
             tiku_press_held(&c->press, MENU_FONT_TILE + i));
        (void)tiku_text_centered(s, tiku_font_at(menu_font_sizes[i]), art,
                                 "Aa", TIKU_C_TEXT);
        snprintf(num, sizeof num, "%d", menu_font_sizes[i]);
        (void)tiku_text_centered(s, plain, text, num, TIKU_C_TEXT);
    }

    heading(s, r.toggles, label_str("prefs.deskbar.options", "Options"));
    for (int i = 0; i < TOGGLE_COUNT; i++) {
        tiku_rect_t box = cell(r.toggles, i, TOGGLE_COUNT);
        tiku_rect_t inner = tiku_inset(box, 4);
        tiku_rect_t art = {
            inner.x, inner.y, inner.w, inner.h - plain->height - 2
        };
        tiku_rect_t cap = {
            inner.x, inner.y + inner.h - plain->height - 2,
            inner.w, plain->height + 2
        };

        tile(s, box, toggle_state(v, i),
             tiku_press_held(&c->press, TOGGLE_TILE + i));
        if (i == 0) {
            draw_ontop_glyph(s, art);
        } else if (i == 1) {
            draw_autohide_glyph(s, art);
        } else {
            draw_clock_glyph(s, art);
        }
        (void)tiku_text_centered(s, plain, cap,
                                 label_str(toggle_labels[i].key,
                                           toggle_labels[i].fallback),
                                 TIKU_C_TEXT);
    }

    if (c->save_status != NULL) {
        const char *status = c->save_status(c->save_context);

        if (status != NULL && *status != '\0') {
            tiku_text_line_draw(s, r.status, TIKU_MEASURE_PLAIN, status,
                                TIKU_C_TEXT);
        }
    }
    tiku_ui_button(s, r.defaults, tiku_str("button.defaults"),
                   (!can_default(c) ? TIKU_S_DISABLED : 0u) |
                   (tiku_press_held(&c->press, DEFAULTS) ? TIKU_S_PRESSED
                                                         : 0u));
    tiku_ui_button(s, r.revert, tiku_str("button.revert"),
                   (!can_revert(c) ? TIKU_S_DISABLED : 0u) |
                   (tiku_press_held(&c->press, REVERT) ? TIKU_S_PRESSED : 0u));
}

/** @brief Return the control id under (@p x, @p y), or 0 for gutters. */
static int
hit(const tiku_trk_deskbar_prefs_window_t *c, tiku_rect_t content,
    int x, int y)
{
    bar_layout_t r = panel_layout(content);

    for (int i = 0; i < DOCK_COUNT; i++) {
        if (inside(cell(r.docks, i, DOCK_COUNT), x, y)) {
            return DOCK_TILE + i;
        }
    }
    for (int i = 0; i < SIZE_COUNT; i++) {
        if (inside(cell(r.bar_icons, i, SIZE_COUNT), x, y)) {
            return SIZE_TILE + i;
        }
    }
    for (int i = 0; i < SIZE_COUNT; i++) {
        if (inside(cell(r.menu_icons, i, SIZE_COUNT), x, y)) {
            return MENU_ICON_TILE + i;
        }
    }
    for (int i = 0; i < MENU_FONT_COUNT; i++) {
        if (inside(cell(r.menu_fonts, i, MENU_FONT_COUNT), x, y)) {
            return MENU_FONT_TILE + i;
        }
    }
    for (int i = 0; i < TOGGLE_COUNT; i++) {
        if (inside(cell(r.toggles, i, TOGGLE_COUNT), x, y)) {
            return TOGGLE_TILE + i;
        }
    }
    if (inside(r.defaults, x, y) && can_default(c)) {
        return DEFAULTS;
    }
    if (inside(r.revert, x, y) && can_revert(c)) {
        return REVERT;
    }
    return 0;
}

/** @brief Apply the released tile or button action. */
static void
activate(tiku_trk_deskbar_prefs_window_t *c, int id)
{
    tiku_trk_deskbar_settings_t *v = &c->model.value;

    if (id >= DOCK_TILE && id < DOCK_TILE + DOCK_COUNT) {
        tiku_trk_deskbar_set_dock(c->deskbar, dock_order[id - DOCK_TILE]);
        save_dock(c);
        redraw(c);
        return;
    }
    if (id >= SIZE_TILE && id < SIZE_TILE + SIZE_COUNT) {
        int want = icon_sizes[id - SIZE_TILE];

        if (v->icon_size != want) {
            v->icon_size = want;
            apply(c);
        }
        return;
    }
    if (id >= MENU_ICON_TILE && id < MENU_ICON_TILE + SIZE_COUNT) {
        int want = icon_sizes[id - MENU_ICON_TILE];

        if (v->menu_icon_size != want) {
            v->menu_icon_size = want;
            apply(c);
        }
        return;
    }
    if (id >= MENU_FONT_TILE && id < MENU_FONT_TILE + MENU_FONT_COUNT) {
        int want = menu_font_sizes[id - MENU_FONT_TILE];

        if (effective_menu_font(v) != want) {
            v->menu_font_size = want;
            apply(c);
        }
        return;
    }
    if (id == TOGGLE_TILE) {
        v->always_on_top = !v->always_on_top;
        apply(c);
        return;
    }
    if (id == TOGGLE_TILE + 1) {
        v->auto_hide = !v->auto_hide;
        apply(c);
        return;
    }
    if (id == TOGGLE_TILE + 2) {
        v->show_clock = !v->show_clock;
        apply(c);
        return;
    }
    if (id == DEFAULTS) {
        tiku_trk_deskbar_settings_t def;

        tiku_trk_deskbar_settings_default(&def);
        v->icon_size = def.icon_size;
        v->menu_icon_size = def.menu_icon_size;
        v->menu_font_size = def.menu_font_size;
        v->always_on_top = def.always_on_top;
        v->auto_raise = def.auto_raise;
        v->auto_hide = def.auto_hide;
        v->show_clock = def.show_clock;
        tiku_trk_deskbar_set_dock(c->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
        save_dock(c);
        apply(c);
        return;
    }
    if (id == REVERT) {
        const tiku_trk_deskbar_settings_t *o = &c->model.opened;

        v->icon_size = o->icon_size;
        v->menu_icon_size = o->menu_icon_size;
        v->menu_font_size = o->menu_font_size;
        v->always_on_top = o->always_on_top;
        v->auto_raise = o->auto_raise;
        v->auto_hide = o->auto_hide;
        v->show_clock = o->show_clock;
        tiku_trk_deskbar_set_dock(c->deskbar, c->opened_dock);
        save_dock(c);
        apply(c);
    }
}

/** @brief Track press, move and release over the tiles and buttons. */
static int
event(tiku_window_t *window, const tiku_event_t *e, void *context)
{
    tiku_trk_deskbar_prefs_window_t *c = context;
    int id;

    if (e->type == TIKU_EVENT_DEACTIVATED) {
        memset(&c->press, 0, sizeof c->press);
        return 0;
    }
    id = hit(c, tiku_window_content(window), e->x, e->y);
    if (e->type == TIKU_EVENT_POINTER_DOWN && e->button == 1 && id != 0) {
        tiku_window_t *under = NULL;

        if (tiku_workspace_hit(c->workspace, e->x, e->y, &under) !=
                TIKU_HIT_CONTENT ||
            under != window) {
            return 0;
        }
        (void)tiku_press_arm(&c->press, id);
    } else if (e->type == TIKU_EVENT_POINTER_UP && c->press.id != 0) {
        int action = tiku_press_release(&c->press, id);

        if (action != 0) {
            activate(c, action);
        }
    } else if (e->type == TIKU_EVENT_POINTER_MOVE && c->press.id != 0) {
        (void)tiku_press_track(&c->press, id);
    } else {
        return 0;
    }
    redraw(c);
    return 1;
}

/** @brief Clear transient window state when the workspace closes it. */
static void
closed(tiku_window_t *window, void *context)
{
    tiku_trk_deskbar_prefs_window_t *c = context;

    (void)window;
    c->window = NULL;
    memset(&c->press, 0, sizeof c->press);
    redraw(c);
}

/** @brief The frame the session remembers, fitted inside the work area. */
static tiku_rect_t
saved_frame(tiku_trk_deskbar_prefs_window_t *c)
{
    int32_t position[2];
    tiku_rect_t previous;
    int found;

    found = tiku_state_read(c->store, TIKU_KEY_SESSION,
                            TIKU_ATTR_DESKBAR_PREFS_FRAME,
                            position, sizeof position) ==
            (int)sizeof position;
    if (found) {
        previous = (tiku_rect_t){ position[0], position[1], 0, 0 };
        return fitted_frame(c, &previous);
    }
    return fitted_frame(c, NULL);
}

void
tiku_trk_deskbar_prefs_window_init(
    tiku_trk_deskbar_prefs_window_t *controller,
    tiku_workspace_t *workspace, tiku_trk_deskbar_t *deskbar,
    tiku_store_t *store, int screen_w, int screen_h, const char *menu_dir,
    int *dirty, tiku_trk_deskbar_prefs_open_fn open_path, void *open_context)
{
    memset(controller, 0, sizeof *controller);
    controller->workspace = workspace;
    controller->deskbar = deskbar;
    controller->store = store;
    controller->screen_w = screen_w;
    controller->screen_h = screen_h;
    controller->dirty = dirty;
    controller->open_path = open_path;
    controller->open_context = open_context;
    controller->opened_dock = tiku_trk_deskbar_dock(deskbar);
    snprintf(controller->menu_dir, sizeof controller->menu_dir, "%s",
             menu_dir != NULL ? menu_dir : "");
    tiku_trk_deskbar_prefs_init(&controller->model);
    (void)tiku_trk_deskbar_prefs_load(&controller->model, store);
    tiku_trk_deskbar_apply_settings(deskbar, &controller->model.value);
}

void
tiku_trk_deskbar_prefs_window_close(
    tiku_trk_deskbar_prefs_window_t *controller)
{
    if (controller->window != NULL && controller->window->open) {
        int32_t position[2] = {
            controller->window->frame.x, controller->window->frame.y
        };

        (void)tiku_state_write(controller->store, TIKU_KEY_SESSION,
                               TIKU_ATTR_DESKBAR_PREFS_FRAME,
                               position, sizeof position);
        (void)tiku_store_flush(controller->store);
        tiku_workspace_close(controller->workspace, controller->window);
    }
    controller->window = NULL;
    redraw(controller);
}

void
tiku_trk_deskbar_prefs_window_destroy(
    tiku_trk_deskbar_prefs_window_t *controller)
{
    tiku_trk_deskbar_prefs_window_close(controller);
}

void
tiku_trk_deskbar_prefs_window_open(
    tiku_trk_deskbar_prefs_window_t *controller)
{
    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_activate(controller->workspace, controller->window);
        return;
    }
    /* Read afresh: the Fonts window writes font fields in the same record. */
    (void)tiku_trk_deskbar_prefs_load(&controller->model, controller->store);
    tiku_trk_deskbar_prefs_mark_opened(&controller->model);
    controller->opened_dock = tiku_trk_deskbar_dock(controller->deskbar);
    controller->window = tiku_workspace_open(controller->workspace,
        tiku_str("title.deskbar_prefs"), saved_frame(controller), draw,
        controller, NULL);
    if (controller->window != NULL) {
        controller->window->min_width = controller->window->frame.w;
        controller->window->min_height = controller->window->frame.h;
        tiku_window_set_size_controls(controller->window, 0, 0);
        tiku_window_set_handlers(controller->window, event, NULL, closed);
    }
    redraw(controller);
}

tiku_window_t *
tiku_trk_deskbar_prefs_window_handle(
    tiku_trk_deskbar_prefs_window_t *controller)
{
    return controller->window;
}

int
tiku_trk_deskbar_prefs_window_key(
    tiku_trk_deskbar_prefs_window_t *controller, const char *key)
{
    tiku_trk_db_dock_t dock;

    if (controller == NULL || controller->window == NULL ||
        !controller->window->open) {
        return 0;
    }
    dock = tiku_trk_deskbar_dock(controller->deskbar);
    if (!tiku_trk_deskbar_prefs_dock_key(key, &dock)) {
        return 0;
    }
    tiku_trk_deskbar_set_dock(controller->deskbar, dock);
    save_dock(controller);
    redraw(controller);
    return 1;
}
