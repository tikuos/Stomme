/*
 * Desktop shell and file manager.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_desktop_startup.c - Startup Preferences: whether the last
 * session's folders reopen, and which installed applications start with
 * the desktop, kept in the session store and launched after boot.
 * Offering an application to the list runs none of its code.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_shell_product.h"
#include "tiku_dialog.h"
#include "tiku_preferences_layout.h"
#include "tiku_text_layout_paint.h"
#include "tiku_trk_desktop_private.h"
#include "tiku_trk_resource_values.h"

#define START_MAX 32
#define START_PAGE 6
#define START_ATTR "Tiku:StartupV1"

/* One application's saved choice, by its install id. */
typedef struct {
    char id[96];
    unsigned char enabled;
} start_choice_t;

/* What the session store keeps under START_ATTR. */
typedef struct {
    unsigned char version, restore, fallback, count;
    start_choice_t choice[START_MAX];
} start_config_t;

/* One installed application on offer; legacy is an older id it had. */
typedef struct {
    char path[TIKU_PATH_MAX], label[96], id[96], legacy[96];
    int trusted, enabled;
} start_app_t;

struct desktop_startup {
    desktop_t *app;
    tiku_window_t *window;
    start_config_t saved;
    start_app_t items[START_MAX];
    int count, restore, fallback, page;
    tiku_dialog_t dialog;
    char status[160];
};

/** @brief The startup state, allocated on first use; NULL out of memory. */
static struct desktop_startup *start_get(desktop_t *app)
{
    if (app->startup == NULL) {
        app->startup = calloc(1, sizeof *app->startup);
        if (app->startup != NULL) {
            app->startup->app = app;
            tiku_dialog_init(&app->startup->dialog);
        }
    }
    return app->startup;
}

/** @brief The index of saved choice @p id, or -1. */
static int start_index(const start_config_t *c, const char *id)
{
    int i;
    for (i = 0; i < c->count; i++) {
        if (!strcmp(c->choice[i].id, id)) return i;
    }
    return -1;
}

/**
 * @brief Whether a saved configuration is well formed: version 1, flags of
 *        0 or 1, ids terminated, non-empty and unique.
 */
static int start_valid(const start_config_t *c)
{
    int i, j;
    if (c->version != 1 || c->restore > 1 || c->fallback > 1 ||
        c->count > START_MAX) return 0;
    for (i = 0; i < c->count; i++) {
        if (!c->choice[i].id[0] || c->choice[i].enabled > 1 ||
            !memchr(c->choice[i].id, 0, sizeof c->choice[i].id)) return 0;
        for (j = 0; j < i; j++) {
            if (!strcmp(c->choice[i].id, c->choice[j].id)) return 0;
        }
    }
    return 1;
}

/**
 * @brief Load the saved choices into the draft, or the defaults when none
 *        are valid; an application with no saved choice is on when it is
 *        trusted.
 */
static void start_load(struct desktop_startup *p)
{
    int i;
    start_config_t c;
    memset(&c, 0, sizeof c);
    if (tiku_state_read(p->app->store, TIKU_KEY_SESSION, START_ATTR,
        &c, sizeof c) != sizeof c || !start_valid(&c)) {
        memset(&c, 0, sizeof c);
        c.version = c.restore = c.fallback = 1;
    }
    p->saved = c;
    p->restore = c.restore;
    p->fallback = c.fallback;
    for (i = 0; i < p->count; i++) {
        int at = start_index(&c, p->items[i].id);
        if (at < 0 && p->items[i].legacy[0])
            at = start_index(&c, p->items[i].legacy);
        p->items[i].enabled = at < 0 ? p->items[i].trusted :
                                      c.choice[at].enabled;
    }
}

/**
 * @brief Offer an installed application to the startup list, kept sorted by
 *        id, without running its code; an id under trusted/ is on by
 *        default.
 */
void desktop_startup_offer_id(desktop_t *app, const char *path,
                             const char *label, const char *id,
                             const char *legacy)
{
    struct desktop_startup *p = start_get(app);
    start_app_t item;
    int i;
    if (p == NULL || p->count == START_MAX) return;
    memset(&item, 0, sizeof item);
    if (strlen(path) >= sizeof item.path ||
        snprintf(item.id, sizeof item.id, "%s", id) >=
        (int)sizeof item.id) return;
    for (i = 0; i < p->count; i++) {
        if (!strcmp(item.id, p->items[i].id)) return;
    }
    snprintf(item.path, sizeof item.path, "%s", path);
    snprintf(item.label, sizeof item.label, "%s", label);
    i = (int)strlen(item.label);
    if (i > 3 && !strcmp(item.label + i - 3, ".so")) {
        item.label[i - 3] = 0;
    }
    snprintf(item.legacy, sizeof item.legacy, "%s", legacy ? legacy : "");
    item.trusted = !strncmp(id, "trusted/", 8);
    for (i = p->count; i > 0 &&
         strcmp(p->items[i - 1].id, item.id) > 0; i--) {
        p->items[i] = p->items[i - 1];
    }
    p->items[i] = item;
    p->count++;
}

/** @brief Offer an application under the id @p group/<its file name>. */
void desktop_startup_offer(desktop_t *app, const char *path,
                          const char *label, const char *group)
{
    char id[96];
    const char *leaf = strrchr(path, '/');
    if (snprintf(id, sizeof id, "%s/%s", group, leaf ? leaf + 1 : path) <
        (int)sizeof id)
        desktop_startup_offer_id(app, path, label, id, NULL);
}

/**
 * @brief Load the startup choices, set @p restore and @p fallback from
 *        them, and, unless @p safe_mode, start every application that is
 *        on.
 */
void desktop_startup_run(desktop_t *app, int safe_mode,
                        int *restore, int *fallback)
{
    struct desktop_startup *p = start_get(app);
    int i;
    *restore = *fallback = 1;
    if (p == NULL) return;
    start_load(p);
    *restore = p->restore;
    *fallback = p->fallback;
    for (i = 0; !safe_mode && i < p->count; i++) {
        start_app_t *a = &p->items[i];
        if (!a->enabled) continue;
        tiku_trk_db_pick_t pick = { .what = TIKU_TRK_DB_LAUNCH_APP };
        snprintf(pick.path, sizeof pick.path, "%s", a->path);
        deskbar_pick_dispatch(app, &pick, 0, 0);
    }
}

/**
 * @brief Save the draft, keeping the choices of applications not installed
 *        now.
 * @return 1 when saved; 0 with the reason in the status line.
 */
static int start_save(struct desktop_startup *p)
{
    start_config_t c = p->saved;
    int i;
    c.restore = (unsigned char)p->restore;
    c.fallback = (unsigned char)p->fallback;
    for (i = 0; i < p->count; i++) {
        int at = start_index(&c, p->items[i].id);
        if (at < 0 && p->items[i].legacy[0])
            at = start_index(&c, p->items[i].legacy);
        if (at < 0) {
            if (c.count == START_MAX) {
                snprintf(p->status, sizeof p->status,
                         "Startup list is full; changes were not saved.");
                return 0;
            }
            at = c.count++;
        }
        snprintf(c.choice[at].id, sizeof c.choice[at].id, "%s",
                 p->items[i].id);
        c.choice[at].enabled = (unsigned char)p->items[i].enabled;
    }
    if (tiku_state_write(p->app->store, TIKU_KEY_SESSION, START_ATTR,
                        &c, sizeof c) < 0 ||
        tiku_store_flush(p->app->store) < 0) {
        (void)tiku_state_write(p->app->store, TIKU_KEY_SESSION,
                              START_ATTR, &p->saved, sizeof p->saved);
        snprintf(p->status, sizeof p->status,
                 "Could not save startup settings. Please try again.");
        return 0;
    }
    p->saved = c;
    return 1;
}

/** @brief Startup panel metrics and tile grid geometry. */
#define START_WIN_W 430
#define START_PAD 12
#define START_GAP 6
#define START_COLS 3
#define START_GRID_ROWS 2

typedef struct {
    tiku_rect_t session, restore, fallback, grid;
    tiku_rect_t previous, next, status, clear, cancel, save;
    int rows; /**< visible app tiles on each page */
} start_layout_t;

/** @brief Divide @p row into equal cells separated by START_GAP. */
static tiku_rect_t start_cell(tiku_rect_t row, int i, int count)
{
    int stride = row.w + START_GAP;
    int x = stride * i / count;

    return (tiku_rect_t){
        row.x + x, row.y, stride * (i + 1) / count - x - START_GAP, row.h
    };
}

/** @brief Centre a rectangle of (@p w, @p h) inside @p box. */
static tiku_rect_t start_center(tiku_rect_t box, int w, int h)
{
    return (tiku_rect_t){
        box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h
    };
}

/** @brief The window's layout, shared by drawing and input. */
static start_layout_t start_layout(tiku_rect_t c, int app_count, int has_status)
{
    start_layout_t l;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int tile_h = 36 + plain + 10;
    int btn_h = tiku_ui_button_h();
    int x = c.x + START_PAD;
    int width = c.w - 2 * START_PAD;
    int y = c.y + START_PAD + bold + 4;
    int grid_rows = app_count > START_COLS ? START_GRID_ROWS : 1;

    l.session = (tiku_rect_t){ x, y, width, tile_h };
    l.restore = start_cell(l.session, 0, 2);
    l.fallback = start_cell(l.session, 1, 2);
    y += l.session.h + START_PAD;
    l.previous = (tiku_rect_t){ x + width - 48, y - 2, 22, bold + 4 };
    l.next = (tiku_rect_t){ x + width - 22, y - 2, 22, bold + 4 };
    y += bold + 4;
    l.rows = START_COLS * START_GRID_ROWS;
    l.grid = (tiku_rect_t){
        x, y, width,
        app_count > 0 ? grid_rows * tile_h + (grid_rows - 1) * START_GAP
                      : plain + 20
    };
    y += l.grid.h + (has_status ? 6 : START_PAD);
    l.status = (tiku_rect_t){ x, y, width, has_status ? plain + 4 : 0 };
    if (has_status) {
        y += l.status.h + 6;
    }
    tiku_preferences_action_t utility = { "Clear", 76 };
    tiku_preferences_action_t actions[] = { { "Cancel", 82 }, { "Save", 82 } };
    tiku_rect_t buttons[2];
    (void)tiku_preferences_actions((tiku_rect_t){ x, y, width, btn_h },
        &utility, actions, 2, START_GAP, &l.clear, buttons);
    l.cancel = buttons[0];
    l.save = buttons[1];
    return l;
}

/** @brief Tile rectangle for visible app slot @p visible on the current page. */
static tiku_rect_t start_app_tile(start_layout_t l, int visible)
{
    int plain = tiku_font_plain()->height;
    int tile_h = 36 + plain + 10;
    int row = visible / START_COLS;
    int col = visible % START_COLS;
    tiku_rect_t band = { l.grid.x, l.grid.y + row * (tile_h + START_GAP),
                         l.grid.w, tile_h };

    return start_cell(band, col, START_COLS);
}

enum { START_PREVIOUS = 40, START_NEXT, START_CLEAR, START_CANCEL, START_SAVE };

/** @brief Register the current page's controls, in focus order. */
static void start_controls(struct desktop_startup *p, start_layout_t l)
{
    tiku_dialog_begin(&p->dialog, START_SAVE, START_CANCEL);
    tiku_dialog_add(&p->dialog, 0, l.restore, TIKU_DIALOG_TOGGLE, 1);
    tiku_dialog_add(&p->dialog, 1, l.fallback, TIKU_DIALOG_TOGGLE, 1);
    for (int i = p->page; i < p->count && i < p->page + l.rows; i++)
        tiku_dialog_add(&p->dialog, i + 2, start_app_tile(l, i - p->page),
                        TIKU_DIALOG_TOGGLE, 1);
    if (p->count > l.rows) {
        tiku_dialog_add(&p->dialog, START_PREVIOUS, l.previous,
                        TIKU_DIALOG_BUTTON, p->page > 0);
        tiku_dialog_add(&p->dialog, START_NEXT, l.next, TIKU_DIALOG_BUTTON,
                        p->page + l.rows < p->count);
    }
    tiku_dialog_add(&p->dialog, START_CLEAR, l.clear, TIKU_DIALOG_BUTTON, 1);
    tiku_dialog_add(&p->dialog, START_CANCEL, l.cancel, TIKU_DIALOG_BUTTON, 1);
    tiku_dialog_add(&p->dialog, START_SAVE, l.save, TIKU_DIALOG_BUTTON, 1);
    tiku_dialog_end(&p->dialog);
}

/** @brief A control's drawing flags: focused, pressed. */
static unsigned start_flags(struct desktop_startup *p, int id)
{
    return (tiku_dialog_focused(&p->dialog, id) ? TIKU_S_FOCUS : 0) |
           (tiku_dialog_pressed(&p->dialog, id) ? TIKU_S_PRESSED : 0);
}

/** @brief Draw the selection border and pressed face of a startup tile. */
static void start_tile(tiku_surface_t *s, tiku_rect_t r, int on, int focused,
                       int held)
{
    tiku_fill(s, r, on ? TIKU_C_SELECT : TIKU_C_PANEL);
    tiku_frame(s, r, (on || focused) ? TIKU_C_FOCUS
                                     : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    tiku_fill(s, tiku_inset(r, 3), held ? TIKU_C_PANEL : TIKU_C_DOC);
}

/** @brief Draw a section heading directly above @p row. */
static void start_heading(tiku_surface_t *s, tiku_rect_t row, const char *label)
{
    const tiku_font_t *bold = tiku_font_bold();

    tiku_text(s, bold, row.x, row.y - 4 - bold->height + bold->ascent,
              label, TIKU_C_TEXT);
}

/** @brief Draw two windows with a reopen arrow for Restore folders. */
static void start_restore_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = start_center(art, 42, 26);
    tiku_rgb_t row_ink = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);
    tiku_rect_t w1 = { g.x, g.y + 4, 24, 17 };
    tiku_rect_t w2 = { g.x + 14, g.y + 8, 26, 17 };

    tiku_fill(s, (tiku_rect_t){ g.x, g.y, 11, 5 }, TIKU_C_TAB_IDLE);
    tiku_frame(s, (tiku_rect_t){ g.x, g.y, 11, 5 }, TIKU_C_TEXT);
    tiku_fill(s, w1, TIKU_C_PANEL);
    tiku_frame(s, w1, TIKU_C_TEXT);

    tiku_fill(s, (tiku_rect_t){ w2.x, w2.y - 4, 13, 5 }, TIKU_C_TAB);
    tiku_frame(s, (tiku_rect_t){ w2.x, w2.y - 4, 13, 5 }, TIKU_C_TEXT);
    tiku_fill(s, w2, TIKU_C_DOC);
    tiku_frame(s, w2, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ w2.x + 4, w2.y + 5, 14, 2 }, row_ink);
    tiku_fill(s, (tiku_rect_t){ w2.x + 4, w2.y + 10, 10, 2 }, row_ink);
}

/** @brief Draw a folder on a desktop screen for Default folders. */
static void start_default_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = start_center(art, 38, 26);
    tiku_rect_t in = tiku_inset(g, 1);

    tiku_fill(s, g, TIKU_C_BACKDROP);
    tiku_frame(s, g, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ in.x + 9, in.y + 5, 8, 3 }, TIKU_C_TAB);
    tiku_fill(s, (tiku_rect_t){ in.x + 9, in.y + 8, 18, 11 }, TIKU_C_TAB);
    tiku_frame(s, (tiku_rect_t){ in.x + 9, in.y + 8, 18, 11 }, TIKU_C_TEXT);
}

/**
 * @brief Draw the window: session tiles, application icon tiles and buttons.
 */
static void start_draw(tiku_window_t *w, tiku_surface_t *s,
                       tiku_rect_t c, void *ctx)
{
    struct desktop_startup *p = ctx;
    const tiku_font_t *f = tiku_font_plain();
    start_layout_t l = start_layout(c, p->count, p->status[0] != '\0');
    int i;
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL);
    (void)w;
    start_controls(p, l);
    tiku_fill(s, c, TIKU_C_PANEL);

    start_heading(s, l.session, "Session");
    {
        tiku_rect_t in = tiku_inset(l.restore, 3);
        tiku_rect_t art = { in.x, in.y + 2, in.w, 32 };
        tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, f->height + 4 };

        start_tile(s, l.restore, p->restore,
                   tiku_dialog_focused(&p->dialog, 0),
                   tiku_dialog_pressed(&p->dialog, 0));
        start_restore_glyph(s, art);
        (void)tiku_text_centered(s, f, text, "Restore folders", TIKU_C_TEXT);

        in = tiku_inset(l.fallback, 3);
        art = (tiku_rect_t){ in.x, in.y + 2, in.w, 32 };
        text = (tiku_rect_t){ in.x + 2, in.y + 34, in.w - 4, f->height + 4 };
        start_tile(s, l.fallback, p->fallback,
                   tiku_dialog_focused(&p->dialog, 1),
                   tiku_dialog_pressed(&p->dialog, 1));
        start_default_glyph(s, art);
        (void)tiku_text_centered(s, f, text, "Default folders", TIKU_C_TEXT);
    }

    start_heading(s, l.grid, "Applications");
    if (p->count > l.rows) {
        tiku_ui_button(s, l.previous, "<", start_flags(p, START_PREVIOUS) |
                       (p->page ? 0 : TIKU_S_DISABLED));
        tiku_ui_button(s, l.next, ">",
            start_flags(p, START_NEXT) |
            (p->page + l.rows < p->count ? 0 : TIKU_S_DISABLED));
    }
    if (!p->count) {
        tiku_fill(s, l.grid, TIKU_C_DOC);
        tiku_frame(s, l.grid, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
        (void)tiku_text_centered(s, f, l.grid, "No applications", quiet);
    } else {
        for (i = p->page; i < p->count && i < p->page + l.rows; i++) {
            tiku_rect_t r = start_app_tile(l, i - p->page);
            tiku_rect_t in = tiku_inset(r, 3);
            tiku_rect_t art = { in.x, in.y + 2, in.w, 32 };
            tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, f->height + 4 };
            const char *icon = "application";

            start_tile(s, r, p->items[i].enabled,
                       tiku_dialog_focused(&p->dialog, i + 2),
                       tiku_dialog_pressed(&p->dialog, i + 2));
            for (int k = 0; k < p->app->apps.count; k++) {
                const tiku_trk_app_t *a = &p->app->apps.app[k];
                if (!strcmp(a->module, p->items[i].path) && a->icon[0])
                    icon = a->icon;
            }
            if (!tiku_icon_paint(s, icon, art.x + (art.w - 24) / 2,
                                 art.y + (art.h - 24) / 2, 24))
                (void)tiku_icon_paint(s, "application",
                                      art.x + (art.w - 24) / 2,
                                      art.y + (art.h - 24) / 2, 24);
            if (tiku_text_width(f, p->items[i].label) <= text.w)
                (void)tiku_text_centered(s, f, text, p->items[i].label,
                                         TIKU_C_TEXT);
            else
                tiku_text_line_draw(s, text, TIKU_MEASURE_PLAIN,
                                    p->items[i].label, TIKU_C_TEXT);
        }
    }
    if (p->status[0] != '\0') {
        tiku_text_line_draw(s, l.status, TIKU_MEASURE_PLAIN, p->status, quiet);
    }
    tiku_ui_button(s, l.clear, "Clear", start_flags(p, START_CLEAR));
    tiku_ui_button(s, l.cancel, "Cancel", start_flags(p, START_CANCEL));
    tiku_ui_button(s, l.save, "Save",
                   TIKU_S_DEFAULT | start_flags(p, START_SAVE));
}

/** @brief Toggle draft choice @p id. */
static void start_toggle(struct desktop_startup *p, int id)
{
    if (id == 0) p->restore = !p->restore;
    else if (id == 1) p->fallback = !p->fallback;
    else p->items[id - 2].enabled = !p->items[id - 2].enabled;
}

/**
 * @brief The window's input: its controls, by pointer or keyboard; Cmd-S
 *        saves and Cmd-W cancels.
 */
static int start_event(tiku_window_t *w, const tiku_event_t *ev, void *ctx)
{
    struct desktop_startup *p = ctx;
    tiku_rect_t c = tiku_window_content(w);
    start_layout_t l = start_layout(c, p->count, p->status[0] != '\0');
    int id;
    start_controls(p, l);
    id = tiku_dialog_event(&p->dialog, ev).activated;
    if (id >= 0) p->status[0] = '\0';
    if (ev->type == TIKU_EVENT_KEY_DOWN && (ev->modifiers & TIKU_MOD_CMD)) {
        if (ev->key == 's') id = START_SAVE;
        if (ev->key == 'w') id = START_CANCEL;
    }
    if (id >= 0 && id < p->count + 2) start_toggle(p, id);
    if (id == START_PREVIOUS) p->page = p->page > l.rows ? p->page - l.rows : 0;
    if (id == START_NEXT) p->page += l.rows;
    if (id == START_CLEAR) {
        p->restore = p->fallback = 0;
        for (int i = 0; i < p->count; i++) p->items[i].enabled = 0;
    }
    if (id == START_CANCEL || (id == START_SAVE && start_save(p)))
        desktop_startup_close(p->app);
    desktop_damage_all(p->app);
    return 1;
}

/** @brief The Startup Preferences window, or NULL. */
tiku_window_t *desktop_startup_handle(desktop_t *app)
{
    return app->startup ? app->startup->window : NULL;
}

/** @brief Close without saving pending changes. */
void desktop_startup_close(desktop_t *app)
{
    tiku_window_t *w = desktop_startup_handle(app);
    if (app->prefs_track == w) app->prefs_track = NULL;
    if (w != NULL && w->open) tiku_workspace_close(app->desk, w);
    if (app->startup != NULL) app->startup->window = NULL;
    desktop_damage_all(app);
}

/** @brief Open Startup Preferences on the saved choices, or raise the
 *         window when it is open. */
void desktop_startup_open(desktop_t *app)
{
    struct desktop_startup *p = start_get(app);
    tiku_rect_t r;
    start_layout_t l;
    if (p == NULL) return;
    if (p->window != NULL && p->window->open) {
        tiku_workspace_activate(app->desk, p->window);
        return;
    }
    start_load(p);
    p->page = 0;
    tiku_dialog_init(&p->dialog);
    p->status[0] = 0;
    r.w = START_WIN_W;
    l = start_layout((tiku_rect_t){ 0, 0, r.w - TIKU_WINDOW_BORDER * 2, 0 },
                     p->count, 0);
    r.h = l.save.y + l.save.h + START_PAD + tiku_window_tab_h() +
          2 * TIKU_WINDOW_BORDER;
    r.x = (app->surf->w - r.w) / 2;
    r.y = (app->surf->h - r.h) / 3;
    r = tiku_trk_deskbar_fit_panel(app->deskbar, app->surf->w, app->surf->h, r);
    p->window = tiku_workspace_open(app->desk, "Startup Preferences", r,
                                    start_draw, p, NULL);
    if (p->window != NULL) {
        p->window->min_width = r.w;
        p->window->min_height = r.h;
        tiku_window_set_handlers(p->window, start_event, NULL, NULL);
    }
    desktop_damage_all(app);
}

/** @brief Release the startup catalog and its window. */
void desktop_startup_destroy(desktop_t *app)
{
    desktop_startup_close(app);
    free(app->startup);
    app->startup = NULL;
}

/** @brief Return the native startup catalog count, or zero without its owner.
 */
int desktop_startup_count(const desktop_t *app)
{
    return app->startup ? app->startup->count : 0;
}

/** @brief Copy a native startup policy or application row as an owned typed
 * object.
 */
tiku_msg_t *desktop_startup_observe(desktop_t *app, int index)
{
    struct desktop_startup *p = app->startup;
    tiku_msg_t *out = trk_value_container("object"); int bad = 0;
    if (!p || index > p->count) { tiku_msg_free(out); return NULL; }
    if (index <= 0) {
        bad |= trk_value_member(
            out, "kind",
            tiku_resource_value_string(TIKU_RESOURCE_TEXT, "policy"));
        bad |= trk_value_member(out, "restore_folders",
                                tiku_resource_value_integer(
                                    TIKU_RESOURCE_BOOLEAN, p->saved.restore));
        bad |= trk_value_member(out, "fallback_folders",
                                tiku_resource_value_integer(
                                    TIKU_RESOURCE_BOOLEAN, p->saved.fallback));
        bad |= trk_value_member(
            out, "application_count",
            tiku_resource_value_integer(TIKU_RESOURCE_INTEGER, p->count));
        if (index < 0) {
            bad |= trk_value_member(
                out, "safe_mode_at_boot",
                tiku_resource_value_integer(TIKU_RESOURCE_BOOLEAN,
                                            app->resource_safe_mode));
            bad |= trk_value_member(
                out, "restore_at_boot",
                tiku_resource_value_integer(TIKU_RESOURCE_BOOLEAN,
                                            app->resource_boot_restore));
            bad |= trk_value_member(
                out, "fallback_at_boot",
                tiku_resource_value_integer(TIKU_RESOURCE_BOOLEAN,
                                            app->resource_boot_fallback));
        }
    } else {
        start_app_t *a = &p->items[index - 1];
        int at = start_index(&p->saved, a->id);
        if (at < 0 && a->legacy[0]) at = start_index(&p->saved,a->legacy);
        bad |= trk_value_member(
            out, "kind",
            tiku_resource_value_string(TIKU_RESOURCE_TEXT, "application"));
        bad |= trk_value_member(
            out, "id", tiku_resource_value_string(TIKU_RESOURCE_TEXT, a->id));
        bad |= trk_value_member(
            out, "label",
            tiku_resource_value_string(TIKU_RESOURCE_TEXT, a->label));
        bad |= trk_value_member(
            out, "path",
            tiku_resource_value_string(TIKU_RESOURCE_TEXT, a->path));
        bad |= trk_value_member(
            out, "trusted",
            tiku_resource_value_integer(TIKU_RESOURCE_BOOLEAN, a->trusted));
        bad |= trk_value_member(
            out, "enabled",
            tiku_resource_value_integer(TIKU_RESOURCE_BOOLEAN,
                                        at < 0 ? a->trusted
                                               : p->saved.choice[at].enabled));
    }
    if (bad) { tiku_msg_free(out); return NULL; }
    return out;
}
