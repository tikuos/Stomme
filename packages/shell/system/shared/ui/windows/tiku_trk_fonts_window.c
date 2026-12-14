/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_fonts_window.c - the Fonts preferences window: family and size
 * tiles, a live specimen card, and Defaults and Revert.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_font.h"
#include "tiku_gfx.h"
#include "tiku_strings.h"
#include "tiku_text_layout_paint.h"
#include "tiku_trk_deskbar_prefs.h"
#include "tiku_trk_fonts_window.h"
#include "tiku_ui.h"
#include <stdio.h>
#include <string.h>

#define PAD 12
#define GAP 6
#define FAMILY_PAGE 4
#define SIZE_COUNT 4

static const int font_sizes[SIZE_COUNT] = { 10, 12, 14, 16 };

enum {
    FAMILY_TILE = 1,
    SIZE_TILE = FAMILY_TILE + FAMILY_PAGE,
    FAMILY_PREV = SIZE_TILE + SIZE_COUNT,
    FAMILY_NEXT,
    DEFAULTS,
    REVERT
};

typedef struct {
    tiku_rect_t families, prev, next, sizes, preview, status, defaults, revert;
} font_layout_t;

/** @brief Lay out the family tiles, size tiles, specimen card and buttons. */
static font_layout_t
panel_layout(tiku_rect_t content, int has_status)
{
    font_layout_t r;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int tile_h = 34 + plain + 8;
    int btn_h = tiku_ui_button_h();
    int x = content.x + PAD;
    int width = content.w - 2 * PAD;
    int y = content.y + PAD + bold + 4;

    r.prev = (tiku_rect_t){ x + width - 48, content.y + PAD - 2, 22, bold + 4 };
    r.next = (tiku_rect_t){ x + width - 22, content.y + PAD - 2, 22, bold + 4 };
    r.families = (tiku_rect_t){ x, y, width, tile_h };
    y += r.families.h + PAD + bold + 4;
    r.sizes = (tiku_rect_t){ x, y, width, tile_h };
    y += r.sizes.h + PAD + bold + 4;
    r.preview = (tiku_rect_t){ x, y, width, bold + plain + 20 };
    y += r.preview.h + (has_status ? 6 : PAD);
    r.status = (tiku_rect_t){ x, y, width, has_status ? plain + 4 : 0 };
    if (has_status) {
        y += r.status.h + 6;
    }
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
redraw(tiku_trk_fonts_window_t *p)
{
    if (p->dirty != NULL) {
        *p->dirty = 1;
    }
}

/** @brief Return the current save status message, or "". */
static const char *
status_text(const tiku_trk_fonts_window_t *p)
{
    const char *s = p->save_status ? p->save_status(p->save_context) : "";

    return (s != NULL) ? s : "";
}

/** @brief How many family tiles are visible on the current page. */
static int
visible_families(const tiku_trk_fonts_window_t *p)
{
    int left = p->offer.count - p->page;

    if (left <= 0) {
        return 0;
    }
    return left < FAMILY_PAGE ? left : FAMILY_PAGE;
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
fitted_frame(const tiku_trk_fonts_window_t *p, const tiku_rect_t *previous)
{
    tiku_rect_t area = tiku_trk_deskbar_work_area(
        p->deskbar, p->screen_w, p->screen_h);
    int has_status = status_text(p)[0] != '\0';
    font_layout_t r = panel_layout(
        (tiku_rect_t){ 0, 0, TIKU_TRK_FONTS_W - TIKU_WINDOW_BORDER * 2, 0 },
        has_status);
    tiku_rect_t frame;

    if (area.w <= 0 || area.h <= 0) {
        area = (tiku_rect_t){ 0, 0, p->screen_w, p->screen_h };
    }
    frame.h = r.defaults.y + r.defaults.h + PAD + tiku_window_tab_h() +
              TIKU_WINDOW_BORDER;
    frame.w = area.w < TIKU_TRK_FONTS_W ? area.w : TIKU_TRK_FONTS_W;
    if (frame.h > area.h) {
        frame.h = area.h;
    }
    frame.x = previous != NULL ? previous->x : area.x + (area.w - frame.w) / 2;
    frame.y = previous != NULL ? previous->y : area.y + (area.h - frame.h) / 3;
    frame.x = fit_origin(frame.x, area.x, area.w, frame.w);
    frame.y = fit_origin(frame.y, area.y, area.h, frame.h);
    return frame;
}

/** @brief Refit after the font size, status line or work area changes. */
static void
refit(tiku_trk_fonts_window_t *p)
{
    tiku_rect_t old, frame;

    if (p->window == NULL || !p->window->open) {
        return;
    }
    old = p->window->frame;
    frame = fitted_frame(p, &old);
    if (old.x != frame.x || old.y != frame.y ||
        old.w != frame.w || old.h != frame.h) {
        p->window->frame = frame;
        redraw(p);
    }
}

/** @brief Keep the active family visible on the current page. */
static void
reveal_chosen(tiku_trk_fonts_window_t *p)
{
    int chosen = tiku_trk_fontprefs_chosen(&p->model, &p->offer);

    if (chosen < 0) {
        p->page = 0;
        return;
    }
    p->page = (chosen / FAMILY_PAGE) * FAMILY_PAGE;
}

/** @brief Save the font settings, apply them through the Deskbar, and refit. */
static void
apply(tiku_trk_fonts_window_t *controller)
{
    tiku_trk_deskbar_prefs_t record;

    if (controller->submit_save != NULL) {
        (void)controller->submit_save(controller->save_context);
        redraw(controller);
        return;
    }
    (void)tiku_trk_fontprefs_save(&controller->model, controller->store);
    (void)tiku_store_flush(controller->store);
    tiku_trk_deskbar_prefs_init(&record);
    if (controller->store != NULL) {
        (void)tiku_trk_deskbar_prefs_load(&record, controller->store);
    } else {
        record.value.font_family = controller->model.value.family;
        record.value.font_size = controller->model.value.size;
    }
    tiku_trk_deskbar_apply_settings(controller->deskbar, &record.value);
    tiku_trk_fontprefs_apply(&controller->model);
    refit(controller);
    redraw(controller);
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

/** @brief Draw a typographic specimen glyph for family slot @p index. */
static void
draw_family_glyph(tiku_surface_t *s, tiku_rect_t art, int index, int dropped)
{
    tiku_rect_t g = center(art, 34, 22);
    tiku_rgb_t ink = TIKU_C_TEXT;
    int ax = g.x + 2;
    int ay = g.y + 3;

    if (dropped) {
        /* Custom font file badge. */
        tiku_rect_t card = center(art, 28, 22);

        tiku_fill(s, card, TIKU_C_PANEL);
        tiku_frame(s, card, ink);
        (void)tiku_text_centered(s, tiku_font_at(16), card, "Aa", ink);
        return;
    }
    if (index == 2) {
        /* Monospace specimen with an amber block cursor. */
        tiku_rect_t badge = center(art, 34, 20);
        tiku_rect_t text = { badge.x + 2, badge.y, badge.w - 10, badge.h };

        tiku_fill(s, badge, TIKU_C_PANEL);
        tiku_frame(s, badge, tiku_dim(ink, TIKU_C_PANEL));
        (void)tiku_text_centered(s, tiku_font_mono(0), text, "Aa", ink);
        tiku_fill(s, (tiku_rect_t){ badge.x + badge.w - 8, badge.y + 3, 5, 14 },
                  TIKU_C_TAB);
        return;
    }
    /* Geometric 'A' for Sans (0) or serifed 'A' with feet and cap for Serif (1). */
    for (int row = 0; row < 16; row++) {
        int spread = (row * 6) / 15;
        int lx = ax + 7 - spread;
        int rx = ax + 8 + spread;

        tiku_fill(s, (tiku_rect_t){ lx, ay + row, 2, 1 }, ink);
        tiku_fill(s, (tiku_rect_t){ rx, ay + row, 2, 1 }, ink);
    }
    tiku_fill(s, (tiku_rect_t){ ax + 4, ay + 10, 9, 2 }, ink);
    if (index == 1) {
        tiku_hline(s, ax + 5, ay, 7, ink);
        tiku_fill(s, (tiku_rect_t){ ax - 1, ay + 15, 6, 2 }, ink);
        tiku_fill(s, (tiku_rect_t){ ax + 12, ay + 15, 6, 2 }, ink);
    }
    /* Companion lowercase 'a'. */
    {
        int bx = ax + 20;
        int by = ay + 5;

        tiku_fill(s, (tiku_rect_t){ bx + 1, by, 7, 2 }, ink);
        tiku_fill(s, (tiku_rect_t){ bx + 7, by + 1, 2, 10 }, ink);
        tiku_fill(s, (tiku_rect_t){ bx + 1, by + 5, 7, 2 }, ink);
        tiku_fill(s, (tiku_rect_t){ bx, by + 6, 2, 4 }, ink);
        tiku_fill(s, (tiku_rect_t){ bx + 1, by + 9, 7, 2 }, ink);
        if (index == 1) {
            tiku_fill(s, (tiku_rect_t){ bx + 7, by + 9, 4, 2 }, ink);
        }
    }
}

/** @brief Draw the family tiles, size tiles, specimen card and buttons. */
static void
draw(tiku_window_t *window, tiku_surface_t *s, tiku_rect_t content, void *ctx)
{
    tiku_trk_fonts_window_t *p = ctx;
    const tiku_font_t *plain = tiku_font_plain();
    const tiku_font_t *bold = tiku_font_bold();
    const char *status = status_text(p);
    int chosen = tiku_trk_fontprefs_chosen(&p->model, &p->offer);
    int shown = visible_families(p);
    char heading_buf[64], num[16];
    font_layout_t r;

    refit(p);
    content = tiku_window_content(window);
    r = panel_layout(content, status[0] != '\0');
    tiku_fill(s, content, TIKU_C_PANEL);

    heading(s, r.families, tiku_str("prefs.fonts.family"));
    if (p->offer.count > FAMILY_PAGE) {
        tiku_ui_button(s, r.prev, "<",
                       (p->page > 0 ? 0u : TIKU_S_DISABLED) |
                           (tiku_press_held(&p->press, FAMILY_PREV)
                                ? TIKU_S_PRESSED : 0u));
        tiku_ui_button(s, r.next, ">",
                       (p->page + FAMILY_PAGE < p->offer.count
                            ? 0u : TIKU_S_DISABLED) |
                           (tiku_press_held(&p->press, FAMILY_NEXT)
                                ? TIKU_S_PRESSED : 0u));
    }
    for (int i = 0; i < shown; i++) {
        int idx = p->page + i;
        tiku_rect_t box = cell(r.families, i, shown);
        tiku_rect_t in = tiku_inset(box, 3);
        tiku_rect_t art = { in.x, in.y + 1, in.w, 33 };
        tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, plain->height + 2 };

        tile(s, box, idx == chosen,
             tiku_press_held(&p->press, FAMILY_TILE + i));
        draw_family_glyph(s, art, idx, p->offer.dropped[idx]);
        (void)tiku_text_centered(s, plain, text, p->offer.name[idx],
                                 TIKU_C_TEXT);
    }

    snprintf(heading_buf, sizeof heading_buf, "%s (%d px)",
             tiku_str("prefs.fonts.size"), p->model.value.size);
    heading(s, r.sizes, heading_buf);
    for (int i = 0; i < SIZE_COUNT; i++) {
        tiku_rect_t box = cell(r.sizes, i, SIZE_COUNT);
        tiku_rect_t in = tiku_inset(box, 3);
        tiku_rect_t art = { in.x, in.y + 1, in.w, 33 };
        tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, plain->height + 2 };

        tile(s, box, p->model.value.size == font_sizes[i],
             tiku_press_held(&p->press, SIZE_TILE + i));
        (void)tiku_text_centered(s, tiku_font_at(font_sizes[i]), art, "Aa",
                                 TIKU_C_TEXT);
        snprintf(num, sizeof num, "%d", font_sizes[i]);
        (void)tiku_text_centered(s, plain, text, num, TIKU_C_TEXT);
    }

    heading(s, r.preview, tiku_str("prefs.fonts.preview"));
    tiku_fill(s, r.preview, TIKU_C_DOC);
    tiku_frame(s, r.preview, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    {
        tiku_rect_t title = { r.preview.x + 10, r.preview.y + 6,
                              r.preview.w - 20, bold->height + 2 };
        tiku_rect_t body = { title.x, title.y + title.h + 4,
                             title.w, plain->height + 2 };

        tiku_text_line_draw(s, title, TIKU_MEASURE_BOLD,
                            tiku_str("prefs.fonts.sample_title"), TIKU_C_TEXT);
        tiku_text_line_draw(s, body, TIKU_MEASURE_PLAIN,
                            tiku_str("prefs.fonts.sample_body"), TIKU_C_TEXT);
    }

    if (status[0] != '\0') {
        tiku_text_line_draw(s, r.status, TIKU_MEASURE_PLAIN, status,
                            TIKU_C_TEXT);
    }

    tiku_ui_button(s, r.defaults, tiku_str("button.defaults"),
                   (tiku_trk_fontprefs_defaultable(&p->model)
                        ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&p->press, DEFAULTS)
                            ? TIKU_S_PRESSED : 0u));
    tiku_ui_button(s, r.revert, tiku_str("button.revert"),
                   (tiku_trk_fontprefs_revertable(&p->model)
                        ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&p->press, REVERT)
                            ? TIKU_S_PRESSED : 0u));
}

/** @brief Identify the tile or button under (@p x, @p y), or 0. */
static int
hit_control(tiku_trk_fonts_window_t *p, tiku_rect_t content, int x, int y)
{
    font_layout_t r = panel_layout(content, status_text(p)[0] != '\0');
    int shown = visible_families(p);

    if (p->offer.count > FAMILY_PAGE) {
        if (inside(r.prev, x, y) && p->page > 0) {
            return FAMILY_PREV;
        }
        if (inside(r.next, x, y) && p->page + FAMILY_PAGE < p->offer.count) {
            return FAMILY_NEXT;
        }
    }
    for (int i = 0; i < shown; i++) {
        if (inside(cell(r.families, i, shown), x, y)) {
            return FAMILY_TILE + i;
        }
    }
    for (int i = 0; i < SIZE_COUNT; i++) {
        if (inside(cell(r.sizes, i, SIZE_COUNT), x, y)) {
            return SIZE_TILE + i;
        }
    }
    if (inside(r.defaults, x, y) && tiku_trk_fontprefs_defaultable(&p->model)) {
        return DEFAULTS;
    }
    if (inside(r.revert, x, y) && tiku_trk_fontprefs_revertable(&p->model)) {
        return REVERT;
    }
    return 0;
}

/** @brief Apply the control chosen on pointer release or key press. */
static void
activate(tiku_trk_fonts_window_t *p, int id)
{
    if (id >= FAMILY_TILE && id < FAMILY_TILE + FAMILY_PAGE) {
        int idx = p->page + (id - FAMILY_TILE);

        if (tiku_trk_fontprefs_choose(&p->model, &p->offer, idx)) {
            apply(p);
        }
        return;
    }
    if (id >= SIZE_TILE && id < SIZE_TILE + SIZE_COUNT) {
        int want = font_sizes[id - SIZE_TILE];

        if (p->model.value.size != want) {
            p->model.value.size = want;
            apply(p);
        }
        return;
    }
    if (id == FAMILY_PREV && p->page > 0) {
        p->page -= FAMILY_PAGE;
        if (p->page < 0) { p->page = 0; }
        redraw(p);
        return;
    }
    if (id == FAMILY_NEXT && p->page + FAMILY_PAGE < p->offer.count) {
        p->page += FAMILY_PAGE;
        redraw(p);
        return;
    }
    if (id == DEFAULTS) {
        tiku_trk_fontprefs_defaults(&p->model);
        reveal_chosen(p);
        apply(p);
        return;
    }
    if (id == REVERT) {
        tiku_trk_fontprefs_revert(&p->model);
        reveal_chosen(p);
        apply(p);
    }
}

/** @brief Arm controls on press, apply on release, and close on Escape. */
static int
event(tiku_window_t *window, const tiku_event_t *ev, void *ctx)
{
    tiku_trk_fonts_window_t *p = ctx;
    tiku_rect_t content = tiku_window_content(window);
    int target;

    if (ev->type == TIKU_EVENT_KEY_DOWN && ev->key == TIKU_KEY_ESCAPE) {
        tiku_trk_fonts_window_close(p);
        return 1;
    }
    target = hit_control(p, content, ev->x, ev->y);
    if (ev->type == TIKU_EVENT_POINTER_DOWN) {
        if (ev->button != 1 || target == 0) {
            return 0;
        }
        (void)tiku_press_arm(&p->press, target);
        redraw(p);
        return 1;
    }
    if (ev->type == TIKU_EVENT_POINTER_MOVE) {
        if (tiku_press_track(&p->press, target)) {
            redraw(p);
        }
        return p->press.id != 0;
    }
    if (ev->type == TIKU_EVENT_POINTER_UP && p->press.id != 0) {
        int id = tiku_press_release(&p->press, target);

        redraw(p);
        if (id != 0) {
            activate(p, id);
        }
        return 1;
    }
    return 0;
}

void
tiku_trk_fonts_window_init(tiku_trk_fonts_window_t *controller,
                           tiku_workspace_t *workspace,
                           tiku_trk_deskbar_t *deskbar,
                           tiku_store_t *store, int screen_w,
                           int screen_h, int *dirty)
{
    memset(controller, 0, sizeof *controller);
    controller->workspace = workspace;
    controller->deskbar = deskbar;
    controller->store = store;
    controller->screen_w = screen_w;
    controller->screen_h = screen_h;
    controller->dirty = dirty;
    tiku_trk_fontprefs_init(&controller->model);
}

void
tiku_trk_fonts_window_close(tiku_trk_fonts_window_t *controller)
{
    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_close(controller->workspace, controller->window);
    }
    controller->window = NULL;
    controller->press = (tiku_press_t){ 0 };
    redraw(controller);
}

void
tiku_trk_fonts_window_destroy(tiku_trk_fonts_window_t *controller)
{
    tiku_trk_fonts_window_close(controller);
}

void
tiku_trk_fonts_window_open(tiku_trk_fonts_window_t *controller)
{
    tiku_rect_t frame;

    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_activate(controller->workspace, controller->window);
        return;
    }
    (void)tiku_trk_fontprefs_load(&controller->model, controller->store);
    tiku_trk_fontprefs_mark_opened(&controller->model);
    (void)tiku_trk_fontprefs_offer(&controller->offer);
    reveal_chosen(controller);
    controller->press = (tiku_press_t){ 0 };

    frame = fitted_frame(controller, NULL);
    controller->window = tiku_workspace_open(controller->workspace,
        tiku_str("title.fonts"), frame, draw, controller, NULL);
    if (controller->window != NULL) {
        controller->window->min_width = frame.w;
        controller->window->min_height = frame.h;
        tiku_window_set_handlers(controller->window, event, NULL, NULL);
    }
    redraw(controller);
}

tiku_window_t *
tiku_trk_fonts_window_handle(tiku_trk_fonts_window_t *controller)
{
    return controller->window;
}
