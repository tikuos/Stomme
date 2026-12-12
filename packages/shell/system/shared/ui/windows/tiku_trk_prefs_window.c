/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_prefs_window.c - the Tracker preferences window: browsing mode,
 * file listing options, window chrome tiles, and Defaults and Revert.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_font.h"
#include "tiku_gfx.h"
#include "tiku_strings.h"
#include "tiku_trk_prefs_window.h"
#include "tiku_ui.h"
#include <stdio.h>
#include <string.h>

#define PAD 12
#define GAP 6
#define BROWSE_COUNT 2
#define FILE_COUNT 3
#define WINDOW_COUNT 2

enum {
    BROWSE_TILE = 1,
    FILE_TILE = BROWSE_TILE + BROWSE_COUNT,
    WINDOW_TILE = FILE_TILE + FILE_COUNT,
    DEFAULTS = WINDOW_TILE + WINDOW_COUNT,
    REVERT
};

static const char *const controlled_prefs[] = {
    "SingleWindowBrowse",
    "SortFolderNamesFirst",
    "HideDotFiles",
    "GenerateImageThumbnails",
    "ShowFullPathInTitleBar",
    "GlobalMenuBar"
};

#define CONTROLLED_COUNT \
    ((int)(sizeof controlled_prefs / sizeof controlled_prefs[0]))

static const char *const browse_keys[BROWSE_COUNT] = {
    "prefs.tracker.separate",
    "prefs.tracker.single"
};

static const char *const file_keys[FILE_COUNT] = {
    "prefs.tracker.folders_first",
    "prefs.tracker.hidden_files",
    "prefs.tracker.thumbnails"
};

static const char *const window_keys[WINDOW_COUNT] = {
    "prefs.tracker.full_path",
    "prefs.tracker.top_menu"
};

typedef struct {
    tiku_rect_t browse, files, windows, defaults, revert;
} prefs_layout_t;

/** @brief Lay out the browsing, files and windows tile rows above the buttons. */
static prefs_layout_t
panel_layout(tiku_rect_t content)
{
    prefs_layout_t r;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int tile_h = 34 + plain + 8;
    int btn_h = tiku_ui_button_h();
    int x = content.x + PAD;
    int width = content.w - 2 * PAD;
    int y = content.y + PAD + bold + 4;

    r.browse = (tiku_rect_t){ x, y, width, tile_h };
    y += r.browse.h + PAD + bold + 4;
    r.files = (tiku_rect_t){ x, y, width, tile_h };
    y += r.files.h + PAD + bold + 4;
    r.windows = (tiku_rect_t){ x, y, width, tile_h };
    y += r.windows.h + PAD;
    r.defaults = (tiku_rect_t){
        x, y, tiku_ui_button_w(tiku_str("button.defaults"), 95), btn_h
    };
    r.revert = (tiku_rect_t){
        x + r.defaults.w + GAP, y,
        tiku_ui_button_w(tiku_str("button.revert"), 90), btn_h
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

/** @brief Whether (@p x, @p y) lies within @p r. */
static int
inside(tiku_rect_t r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/** @brief Request a desktop repaint when a dirty flag is bound. */
static void
redraw(tiku_trk_prefs_window_t *c)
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

/** @brief Compute the frame that fits the current controls and screen bounds. */
static tiku_rect_t
fitted_frame(tiku_trk_prefs_window_t *c, const tiku_rect_t *previous)
{
    int top = tiku_trk_prefs_get(&c->model, "GlobalMenuBar")
                  ? tiku_font_plain()->height + 8
                  : 0;
    tiku_rect_t area = { 0, top, c->screen_w, c->screen_h - top };
    prefs_layout_t r = panel_layout(
        (tiku_rect_t){ 0, 0, TIKU_TRK_PREFS_WIN_W - TIKU_WINDOW_BORDER * 2, 0 });
    tiku_rect_t frame;

    if (area.w <= 0 || area.h <= 0) {
        area = (tiku_rect_t){ 0, 0, c->screen_w, c->screen_h };
    }
    frame.h = r.defaults.y + r.defaults.h + PAD + tiku_window_tab_h() +
              TIKU_WINDOW_BORDER;
    frame.w = area.w < TIKU_TRK_PREFS_WIN_W ? area.w : TIKU_TRK_PREFS_WIN_W;
    if (frame.h > area.h) {
        frame.h = area.h;
    }
    frame.x = previous != NULL ? previous->x : area.x + (area.w - frame.w) / 2;
    frame.y = previous != NULL ? previous->y : area.y + (area.h - frame.h) / 3;
    frame.x = fit_origin(frame.x, area.x, area.w, frame.w);
    frame.y = fit_origin(frame.y, area.y, area.h, frame.h);
    return frame;
}

/** @brief Refit after the font size or top bar changes while open. */
static void
refit(tiku_trk_prefs_window_t *c)
{
    tiku_rect_t old = c->window->frame;
    tiku_rect_t frame = fitted_frame(c, &old);

    if (old.x != frame.x || old.y != frame.y ||
        old.w != frame.w || old.h != frame.h) {
        c->window->frame = frame;
        redraw(c);
    }
}

/** @brief Whether any setting controlled by this window differs from default. */
static int
can_default(tiku_trk_prefs_window_t *c)
{
    for (int i = 0; i < CONTROLLED_COUNT; i++) {
        const tiku_trk_pref_t *pref =
            tiku_trk_prefs_find(&c->model, controlled_prefs[i]);

        if (pref != NULL && pref->value != pref->def) {
            return 1;
        }
    }
    return 0;
}

/** @brief Whether any setting controlled by this window differs from opened. */
static int
can_revert(tiku_trk_prefs_window_t *c)
{
    for (int i = 0; i < CONTROLLED_COUNT; i++) {
        const tiku_trk_pref_t *pref =
            tiku_trk_prefs_find(&c->model, controlled_prefs[i]);

        if (pref != NULL && pref->value != pref->opened) {
            return 1;
        }
    }
    return 0;
}

/** @brief Restore the controlled settings to their compiled defaults. */
static void
reset_defaults(tiku_trk_prefs_window_t *c)
{
    for (int i = 0; i < CONTROLLED_COUNT; i++) {
        const tiku_trk_pref_t *pref =
            tiku_trk_prefs_find(&c->model, controlled_prefs[i]);

        if (pref != NULL) {
            tiku_trk_prefs_set(&c->model, pref->name, pref->def);
        }
    }
}

/** @brief Restore the controlled settings to their values when opened. */
static void
restore_opened(tiku_trk_prefs_window_t *c)
{
    for (int i = 0; i < CONTROLLED_COUNT; i++) {
        tiku_trk_pref_t *pref =
            tiku_trk_prefs_find(&c->model, controlled_prefs[i]);

        if (pref != NULL) {
            pref->value = pref->opened;
        }
    }
}

/** @brief Submit edits to the bound settings file and ask for a redraw. */
static void
submit(tiku_trk_prefs_window_t *c)
{
    if (c->path[0] != '\0') {
        (void)tiku_trk_prefs_submit(&c->model, c->path);
    }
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

/** @brief Draw two cascaded folder windows for separate-window browsing. */
static void
draw_separate_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 46, 28);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rect_t btab = { g.x, g.y, 13, 5 };
    tiku_rect_t bwin = { g.x, g.y + 4, 28, 19 };
    tiku_rect_t ftab = { g.x + 16, g.y + 5, 14, 5 };
    tiku_rect_t fwin = { g.x + 16, g.y + 9, 30, 19 };

    tiku_fill(s, btab, TIKU_C_TAB_IDLE);
    tiku_frame(s, btab, TIKU_C_TEXT);
    tiku_fill(s, bwin, TIKU_C_PANEL);
    tiku_frame(s, bwin, TIKU_C_TEXT);
    tiku_hline(s, bwin.x + 4, bwin.y + 6, 11, row_ink);
    tiku_hline(s, bwin.x + 4, bwin.y + 10, 9, row_ink);

    tiku_vline(s, fwin.x - 1, fwin.y + 1, fwin.h - 2,
               tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_4));
    tiku_fill(s, ftab, TIKU_C_TAB);
    tiku_frame(s, ftab, TIKU_C_TEXT);
    tiku_fill(s, fwin, TIKU_C_DOC);
    tiku_frame(s, fwin, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ fwin.x + 4, fwin.y + 5, 16, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ fwin.x + 4, fwin.y + 10, 20, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ fwin.x + 4, fwin.y + 14, 13, 2 }, row_ink);
}

/** @brief Draw one window navigating in place for single-window browsing. */
static void
draw_single_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 46, 28);
    tiku_rect_t tab = { g.x + 2, g.y + 1, 17, 5 };
    tiku_rect_t win = { g.x + 2, g.y + 5, 42, 22 };
    int cy = win.y + win.h / 2;

    tiku_fill(s, tab, TIKU_C_TAB);
    tiku_frame(s, tab, TIKU_C_TEXT);
    tiku_fill(s, win, TIKU_C_DOC);
    tiku_frame(s, win, TIKU_C_TEXT);

    /* Left mini folder. */
    tiku_fill(s, (tiku_rect_t){ win.x + 5, cy - 5, 5, 2 }, TIKU_C_TAB);
    tiku_fill(s, (tiku_rect_t){ win.x + 5, cy - 3, 10, 7 }, TIKU_C_TAB);
    tiku_frame(s, (tiku_rect_t){ win.x + 5, cy - 3, 10, 7 }, TIKU_C_TEXT);

    /* Right-pointing navigation arrow. */
    tiku_fill(s, (tiku_rect_t){ win.x + 18, cy - 1, 6, 2 }, TIKU_C_TEXT);
    for (int k = 0; k < 4; k++) {
        tiku_vline(s, win.x + 24 + k, cy - (3 - k), 2 * (3 - k) + 1,
                   TIKU_C_TEXT);
    }

    /* Destination file card inside the same window. */
    tiku_fill(s, (tiku_rect_t){ win.x + 30, cy - 5, 8, 10 }, TIKU_C_PANEL);
    tiku_frame(s, (tiku_rect_t){ win.x + 30, cy - 5, 8, 10 }, TIKU_C_TEXT);
    tiku_hline(s, win.x + 32, cy - 1, 4, TIKU_C_TEXT);
    tiku_hline(s, win.x + 32, cy + 2, 4, TIKU_C_TEXT);
}

/** @brief Draw a mini list with a folder row sorted above file rows. */
static void
draw_folders_first_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 38, 26);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);

    tiku_fill(s, g, TIKU_C_DOC);
    tiku_frame(s, g, TIKU_C_TEXT);

    /* Top row: amber folder with bold label bar. */
    tiku_fill(s, (tiku_rect_t){ g.x + 4, g.y + 3, 5, 2 }, TIKU_C_TAB);
    tiku_fill(s, (tiku_rect_t){ g.x + 4, g.y + 5, 10, 6 }, TIKU_C_TAB);
    tiku_frame(s, (tiku_rect_t){ g.x + 4, g.y + 5, 10, 6 }, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ g.x + 17, g.y + 7, 16, 2 }, TIKU_C_TEXT);

    /* Lower rows: file glyphs with dimmed label bars. */
    tiku_fill(s, (tiku_rect_t){ g.x + 5, g.y + 13, 8, 5 }, TIKU_C_PANEL);
    tiku_frame(s, (tiku_rect_t){ g.x + 5, g.y + 13, 8, 5 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ g.x + 17, g.y + 15, 14, 2 }, row_ink);

    tiku_fill(s, (tiku_rect_t){ g.x + 5, g.y + 19, 8, 5 }, TIKU_C_PANEL);
    tiku_frame(s, (tiku_rect_t){ g.x + 5, g.y + 19, 8, 5 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ g.x + 17, g.y + 21, 11, 2 }, row_ink);
}

/** @brief Draw a normal file beside a dashed dotfile icon. */
static void
draw_hidden_files_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 38, 26);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rect_t f1 = { g.x + 2, g.y + 2, 15, 20 };
    tiku_rect_t f2 = { g.x + 21, g.y + 4, 15, 20 };

    /* Regular file. */
    tiku_fill(s, f1, TIKU_C_DOC);
    tiku_frame(s, f1, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ f1.x + f1.w - 5, f1.y + 1, 4, 4 },
              TIKU_C_PANEL);
    tiku_vline(s, f1.x + f1.w - 5, f1.y + 1, 4, TIKU_C_TEXT);
    tiku_hline(s, f1.x + f1.w - 5, f1.y + 5, 4, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ f1.x + 3, f1.y + 8, 8, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ f1.x + 3, f1.y + 12, 9, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ f1.x + 3, f1.y + 16, 6, 2 }, row_ink);

    /* Dashed dotfile with a prominent leading dot. */
    tiku_fill(s, f2, TIKU_C_PANEL);
    for (int x = f2.x; x < f2.x + f2.w; x += 4) {
        int len = (x + 2 <= f2.x + f2.w) ? 2 : (f2.x + f2.w - x);

        tiku_hline(s, x, f2.y, len, row_ink);
        tiku_hline(s, x, f2.y + f2.h - 1, len, row_ink);
    }
    for (int y = f2.y; y < f2.y + f2.h; y += 4) {
        int len = (y + 2 <= f2.y + f2.h) ? 2 : (f2.y + f2.h - y);

        tiku_vline(s, f2.x, y, len, row_ink);
        tiku_vline(s, f2.x + f2.w - 1, y, len, row_ink);
    }
    tiku_fill(s, (tiku_rect_t){ f2.x + 3, f2.y + 10, 3, 3 }, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ f2.x + 8, f2.y + 11, 5, 2 }, TIKU_C_TEXT);
}

/** @brief Draw a framed miniature landscape picture for image thumbnails. */
static void
draw_thumbnails_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 38, 26);
    tiku_rect_t in = tiku_inset(g, 2);
    tiku_rgb_t back_peak = tiku_tint(TIKU_C_TAB, TIKU_DARKEN_2);
    int base = in.y + in.h - 1;

    tiku_fill(s, g, TIKU_C_PANEL);
    tiku_frame(s, g, TIKU_C_TEXT);
    tiku_fill(s, in, TIKU_C_BACKDROP);

    /* Sun disc in the upper left. */
    tiku_fill_round(s, (tiku_rect_t){ in.x + 5, in.y + 3, 5, 5 }, 2,
                    TIKU_CORNER_ALL, TIKU_C_SELTEXT);

    /* Back peak on the right. */
    for (int row = 0; row < 14; row++) {
        int py = base - 13 + row;
        int x0 = in.x + 22 - row;
        int x1 = in.x + 22 + row + 1;

        if (x0 < in.x) { x0 = in.x; }
        if (x1 > in.x + in.w) { x1 = in.x + in.w; }
        if (x1 > x0) {
            tiku_hline(s, x0, py, x1 - x0, back_peak);
        }
    }

    /* Front peak on the left. */
    for (int row = 0; row < 11; row++) {
        int py = base - 10 + row;
        int x0 = in.x + 12 - row;
        int x1 = in.x + 12 + row + 1;

        if (x0 < in.x) { x0 = in.x; }
        if (x1 > in.x + in.w) { x1 = in.x + in.w; }
        if (x1 > x0) {
            tiku_hline(s, x0, py, x1 - x0, TIKU_C_TAB);
        }
    }
}

/** @brief Draw a folder window whose title tab displays a full path. */
static void
draw_full_path_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 46, 26);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rect_t tab = { g.x, g.y, 40, 8 };
    tiku_rect_t win = { g.x, g.y + 7, 46, 19 };
    static const int slashes[3] = { 4, 16, 28 };

    tiku_fill(s, tab, TIKU_C_TAB);
    tiku_frame(s, tab, TIKU_C_TEXT);
    for (int i = 0; i < 3; i++) {
        int sx = tab.x + slashes[i];

        for (int k = 0; k < 4; k++) {
            tiku_fill(s, (tiku_rect_t){ sx + 3 - k, tab.y + 2 + k, 1, 1 },
                      TIKU_C_TABTEXT);
        }
        tiku_fill(s, (tiku_rect_t){ sx + 5, tab.y + 4, (i == 2) ? 4 : 6, 2 },
                  TIKU_C_TABTEXT);
    }

    tiku_fill(s, win, TIKU_C_DOC);
    tiku_frame(s, win, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ win.x + 5, win.y + 5, 22, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ win.x + 5, win.y + 10, 16, 2 }, row_ink);
}

/** @brief Draw a screen with the global menu bar along its top edge. */
static void
draw_menubar_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t screen = center(art, 44, 26);
    tiku_rect_t in = tiku_inset(screen, 1);
    tiku_rect_t tab = { in.x + 8, in.y + 9, 12, 3 };
    tiku_rect_t win = { in.x + 8, in.y + 11, 26, 11 };

    tiku_fill(s, screen, TIKU_C_BACKDROP);
    tiku_frame(s, screen, TIKU_C_TEXT);

    /* Highlighted top menu strip with three menu marks. */
    tiku_fill(s, (tiku_rect_t){ in.x, in.y, in.w, 6 }, TIKU_C_TAB);
    tiku_hline(s, in.x, in.y + 6, in.w, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ in.x + 3, in.y + 2, 6, 2 }, TIKU_C_TABTEXT);
    tiku_fill(s, (tiku_rect_t){ in.x + 12, in.y + 2, 7, 2 }, TIKU_C_TABTEXT);
    tiku_fill(s, (tiku_rect_t){ in.x + 22, in.y + 2, 6, 2 }, TIKU_C_TABTEXT);

    /* Folder window sitting below the global bar. */
    tiku_fill(s, tab, TIKU_C_TAB_IDLE);
    tiku_frame(s, tab, TIKU_C_TEXT);
    tiku_fill(s, win, TIKU_C_DOC);
    tiku_frame(s, win, TIKU_C_TEXT);
}

/** @brief Return the on/off state for file option tile @p which. */
static int
file_tile_on(tiku_trk_prefs_window_t *c, int which)
{
    if (which == 0) {
        return tiku_trk_prefs_get(&c->model, "SortFolderNamesFirst") != 0;
    }
    if (which == 1) {
        return tiku_trk_prefs_get(&c->model, "HideDotFiles") == 0;
    }
    return tiku_trk_prefs_get(&c->model, "GenerateImageThumbnails") != 0;
}

/** @brief Return the on/off state for window option tile @p which. */
static int
window_tile_on(tiku_trk_prefs_window_t *c, int which)
{
    if (which == 0) {
        return tiku_trk_prefs_get(&c->model, "ShowFullPathInTitleBar") != 0;
    }
    return tiku_trk_prefs_get(&c->model, "GlobalMenuBar") != 0;
}

/** @brief Draw one labelled graphical tile using @p paint for its artwork. */
static void
draw_tile(tiku_surface_t *s, tiku_rect_t box, int selected, int held,
          const char *label, void (*paint)(tiku_surface_t *, tiku_rect_t))
{
    const tiku_font_t *plain = tiku_font_plain();
    tiku_rect_t in = tiku_inset(box, 3);
    tiku_rect_t art = { in.x, in.y + 1, in.w, 33 };
    tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, plain->height + 2 };

    tile(s, box, selected, held);
    paint(s, art);
    (void)tiku_text_centered(s, plain, text, label, TIKU_C_TEXT);
}

/** @brief Draw the browsing, file and window tile rows and the action buttons. */
static void
draw(tiku_window_t *window, tiku_surface_t *s, tiku_rect_t content,
     void *context)
{
    tiku_trk_prefs_window_t *c = context;
    int single = tiku_trk_prefs_get(&c->model, "SingleWindowBrowse") != 0;
    prefs_layout_t r;

    refit(c);
    content = tiku_window_content(window);
    r = panel_layout(content);
    tiku_fill(s, content, TIKU_C_PANEL);

    heading(s, r.browse, tiku_str("prefs.tracker.browsing"));
    draw_tile(s, cell(r.browse, 0, BROWSE_COUNT), !single,
              tiku_press_held(&c->press, BROWSE_TILE),
              tiku_str(browse_keys[0]), draw_separate_glyph);
    draw_tile(s, cell(r.browse, 1, BROWSE_COUNT), single,
              tiku_press_held(&c->press, BROWSE_TILE + 1),
              tiku_str(browse_keys[1]), draw_single_glyph);

    heading(s, r.files, tiku_str("prefs.tracker.files"));
    draw_tile(s, cell(r.files, 0, FILE_COUNT), file_tile_on(c, 0),
              tiku_press_held(&c->press, FILE_TILE),
              tiku_str(file_keys[0]), draw_folders_first_glyph);
    draw_tile(s, cell(r.files, 1, FILE_COUNT), file_tile_on(c, 1),
              tiku_press_held(&c->press, FILE_TILE + 1),
              tiku_str(file_keys[1]), draw_hidden_files_glyph);
    draw_tile(s, cell(r.files, 2, FILE_COUNT), file_tile_on(c, 2),
              tiku_press_held(&c->press, FILE_TILE + 2),
              tiku_str(file_keys[2]), draw_thumbnails_glyph);

    heading(s, r.windows, tiku_str("prefs.tracker.windows"));
    draw_tile(s, cell(r.windows, 0, WINDOW_COUNT), window_tile_on(c, 0),
              tiku_press_held(&c->press, WINDOW_TILE),
              tiku_str(window_keys[0]), draw_full_path_glyph);
    draw_tile(s, cell(r.windows, 1, WINDOW_COUNT), window_tile_on(c, 1),
              tiku_press_held(&c->press, WINDOW_TILE + 1),
              tiku_str(window_keys[1]), draw_menubar_glyph);

    tiku_ui_button(s, r.defaults, tiku_str("button.defaults"),
                   (can_default(c) ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&c->press, DEFAULTS) ? TIKU_S_PRESSED
                                                             : 0u));
    tiku_ui_button(s, r.revert, tiku_str("button.revert"),
                   (can_revert(c) ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&c->press, REVERT) ? TIKU_S_PRESSED
                                                           : 0u));
}

/** @brief Identify the tile or button under (@p x, @p y), or 0. */
static int
hit_control(tiku_trk_prefs_window_t *c, tiku_rect_t content, int x, int y)
{
    prefs_layout_t r = panel_layout(content);

    for (int i = 0; i < BROWSE_COUNT; i++) {
        if (inside(cell(r.browse, i, BROWSE_COUNT), x, y)) {
            return BROWSE_TILE + i;
        }
    }
    for (int i = 0; i < FILE_COUNT; i++) {
        if (inside(cell(r.files, i, FILE_COUNT), x, y)) {
            return FILE_TILE + i;
        }
    }
    for (int i = 0; i < WINDOW_COUNT; i++) {
        if (inside(cell(r.windows, i, WINDOW_COUNT), x, y)) {
            return WINDOW_TILE + i;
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

/** @brief Apply the tile or button chosen on pointer release. */
static void
activate(tiku_trk_prefs_window_t *c, int id)
{
    if (id == BROWSE_TILE || id == BROWSE_TILE + 1) {
        int want = (id == BROWSE_TILE + 1);

        if ((tiku_trk_prefs_get(&c->model, "SingleWindowBrowse") != 0) !=
            want) {
            tiku_trk_prefs_set(&c->model, "SingleWindowBrowse", want);
            submit(c);
        }
        return;
    }
    if (id == FILE_TILE) {
        int v = tiku_trk_prefs_get(&c->model, "SortFolderNamesFirst") != 0;

        tiku_trk_prefs_set(&c->model, "SortFolderNamesFirst", !v);
        submit(c);
        return;
    }
    if (id == FILE_TILE + 1) {
        int v = tiku_trk_prefs_get(&c->model, "HideDotFiles") != 0;

        tiku_trk_prefs_set(&c->model, "HideDotFiles", !v);
        submit(c);
        return;
    }
    if (id == FILE_TILE + 2) {
        int v = tiku_trk_prefs_get(&c->model, "GenerateImageThumbnails") != 0;

        tiku_trk_prefs_set(&c->model, "GenerateImageThumbnails", !v);
        submit(c);
        return;
    }
    if (id == WINDOW_TILE) {
        int v = tiku_trk_prefs_get(&c->model, "ShowFullPathInTitleBar") != 0;

        tiku_trk_prefs_set(&c->model, "ShowFullPathInTitleBar", !v);
        submit(c);
        return;
    }
    if (id == WINDOW_TILE + 1) {
        int v = tiku_trk_prefs_get(&c->model, "GlobalMenuBar") != 0;

        tiku_trk_prefs_set(&c->model, "GlobalMenuBar", !v);
        submit(c);
        return;
    }
    if (id == DEFAULTS) {
        reset_defaults(c);
        submit(c);
        return;
    }
    if (id == REVERT) {
        restore_opened(c);
        submit(c);
    }
}

/** @brief Arm a tile or button on press and apply it on release over itself. */
static int
event(tiku_window_t *window, const tiku_event_t *ev, void *context)
{
    tiku_trk_prefs_window_t *c = context;
    tiku_rect_t content;
    int target;

    if (c->blocked != NULL && *c->blocked) {
        return 0;
    }
    content = tiku_window_content(window);
    target = hit_control(c, content, ev->x, ev->y);

    if (ev->type == TIKU_EVENT_POINTER_DOWN) {
        if (ev->button != 1 || target == 0) {
            return 0;
        }
        (void)tiku_press_arm(&c->press, target);
        redraw(c);
        return 1;
    }
    if (ev->type == TIKU_EVENT_POINTER_MOVE) {
        if (tiku_press_track(&c->press, target)) {
            redraw(c);
        }
        return c->press.id != 0;
    }
    if (ev->type == TIKU_EVENT_POINTER_UP && c->press.id != 0) {
        int id = tiku_press_release(&c->press, target);

        redraw(c);
        if (id != 0) {
            activate(c, id);
        }
        return 1;
    }
    return 0;
}

void
tiku_trk_prefs_window_init(tiku_trk_prefs_window_t *controller,
    tiku_workspace_t *workspace, int screen_w, int screen_h,
    const char *settings_path, int *dirty, const int *blocked)
{
    memset(controller, 0, sizeof *controller);
    controller->workspace = workspace;
    controller->screen_w = screen_w;
    controller->screen_h = screen_h;
    controller->dirty = dirty;
    controller->blocked = blocked;
    tiku_trk_prefs_init(&controller->model);
    if (settings_path != NULL && settings_path[0] != '\0') {
        snprintf(controller->path, sizeof controller->path, "%s",
                 settings_path);
        (void)tiku_trk_prefs_load(&controller->model, controller->path);
    }
}

void
tiku_trk_prefs_window_destroy(tiku_trk_prefs_window_t *controller)
{
    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_close(controller->workspace, controller->window);
    }
    controller->window = NULL;
    tiku_trk_prefs_free(&controller->model);
}

tiku_trk_prefs_t *
tiku_trk_prefs_window_model(tiku_trk_prefs_window_t *controller)
{
    return &controller->model;
}

tiku_window_t *
tiku_trk_prefs_window_handle(tiku_trk_prefs_window_t *controller)
{
    return controller->window;
}

void
tiku_trk_prefs_window_open(tiku_trk_prefs_window_t *controller)
{
    tiku_rect_t frame;

    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_activate(controller->workspace, controller->window);
        return;
    }
    frame = fitted_frame(controller, NULL);
    tiku_trk_prefs_mark_opened(&controller->model);
    controller->press = (tiku_press_t){ 0 };
    controller->window = tiku_workspace_open(controller->workspace,
        tiku_str("title.tracker_prefs"), frame, draw, controller, NULL);
    if (controller->window != NULL) {
        tiku_window_set_size_controls(controller->window, 0, 0);
        tiku_window_set_handlers(controller->window, event, NULL, NULL);
    }
}

void
tiku_trk_prefs_window_close(tiku_trk_prefs_window_t *controller)
{
    if (controller == NULL || controller->window == NULL ||
        !controller->window->open) {
        return;
    }
    tiku_workspace_close(controller->workspace, controller->window);
    controller->window = NULL;
}
