/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_desktop_associations.c - the File Associations window: for each
 * file type, the application that opens it, edited as a draft that only
 * Save writes to the store.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_dialog.h"
#include "tiku_preferences_layout.h"
#include "tiku_text_layout_paint.h"
#include "tiku_trk_associations.h"
#include "tiku_trk_desktop_private.h"

#define ASSOC_PAGE 5
#define ASSOC_WIN_W 520
#define ASSOC_PAD 12
#define ASSOC_GAP 8
enum { ASSOC_APP = 200, ASSOC_PREV = 300, ASSOC_NEXT,
       ASSOC_APP_PREV, ASSOC_APP_NEXT, ASSOC_CANCEL, ASSOC_SAVE };

struct desktop_associations {
    desktop_t *app;
    tiku_window_t *window;
    tiku_trk_associations_t model;
    tiku_dialog_t dialog;
    tiku_trk_cand_t candidates[TIKU_TRK_APP_MAX];
    int selected, page, app_page, count, saving;
    unsigned generation, submitted_generation;
    char status[160];
};

typedef struct {
    tiku_rect_t types, apps, previous, next, app_previous, app_next;
    tiku_rect_t detail, status, cancel, save;
    int rows; /**< visible list rows on each page */
} assoc_layout_t;

/** @brief Row height for icon-backed file type and application cards. */
static int assoc_row_h(void)
{
    int h = tiku_font_plain()->height + 16;

    return h < 30 ? 30 : h;
}

/** @brief The window's layout, scaled to the font; painting and input
 *         share it. */
static assoc_layout_t assoc_layout(tiku_rect_t c)
{
    assoc_layout_t l;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int row = assoc_row_h(), bh = tiku_ui_button_h();
    int width = c.w - 2 * ASSOC_PAD;
    int half = (width - ASSOC_GAP) / 2;
    int top = c.y + ASSOC_PAD + bold + 6;
    int overhead = (top - c.y) + 8 + plain + 8 + bh + ASSOC_PAD;

    l.rows = ASSOC_PAGE;
    if (c.h > 0 && c.h < overhead + l.rows * row + 8) {
        l.rows = (c.h - overhead - 8) / row;
        if (l.rows < 1) l.rows = 1;
    }
    l.types = (tiku_rect_t){ c.x + ASSOC_PAD, top, half, l.rows * row + 8 };
    l.apps = (tiku_rect_t){ l.types.x + half + ASSOC_GAP, top,
                            width - half - ASSOC_GAP, l.types.h };
    l.previous = (tiku_rect_t){ l.types.x + l.types.w - 48,
                                c.y + ASSOC_PAD - 2, 22, bold + 4 };
    l.next = (tiku_rect_t){ l.types.x + l.types.w - 22,
                            c.y + ASSOC_PAD - 2, 22, bold + 4 };
    l.app_previous = (tiku_rect_t){ l.apps.x + l.apps.w - 48,
                                    c.y + ASSOC_PAD - 2, 22, bold + 4 };
    l.app_next = (tiku_rect_t){ l.apps.x + l.apps.w - 22,
                                c.y + ASSOC_PAD - 2, 22, bold + 4 };
    l.detail = (tiku_rect_t){ c.x + ASSOC_PAD, l.types.y + l.types.h + 8,
                              width, plain + 4 };
    l.status = l.detail;
    tiku_preferences_action_t actions[] = { { "Cancel", 82 }, { "Save", 82 } };
    tiku_rect_t buttons[2];
    (void)tiku_preferences_actions(
        (tiku_rect_t){ c.x + ASSOC_PAD, l.detail.y + l.detail.h + 8,
                       width, bh },
        NULL, actions, 2, 8, NULL, buttons);
    l.cancel = buttons[0];
    l.save = buttons[1];
    return l;
}

/** @brief Row @p i of a list, inset from the list's bevel. */
static tiku_rect_t assoc_row(tiku_rect_t list, int i)
{
    int rh = assoc_row_h();

    return (tiku_rect_t){ list.x + 4, list.y + 4 + i * rh, list.w - 8, rh };
}

/** @brief Pick a built-in icon name for MIME type @p mime. */
static const char *assoc_type_icon(const char *mime)
{
    if (mime == NULL) return "file";
    if (!strncmp(mime, "text/", 5)) return "text_file";
    if (!strncmp(mime, "image/", 6)) return "image_viewer";
    if (!strncmp(mime, "audio/", 6)) return "sound_recorder";
    if (!strcmp(mime, "application/pdf")) return "pdf_viewer";
    if (!strcmp(mime, "application/zip") ||
        !strcmp(mime, "application/gzip") ||
        !strcmp(mime, "application/x-tar"))
        return "archive_file";
    return "file";
}

/** @brief Paint icon @p name, falling back to @p fallback if unregistered. */
static void assoc_paint_icon(tiku_surface_t *s, const char *name,
                             const char *fallback, int x, int y, int size)
{
    if (!tiku_icon_paint(s, name, x, y, size))
        (void)tiku_icon_paint(s, fallback, x, y, size);
}

/** @brief Fill p->candidates with the applications that can open the
 *         selected type, from their declared capabilities, and go back to
 *         the first page of them. */
static void assoc_candidates(struct desktop_associations *p)
{
    p->count = 0; p->app_page = 0;
    if (!p->model.count) return;
    const char *type = p->model.row[p->selected].type;
    p->count = tiku_trk_launch_candidates(&p->app->apps, &type, 1, NULL,
                                         p->candidates, TIKU_TRK_APP_MAX);
}

/** @brief Register all visible controls for release-to-activate and Tab. */
static void assoc_controls(struct desktop_associations *p, assoc_layout_t l)
{
    tiku_dialog_begin(&p->dialog, ASSOC_SAVE, ASSOC_CANCEL);
    for (int i = p->page; i < p->model.count && i < p->page + l.rows; i++)
        tiku_dialog_add(&p->dialog, i, assoc_row(l.types, i - p->page),
                        TIKU_DIALOG_TOGGLE, 1);
    for (int i = p->app_page; i <= p->count &&
         i < p->app_page + l.rows && p->model.count; i++)
        tiku_dialog_add(&p->dialog, ASSOC_APP + i,
            assoc_row(l.apps, i - p->app_page), TIKU_DIALOG_TOGGLE, 1);
    if (p->model.count > l.rows) {
        tiku_dialog_add(&p->dialog, ASSOC_PREV, l.previous,
                        TIKU_DIALOG_BUTTON, p->page > 0);
        tiku_dialog_add(&p->dialog, ASSOC_NEXT, l.next, TIKU_DIALOG_BUTTON,
                        p->page + l.rows < p->model.count);
    }
    if (p->count + 1 > l.rows) {
        tiku_dialog_add(&p->dialog, ASSOC_APP_PREV, l.app_previous,
                        TIKU_DIALOG_BUTTON, p->app_page > 0);
        tiku_dialog_add(&p->dialog, ASSOC_APP_NEXT, l.app_next,
                        TIKU_DIALOG_BUTTON, p->app_page + l.rows <= p->count);
    }
    tiku_dialog_add(&p->dialog, ASSOC_CANCEL, l.cancel, TIKU_DIALOG_BUTTON, 1);
    tiku_dialog_add(&p->dialog, ASSOC_SAVE, l.save, TIKU_DIALOG_BUTTON,
                    tiku_trk_associations_changed(&p->model));
    tiku_dialog_end(&p->dialog);
}

/** @brief A control's drawing flags: focused, pressed, disabled. */
static unsigned assoc_flags(struct desktop_associations *p, int id)
{
    unsigned flags = tiku_dialog_focused(&p->dialog, id) ? TIKU_S_FOCUS : 0;
    if (tiku_dialog_pressed(&p->dialog, id)) flags |= TIKU_S_PRESSED;
    for (int i = 0; i < p->dialog.count; i++)
        if (p->dialog.control[i].id == id && !p->dialog.control[i].enabled)
            flags |= TIKU_S_DISABLED;
    return flags;
}

/** @brief Paint one line of text, clipped to @p r. */
static void assoc_line(tiku_surface_t *s, tiku_rect_t r, const char *text,
                        tiku_rgb_t color)
{
    tiku_text_line_draw(s, r, TIKU_MEASURE_PLAIN, text, color);
}

/** @brief Draw the active status or selected MIME type in the compact footer. */
static void assoc_detail(struct desktop_associations *p, tiku_surface_t *s,
                         assoc_layout_t l)
{
    tiku_rgb_t quiet = tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL);
    char text[180];

    if (p->status[0] != '\0') {
        assoc_line(s, l.detail, p->status, TIKU_C_TEXT);
        return;
    }
    if (!p->model.count) {
        assoc_line(s, l.detail, "No document applications installed.", quiet);
        return;
    }
    tiku_trk_association_t *r = &p->model.row[p->selected];
    int available = !r->chosen[0];
    for (int i = 0; i < p->count; i++)
        available |= !strcmp(r->chosen, p->candidates[i].app->name);
    if (!available) {
        snprintf(text, sizeof text, "Unavailable: %.47s (using Automatic)",
                 r->chosen);
        assoc_line(s, l.detail, text, TIKU_C_TEXT);
        return;
    }
    assoc_line(s, l.detail, r->type, quiet);
}

/** @brief Reconcile saved values for rows without a pending draft change. */
static void assoc_sync(struct desktop_associations *p);

/**
 * @brief Draw the window: icon-backed file types beside visual application
 *        cards, paging buttons when needed, Cancel and Save.
 */
static void assoc_draw(tiku_window_t *w, tiku_surface_t *s,
                       tiku_rect_t c, void *ctx)
{
    struct desktop_associations *p = ctx;
    assoc_layout_t l = assoc_layout(c);
    const tiku_font_t *bold = tiku_font_bold();
    (void)w;
    assoc_sync(p);
    assoc_controls(p, l);
    tiku_fill(s, c, TIKU_C_PANEL);
    tiku_text(s, bold, l.types.x,
              l.types.y - 6 - bold->height + bold->ascent,
              "File types", TIKU_C_TEXT);
    tiku_text(s, bold, l.apps.x,
              l.apps.y - 6 - bold->height + bold->ascent,
              "Opens with", TIKU_C_TEXT);
    if (p->model.count > l.rows) {
        tiku_ui_button(s, l.previous, "<", assoc_flags(p, ASSOC_PREV));
        tiku_ui_button(s, l.next, ">", assoc_flags(p, ASSOC_NEXT));
    }
    if (p->count + 1 > l.rows) {
        tiku_ui_button(s, l.app_previous, "<", assoc_flags(p, ASSOC_APP_PREV));
        tiku_ui_button(s, l.app_next, ">", assoc_flags(p, ASSOC_APP_NEXT));
    }
    tiku_fill(s, l.types, TIKU_C_DOC);
    tiku_frame(s, l.types, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    tiku_fill(s, l.apps, TIKU_C_DOC);
    tiku_frame(s, l.apps, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    for (int i = p->page; i < p->model.count && i < p->page + l.rows; i++) {
        tiku_rect_t r = assoc_row(l.types, i - p->page);
        tiku_rect_t text = { r.x + 28, r.y, r.w - 32, r.h };
        int sel = (i == p->selected);

        if (sel) tiku_fill(s, r, TIKU_C_SELECT);
        assoc_paint_icon(s, assoc_type_icon(p->model.row[i].type), "file",
                         r.x + 6, r.y + (r.h - 16) / 2, 16);
        assoc_line(s, text, p->model.row[i].label,
                   sel ? TIKU_C_SELTEXT : TIKU_C_TEXT);
        if (tiku_dialog_focused(&p->dialog, i))
            tiku_frame(s, tiku_inset(r, 1), TIKU_C_FOCUS);
    }
    for (int i = p->app_page; i <= p->count &&
         i < p->app_page + l.rows && p->model.count; i++) {
        tiku_rect_t r = assoc_row(l.apps, i - p->app_page);
        tiku_rect_t card = tiku_inset(r, 2);
        const char *chosen = p->model.row[p->selected].chosen;
        const char *name = i ? p->candidates[i - 1].app->name : "";
        const char *icon = (i && p->candidates[i - 1].app->icon[0])
                               ? p->candidates[i - 1].app->icon
                               : (!i && p->count && p->candidates[0].app->icon[0])
                                     ? p->candidates[0].app->icon
                                     : "application";
        int active = !strcmp(chosen, name);
        int held = tiku_dialog_pressed(&p->dialog, ASSOC_APP + i);
        int focused = tiku_dialog_focused(&p->dialog, ASSOC_APP + i);
        char label[80];

        snprintf(label, sizeof label, i ? "%s" : "Auto (%s)",
            i ? name : p->count ? p->candidates[0].app->name : "none");
        tiku_fill(s, card, active ? TIKU_C_SELECT : TIKU_C_PANEL);
        tiku_frame(s, card, (active || focused) ? TIKU_C_FOCUS
                                                : tiku_tint(TIKU_C_PANEL,
                                                            TIKU_DARKEN_2));
        tiku_fill(s, tiku_inset(card, 2), held ? TIKU_C_PANEL : TIKU_C_DOC);
        assoc_paint_icon(s, icon, "application",
                         card.x + 6, card.y + (card.h - 16) / 2, 16);
        assoc_line(s, (tiku_rect_t){ card.x + 26, card.y, card.w - 30, card.h },
                   label, TIKU_C_TEXT);
    }
    assoc_detail(p, s, l);
    tiku_ui_button(s, l.cancel, "Cancel", assoc_flags(p, ASSOC_CANCEL));
    {
        unsigned sf = assoc_flags(p, ASSOC_SAVE);
        if (!(sf & TIKU_S_DISABLED)) sf |= TIKU_S_DEFAULT;
        tiku_ui_button(s, l.save, "Save", sf);
    }
}

/** @brief Reconcile clean rows with saved values while preserving unsaved
 * draft preconditions.
 */
static void assoc_sync(struct desktop_associations *p)
{
    int i;
    if (p->saving) return;
    for (i = 0; i < p->model.count; i++) {
        tiku_trk_association_t *row = &p->model.row[i];
        if (!strcmp(row->saved, row->chosen)) {
            tiku_trk_launch_preferred(p->app->store, row->type, row->saved,
                                      sizeof row->saved);
            strcpy(row->chosen, row->saved);
        }
    }
}

/** @brief Close the submitted draft after persistence, or retain it with its
 * error.
 */
static void assoc_saved(void *context, tiku_resource_error_t error)
{
    struct desktop_associations *p = context;
    p->saving = 0;
    if (p->generation != p->submitted_generation) return;
    if (!error) desktop_associations_close(p->app);
    else
        snprintf(
            p->status, sizeof p->status,
            error == TIKU_RESOURCE_STALE
                ? "Associations changed. Reopen this window before saving."
            : error == TIKU_RESOURCE_UNKNOWN_OUTCOME
                ? "The save outcome is uncertain. Reopen to check the saved associations."
                : "Could not save. Your previous associations are unchanged.");
    desktop_damage_all(p->app);
}

/** @brief Mouse and keyboard edit a draft; only Save changes associations. */
static int assoc_event(tiku_window_t *w, const tiku_event_t *ev, void *ctx)
{
    struct desktop_associations *p = ctx;
    assoc_layout_t l = assoc_layout(tiku_window_content(w));
    assoc_controls(p, l);
    int id = tiku_dialog_event(&p->dialog, ev).activated;
    if (ev->type == TIKU_EVENT_KEY_DOWN && (ev->modifiers & TIKU_MOD_CMD)) {
        if (ev->key == 's') id = ASSOC_SAVE;
        if (ev->key == 'w' || ev->key == 'q') id = ASSOC_CANCEL;
    }
    if (p->saving) {
        if (id == ASSOC_CANCEL) desktop_associations_close(p->app);
        return 1;
    }
    if (id >= 0 && id < p->model.count) {
        p->selected = id; assoc_candidates(p);
    } else if (id >= ASSOC_APP && id <= ASSOC_APP + p->count &&
               p->model.count) {
        int i = id - ASSOC_APP;
        snprintf(p->model.row[p->selected].chosen,
            sizeof p->model.row[p->selected].chosen, "%s",
            i ? p->candidates[i - 1].app->name : "");
        p->status[0] = 0;
    }
    if (id == ASSOC_PREV) p->page = p->page > l.rows ? p->page - l.rows : 0;
    if (id == ASSOC_NEXT) p->page += l.rows;
    if (id == ASSOC_APP_PREV) p->app_page = p->app_page > l.rows ? p->app_page - l.rows : 0;
    if (id == ASSOC_APP_NEXT) p->app_page += l.rows;
    if (id == ASSOC_CANCEL) desktop_associations_close(p->app);
    if (id == ASSOC_SAVE && tiku_trk_associations_changed(&p->model)) {
        if (p->app->catalog_settings) {
            if (!tiku_trk_catalog_settings_submit(p->app->catalog_settings,
                                                  &p->model, assoc_saved, p)) {
                p->saving = 1; p->submitted_generation = p->generation;
                snprintf(p->status, sizeof p->status, "Saving associations...");
            } else
                snprintf(
                    p->status, sizeof p->status,
                    "Could not start saving. Retry after other settings finish.");
        } else if (tiku_trk_associations_save(&p->model, p->app->store))
            desktop_associations_close(p->app);
        else snprintf(p->status, sizeof p->status,
            "Could not save. Your previous associations are unchanged.");
    }
    desktop_damage_all(p->app);
    return 1;
}

/** @brief The File Associations window, or NULL. */
tiku_window_t *desktop_associations_handle(desktop_t *app)
{
    return app->associations ? app->associations->window : NULL;
}

/** @brief Close the window; unsaved choices are dropped and the store is
 *         not touched. */
void desktop_associations_close(desktop_t *app)
{
    tiku_window_t *w = desktop_associations_handle(app);
    if (app->prefs_track == w) app->prefs_track = NULL;
    if (w && w->open) tiku_workspace_close(app->desk, w);
    if (app->associations) {
        app->associations->window = NULL;
        app->associations->generation++;
    }
    desktop_damage_all(app);
}

/** @brief Open the window with the saved associations loaded, or raise it
 *         when it is open. */
void desktop_associations_open(desktop_t *app)
{
    if (!app->associations) {
        app->associations = calloc(1, sizeof *app->associations);
        if (!app->associations) return;
        app->associations->app = app;
    }
    struct desktop_associations *p = app->associations;
    if (p->window && p->window->open) {
        tiku_workspace_activate(app->desk, p->window); return;
    }
    tiku_trk_associations_load(&p->model, &app->apps, &app->types, app->store);
    p->generation++;
    p->selected = p->page = 0; p->status[0] = 0;
    tiku_dialog_init(&p->dialog);
    assoc_candidates(p);
    tiku_rect_t r = { 0, 0, ASSOC_WIN_W, 0 };
    assoc_layout_t l = assoc_layout(
        (tiku_rect_t){ 0, 0, r.w - TIKU_WINDOW_BORDER * 2, 0 });
    r.h = l.save.y + l.save.h + ASSOC_PAD + tiku_window_tab_h() +
          2 * TIKU_WINDOW_BORDER;
    r.x = (app->surf->w - r.w) / 2;
    r.y = (app->surf->h - r.h) / 3;
    r = tiku_trk_deskbar_fit_panel(app->deskbar, app->surf->w, app->surf->h, r);
    p->window = tiku_workspace_open(app->desk, "File Associations", r,
                                    assoc_draw, p, NULL);
    if (p->window) {
        p->window->min_width = r.w;
        p->window->min_height = r.h;
        tiku_window_set_handlers(p->window, assoc_event, NULL, NULL);
    }
    desktop_damage_all(app);
}

/** @brief Release the window and its unsaved draft at desktop shutdown. */
void desktop_associations_destroy(desktop_t *app)
{
    desktop_associations_close(app);
    free(app->associations); app->associations = NULL;
}
