/*
 * Desktop shell and file manager.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_desktop_embed.c - hosting an application in the desktop's own
 * process: the services it is given (windows, menus, placement, the file
 * panel, the clipboard, boards and help) and the windows held for it; and
 * the product's built-in applications, whose windows are the desktop's.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_shell_product.h"
#include "tiku_trail.h"
#include "tiku_trk_builtin.h"
#include "tiku_trk_desktop_private.h"
#include "tiku_trk_desktop_appgroups.inl"

#if TIKU_SHELL_PACKAGE_HOST
#include "tiku_trk_package.h"
static void desktop_packages_turn(desktop_t *app);
#endif

/* The product's built-in applications, when it links any. */
extern const tiku_trk_builtin_t *tiku_trk_builtins(int *count) __attribute__((weak));
extern void tiku_trk_builtin_turn_hook(void) __attribute__((weak));
extern int tiku_trk_builtin_tray_hit(const char *id) __attribute__((weak));

/** @brief The product's built-in applications, @p *count of them. */
static const tiku_trk_builtin_t *
builtin_list(int *count)
{
    *count = 0;
    return tiku_trk_builtins != NULL ? tiku_trk_builtins(count) : NULL;
}

/**
 * @brief The 75 ms periodic task: pump the board run, then tick every
 *        running hosted application.
 * @return 0, so the task stays scheduled.
 */
int
tick_embeds(void *ctx)
{
    desktop_t *app = ctx;
    int e;
#if TIKU_SHELL_BOARD_SERVICES


    /* The desktop owns the board run; the asking application is sent
     * what it prints. */
    desktop_board_pump(app);
#endif


    for (e = 0; e < TIKU_TRK_EMBED_MAX; e++) {
        if (app->embeds[e].running &&
            app->embeds[e].descriptor->tick != NULL) {
            app->embeds[e].descriptor->tick(app->embeds[e].state,
                                            tiku_trk_now());
        }
    }
    return 0;
}

/* The desktop whose workspace holds the built-in applications' windows. */
static desktop_t *builtin_desktop;

void
desktop_builtins_turn(desktop_t *app)
{
    int count;
    const tiku_trk_builtin_t *list = builtin_list(&count);

#if TIKU_SHELL_PACKAGE_HOST
    desktop_packages_turn(app);
#endif
    if (desktop_tray_panel(app) != NULL &&
        tiku_workspace_focused(app->desk) != app->tray_panel) {
        close_window(app, app->tray_panel);
    }
    for (int i = 0; list != NULL && i < count; i++) {
        if (list[i].tick != NULL) {
            list[i].tick(tiku_trk_now());
        }
    }
    if (tiku_trk_builtin_turn_hook != NULL) {
        tiku_trk_builtin_turn_hook();
    }
}

void
tiku_trk_builtin_damage(tiku_window_t *window, tiku_rect_t rect)
{
    desktop_t *app = builtin_desktop;
    tiku_rect_t f;
    int x0, y0, x1, y1;

    if (app == NULL || window == NULL) {
        return;
    }
    f = window->frame;
    x0 = rect.x > f.x ? rect.x : f.x;
    y0 = rect.y > f.y ? rect.y : f.y;
    x1 = rect.x + rect.w < f.x + f.w ? rect.x + rect.w : f.x + f.w;
    y1 = rect.y + rect.h < f.y + f.h ? rect.y + rect.h : f.y + f.h;
    if (x1 <= x0 || y1 <= y0) {
        return;
    }
    tiku_workspace_cache_forget(app->desk, window);
    if (!window->hidden) {
        desktop_damage_rect(app, (tiku_rect_t){ x0, y0, x1 - x0, y1 - y0 });
    }
}

void
tiku_trk_builtin_pick_file(const char *start,
                           void (*picked)(void *ctx, const char *path),
                           void *ctx)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || picked == NULL) {
        return;
    }
    if (panel_asks_desktop(app) ||
        (app->pending_pick.kind != 0 &&
         !(app->pending_pick.kind == 3 &&
           app->pending_pick.picked == picked &&
           app->pending_pick.picked_ctx == ctx))) {
        return;
    }
    if (start == NULL || start[0] == '\0') {
        const char *home = getenv("HOME");

        start = (home != NULL && home[0] != '\0') ? home : "/";
    }
    app->pending_pick.kind = 3;
    app->pending_pick.slot = NULL;
    app->pending_pick.local = 0;
    app->pending_pick.picked = picked;
    app->pending_pick.picked_ctx = ctx;
    tiku_trk_panel_window_open_file(&app->file_panel, &app->pending_pick,
                                    TIKU_TRK_CMD_APP_PICK, start, NULL);
    desktop_damage_all(app);
}

/** @brief Locate open window matching generation @p id, or NULL. */
static tiku_window_t *
builtin_find_window(desktop_t *app, uint32_t id)
{
    int n;

    if (app == NULL || app->desk == NULL || id == 0u) {
        return NULL;
    }
    n = tiku_workspace_count(app->desk);
    for (int i = 0; i < n; i++) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);

        if (w != NULL && w->open && (uint32_t)w->generation == id) {
            return w;
        }
    }
    return NULL;
}

/** @brief Append available wallpaper paths into @p out. */
static void
builtin_fill_wallpapers(desktop_t *app, char *out, size_t cap)
{
    static char cached[256];
    static int primed;
    const char *dirs[2];
    int ndirs = 0;

    if (!primed && app != NULL) {
        static tiku_trk_deskprefs_pictures_t pics;
        size_t pos = 0u;

        if (app->desktop_prefs_window.pictures_dir[0] != '\0') {
            dirs[ndirs++] = app->desktop_prefs_window.pictures_dir;
        }
        if (ndirs == 0 || strcmp(dirs[0], "/system/wallpapers") != 0) {
            dirs[ndirs++] = "/system/wallpapers";
        }
        memset(&pics, 0, sizeof pics);
        (void)tiku_trk_deskprefs_pictures(&pics, dirs, ndirs);
        cached[0] = '\0';
        for (int i = 0; i < pics.count && pos + 2u < sizeof cached; i++) {
            int w = snprintf(cached + pos, sizeof cached - pos, "%s\n",
                             pics.picture[i]);

            if (w > 0 && (size_t)w < sizeof cached - pos) pos += (size_t)w;
        }
        primed = 1;
    }
    snprintf(out, cap, "%s", cached);
}

int
tiku_trk_builtin_shell_snapshot(tiku_trk_builtin_shell_snapshot_t *out)
{
    desktop_t *app = builtin_desktop;
    tiku_trk_folder_window_t *desk;
    tiku_trk_prefs_t *prefs;
    tiku_window_t *focused;
    const char *clip;
    int n;

    if (app == NULL || out == NULL || app->desk == NULL) {
        return 0;
    }
    memset(out, 0, sizeof *out);
    out->theme = app->theme_mode;
    out->widget_mode = app->widget_mode != 0;
    out->widget_screen = app->widget_screen;
    if (app->surf != NULL) {
        out->screen_w = app->surf->w;
        out->screen_h = app->surf->h;
    }
    if (app->deskbar != NULL) {
        size_t pos = 0u;
        tiku_trk_replicant_t rep;

        out->deskbar_dock = (int)tiku_trk_deskbar_dock(app->deskbar);
        out->deskbar_clock = tiku_trk_deskbar_clock_visible(app->deskbar) != 0;
        out->deskbar_frame = tiku_trk_deskbar_frame(app->deskbar);
        for (int i = 0; tiku_trk_deskbar_replicant_at(app->deskbar, i, &rep) == 0;
             i++) {
            int w = snprintf(out->tray_text + pos, sizeof out->tray_text - pos,
                             "%d\t%s\t%s\t%s\n", rep.id, rep.label, rep.path,
                             rep.valid ? rep.value : "-");

            if (w <= 0 || (size_t)w >= sizeof out->tray_text - pos) break;
            pos += (size_t)w;
        }
    }
    out->font_size = tiku_font_size();
    {
        static tiku_trk_fontprefs_offer_t offer;
        static int offer_primed;
        static unsigned offer_gen;
        unsigned cur_gen = tiku_font_generation();
        int chosen;
        size_t pos = 0u;

        if (!offer_primed || cur_gen != offer_gen) {
            (void)tiku_trk_fontprefs_offer(&offer);
            offer_gen = cur_gen;
            offer_primed = 1;
        }
        chosen = tiku_trk_fontprefs_chosen(&app->fonts_window.model, &offer);
        if (chosen >= 0 && chosen < offer.count) {
            snprintf(out->font_family, sizeof out->font_family, "%s",
                     offer.name[chosen]);
        } else if (offer.count > 0) {
            snprintf(out->font_family, sizeof out->font_family, "%s",
                     offer.name[0]);
        }
        for (int i = 0; i < offer.count && pos + 2u < sizeof out->font_offers; i++) {
            int w = snprintf(out->font_offers + pos,
                             sizeof out->font_offers - pos, "%s%s",
                             i > 0 ? "," : "", offer.name[i]);

            if (w <= 0 || (size_t)w >= sizeof out->font_offers - pos) break;
            pos += (size_t)w;
        }
    }
    prefs = prefs_model(app);
    if (prefs != NULL) {
        out->global_menubar = tiku_trk_prefs_get(prefs, "GlobalMenuBar") != 0;
        out->reduce_motion = tiku_trk_prefs_get(prefs, "ReduceMotion") != 0;
    }
    desk = tiku_trk_desktop_view_folder(&app->desktop_view);
    if (desk != NULL && desk->view != NULL) {
        out->icon_size = tiku_trk_poseview_icon_size(desk->view);
    }
    if (desk != NULL && desk->bg_drawn && desk->bg_shown[0] != '\0') {
        snprintf(out->wallpaper, sizeof out->wallpaper, "%s", desk->bg_shown);
    } else if (app->desktop_prefs_window.model.value.have_bg &&
               app->desktop_prefs_window.model.value.bg.path[0] != '\0') {
        snprintf(out->wallpaper, sizeof out->wallpaper, "%s",
                 app->desktop_prefs_window.model.value.bg.path);
    }
    builtin_fill_wallpapers(app, out->wallpapers, sizeof out->wallpapers);
    clip = tiku_clipboard_text();
    if (clip != NULL && clip[0] != '\0') {
        snprintf(out->clipboard, sizeof out->clipboard, "%s", clip);
    }
    focused = tiku_workspace_focused(app->desk);
    if (focused != NULL && focused->open) {
        out->focused_id = (uint32_t)focused->generation;
    }
    n = tiku_workspace_count(app->desk);
    for (int i = 0; i < n && out->win_count < TIKU_WINDOW_MAX; i++) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);
        tiku_trk_builtin_win_t *dst;

        if (w == NULL || !w->open) {
            continue;
        }
        dst = &out->wins[out->win_count++];
        dst->id = (uint32_t)w->generation;
        dst->frame = w->frame;
        dst->home = w->auto_hide_tab && !w->resizable && w->zoom_valid
                        ? w->saved_zoom : w->frame;
        dst->focused = (uint8_t)(w == focused);
        dst->minimized = (uint8_t)(w->minimized != 0);
        dst->resizable = (uint8_t)(w->resizable != 0);
        dst->zoomed = (uint8_t)(w->zoom_valid != 0);
        dst->hidden = (uint8_t)(w->hidden != 0);
        dst->widget = (uint8_t)(w->auto_hide_tab != 0);
        dst->screen = (uint8_t)(app->widget_mode && !w->hidden
                                    ? app->widget_screen : w->widget_screen);
        snprintf(dst->title, sizeof dst->title, "%s", w->title);
    }
    return 1;
}

int
tiku_trk_builtin_shell_set_theme(int mode)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || mode < 0 || mode > 2) {
        return 0;
    }
    desktop_apply_theme_now(app, mode);
    return 1;
}

int
tiku_trk_builtin_shell_set_widget_mode(int enabled)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL) {
        return 0;
    }
    desktop_set_widget_mode(app, enabled);
    return 1;
}

int
tiku_trk_builtin_shell_show_widget_screen(int screen)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || !app->widget_mode) {
        return 0;
    }
    desktop_show_widget_screen(app, screen);
    return app->widget_screen == screen;
}

int
tiku_trk_builtin_shell_set_wallpaper(const char *path)
{
    desktop_t *app = builtin_desktop;
    tiku_trk_folder_window_t *desk;

    if (app == NULL) {
        return 0;
    }
    if (path == NULL || path[0] == '\0' || strcmp(path, "none") == 0 ||
        strcmp(path, "solid") == 0) {
        tiku_trk_deskprefs_clear_picture(&app->desktop_prefs_window.model);
    } else {
        if (strlen(path) >= sizeof app->desktop_prefs_window.model.value.bg.path ||
            !tiku_image_is_image(path)) {
            return 0;
        }
        tiku_trk_deskprefs_set_picture(&app->desktop_prefs_window.model, path);
    }
    if (app->desktop_settings != NULL) {
        (void)tiku_trk_desktop_settings_submit(app->desktop_settings);
    } else if (app->desktop_prefs_window.store != NULL &&
               app->desktop_prefs_window.node[0] != '\0') {
        (void)tiku_trk_deskprefs_save(&app->desktop_prefs_window.model,
                                      app->desktop_prefs_window.store,
                                      app->desktop_prefs_window.node);
        (void)tiku_store_flush(app->desktop_prefs_window.store);
    }
    desk = tiku_trk_desktop_view_folder(&app->desktop_view);
    if (desk != NULL) {
        tiku_trk_folder_window_forget(desk);
    }
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_set_deskbar_dock(int dock)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->deskbar == NULL ||
        dock < 0 || dock >= (int)TIKU_TRK_DB_DOCKS) {
        return 0;
    }
    tiku_trk_deskbar_set_dock(app->deskbar, (tiku_trk_db_dock_t)dock);
    (void)tiku_trk_desktop_view_ensure_visible(&app->desktop_view);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_set_deskbar_clock(int visible)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->deskbar == NULL) {
        return 0;
    }
    app->deskbar_prefs_window.model.value.show_clock = visible != 0;
    tiku_trk_deskbar_set_clock_visible(app->deskbar, visible != 0);
    if (app->record_settings != NULL) {
        (void)tiku_trk_record_settings_submit(app->record_settings, 0);
    }
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_tray_add(const char *label, const char *path)
{
    desktop_t *app = builtin_desktop;
    char resolved[TIKU_PATH_MAX];
    const char *target = path;
    static tiku_model_t model;

    if (app == NULL || app->deskbar == NULL || app->backend == NULL ||
        label == NULL || label[0] == '\0' || path == NULL || path[0] != '/') {
        return 0;
    }
    if (app->backend->ops->stat(app->backend, path, &model) != 0) {
        int slots = tiku_mount_slots(app->backend);

        target = NULL;
        for (int i = 0; i < slots; i++) {
            const char *prefix = tiku_mount_prefix_at(app->backend, i);

            if (prefix != NULL && strncmp(prefix, "/devices/", 9) == 0 &&
                snprintf(resolved, sizeof resolved, "%s%s", prefix, path) <
                    (int)sizeof resolved &&
                app->backend->ops->stat(app->backend, resolved, &model) == 0) {
                target = resolved;
                break;
            }
        }
        if (target == NULL) {
            return 0;
        }
    }
    tiku_trk_deskbar_set_show_replicants(app->deskbar, 1);
    if (tiku_trk_deskbar_add_replicant(app->deskbar, label, target) < 0) {
        return 0;
    }
    (void)tiku_trk_deskbar_refresh(app->deskbar);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_tray_drop(int id)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->deskbar == NULL || id <= 0) {
        return 0;
    }
    if (!tiku_trk_deskbar_drop_replicant(app->deskbar, id)) {
        return 0;
    }
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_launch(const char *id)
{
    desktop_t *app = builtin_desktop;
    char module[TIKU_PATH_MAX];

    if (app == NULL || id == NULL || id[0] == '\0') {
        return 0;
    }
    if (snprintf(module, sizeof module, "%s%s", TIKU_TRK_LAUNCH_BUILTIN, id) <
        (int)sizeof module &&
        desktop_launch_builtin_path(app, module)) {
        return 1;
    }
#if TIKU_SHELL_PACKAGE_HOST
    if (snprintf(module, sizeof module, "%s%s", TIKU_TRK_LAUNCH_PACKAGE, id) <
        (int)sizeof module &&
        desktop_launch_builtin_path(app, module)) {
        return 1;
    }
#endif
    return 0;
}

int
tiku_trk_builtin_shell_open_path(const char *path)
{
    desktop_t *app = builtin_desktop;
    int ok;

    if (app == NULL || path == NULL || path[0] != '/') {
        return 0;
    }
    ok = desktop_app_open_path(app, path);
    if (ok) {
        desktop_damage_all(app);
    }
    return ok;
}

int
tiku_trk_builtin_shell_screenshot(const char *path)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->surf == NULL || path == NULL || path[0] != '/') {
        return 0;
    }
    return tiku_surface_png(app->surf, path) == 0;
}

int
tiku_trk_builtin_shell_set_font_size(int size)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || size < TIKU_TRK_FONT_MIN || size > TIKU_TRK_FONT_MAX ||
        ((size - TIKU_TRK_FONT_MIN) % TIKU_TRK_FONT_STEP) != 0) {
        return 0;
    }
    app->fonts_window.model.value.size = size;
    tiku_trk_fontprefs_apply(&app->fonts_window.model);
    if (app->record_settings != NULL) {
        (void)tiku_trk_record_settings_submit(app->record_settings, 1);
    }
    tiku_workspace_cache_forget(app->desk, NULL);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_set_font_family(const char *name)
{
    desktop_t *app = builtin_desktop;
    static tiku_trk_fontprefs_offer_t offer;

    if (app == NULL || name == NULL || name[0] == '\0') {
        return 0;
    }
    (void)tiku_trk_fontprefs_offer(&offer);
    for (int i = 0; i < offer.count; i++) {
        if (strcmp(offer.name[i], name) == 0) {
            (void)tiku_trk_fontprefs_choose(&app->fonts_window.model, &offer, i);
            tiku_trk_fontprefs_apply(&app->fonts_window.model);
            if (app->record_settings != NULL) {
                (void)tiku_trk_record_settings_submit(app->record_settings, 1);
            }
            tiku_workspace_cache_forget(app->desk, NULL);
            desktop_damage_all(app);
            return 1;
        }
    }
    return 0;
}

int
tiku_trk_builtin_shell_set_pref(const char *key, int value)
{
    desktop_t *app = builtin_desktop;
    tiku_trk_prefs_t *prefs;

    if (app == NULL || key == NULL) {
        return 0;
    }
    if (strcmp(key, "GlobalMenuBar") != 0 && strcmp(key, "ReduceMotion") != 0) {
        return 0;
    }
    prefs = prefs_model(app);
    tiku_trk_prefs_set(prefs, key, value != 0);
    if (app->prefs_window.path[0] != '\0') {
        (void)tiku_trk_prefs_submit(prefs, app->prefs_window.path);
    }
    sync_folder_preferences(app);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_set_icon_size(int size)
{
    desktop_t *app = builtin_desktop;
    tiku_trk_folder_window_t *desk;
    int valid = 0;

    if (app == NULL) {
        return 0;
    }
    for (int i = 0; i < TIKU_TRK_DESK_ICON_STEPS; i++) {
        if (tiku_trk_deskprefs_icon_step(i) == size) {
            valid = 1;
            break;
        }
    }
    if (!valid) {
        return 0;
    }
    app->desktop_prefs_window.model.value.icon_size = size;
    if (app->desktop_settings != NULL) {
        (void)tiku_trk_desktop_settings_submit(app->desktop_settings);
    }
    desk = tiku_trk_desktop_view_folder(&app->desktop_view);
    if (desk != NULL && desk->view != NULL) {
        tiku_trk_poseview_set_icon_size(desk->view, size);
        tiku_trk_folder_window_forget(desk);
    }
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_set_clipboard(const char *text, size_t len)
{
    if (builtin_desktop == NULL || text == NULL) {
        return 0;
    }
    return tiku_clipboard_import(text, len) != 0;
}

int
tiku_trk_builtin_shell_notify(const char *text)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || text == NULL || text[0] == '\0') {
        return 0;
    }
    tiku_alert_open(alert_model(app), TIKU_ALERT_INFO, TIKU_TRK_ALERT_TAG_NONE,
                    text, "OK");
    tiku_sound_play(TIKU_SOUND_BEEP);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_window_frame(uint32_t id, tiku_rect_t frame)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);

    if (w == NULL || frame.w <= 0 || frame.h <= 0) {
        return 0;
    }
    if (desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_MOVE,
                                        frame.x, frame.y) != TIKU_RESOURCE_OK) {
        return 0;
    }
    if (w->resizable &&
        (frame.w != w->frame.w || frame.h != w->frame.h)) {
        (void)desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_RESIZE,
                                              frame.w, frame.h);
    }
    tiku_workspace_cache_forget(app->desk, w);
    desktop_damage_all(app);
    return 1;
}

int
tiku_trk_builtin_shell_widget_home(uint32_t id, int x, int y)
{
    tiku_window_t *w = builtin_find_window(builtin_desktop, id);

    if (w == NULL || !w->auto_hide_tab || !w->zoom_valid) {
        return 0;
    }
    w->saved_zoom.x = x;
    w->saved_zoom.y = y;
    return 1;
}

int
tiku_trk_builtin_shell_widget_screen(uint32_t id, int screen)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);
    int hidden;

    if (w == NULL || !w->auto_hide_tab || screen < 0 ||
        screen >= TIKU_WINDOW_MAX) {
        return 0;
    }
    hidden = app->widget_mode ? screen != app->widget_screen
                              : !desktop_widgets_on_desktop();
    w->widget_screen = screen;
    if (hidden != w->hidden) {
        w->hidden = hidden;
        if (hidden && tiku_workspace_focused(app->desk) == w) {
            tiku_workspace_deactivate(app->desk, w);
        }
        tiku_workspace_cache_forget(app->desk, w);
        desktop_damage_all(app);
    }
    return 1;
}

int
tiku_trk_builtin_shell_window_focus(uint32_t id)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);

    if (w == NULL) {
        return 0;
    }
    return desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_FOCUS,
                                           0, 0) == TIKU_RESOURCE_OK;
}

int
tiku_trk_builtin_shell_window_minimize(uint32_t id, int minimized)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);

    if (w == NULL) {
        return 0;
    }
    return desktop_window_resource_perform(
               app, w,
               minimized ? TIKU_TRK_WINDOW_MINIMIZE : TIKU_TRK_WINDOW_RESTORE,
               0, 0) == TIKU_RESOURCE_OK;
}

int
tiku_trk_builtin_shell_window_zoom(uint32_t id, int zoomed)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);

    if (w == NULL || !w->zoomable) {
        return 0;
    }
    return desktop_window_resource_perform(
               app, w,
               zoomed ? TIKU_TRK_WINDOW_MAXIMIZE : TIKU_TRK_WINDOW_RESTORE,
               0, 0) == TIKU_RESOURCE_OK;
}

int
tiku_trk_builtin_shell_window_close(uint32_t id)
{
    desktop_t *app = builtin_desktop;
    tiku_window_t *w = builtin_find_window(app, id);

    if (w == NULL) {
        return 0;
    }
    return desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_CLOSE,
                                           0, 0) == TIKU_RESOURCE_OK;
}

int
tiku_trk_builtin_shell_trayicon_set(const char *id, const char *icon,
                                    const char *text, const char *tip)
{
    desktop_t *app = builtin_desktop;
    tiku_rect_t before;
    int rc;

    if (app == NULL || app->deskbar == NULL) {
        return 0;
    }
    before = tiku_trk_deskbar_frame(app->deskbar);
    rc = tiku_trk_deskbar_trayicon_set(app->deskbar,
                                       TIKU_TRK_DB_TRAY_OWNER_SHELL,
                                       id, icon, text, tip);
    if (rc > 0) {
        if (!app->widget_mode) {
            desktop_damage(app, tiku_rect_union(before,
                                                tiku_trk_deskbar_frame(app->deskbar)));
        }
        return 1;
    }
    return 0;
}

int
tiku_trk_builtin_shell_trayicon_remove(const char *id)
{
    desktop_t *app = builtin_desktop;
    tiku_rect_t before;

    if (app == NULL || app->deskbar == NULL) {
        return 0;
    }
    before = tiku_trk_deskbar_frame(app->deskbar);
    if (tiku_trk_deskbar_trayicon_remove(app->deskbar,
                                         TIKU_TRK_DB_TRAY_OWNER_SHELL, id)) {
        if (!app->widget_mode) {
            desktop_damage(app, tiku_rect_union(before,
                                                tiku_trk_deskbar_frame(app->deskbar)));
        }
        return 1;
    }
    return 0;
}

int
tiku_trk_builtin_shell_embed_running(const char *descriptor_id)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || descriptor_id == NULL || descriptor_id[0] == '\0') {
        return 0;
    }
    for (int i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        const struct desktop_embed *slot = &app->embeds[i];

        if (slot->running && slot->descriptor != NULL &&
            slot->descriptor->id != NULL &&
            strcmp(slot->descriptor->id, descriptor_id) == 0) {
            return 1;
        }
    }
    return 0;
}

int
tiku_trk_builtin_shell_embed_raise(const char *descriptor_id)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->desk == NULL || descriptor_id == NULL ||
        descriptor_id[0] == '\0') {
        return 0;
    }
    for (int i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        struct desktop_embed *slot = &app->embeds[i];

        if (slot->running && slot->descriptor != NULL &&
            slot->descriptor->id != NULL &&
            strcmp(slot->descriptor->id, descriptor_id) == 0) {
            for (int j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
                if (slot->win[j].window != NULL) {
                    tiku_workspace_restore(app->desk, slot->win[j].window);
                    tiku_workspace_activate(app->desk, slot->win[j].window);
                    desktop_damage_all(app);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/**
 * @brief Forget @p window's cached content and damage @p part of it, in the
 *        content's own coordinates.
 * @return 1, or 0 when no pixel of the part is on the screen.
 */
static int
embed_damage(desktop_t *app, tiku_window_t *window, tiku_rect_t part)
{
    tiku_rect_t content = tiku_window_content(window);

    part.x += content.x;
    part.y += content.y;
    part = tiku_rect_intersect(content, part);
    if (part.w <= 0 || part.h <= 0) {
        return 0;
    }
    tiku_workspace_cache_forget(app->desk, window);
    if (!window->open || window->minimized || window->hidden) {
        return 0;
    }
    desktop_damage_rect(app, part);
    return 1;
}

int
tiku_trk_builtin_shell_embed_damage(const char *descriptor_id,
                                    uint32_t win_id, tiku_rect_t rect)
{
    desktop_t *app = builtin_desktop;

    if (app == NULL || app->desk == NULL || descriptor_id == NULL ||
        descriptor_id[0] == '\0' || win_id == 0u ||
        rect.w <= 0 || rect.h <= 0) {
        return 0;
    }
    for (int i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        struct desktop_embed *slot = &app->embeds[i];

        if (!slot->running || slot->descriptor == NULL ||
            slot->descriptor->id == NULL ||
            strcmp(slot->descriptor->id, descriptor_id) != 0) {
            continue;
        }
        for (int j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
            struct embed_win *ew = &slot->win[j];

            if (ew->window == NULL || ew->id != win_id) {
                continue;
            }
            return embed_damage(app, ew->window, rect);
        }
        return 0;
    }
    return 0;
}

int
tiku_trk_builtin_shell_focus_title(const char *title, int prefix)
{
    desktop_t *app = builtin_desktop;
    size_t len;
    int n;

    if (app == NULL || app->desk == NULL || title == NULL || title[0] == '\0') {
        return 0;
    }
    len = strlen(title);
    n = tiku_workspace_count(app->desk);
    for (int i = n - 1; i >= 0; i--) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);

        if (w == NULL || !w->open) {
            continue;
        }
        if (prefix ? (strncmp(w->title, title, len) == 0)
                   : (strcmp(w->title, title) == 0)) {
            tiku_workspace_restore(app->desk, w);
            tiku_workspace_activate(app->desk, w);
            desktop_damage_all(app);
            return 1;
        }
    }
    return 0;
}

/** @brief Dispatch a click on a shell-owned Deskbar tray utility icon. */
void
desktop_builtin_tray_hit(desktop_t *app, const char *id)
{
    if (app == NULL || id == NULL || id[0] == '\0') {
        return;
    }
    if (tiku_trk_builtin_tray_hit != NULL && tiku_trk_builtin_tray_hit(id)) {
        return;
    }
    (void)tiku_trk_builtin_shell_launch(id);
}

static int embed_start_document(desktop_t *app, const tiku_app_descriptor_t *descriptor,
                                const char *path);

#if TIKU_SHELL_PACKAGE_HOST
static int package_path(const char *path)
{
    return path && !strncmp(path, TIKU_TRK_LAUNCH_PACKAGE, sizeof TIKU_TRK_LAUNCH_PACKAGE - 1);
}

static void desktop_packages_turn(desktop_t *app)
{
    for (int i = 0; i < TIKU_TRK_EMBED_MAX; ++i) {
        const tiku_app_descriptor_t *image = app->package_image[i];
        if (image && (!app->embeds[i].running || app->embeds[i].descriptor != image)) {
            tiku_trk_package_close(image);
            app->package_image[i] = NULL;
        }
    }
    unsigned generation = tiku_trk_package_generation();
    if (generation == app->package_generation || tiku_trk_deskbar_menu_open(app->deskbar)) return;
    int keep = 0;
    for (int i = 0; i < app->apps.count; ++i) {
        if (package_path(app->apps.app[i].module)) continue;
        if (keep != i) app->apps.app[keep] = app->apps.app[i];
        ++keep;
    }
    app->apps.count = keep;
    tiku_trk_deskbar_remove_apps(app->deskbar, TIKU_TRK_LAUNCH_PACKAGE);
    tiku_manifest_t m;
    for (unsigned i = 0; tiku_trk_package_manifest(i, &m); ++i) {
        int duplicate = 0;
        for (int j = 0; j < app->apps.count; ++j)
            if (!strcmp(m.id, app->apps.app[j].id)) duplicate = 1;
        if (duplicate) continue;
        int at = tiku_trk_launch_add(&app->apps, m.name, "", m.types);
        if (at < 0) break;
        tiku_trk_app_t *entry = &app->apps.app[at];
        snprintf(entry->module, sizeof entry->module, "%s%s", TIKU_TRK_LAUNCH_PACKAGE, m.id);
        strcpy(entry->id, m.id);
        strcpy(entry->icon, m.icon);
        strcpy(entry->category, m.category);
        strcpy(entry->help, m.help);
        strcpy(entry->startup, m.startup);
        if (!tiku_trk_deskbar_add_app_in(app->deskbar, installed_group(m.category),
                                         m.name, entry->module, m.icon)) {
            --app->apps.count;
            break;
        }
    }
    app->package_generation = generation;
    desktop_damage_all(app);
}

static int package_launch(desktop_t *app, const char *id, const char *const *paths, int n)
{
    if (n < 0 || n > 1 || (n && (!paths || !paths[0]))) return 0;
#if TIKU_SHELL_PACKAGE_PROCESSES
    (void)app;
    return tiku_trk_package_launch(id, n ? paths[0] : NULL);
#else
    for (int i = 0; i < TIKU_TRK_EMBED_MAX; ++i) {
        const tiku_app_descriptor_t *image = app->package_image[i];
        if (image && !strcmp(id, image->id))
            return !n && app->embeds[i].running && embed_open_or_raise(app, image);
    }
    const tiku_app_descriptor_t *image = tiku_trk_package_open(id);
    if (!image) return 0;
    if (embed_start_document(app, image, n ? paths[0] : NULL)) {
        for (int i = 0; i < TIKU_TRK_EMBED_MAX; ++i) {
            if (app->embeds[i].running && app->embeds[i].descriptor == image) {
                app->package_image[i] = image;
                return 1;
            }
        }
    }
    tiku_trk_package_close(image);
    return 0;
#endif
}
#endif

/* the panel of a tray icon */

/** @brief The gap between a panel, the Deskbar and the screen's edges. */
#define TRAY_PANEL_GAP 4

tiku_window_t *
desktop_tray_panel(const desktop_t *app)
{
    tiku_window_t *w = app->tray_panel;

    return w != NULL && w->open && w->generation == app->tray_panel_gen
               ? w : NULL;
}

/** @brief The next press outside the panel is the panel's. */
static int
tray_panel_hit(void *self, int x, int y)
{
    const tiku_window_t *w = desktop_tray_panel(self);

    return w != NULL && !tiku_rect_contains(w->frame, x, y);
}

/** @brief Close the panel and give the frame that shows what was under it. */
static int
tray_panel_dismiss(desktop_t *app, tiku_rect_t *damage)
{
    *damage = tiku_trk_damage_all();
    close_window(app, app->tray_panel);
    return 1;
}

static int
tray_panel_press(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    (void)ev;
    return tray_panel_dismiss(self, damage);
}

/** @brief Escape closes the panel; the window gets every other key. */
static int
tray_panel_key(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    if (desktop_tray_panel(self) == NULL ||
        ev->type != TIKU_EVENT_KEY_DOWN || ev->key != TIKU_KEY_ESCAPE) {
        return 0;
    }
    return tray_panel_dismiss(self, damage);
}

void
desktop_tray_panel_attach(desktop_t *app)
{
    app->tray_panel_responder = (tiku_trk_responder_t){
        .name = "tray-panel", .self = app, .hit = tray_panel_hit,
        .press = tray_panel_press, .key = tray_panel_key
    };
    (void)tiku_trk_responders_push(&app->responders,
                                   &app->tray_panel_responder);
}

/** @brief The place of a panel @p w by @p h beside the Deskbar, level with
 *         tray icon @p icon and inside the screen. */
static tiku_rect_t
tray_panel_place(const desktop_t *app, tiku_rect_t icon, int w, int h)
{
    tiku_rect_t bar = tiku_trk_deskbar_frame(app->deskbar);
    tiku_rect_t at = { icon.x + (icon.w - w) / 2, icon.y + (icon.h - h) / 2,
                       w, h };
    int top = TRAY_PANEL_GAP + (app->gbar_on == 1 ? app->menus.bar.height : 0);

    if (tiku_trk_deskbar_vertical(tiku_trk_deskbar_dock(app->deskbar))) {
        at.x = bar.x > app->surf->w / 2 ? bar.x - w - TRAY_PANEL_GAP
                                        : bar.x + bar.w + TRAY_PANEL_GAP;
    } else {
        at.y = bar.y > app->surf->h / 2 ? bar.y - h - TRAY_PANEL_GAP
                                        : bar.y + bar.h + TRAY_PANEL_GAP;
    }
    if (at.x > app->surf->w - TRAY_PANEL_GAP - w) {
        at.x = app->surf->w - TRAY_PANEL_GAP - w;
    }
    if (at.y > app->surf->h - TRAY_PANEL_GAP - h) {
        at.y = app->surf->h - TRAY_PANEL_GAP - h;
    }
    if (at.x < TRAY_PANEL_GAP) {
        at.x = TRAY_PANEL_GAP;
    }
    if (at.y < top) {
        at.y = top;
    }
    return at;
}

int
tiku_trk_builtin_shell_tray_panel(tiku_window_t *window, const char *id)
{
    desktop_t *app = builtin_desktop;
    tiku_rect_t icon = { 0, 0, 0, 0 };
    tiku_trk_trayicon_t item;
    int n;

    if (app == NULL || app->deskbar == NULL || app->widget_mode ||
        window == NULL || id == NULL || !tiku_trk_deskbar_shown(app->deskbar)) {
        return 0;
    }
    n = tiku_trk_deskbar_trayicons(app->deskbar, -1, NULL);
    for (int i = 0; i < n; i++) {
        (void)tiku_trk_deskbar_trayicons(app->deskbar, i, &item);
        if (item.owner == TIKU_TRK_DB_TRAY_OWNER_SHELL &&
            strcmp(item.id, id) == 0) {
            icon = tiku_trk_deskbar_trayicon_rect(app->deskbar, i);
        }
    }
    if (icon.w <= 0) {
        return 0;
    }
    if (desktop_tray_panel(app) != NULL && app->tray_panel != window) {
        close_window(app, app->tray_panel);
    }
    if (!window->plain) {
        /* The frame gives up the tab and keeps a hairline. */
        window->frame.w -= 2 * TIKU_WINDOW_BORDER - 2;
        window->frame.h -= tiku_window_tab_h() + 2 * TIKU_WINDOW_BORDER - 2;
        tiku_window_set_size_controls(window, 0, 0);
        tiku_window_set_plain(window, 1);
    }
    window->frame = tray_panel_place(app, icon, window->frame.w,
                                     window->frame.h);
    app->tray_panel = window;
    app->tray_panel_gen = window->generation;
    tiku_workspace_activate(app->desk, window);
    desktop_damage_all(app);
    return 1;
}

/**
 * @brief The launcher's host for built-in applications: open built-in @p a
 *        on each of @p paths, or alone when there are none, below the
 *        global bar.
 * @return nonzero when a window opened.
 */
static int
builtin_launch(void *context, const tiku_trk_app_t *a, const char *const *paths, int n)
{
    desktop_t *app = context;
#if TIKU_SHELL_PACKAGE_HOST
    if (package_path(a->module)) return package_launch(app, a->id, paths, n);
#endif
    const char *id = a->module + sizeof TIKU_TRK_LAUNCH_BUILTIN - 1u;
    int count, opened = 0;
    const tiku_trk_builtin_t *list = builtin_list(&count);
    tiku_rect_t area = {0, 0, app->surf->w, app->surf->h};

    if (app->gbar_on == 1) {
        area.y = app->menus.bar.height;
        area.h -= area.y;
    }
    for (int i = 0; list != NULL && i < count; i++) {
        if (list[i].id == NULL || strcmp(list[i].id, id) != 0) {
            continue;
        }
        if (list[i].descriptor != NULL) {
            if (n == 0) return embed_start_document(app, list[i].descriptor, NULL);
            for (int k = 0; k < n; k++) {
                if (paths[k]) opened |= embed_start_document(app, list[i].descriptor, paths[k]);
            }
            return opened;
        }
        if (list[i].open == NULL) return n == 0 && list[i].start && list[i].start();
        if (n <= 0) {
            return list[i].open(app->desk, area, &app->dirty, NULL) != NULL;
        }
        for (int k = 0; k < n; k++) {
            opened |= paths[k] != NULL &&
                      list[i].open(app->desk, area, &app->dirty, paths[k]) != NULL;
        }
        return opened;
    }
    return 0;
}

int
desktop_launch_builtin_path(desktop_t *app, const char *path)
{
    if (path == NULL || (
#if TIKU_SHELL_PACKAGE_HOST
        !package_path(path) &&
#endif
        strncmp(path, TIKU_TRK_LAUNCH_BUILTIN,
                                sizeof TIKU_TRK_LAUNCH_BUILTIN - 1u) != 0)) {
        return 0;
    }
    for (int i = 0; i < app->apps.count; i++) {
        if (strcmp(app->apps.app[i].module, path) == 0) {
            if (tiku_trk_launch_run(&app->apps.app[i], NULL, 0) != TIKU_TRK_LAUNCH_OK) {
                snprintf(app->status, sizeof app->status, "could not start %s",
                         app->apps.app[i].name);
                desktop_damage_all(app);
            }
            return 1;
        }
    }
    return 0;
}

void
desktop_offer_builtins(desktop_t *app)
{
    int count;
    const tiku_trk_builtin_t *list = builtin_list(&count);

    builtin_desktop = app;
    for (int i = 0; list != NULL && i < count; i++) {
        tiku_trk_app_t *entry;
        char module[TIKU_PATH_MAX];
        int at;

        if (list[i].id == NULL || list[i].name == NULL || (!list[i].open && !list[i].start && !list[i].descriptor) ||
            snprintf(module, sizeof module, "%s%s", TIKU_TRK_LAUNCH_BUILTIN,
                     list[i].id) >= (int)sizeof module) {
            continue;
        }
        /* No runner: the module names the application, which runs here. */
        at = tiku_trk_launch_add(&app->apps, list[i].name, "",
                                 list[i].types != NULL ? list[i].types : "");
        if (at < 0) {
            continue;
        }
        entry = &app->apps.app[at];
        snprintf(entry->module, sizeof entry->module, "%s", module);
        snprintf(entry->id, sizeof entry->id, "%s", list[i].id);
        snprintf(entry->icon, sizeof entry->icon, "%s",
                 list[i].icon != NULL ? list[i].icon : "");
        snprintf(entry->category, sizeof entry->category, "%s",
                 list[i].category != NULL ? list[i].category : "");
        (void)tiku_trk_deskbar_add_app_in(app->deskbar,
            installed_group(entry->category), list[i].name, module, entry->icon);
    }
    tiku_trk_launch_set_host(builtin_launch, app);
}

/** @brief Draw a hosted application's window: through its painter, on a
 *         view of the desktop's surface, or its latest frame on the panel
 *         colour. */
static void
embed_window_draw(tiku_window_t *window, tiku_surface_t *surface,
                  tiku_rect_t content, void *context)
{
    struct embed_win *ew = context;

    (void)window;
    if (ew != NULL && ew->paint != NULL) {
        tiku_surface_t view, *whole;

        /* The view does not record: a recording desktop's list is not
         * whole for this window. */
        tiku_gfx_rec_miss(surface);
        if (tiku_surface_view(&view, surface, content) == 0) {
            if (view.clip.w > 0 && view.clip.h > 0) {
                ew->paint(ew->paint_app, ew->id, &view);
            }
            return;
        }
        /* Partly off the surface: painted whole for this draw only, and
         * the part on the surface copied. */
        whole = tiku_surface_new(content.w, content.h, TIKU_C_PANEL);
        if (whole != NULL && (surface->scale <= 1 ||
                              tiku_surface_rescale(whole, surface->scale, TIKU_C_PANEL) == 0)) {
            ew->paint(ew->paint_app, ew->id, whole);
            tiku_blit(surface, content.x, content.y, whole);
        }
        tiku_surface_free(whole);
        return;
    }
    tiku_fill(surface, content, TIKU_C_PANEL);
    if (ew == NULL || ew->frame == NULL) {
        return;
    }
    tiku_surface_t frame = {.px = ew->frame, .w = ew->fw,
                            .h = ew->fh, .scale = 1};
    tiku_blit(surface, content.x, content.y, &frame);
}

/** @brief The window @p w of a hosted application, or NULL. */
struct embed_win *
embed_win_of_window(desktop_t *app, const tiku_window_t *w)
{
    int i, j;

    if (w == NULL) {
        return NULL;
    }
    for (i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        if (!app->embeds[i].running
#if TIKU_SHELL_PACKAGE_HOST
            && !app->package_image[i]
#endif
        ) {
            continue;
        }
        for (j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
            if (app->embeds[i].win[j].window == w) {
                return &app->embeds[i].win[j];
            }
        }
    }
    return NULL;
}

/** @brief The window this application knows as @p id, or NULL. */
static struct embed_win *
embed_win_of_id(struct desktop_embed *slot, uint32_t id)
{
    int j;

    for (j = 0; slot != NULL && j < TIKU_TRK_EMBED_WINDOWS; j++) {
        if (slot->win[j].window != NULL && slot->win[j].id == id) {
            return &slot->win[j];
        }
    }
    return NULL;
}

/** @brief How many windows this application still holds. */
static int
embed_window_count(const struct desktop_embed *slot)
{
    int j, n = 0;

    for (j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
        if (slot->win[j].window != NULL) {
            n++;
        }
    }
    return n;
}

/**
 * @brief Open a window for the embedded application, @p w by @p h,
 *        titled @p title.  @return its id; 0 when the slot has no free
 *        window or the workspace opens none.
 */
static uint32_t
embed_open_window(void *ctx, const char *title, int w, int h,
                  void (*paint)(void *app, uint32_t id, tiku_surface_t *s),
                  void *paint_app)
{
    struct desktop_embed *slot = ctx;
    desktop_t *app = slot->app;
    struct embed_win *ew = NULL;
    tiku_rect_t frame;
    int j;

    for (j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
        if (slot->win[j].window == NULL) {
            ew = &slot->win[j];
            break;
        }
    }
    if (ew == NULL) {
        return 0;               /* no free window in the slot */
    }
    frame.w = w + 2 * TIKU_WINDOW_BORDER;
    frame.h = h + tiku_window_tab_h() + 2 * TIKU_WINDOW_BORDER;
    frame.x = (app->surf->w - frame.w) / 2;
    frame.y = (app->surf->h - frame.h) / 3;
    /* Each application's windows start offset by its slot, and are laid
     * side by side in a grid, so none covers another's tab. */
    frame.x += (int)(slot - app->embeds) * 24;
    frame.y += (int)(slot - app->embeds) * 20;
    {
        int across = frame.w + 8;
        int down = frame.h + 8;
        int cols = (across > 0) ? (app->surf->w / across) : 1;

        if (cols < 1) {
            cols = 1;
        }
        frame.x += (j % cols) * across;
        frame.y += (j / cols) * down;
        /* Kept on the screen; when it does not fit, the top-left corner
         * stays on and the bottom is cut. */
        if (frame.y + frame.h > app->surf->h) {
            frame.y = app->surf->h - frame.h;
        }
        if (frame.x + frame.w > app->surf->w) {
            frame.x = app->surf->w - frame.w;
        }
        if (frame.x < 0) {
            frame.x = 0;
        }
        if (frame.y < 0) {
            frame.y = 0;
        }
        /* Never under the global bar, so the tab stays reachable; the
         * bottom may run off the screen. */
        if (app->gbar_on == 1 && frame.y < app->menus.bar.height) {
            frame.y = app->menus.bar.height;
        }
    }
    ew->slot = slot;
    ew->id = slot->next_id++;
#if TIKU_SHELL_TOUCH_KEYBOARD
    ew->text_input = 0;
#endif
    ew->paint = paint;
    ew->paint_app = paint_app;
    /* The workspace tag is this window's own entry, so
     * tiku_workspace_find() by tag, as the Deskbar's window rows use it,
     * returns this window and not another of the application's. */
    ew->window = tiku_workspace_open(app->desk, title, frame,
                                          embed_window_draw, ew, ew);
    if (ew->window == NULL) {
        return 0;
    }
    tiku_window_set_opaque(ew->window, 1);
    tiku_window_set_size_controls(ew->window, 0, 0);
    desktop_damage_all(app);
    return ew->id;
}

#if TIKU_SHELL_TOUCH_KEYBOARD
static int embed_text_focus(void *ctx, const tiku_msg_t *message)
{
    int32_t id, active;
    if (tiku_msg_what(message) != TIKU_MSG_TEXT_FOCUS ||
        !tiku_msg_find_int32(message, "window", 0, &id) ||
        !tiku_msg_find_int32(message, "active", 0, &active)) return 0;
    struct embed_win *window = embed_win_of_id(ctx, (uint32_t)id);
    if (!window) return 0;
    window->text_input = !!active;
    return 1;
}
#endif

static uint32_t
embed_svc_open(void *ctx, const char *title, int w, int h)
{
    return embed_open_window(ctx, title, w, h, NULL, NULL);
}

/** @brief A window the application paints when the desktop draws it, on
 *         a view of the desktop's surface; it keeps no pixels. */
static uint32_t
embed_svc_open_drawn(void *ctx, const char *title, int w, int h,
                     void (*draw)(void *app, uint32_t id, tiku_surface_t *s),
                     void *app)
{
    return draw != NULL ? embed_open_window(ctx, title, w, h, draw, app) : 0;
}

/** @brief Draw a part of window @p id's content again. */
static void
embed_svc_redraw_part(void *ctx, uint32_t id, tiku_rect_t part)
{
    struct desktop_embed *slot = ctx;
    struct embed_win *ew = embed_win_of_id(slot, id);

    if (ew != NULL && ew->window != NULL) {
        (void)embed_damage(slot->app, ew->window, part);
    }
}

/** @brief Draw window @p id's content again. */
static void
embed_svc_redraw(void *ctx, uint32_t id)
{
    struct embed_win *ew = embed_win_of_id(ctx, id);

    if (ew != NULL && ew->window != NULL) {
        tiku_rect_t content = tiku_window_content(ew->window);

        embed_svc_redraw_part(ctx, id,
                              (tiku_rect_t){ 0, 0, content.w, content.h });
    }
}

/**
 * @brief Take a frame of pixels for window @p id, kept as a copy of the
 *        application's own.  @return 0, -1 for no such window or no memory.
 */
static int
embed_svc_frame(void *ctx, uint32_t id, const uint32_t *px, int w, int h)
{
    struct desktop_embed *slot = ctx;
    struct embed_win *ew = embed_win_of_id(slot, id);
    uint32_t *copy;

    if (ew == NULL || px == NULL || w < 1 || h < 1) {
        return -1;
    }
    size_t stride = (size_t)w * sizeof *px;
    if ((size_t)w > SIZE_MAX / sizeof *px || (size_t)h > SIZE_MAX / stride) return -1;
    if (ew->frame && ew->fw == w && ew->fh == h) {
        int first = h, last = 0;
        for (int y = 0; y < h; ++y) {
            size_t at = (size_t)y * w;
            if (memcmp(ew->frame + at, px + at, stride) == 0) continue;
            memcpy(ew->frame + at, px + at, stride);
            if (first == h) first = y;
            last = y;
        }
        if (first < h) {
            tiku_rect_t content = tiku_window_content(ew->window);
            tiku_workspace_cache_forget(slot->app->desk, ew->window);
            if (!ew->window->hidden)
                desktop_damage_rect(slot->app, (tiku_rect_t){content.x, content.y + first,
                                                            w, last - first + 1});
        }
        return 0;
    }
    copy = realloc(ew->frame, stride * h);
    if (copy == NULL) return -1;
    memcpy(copy, px, stride * h);
    ew->frame = copy;
    ew->fw = w;
    ew->fh = h;
    desktop_damage_window(slot->app, ew->window);
    return 0;
}

/**
 * @brief A menu row picked in an embedded window, handed to the
 *        application with the id of the window that published it.
 */
static void
embed_menu_pick(tiku_window_t *window, int command, void *context)
{
    struct embed_win *ew = context;
    struct desktop_embed *slot = (ew != NULL) ? ew->slot : NULL;

    (void)window;
    if (slot != NULL && slot->running && slot->descriptor->pick != NULL &&
        slot->descriptor->pick(slot->state, ew->id, command)) {
        embed_stop(slot);
    }
}

/** @brief Publish @p set as window @p id's menus; a pick goes to
 *         embed_menu_pick(). */
static int
embed_svc_menus(void *ctx, uint32_t id, const tiku_menuset_t *set)
{
    struct desktop_embed *slot = ctx;
    struct embed_win *ew = embed_win_of_id(slot, id);

    if (ew != NULL) {
        tiku_window_publish_menus(ew->window, set, embed_menu_pick, ew);
    }
    return 0;
}

/**
 * @brief Place window @p id by its role: an announcement or a panel goes
 *        centred in the upper third, at a fixed size.  The application
 *        names the role; the desktop chooses the place.
 * @return 0, or -1 for another role or no such window.
 */
static int
embed_svc_place(void *ctx, uint32_t id, int role)
{
    struct desktop_embed *slot = ctx;
    desktop_t *app = slot->app;
    struct embed_win *ew = embed_win_of_id(slot, id);
    int plain = (role == TIKU_APP_PLACE_ANNOUNCE);
#if TIKU_SHELL_NOTE_TABS


    if (ew == NULL || (role != TIKU_APP_PLACE_ANNOUNCE &&
                       role != TIKU_APP_PLACE_PANEL &&
                       role != TIKU_APP_PLACE_NOTE)) {
#else


    if (ew == NULL || (role != TIKU_APP_PLACE_ANNOUNCE &&
                       role != TIKU_APP_PLACE_PANEL)) {
#endif

        return -1;
#if TIKU_SHELL_NOTE_TABS

    }
    tiku_window_set_tab_auto_hide(ew->window, role == TIKU_APP_PLACE_NOTE);
    if (role == TIKU_APP_PLACE_NOTE) {
        desktop_damage_all(app);
        return 0;
#endif

    }
    if (plain) {
        /* An announcement has no tab: its frame shrinks to the content
         * and a hairline.  A panel keeps its tab and its frame. */
        ew->window->frame.w -= 2 * TIKU_WINDOW_BORDER - 2;
        ew->window->frame.h -= tiku_window_tab_h() +
                               2 * TIKU_WINDOW_BORDER - 2;
    }
    ew->window->frame.x = (app->surf->w - ew->window->frame.w) / 2;
    ew->window->frame.y = (app->surf->h - ew->window->frame.h) / 3;
    tiku_window_set_size_controls(ew->window, 0, 0);
    /* An announcement has no tab and no close box; a panel keeps
     * both. */
    tiku_window_set_plain(ew->window, plain);
    desktop_damage_all(app);
    return 0;
}

/** @brief The room an expanded widget may take: the screen in Widgets mode,
 *         or the Deskbar's work area, above the theme pill's row. */
static tiku_rect_t
embed_widget_room(const desktop_t *app)
{
    tiku_rect_t room = { 0, 0, app->surf->w, app->surf->h };
    int bottom = desktop_theme_pill_rect(app).y - 4;

    if (!app->widget_mode) {
        room = tiku_trk_deskbar_work_area(app->deskbar, app->surf->w,
                                          app->surf->h);
    }
    if (room.y + room.h > bottom) {
        room.h = bottom - room.y;
    }
    return room;
}

/**
 * @brief Give a widget's window the frame size @p w by @p h.
 *
 * More than it has puts it in the middle of the room for widgets, with its
 * place kept in saved_zoom; the size it had there takes it back.
 *
 * @return 1 when done, 0 when the size is neither, -1 when the room is
 *         smaller.
 */
static int
embed_widget_expand(desktop_t *app, tiku_window_t *window, int w, int h)
{
    tiku_rect_t room;

    if (window->zoom_valid && w == window->saved_zoom.w &&
        h == window->saved_zoom.h) {
        window->frame = window->saved_zoom;
        window->zoom_valid = 0;
        return 1;
    }
    if (w <= window->frame.w && h <= window->frame.h) {
        return 0;
    }
    room = embed_widget_room(app);
    if (w > room.w || h > room.h) {
        return -1;
    }
    if (!window->zoom_valid) {
        window->saved_zoom = window->frame;
        window->zoom_valid = 1;
    }
    window->frame = (tiku_rect_t){ room.x + (room.w - w) / 2,
                                   room.y + (room.h - h) / 2, w, h };
    return 1;
}

/**
 * @brief Resize window @p id to content @p w by @p h; its corner stays
 *        put unless the window would run off the screen, and a widget's is
 *        placed by embed_widget_expand().
 * @return 0, or -1 for no such window, a bad size, or a widget that has no
 *         room for it.
 */
static int
embed_svc_resize(void *ctx, uint32_t id, int w, int h)
{
    struct desktop_embed *slot = ctx;
    desktop_t *app = slot->app;
    struct embed_win *ew = embed_win_of_id(slot, id);

    if (ew == NULL || w <= 0 || h <= 0) {
        return -1;
    }
    if (ew->window->auto_hide_tab) {
        int done = embed_widget_expand(app, ew->window,
                                       w + 2 * TIKU_WINDOW_BORDER,
                                       h + tiku_window_tab_h() +
                                           2 * TIKU_WINDOW_BORDER);

        if (done != 0) {
            if (done > 0) {
                tiku_workspace_cache_forget(app->desk, ew->window);
                desktop_damage_all(app);
            }
            return done > 0 ? 0 : -1;
        }
    }
    ew->window->frame.w = w + 2 * TIKU_WINDOW_BORDER;
    ew->window->frame.h = h + tiku_window_tab_h() +
                          2 * TIKU_WINDOW_BORDER;
    /* Clamped to the screen as at opening: the top-left corner stays on
     * when the window does not fit. */
    if (ew->window->frame.y + ew->window->frame.h > app->surf->h) {
        ew->window->frame.y = app->surf->h - ew->window->frame.h;
    }
    if (ew->window->frame.x + ew->window->frame.w > app->surf->w) {
        ew->window->frame.x = app->surf->w - ew->window->frame.w;
    }
    if (ew->window->frame.y < 0) {
        ew->window->frame.y = 0;
    }
    if (ew->window->frame.x < 0) {
        ew->window->frame.x = 0;
    }
    desktop_damage_all(app);
    return 0;
}

/**
 * @brief An application asks for the file panel: the desktop shows its
 *        panel and answers later.
 *
 * One question at a time: while the desktop's own question or an
 * application's question is up, another application's is refused, not
 * queued, and may be asked again.  The window whose question is up may ask
 * a newer one, which replaces it.
 *
 * @return 1 when the panel opened, 0 when refused.
 */
static int
embed_svc_pick(void *ctx, uint32_t id, int mode, const char *start,
               const char *name)
{
    struct desktop_embed *slot = ctx;
    desktop_t *app = slot->app;

    if (panel_asks_desktop(app) ||
        (app->pending_pick.kind != 0 &&
         !(app->pending_pick.kind == 1 && app->pending_pick.slot == slot &&
           app->pending_pick.window == id))) {
        return 0;
    }
    app->pending_pick.kind = 1;
    app->pending_pick.slot = slot;
    app->pending_pick.window = id;
    app->pending_pick.local = 0;
    if (mode == TIKU_APP_PICK_SAVE) {
        tiku_trk_panel_window_open_save(&app->file_panel,
            &app->pending_pick, TIKU_TRK_CMD_APP_PICK, start, name);
    } else if (mode == TIKU_APP_PICK_LOCAL_FOLDER) {
        /* A folder is the answer, as in the desktop's own folder
         * questions. */
        tiku_trk_panel_window_open(&app->file_panel, &app->pending_pick,
                                   TIKU_TRK_CMD_APP_PICK, start);
    } else {
        /* To open, a non-empty @p name filters the offer: only that file
         * name can be chosen, and every other file is greyed. */
        tiku_trk_panel_window_open_file(&app->file_panel,
            &app->pending_pick, TIKU_TRK_CMD_APP_PICK, start, name);
    }
    desktop_damage_all(app);
    return 1;
}

/**
 * @brief Close one window of an application; the last one closing stops
 *        the application.
 *
 * @param tell nonzero when the desktop closed it and the application is to
 *        be told; zero when the application asked.
 */
void
embed_drop_window(struct embed_win *ew, int tell)
{
    struct desktop_embed *slot = (ew != NULL) ? ew->slot : NULL;
    tiku_window_t *window;

    if (slot == NULL || ew->window == NULL) {
        return;
    }
    window = ew->window;
    ew->window = NULL;          /* before the close, so nothing re-enters */
    ew->paint = NULL;
    ew->paint_app = NULL;
    free(ew->frame);
    ew->frame = NULL;
    ew->fw = 0;
    ew->fh = 0;
    if (slot->app->embed_press == ew) {
        slot->app->embed_press = NULL;
    }
    tiku_workspace_close(slot->app->desk, window);
    if (tell && slot->running && slot->descriptor->closed != NULL) {
        slot->descriptor->closed(slot->state, ew->id);
    }
    desktop_damage_all(slot->app);
    if (embed_window_count(slot) == 0) {
        embed_stop(slot);
    }
}

/**
 * @brief Let the person resize window @p id from now on.
 * @return 0, or -1 for no such window.
 */
static int
embed_svc_sizeable(void *ctx, uint32_t id)
{
    struct desktop_embed *slot = ctx;
    struct embed_win *ew = embed_win_of_id(slot, id);

    if (ew == NULL || ew->window == NULL) {
        return -1;
    }
    /* A resizable window gets the zoom box too: to the whole desk and
     * back. */
    tiku_window_set_size_controls(ew->window, 1, 1);
    return 0;
}

/** @brief Set the desk's clipboard to @p text, for an application in this
 *         process.  @return 1 after complete publication, else 0. */
static int
embed_svc_clip_set(void *ctx, const char *text)
{
    (void)ctx;
    if (!text) text = "";
    /* The new stamp makes clip_mirror() send the text to the remote
     * sessions on the next turn, as for a field's copy. */
    return tiku_clipboard_import(text, strlen(text));
}

/** @brief The clipboard's text, the desk's own, and its stamp. */
static const char *
embed_svc_clip_text(void *ctx, unsigned *stamp)
{
    (void)ctx;
    if (stamp != NULL) {
        *stamp = tiku_clipboard_stamp();
    }
    return tiku_clipboard_text();
}

/** @brief Bring one of this application's windows to the front. */
static int
embed_svc_raise(void *ctx, uint32_t id)
{
    struct desktop_embed *slot = ctx;
    struct embed_win *ew = embed_win_of_id(slot, id);

    if (ew == NULL) {
        return -1;
    }
    tiku_workspace_activate(slot->app->desk, ew->window);
    desktop_damage_all(slot->app);
    return 0;
}

/** @brief Close window @p id at the application's own request. */
static void
embed_svc_close(void *ctx, uint32_t id)
{
    struct desktop_embed *slot = ctx;

    /* The application asked, so it is not told. */
    embed_drop_window(embed_win_of_id(slot, id), 0);
}

/**
 * @brief Stop the embedded application in @p slot: its stop hook, then
 *        every window it still holds.  A stopped slot is left alone.
 */
void
embed_stop(struct desktop_embed *slot)
{
    desktop_t *app = slot->app;
    int j;

    if (!slot->running) {
        return;
    }
    slot->running = 0;
    if (slot->descriptor->stop != NULL) {
        slot->descriptor->stop(slot->state);
    }
    slot->state = NULL;
#if TIKU_SHELL_PACKAGE_HOST
    if (app->pending_pick.slot == slot) {
        app->pending_pick.slot = NULL;
        app->pending_pick.kind = 0;
        tiku_trk_panel_window_close(&app->file_panel);
    }
#endif
    for (j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
        struct embed_win *ew = &slot->win[j];

        if (ew->window != NULL) {
            tiku_workspace_close(app->desk, ew->window);
            ew->window = NULL;
        }
        free(ew->frame);
        ew->frame = NULL;
        if (app->embed_press == ew) {
            app->embed_press = NULL;
        }
    }
    desktop_damage_all(app);
}

/**
 * @brief Hand @p ev to the application with the id of window @p ew; an
 *        application with no windowed handler gets its plain one.
 * Stops the application when its handler returns nonzero.
 * @return nonzero when the application says it is done.
 */
int
embed_deliver(struct embed_win *ew, const tiku_event_t *ev)
{
    struct desktop_embed *slot = (ew != NULL) ? ew->slot : NULL;

    if (slot == NULL || !slot->running) {
        return 0;
    }
    int done=tiku_app_deliver_event(slot->descriptor, slot->state,ew->id,ev);
    if(done)embed_stop(slot);
    return done;
}
#if TIKU_SHELL_BOARD_SERVICES


/*---------------------------------------------------------------------------*/
/* BOARD, PATH AND HELP SERVICES, AND STARTING AN APPLICATION                */
/*---------------------------------------------------------------------------*/

/** @brief The boards the desktop has mounted, for a hosted application. */
static int
embed_svc_board_names(void *ctx, char *out, size_t max)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_names(slot->app, out, max);
}

/** @brief The current device (empty for this machine), for an app that
 *         defaults its work to it. */
static int
embed_svc_current_device(void *ctx, char *out, size_t max)
{
    struct desktop_embed *slot = ctx;

    if (out == NULL || max == 0u) {
        return 0;
    }
    snprintf(out, max, "%s", slot->app->current_device);
    return (int)strlen(out);
}

/** @brief What a board says about itself, for an app that shows it. */
static int
embed_svc_device_stats(void *ctx, const char *board, char *out, size_t max)
{
    struct desktop_embed *slot = ctx;

    return desktop_device_stats(slot->app, board, out, max);
}

/** @brief Run a program on a board, telling this slot what it prints. */
static int
embed_svc_board_run(void *ctx, const char *board, const char *program)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_run(slot->app, slot, board, program);
}

/** @brief Answer the running program's INPUT. */
static int
embed_svc_board_input(void *ctx, const char *text)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_input(slot->app, text);
}

/** @brief Save a program on a board, telling this slot when it is
 *         saved. */
static int
embed_svc_board_save(void *ctx, const char *board, const char *name,
                     const char *program)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_save(slot->app, slot, board, name, program);
}

/** @brief The port a board is on. */
static int
embed_svc_board_port(void *ctx, const char *board, char *out, size_t max)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_port(slot->app, board, out, max);
}

/** @brief The processor a board reports. */
static int
embed_svc_board_mcu(void *ctx, const char *board, char *out, size_t max)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_mcu(slot->app, board, out, max);
}

/** @brief Look for boards on this machine's ports; the slot is told when
 *         the look ends. */
static int
embed_svc_board_find(void *ctx)
{
    struct desktop_embed *slot = ctx;

    desktop_board_look_begin(slot->app, -1, slot);
    return 1;
}
#endif


/**
 * @brief Open @p path for an application: a folder in a folder window,
 *        anything else through open_one(), and, when nothing opens it, the
 *        folder that holds it.
 * @return 1 when something opened.
 */
int
desktop_app_open_path(desktop_t *app, const char *path)
{
    tiku_model_t model;

    if (app == NULL || path == NULL ||
        app->backend == NULL ||
        app->backend->ops->stat(app->backend, path,
                                      &model) != 0) {
        return 0;
    }
    tiku_trail("open %s for an application", path);
    /* A folder opens in a folder window of its own. */
    if (tiku_model_is_container(&model)) {
        return open_folder(app, path) ? 1 : 0;
    }
    if (open_one(app, &model)) {
        return 1;
    }
    /* No application opens it (a fresh machine has no registry): open
     * the folder holding it. */
    {
        char folder[TIKU_PATH_MAX];
        char *slash;

        snprintf(folder, sizeof folder, "%s", path);
        slash = strrchr(folder, '/');
        if (slash == NULL || slash == folder) {
            return 0;
        }
        *slash = '\0';
        return open_folder(app, folder) != NULL;
    }
}

/** @brief Play the timer sound for the hosted application. */
static void embed_svc_ring(void *ctx)
{
    (void)ctx;
    tiku_sound_play(TIKU_SOUND_TIMER);
}

/** @brief Open @p path for the hosted application, as
 *         desktop_app_open_path() does. */
static int embed_svc_open_path(void *ctx, const char *path)
{
    struct desktop_embed *slot = ctx;
    return slot && desktop_app_open_path(slot->app, path);
}

/**
 * @brief Remember the help page this application named for itself.
 * @return whether the desktop has a help folder.
 */
static int embed_svc_help_page(void *ctx, const char *page)
{
    struct desktop_embed *slot = ctx;

    if (slot == NULL) return 0;
    snprintf(slot->help_page, sizeof slot->help_page, "%s",
             page != NULL ? page : "");
    return desktop_help_ready(slot->app);
}

/** @brief Open help page @p page for the application; a name of 256 bytes
 *         or more is refused. */
static int embed_svc_help_open(void *ctx, const char *page)
{
    struct desktop_embed *slot = ctx;
    if (!slot || !page || strlen(page) >= 256) return 0;
    return desktop_help_open(slot->app, page);
}

/**
 * @brief Show generated HTML under @p title in the reader, which owns it
 *        from then on; HTML over 15000 bytes or a title over 127 is
 *        refused.
 */
static int embed_svc_help_html(void *ctx, const char *title, const char *html)
{
    struct desktop_embed *slot = ctx;
    if (!slot || !html || strlen(html) > 15000 ||
        (title && strlen(title) > 127)) return 0;
    return desktop_help_html(slot->app, title, html);
}
#if TIKU_SHELL_BOARD_SERVICES


/** @brief Release a board: unmount it and close its port and its window
 *         channel, and remember it for a reclaim. */
static int
embed_svc_board_release(void *ctx, const char *board)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_release(slot->app, board);
}

/** @brief Ask for a released board back. */
static int
embed_svc_board_reclaim(void *ctx, const char *board)
{
    struct desktop_embed *slot = ctx;

    /* The slot is told RECLAIMED or FAILED once every port has answered;
     * this returns only whether the asking was taken. */
    return desktop_board_reclaim(slot->app, board, -1, slot);
}

/** @brief Break the running program. */
static int
embed_svc_board_stop(void *ctx)
{
    struct desktop_embed *slot = ctx;

    return desktop_board_stop(slot->app);
}
#endif


/**
 * @brief Host @p descriptor in this process, over workspace services.
 *
 * @return nonzero when it started and took a slot.
 */
static int
embed_start_document(desktop_t *app, const tiku_app_descriptor_t *descriptor, const char *path)
{
    struct desktop_embed *slot = NULL;
    int i;

    for (i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        if (!app->embeds[i].running
#if TIKU_SHELL_PACKAGE_HOST
            && !app->package_image[i]
#endif
        ) {
            slot = &app->embeds[i];
            break;
        }
    }
    if (slot == NULL || descriptor == NULL || descriptor->start == NULL) {
        return 0;
    }
    memset(slot, 0, sizeof *slot);
    slot->app = app;
    slot->descriptor = descriptor;
    slot->next_id = 1;
    /* The services table lives in the slot: an application keeps the
     * pointer for its lifetime, and each table's context is its own
     * slot. */
    slot->services.ctx = slot;
#if TIKU_SHELL_TOUCH_KEYBOARD
    slot->services.send_message = embed_text_focus;
#endif
    slot->services.open = embed_svc_open;
    slot->services.open_drawn = embed_svc_open_drawn;
    slot->services.redraw = embed_svc_redraw;
    slot->services.redraw_part = embed_svc_redraw_part;
    slot->services.frame = embed_svc_frame;
    slot->services.menus = embed_svc_menus;
    slot->services.close = embed_svc_close;
    slot->services.place = embed_svc_place;
    slot->services.resize = embed_svc_resize;
    slot->services.pick = embed_svc_pick;
    slot->services.raise_window = embed_svc_raise;
    slot->services.sizeable = embed_svc_sizeable;
    slot->services.clip_set = embed_svc_clip_set;
    slot->services.clip_text = embed_svc_clip_text;
#if TIKU_SHELL_BOARD_SERVICES

    slot->services.board_names = embed_svc_board_names;
    slot->services.current_device = embed_svc_current_device;
    slot->services.device_stats = embed_svc_device_stats;
    slot->services.board_run = embed_svc_board_run;
    slot->services.board_input = embed_svc_board_input;
        slot->services.board_stop = embed_svc_board_stop;
        slot->services.board_save = embed_svc_board_save;
        slot->services.board_port = embed_svc_board_port;
    slot->services.board_mcu = embed_svc_board_mcu;
        slot->services.board_release = embed_svc_board_release;
#endif

    slot->services.open_path = embed_svc_open_path;
    slot->services.ring = embed_svc_ring;
#if TIKU_SHELL_BOARD_SERVICES

        slot->services.board_reclaim = embed_svc_board_reclaim;
    slot->services.board_find = embed_svc_board_find;
#endif

    slot->services.help_page = embed_svc_help_page;
    slot->services.help_open = embed_svc_help_open;
    slot->services.help_html = embed_svc_help_html;
    slot->services.startup_document = path;
    int result = descriptor->start(&slot->state, &slot->services);
    slot->services.startup_document = NULL;
    if (result != 0) {
#if TIKU_SHELL_PACKAGE_HOST
        for (i = 0; i < TIKU_TRK_EMBED_WINDOWS; ++i)
            embed_drop_window(&slot->win[i], 0);
        if (app->pending_pick.slot == slot) {
            app->pending_pick.slot = NULL;
            app->pending_pick.kind = 0;
            tiku_trk_panel_window_close(&app->file_panel);
        }
        slot->descriptor = NULL;
#endif
        return 0;
    }
    slot->running = 1;
    return 1;
}

int
embed_start(desktop_t *app, const tiku_app_descriptor_t *descriptor)
{
    return embed_start_document(app, descriptor, NULL);
}

/**
 * @brief Start @p descriptor, or, when an application with its id runs,
 *        bring that application's window forward.
 * @return nonzero when it runs.
 */
int
embed_open_or_raise(desktop_t *app, const tiku_app_descriptor_t *descriptor)
{
    int i;

    if (descriptor == NULL || descriptor->id == NULL) {
        return 0;
    }
    for (i = 0; i < TIKU_TRK_EMBED_MAX; i++) {
        struct desktop_embed *slot = &app->embeds[i];

        if (slot->running && slot->descriptor->id != NULL &&
            strcmp(slot->descriptor->id, descriptor->id) == 0) {
            int j;

            /* The window in the lowest slot the application holds. */
            for (j = 0; j < TIKU_TRK_EMBED_WINDOWS; j++) {
                if (slot->win[j].window != NULL) {
                    tiku_workspace_activate(app->desk,
                                                 slot->win[j].window);
                    break;
                }
            }
            desktop_damage_all(app);
            return 1;
        }
    }
    return embed_start(app, descriptor);
}
