/*
 * Desktop shell and file manager.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_desktop_draw.c - drawing a frame: the backdrop, the windows, the
 * Deskbar, the menus and the overlays, and presenting it to the display;
 * the damage that asks for a frame, the screen resize and the font change
 * that reshape it, and the background work done each turn.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_shell_product.h"
#include "tiku_state.h"
#include "tiku_trail.h"
#include "tiku_trk_desktop_private.h"
#include <sys/stat.h>
#include <time.h>

/* Used before they are defined. */
void desktop_draw_splash(desktop_t *app);
void desktop_draw_overlays(desktop_t *app);
void desktop_draw_popup(desktop_t *app);
void desktop_draw_bars(desktop_t *app);
void desktop_draw_drag(desktop_t *app);
void desktop_draw_lens(desktop_t *app);
void desktop_draw_calibrate(desktop_t *app);
void desktop_draw_strip_drag(desktop_t *app);
/* End of the forward declarations. */

/** @brief The preferences' backdrop colour, taken as the desktop's. */
void
set_backdrop_color(void *context, const tiku_trk_color_t *color)
{
    desktop_t *app = context;

    if (app != NULL && color != NULL) {
        app->backdrop_color = TIKU_RGB(color->r, color->g, color->b);
    }
}

/**
 * @brief The clock's periodic task: repaint when the Deskbar clock's text
 *        changes (DB-044).
 * @return 0, so the task stays scheduled.
 */
int
tick_clock(void *ctx)
{
    desktop_t *app = ctx;
    char stamp[64];

    if (tiku_trk_deskbar_clock_stamp(app->deskbar, stamp,
                                     sizeof stamp) &&
        strcmp(stamp, app->clock_stamp) != 0) {
        /* The first stamp seen is recorded without a repaint: the
         * settings and a test fixture's frozen clock arrive after the
         * loop starts.  The clock is drawn in the Deskbar. */
        if (app->clock_stamp[0] != '\0' && !app->widget_mode) {
            desktop_damage(app, tiku_trk_deskbar_frame(app->deskbar));
        }
        snprintf(app->clock_stamp, sizeof app->clock_stamp, "%s", stamp);
    }
    return 0;
}

/**
 * @brief Present the frame on the display, only its damaged region after a
 *        bounded frame.  With no host nothing is presented: the surface is
 *        the output, and -shot writes it.
 */
void
blit(desktop_t *app)
{
    if (app->host && tiku_host_present_in(app->host, app->surf,
            app->frame_partial ? &app->frame_damage : NULL) < 0) {
        desktop_damage_all(app);
        return;
    }
    /* A lit pill's time starts with the frame that shows it and again with
     * a full frame, which is what its action draws. */
    if (app->widget_pill_lit != DESK_PILL_NONE &&
        (app->widget_pill_lit_until == 0 || !app->frame_partial)) {
        app->widget_pill_lit_until = tiku_trk_now() + DESK_PILL_LIT_US;
    }
    if (app->theme_target >= 0 && app->theme_submitted && !app->frame_partial &&
        app->theme_mode == app->theme_target &&
        !tiku_trk_settings_save_busy(app->settings)) {
        app->theme_target = -1;
        tiku_alert_t *alert = alert_model(app);
        if (alert->open && alert->tag == TIKU_TRK_ALERT_TAG_THEME_SWITCH) {
            tiku_rect_t dialog = tiku_trk_status_overlay_alert_frame(&app->status_overlay);
            tiku_alert_reset(alert);
            desktop_damage(app, dialog);
        }
    }
}

/**
 * @brief Resize the surface and tell every window controller the new
 *        screen size.  @return 1 when the size changed, 0 when it did
 *        not or the request was empty, -1 when the surface refused.
 */
int
resize_desktop(desktop_t *app, int width, int height)
{
    if (app == NULL || width <= 0 || height <= 0 ||
        (width == app->surf->w && height == app->surf->h)) {
        return 0;
    }
    if (tiku_surface_resize(app->surf, width, height,
                                 app->backdrop_color) != 0) {
        return -1;
    }
    app->status_overlay.screen_w = width;
    app->status_overlay.screen_h = height;
    app->find_window.screen_w = width;
    app->find_window.screen_h = height;
    app->select_window.screen_w = width;
    app->select_window.screen_h = height;
    app->prefs_window.screen_w = width;
    app->prefs_window.screen_h = height;
    app->deskbar_prefs_window.screen_w = width;
    app->deskbar_prefs_window.screen_h = height;
    app->desktop_prefs_window.screen_w = width;
    app->desktop_prefs_window.screen_h = height;
    app->fonts_window.screen_w = width;
    app->fonts_window.screen_h = height;
    app->sounds_window.screen_w = width;
    app->sounds_window.screen_h = height;
    app->open_with_window.screen_w = width;
    app->open_with_window.screen_h = height;
    app->switcher_window.screen_w = width;
    app->switcher_window.screen_h = height;
    app->file_panel.screen_w = width;
    app->file_panel.screen_h = height;
    app->folder_render.screen_w = width;
    app->folder_render.screen_h = height;
    app->folder_lifecycle.screen_w = width;
    app->folder_lifecycle.screen_h = height;
    (void)tiku_trk_desktop_view_resize(&app->desktop_view, width, height);
    app->drop_controller.screen_w = width;
    app->drop_controller.screen_h = height;
    return 1;
}

/**
 * @brief Keep the row height in step with the plain font: when the font's
 *        height changes, set the new row height in every controller that
 *        keeps a copy, give an open Select window its new height, and
 *        repaint.
 * @note Called at the start of every frame, so a font changed from any
 *       window is followed.
 */
static void
follow_font(desktop_t *app)
{
    int want = tiku_font_plain()->height + 5;

    if (want == app->row_h) {
        return;
    }
    app->row_h = want;
    app->folder_render.row_h = want;
    app->band_controller.row_h = want;
    app->drag_target.row_h = want;
    app->file_panel.row_h = want;
    app->script_adapter.row_h = want;
    /*
     * The open views are not set here: each folder sets its view's row
     * height from folder_render when it draws, after this runs.
     */
    tiku_trk_select_window_refit(&app->select_window);
    tiku_workspace_cache_forget(app->desk, NULL);
    desktop_damage_all(app);
}

/** @brief Ask for a full frame. */
void
desktop_damage_all(desktop_t *app)
{
    app->dirty = 1;
}

/** @brief The pixels in @p r. */
static int64_t
rect_area(tiku_rect_t r)
{
    return (int64_t)r.w * r.h;
}

/** @brief @p rect widened by the reach of a window's shadow. */
static tiku_rect_t
shadow_reach(tiku_rect_t rect)
{
    rect.x -= TIKU_WINDOW_SHADOW; rect.y -= TIKU_WINDOW_SHADOW;
    rect.w += 2 * TIKU_WINDOW_SHADOW; rect.h += 2 * TIKU_WINDOW_SHADOW;
    return rect;
}

/**
 * @brief Accumulate known damage without weakening a full invalidation.
 *
 * A rectangle whose union with the damage already asked for would cover
 * more than twice their two areas is drawn in the frame after instead.
 */
void desktop_damage_rect(desktop_t *app, tiku_rect_t rect)
{
    tiku_rect_t joined;

    if (rect.w <= 0 || rect.h <= 0) return;
    /* dirty == 1 asks for a full frame; bounded damage never turns it
     * into a partial one. */
    if (app->dirty && app->dirty != 2) return;
    if (!app->dirty) {
        app->damage = rect;
        app->dirty = 2;
        return;
    }
    joined = tiku_rect_union(app->damage, rect);
    if (rect_area(joined) > 2 * (rect_area(app->damage) + rect_area(rect))) {
        app->damage_next = app->damage_next.w > 0
            ? tiku_rect_union(app->damage_next, rect) : rect;
        return;
    }
    app->damage = joined;
}

/** @brief Include the shadow when invalidating a frame or control. */
void desktop_damage(desktop_t *app, tiku_rect_t rect)
{
    if (rect.w > 0 && rect.h > 0) desktop_damage_rect(app, shadow_reach(rect));
}

void
desktop_damage_window(desktop_t *app, tiku_window_t *window)
{
    if (window == NULL) {
        return;
    }
    tiku_workspace_cache_forget(app->desk, window);
    desktop_damage(app, window->frame);
}

/** @brief FNV-1a over @p n bytes at @p data, continuing from @p h. */
static uint32_t
scope_mix(uint32_t h, const void *data, size_t n)
{
    const unsigned char *b = data;
    size_t i;

    for (i = 0; i < n; i++) {
        h = (h ^ b[i]) * 16777619u;
    }
    return h;
}

/** @brief Where the open menus are drawn: none with no menu, all while a
 *         navigator walk shows, whose levels are placed as they are drawn. */
static tiku_rect_t
scope_menu_area(desktop_t *app)
{
    tiku_rect_t area;

    if (app->nav_on || app->spring_nav_on) {
        return tiku_trk_damage_all();
    }
    if (app->popup == NULL) {
        return tiku_trk_damage_none();
    }
    area = app->popup_frame;
    if (app->popup_sub != NULL) {
        area = tiku_rect_union(area, app->popup_sub_frame);
    }
    if (app->gbar_open >= 0) {
        area = tiku_rect_union(area, global_bar_rect(app));
    }
    if (app->bar_fl != NULL && app->bar_fl->win != NULL) {
        area = tiku_rect_union(area, app->bar_fl->win->frame);
    }
    return area;
}

void
desktop_scope_begin(desktop_t *app, desktop_scope_t *scope)
{
    uint32_t h = 2166136261u;
    const void *held[] = { app->popup, app->popup_sub, app->bar_fl,
                           app->popup_fl };
    int menus[] = { app->bar_open, app->gbar_open, app->gbar.open,
                    app->menus.bar.open, app->nav_on, app->spring_nav_on,
                    app->popup != NULL ? app->popup->hot : -1,
                    app->popup_sub != NULL ? app->popup_sub->hot : -1 };
    const void *edited[] = { app->folder_edit.rename_folder };
    int overlays[] = { app->folder_edit.renaming, app->finding,
                       app->qdrag_on, app->gbar_on, app->shot_pending,
                       app->widget_mode, app->widget_enter_pressed,
                       app->widget_return_pressed, app->widget_snap_pressed,
                       app->widget_screen_pressed,
                       alert_model(app)->open,
                       tiku_trk_drag_active(&app->drag),
                       tiku_trk_titleview_tracking(&app->tstrip),
                       tiku_trk_deskbar_raised(app->deskbar) };
    int i, n = tiku_workspace_count(app->desk);

    memset(scope, 0, sizeof *scope);
    scope->count = n < TIKU_WINDOW_MAX ? n : TIKU_WINDOW_MAX;
    scope->focused = tiku_workspace_focused(app->desk);
    scope->bar_window = app->bar_fl != NULL ? app->bar_fl->win : NULL;
    for (i = 0; i < scope->count; i++) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);

        scope->at[i].window = w;
        scope->at[i].generation = w->generation;
        scope->at[i].frame = w->frame;
        scope->at[i].shown = (w->open != 0) | (w->minimized != 0) << 1 |
                             (w->hidden != 0) << 2 | (w->plain != 0) << 3 |
                             (w->auto_hide_tab != 0) << 4;
        scope->at[i].pressed = w->pressed;
        scope->at[i].title = scope_mix(h, w->title, strlen(w->title));
    }
    scope->menus = scope_mix(scope_mix(scope_mix(scope_mix(h, held,
        sizeof held), menus, sizeof menus), &app->popup_frame,
        sizeof app->popup_frame), &app->popup_sub_frame,
        app->popup_sub != NULL ? sizeof app->popup_sub_frame : 0);
    scope->menu_area = scope_menu_area(app);
    scope->overlays = scope_mix(scope_mix(scope_mix(h, edited, sizeof edited),
        overlays, sizeof overlays), app->status, strlen(app->status));
}

/**
 * @brief Add @p rect to @p damage, deferring it to the next frame when their
 *        union would exceed twice their combined area.
 */
static tiku_rect_t
scope_add_rect(desktop_t *app, tiku_rect_t damage, tiku_rect_t rect)
{
    tiku_rect_t joined;

    if (tiku_trk_damage_is_none(rect) || tiku_trk_damage_is_all(damage)) {
        return damage;
    }
    if (tiku_trk_damage_is_none(damage)) {
        return rect;
    }
    joined = tiku_rect_union(damage, rect);
    if (rect_area(joined) > 2 * (rect_area(damage) + rect_area(rect))) {
        desktop_damage_later(app, rect);
        return damage;
    }
    return joined;
}

/** @brief Whether @p window has pixels on the screen. */
static int
scope_shown(const tiku_window_t *window)
{
    return window->open && !window->minimized && !window->hidden;
}

/**
 * @brief Add where two windows that swapped their order overlap, shadows
 *        included; @p was holds each window's earlier place in the stack.
 */
static tiku_rect_t
scope_add_restacked(desktop_t *app, tiku_rect_t damage,
                    const desktop_scope_t *now, const int *was)
{
    for (int i = 0; i < now->count; i++) {
        const tiku_window_t *low = now->at[i].window;

        if (!scope_shown(low)) continue;
        for (int j = i + 1; j < now->count; j++) {
            const tiku_window_t *high = now->at[j].window;

            if (was[i] < was[j] || !scope_shown(high)) continue;
            damage = scope_add_rect(app, damage,
                tiku_rect_intersect(shadow_reach(low->frame),
                                    shadow_reach(high->frame)));
        }
    }
    return damage;
}

tiku_rect_t
desktop_scope_bound(desktop_t *app, const desktop_scope_t *before,
                    tiku_window_t *own, tiku_rect_t also, int menus)
{
    desktop_scope_t now;
    tiku_rect_t damage = also;
    int was[TIKU_WINDOW_MAX];
    int i, j;

    desktop_scope_begin(app, &now);
    if (app->dirty == 1 || now.count != before->count ||
        now.overlays != before->overlays) {
        return tiku_trk_damage_all();
    }
    if (now.menus != before->menus) {
        if (!menus) {
            return tiku_trk_damage_all();
        }
        /* A folder window draws its own menu bar in its content, the open
         * menu's title lit, so its cached content no longer holds. */
        if (before->bar_window != NULL) {
            tiku_workspace_cache_forget(app->desk, before->bar_window);
        }
        if (now.bar_window != NULL) {
            tiku_workspace_cache_forget(app->desk, now.bar_window);
        }
        damage = tiku_trk_damage_union(damage, before->menu_area);
        damage = tiku_trk_damage_union(damage, now.menu_area);
        if (tiku_trk_damage_is_all(damage)) {
            return damage;
        }
    }
    for (i = 0; i < now.count; i++) {
        for (j = 0; j < before->count; j++) {
            if (before->at[j].window == now.at[i].window) {
                break;
            }
        }
        if (j == before->count ||
            before->at[j].generation != now.at[i].generation ||
            before->at[j].shown != now.at[i].shown ||
            memcmp(&before->at[j].frame, &now.at[i].frame,
                   sizeof now.at[i].frame) != 0) {
            return tiku_trk_damage_all();
        }
        was[i] = j;
        if (before->at[j].pressed != now.at[i].pressed ||
            before->at[j].title != now.at[i].title) {
            damage = tiku_trk_damage_union(damage, now.at[i].frame);
        }
    }
    if (now.focused != before->focused) {
        if (now.focused != NULL) {
            damage = scope_add_rect(app, damage,
                                    tiku_window_focus_area(now.focused));
        }
        if (before->focused != NULL) {
            damage = scope_add_rect(app, damage,
                                    tiku_window_focus_area(before->focused));
        }
        if (!app->widget_mode) {
            damage = scope_add_rect(app, damage,
                                    tiku_trk_deskbar_frame(app->deskbar));
            if (app->gbar_on == 1) {
                damage = scope_add_rect(app, damage, global_bar_rect(app));
            }
        }
    }
    damage = scope_add_restacked(app, damage, &now, was);
    if (own != NULL) {
        tiku_workspace_cache_forget(app->desk, own);
        damage = tiku_trk_damage_union(damage, own->frame);
    }
    return damage;
}

/**
 * @brief Draw one frame at clock @p started: within @p damage, or the whole
 *        screen when it is NULL, from the backdrop up to the force-quit
 *        banner.
 */
static void
draw_frame(desktop_t *app, const tiku_rect_t *damage, int64_t started)
{
    int partial = damage != NULL;

    tiku_clip_damage(app->surf, damage);
    app->frame_partial = partial;
    app->frame_damage = app->surf->clip;
    tiku_workspace_cache_mode(app->desk,
        partial ? TIKU_CACHE_REUSE : TIKU_CACHE_REFRESH);
    /* With a display the caches get the clock; a scripted run's frames
     * copy every content drawn whole. */
    tiku_workspace_cache_clock(app->desk, app->host != NULL ? started : 0);
    app->frame_pixels += (uint64_t)app->surf->clip.w*app->surf->clip.h;
    if (partial) app->partial_frames++;
    else app->full_frames++;
    /* The strip tracker's owner, refreshed per frame so only the window a
     * gesture is running in draws the slide and the guide (TS-063). */
    app->folder_render.strip_owner =
        (tiku_trk_titleview_tracking(&app->tstrip) != TIKU_TRK_TRACK_NONE)
            ? app->tstrip_fl : NULL;

    /* The workspace's draw begins by filling the clip with the backdrop,
     * so the frame is not filled here as well. */
    desktop_publish_teams(app);    /* a row per application */
    /* Animations (a window rising as it opens) get the clock only with
     * a display and Reduce motion off; with no host the frames stay
     * still for a script to read. */
    int motion = app->host != NULL &&
        !tiku_trk_prefs_get(prefs_model(app), "ReduceMotion");
    tiku_workspace_set_now(app->desk, motion ? started : 0);
    tiku_trk_deskbar_set_now(app->deskbar, motion ? started : 0);
    if (app->widget_mode) {
        tiku_workspace_draw(app->desk);
        desktop_draw_widget_return(app);
    } else if (!tiku_trk_deskbar_raised(app->deskbar)) {
        /* The bar not raised is drawn under the windows, which may
         * cover it; the drawing order is the z-order (DB-052). */
        tiku_trk_deskbar_draw(app->deskbar, app->surf);
        tiku_workspace_draw(app->desk);
        desktop_draw_widget_enter(app);
    } else {
        tiku_workspace_draw(app->desk);
        tiku_trk_deskbar_draw(app->deskbar, app->surf);
        desktop_draw_widget_enter(app);
    }
    desktop_draw_theme_pill(app);
    desktop_draw_widget_snap_guides(app);
    if (tiku_workspace_animating(app->desk)) {
        /* The next frame damages only where the animation moves. */
        desktop_damage(app, tiku_workspace_motion(app->desk));
    }
    /* A Deskbar menu still fading in asks for its own rectangle again. */
    if (!app->widget_mode) {
        desktop_damage(app, tiku_trk_deskbar_motion_damage(app->deskbar));
    }
    tiku_trk_responders_paint(&app->responders, app->surf);
    desktop_draw_strip_drag(app);
    desktop_draw_drag(app);
    desktop_draw_bars(app);
    desktop_draw_popup(app);
    desktop_draw_overlays(app);
    desktop_draw_lens(app);
    desktop_draw_calibrate(app);
    desktop_draw_splash(app);
    desktop_forcequit_overlay(app);
#if TIKU_SHELL_TOUCH_KEYBOARD
    desktop_keyboard_paint(app);
#endif
    tiku_clip_damage(app->surf, NULL);
}

/** @brief Shared width of the Desktop/Widgets mode toggle pill. */
static int
widget_mode_pill_width(void)
{
    const tiku_font_t *bold = tiku_font_bold();
    int tw_w = tiku_text_width(bold, "Widgets");
    int tw_d = tiku_text_width(bold, "Desktop");
    int tw = (tw_w > tw_d) ? tw_w : tw_d;
    int w = tw + 48;

    return (w < 104) ? 104 : w;
}

/**
 * @brief Draw the shared Desktop/Widgets toggle pill: shadow, rounded body,
 *        miniature toggle switch (knob left when @p on is 0, right when 1),
 *        and in bold the mode the switch shows: Desktop with the knob left,
 *        Widgets with it right.  A pill that is @p lit is filled with the
 *        selection colour and carries its outline, label and switch in the
 *        selection's text colour.
 */
static void
draw_widget_mode_pill(tiku_surface_t *s, tiku_rect_t pill, int lit, int on)
{
    const tiku_font_t *bold = tiku_font_bold();
    tiku_rect_t shadow = { pill.x + 1, pill.y + 2, pill.w, pill.h };
    tiku_rect_t track = { pill.x + 9, pill.y + (pill.h - 12) / 2, 22, 12 };
    tiku_rect_t knob = { on ? (track.x + track.w - 11) : (track.x + 1),
                         track.y + 1, 10, 10 };
    tiku_rect_t label_box = { track.x + track.w + 4, pill.y,
                              pill.x + pill.w - (track.x + track.w + 8),
                              pill.h };
    tiku_rgb_t shadow_col = tiku_theme_is_dark()
                                ? TIKU_RGB(0x0a, 0x0d, 0x12)
                                : tiku_tint(TIKU_C_PANEL, 1.55f);
    tiku_rgb_t accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                                : TIKU_C_SELECT;
    tiku_rgb_t bg = lit ? accent : TIKU_C_PANEL;
    tiku_rgb_t ink = lit ? TIKU_C_SELTEXT : TIKU_C_TEXT;
    /* The outline in the text colour keeps a lit pill apart from a
     * backdrop of the selection colour. */
    tiku_rgb_t border = lit ? TIKU_C_SELTEXT : tiku_tint(TIKU_C_PANEL, 1.48f);
    /* On a lit pill the knob's side alone tells on from off: the track is
     * a darker shade of the pill's colour. */
    tiku_rgb_t track_bg = lit ? tiku_tint(accent, 1.38f)
                        : on  ? accent : tiku_tint(TIKU_C_PANEL, 1.28f);

    tiku_fill_round(s, shadow, 6, TIKU_CORNER_ALL, shadow_col);
    tiku_fill_round(s, pill, 6, TIKU_CORNER_ALL, bg);
    tiku_frame_round(s, pill, 6, TIKU_CORNER_ALL, border);
    tiku_fill_round(s, track, 6, TIKU_CORNER_ALL, track_bg);
    tiku_frame_round(s, track, 6, TIKU_CORNER_ALL, border);
    tiku_fill_round(s, knob, 5, TIKU_CORNER_ALL, TIKU_C_SELTEXT);
    tiku_text_centered(s, bold, label_box, on ? "Widgets" : "Desktop", ink);
}

/**
 * @brief Draw the Snap pill: shadow, rounded body, a two by two grid and
 *        the bold label.  A pill that is @p lit is filled with the
 *        selection colour and carries its outline, grid and label in the
 *        selection's text colour.
 */
static void
draw_widget_snap_pill(tiku_surface_t *s, tiku_rect_t sp, int lit)
{
    tiku_rect_t shadow = { sp.x + 1, sp.y + 2, sp.w, sp.h };
    tiku_rgb_t accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                                : TIKU_C_SELECT;
    tiku_rgb_t glyph = lit ? TIKU_C_SELTEXT : accent;
    int gx = sp.x + 10;
    int gy = sp.y + (sp.h - 11) / 2;
    tiku_rect_t label = { gx + 14, sp.y, sp.x + sp.w - (gx + 18), sp.h };

    tiku_fill_round(s, shadow, 6, TIKU_CORNER_ALL, TIKU_RGB(0x0a, 0x0d, 0x12));
    tiku_fill_round(s, sp, 6, TIKU_CORNER_ALL, lit ? accent : TIKU_C_PANEL);
    tiku_frame_round(s, sp, 6, TIKU_CORNER_ALL,
                     lit ? TIKU_C_SELTEXT : tiku_tint(TIKU_C_PANEL, 1.48f));
    tiku_fill(s, (tiku_rect_t){ gx,     gy,     5, 5 }, glyph);
    tiku_fill(s, (tiku_rect_t){ gx + 6, gy,     5, 5 }, glyph);
    tiku_fill(s, (tiku_rect_t){ gx,     gy + 6, 5, 5 }, glyph);
    tiku_fill(s, (tiku_rect_t){ gx + 6, gy + 6, 5, 5 }, glyph);
    tiku_text_centered(s, tiku_font_bold(), label, "Snap",
                       lit ? TIKU_C_SELTEXT : TIKU_C_TEXT);
}

void
desktop_widget_pill_acted(desktop_t *app, int pill, tiku_rect_t rect)
{
    tiku_rect_t damage = tiku_inset(rect, -4);

    app->widget_pill_lit = pill;
    app->widget_pill_lit_until = 0;
    app->widget_pill_flipped = pill == DESK_PILL_MODE;
    draw_frame(app, &damage, tiku_trk_now());
    blit(app);
    app->widget_pill_flipped = 0;
}

int
desktop_widget_pill_tick(desktop_t *app, int64_t now, tiku_rect_t *damage)
{
    tiku_rect_t rect;

    *damage = tiku_trk_damage_none();
    if (app->widget_pill_lit == DESK_PILL_NONE ||
        app->widget_pill_lit_until == 0 || now < app->widget_pill_lit_until) {
        return 0;
    }
    rect = app->widget_pill_lit == DESK_PILL_THEME
               ? desktop_theme_pill_rect(app)
           : app->widget_pill_lit == DESK_PILL_SNAP
               ? desktop_widget_snap_rect(app)
           : app->widget_mode ? desktop_widget_return_rect(app)
                              : desktop_widget_enter_rect(app);
    app->widget_pill_lit = DESK_PILL_NONE;
    *damage = tiku_inset(rect, -4);
    return 1;
}

tiku_rect_t
desktop_widget_enter_rect(const desktop_t *app)
{
    int w = widget_mode_pill_width();
    int h = 28;
    int sw = (app != NULL && app->surf != NULL) ? app->surf->w : DESK_W;
    int sh = (app != NULL && app->surf != NULL) ? app->surf->h : DESK_H;
    int x = 12;
    int y = sh - h - 12;

    if (app != NULL && app->deskbar != NULL &&
        tiku_trk_deskbar_shown(app->deskbar)) {
        tiku_rect_t bar = tiku_trk_deskbar_frame(app->deskbar);

        if (bar.w > bar.h && bar.y > sh / 2 && bar.y - h - 10 < y) {
            y = bar.y - h - 10;
        } else if (bar.h > bar.w && bar.x < sw / 2 &&
                   bar.y + bar.h > y - 4 && bar.x + bar.w + 12 > x) {
            x = bar.x + bar.w + 12;
        }
    }
    if (y < 12) {
        y = 12;
    }
    return (tiku_rect_t){ x, y, w, h };
}

void
desktop_draw_widget_enter(desktop_t *app)
{
    tiku_surface_t *s;
    tiku_rect_t pill;

    if (app == NULL || app->widget_mode || app->surf == NULL) {
        return;
    }
    s = app->surf;
    pill = desktop_widget_enter_rect(app);
    if (s->damage_active &&
        (pill.x + pill.w + 2 <= s->damage.x ||
         pill.y + pill.h + 3 <= s->damage.y ||
         pill.x - 1 >= s->damage.x + s->damage.w ||
         pill.y - 1 >= s->damage.y + s->damage.h)) {
        return;
    }
    draw_widget_mode_pill(s, pill, app->widget_enter_pressed ||
                              app->widget_pill_lit == DESK_PILL_MODE,
                          app->widget_pill_flipped);
}

tiku_rect_t
desktop_widget_return_rect(const desktop_t *app)
{
    int w = widget_mode_pill_width();
    int h = 28;
    int sh = (app != NULL && app->surf != NULL) ? app->surf->h : DESK_H;
    int y = sh - h - 12;

    if (y < 12) {
        y = 12;
    }
    return (tiku_rect_t){ 12, y, w, h };
}

tiku_rect_t
desktop_widget_snap_rect(const desktop_t *app)
{
    tiku_rect_t ret = desktop_widget_return_rect(app);
    int tw = tiku_text_width(tiku_font_bold(), "Snap");
    int w = tw + 34;

    if (w < 78) {
        w = 78;
    }
    return (tiku_rect_t){ ret.x + ret.w + 8, ret.y, w, ret.h };
}

int
desktop_widget_screens(const desktop_t *app)
{
    int last = 0;

    for (int i = 0; i < tiku_workspace_count(app->desk); i++) {
        const tiku_window_t *w = tiku_workspace_at(app->desk, i);
        int screen;

        if (w == NULL || !w->open || !w->auto_hide_tab) {
            continue;
        }
        screen = w->hidden ? w->widget_screen : app->widget_screen;
        if (screen > last) {
            last = screen;
        }
    }
    return last + 1;
}

tiku_rect_t
desktop_widget_screens_rect(const desktop_t *app)
{
    tiku_rect_t r = desktop_widget_snap_rect(app);
    int n = desktop_widget_screens(app);

    r.x += r.w + 8;
    r.w = n > 1 ? n * DESK_SCREEN_PILL_W : 0;
    return r;
}

tiku_rect_t
desktop_widget_pills_rect(const desktop_t *app)
{
    tiku_rect_t r = desktop_widget_return_rect(app);
    tiku_rect_t last = desktop_widget_screens_rect(app);

    if (last.w == 0) {
        last = desktop_widget_snap_rect(app);
    }
    r.w = last.x + last.w - r.x;
    return r;
}

/**
 * @brief Draw the screen pill: shadow, rounded body and the numbers of the
 *        screens, the one shown filled with the selection colour.  While
 *        the pill is held, that is the one a release shows.
 */
static void
draw_widget_screen_pill(tiku_surface_t *s, const desktop_t *app)
{
    tiku_rect_t pill = desktop_widget_screens_rect(app);
    int shown = app->widget_screen_pressed ? app->widget_screen_pressed - 1
                                           : app->widget_screen;

    if (pill.w == 0) {
        return;
    }
    tiku_fill_round(s, (tiku_rect_t){ pill.x + 1, pill.y + 2, pill.w, pill.h },
                    6, TIKU_CORNER_ALL, TIKU_RGB(0x0a, 0x0d, 0x12));
    tiku_fill_round(s, pill, 6, TIKU_CORNER_ALL, TIKU_C_PANEL);
    tiku_frame_round(s, pill, 6, TIKU_CORNER_ALL, tiku_tint(TIKU_C_PANEL, 1.48f));
    for (int i = 0; i * DESK_SCREEN_PILL_W < pill.w; i++) {
        tiku_rect_t at = { pill.x + i * DESK_SCREEN_PILL_W, pill.y,
                           DESK_SCREEN_PILL_W, pill.h };
        char number[12];

        if (i == shown) {
            tiku_fill_round(s, tiku_inset(at, 3), 4, TIKU_CORNER_ALL,
                            tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                                    : TIKU_C_SELECT);
        }
        snprintf(number, sizeof number, "%d", i + 1);
        tiku_text_centered(s, tiku_font_bold(), at, number,
                           i == shown ? TIKU_C_SELTEXT : TIKU_C_TEXT);
    }
}

void
desktop_draw_widget_return(desktop_t *app)
{
    tiku_surface_t *s;
    tiku_rect_t pill, sp;
    int i, n, visible_widgets = 0;

    if (app == NULL || !app->widget_mode || app->surf == NULL) {
        return;
    }
    s = app->surf;
    n = tiku_workspace_count(app->desk);
    for (i = 0; i < n; i++) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);
        if (w != NULL && w->open && !w->hidden && !w->minimized &&
            w->auto_hide_tab) {
            visible_widgets++;
        }
    }
    if (visible_widgets == 0) {
        const tiku_font_t *f = tiku_font_plain();
        tiku_rect_t hint = { 0, s->h / 2 - 14, s->w, 28 };
        tiku_text_centered(s, f, hint,
                           "Widgets mode - tap Widgets to leave",
                           tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL));
    }
    pill = desktop_widget_return_rect(app);
    sp = desktop_widget_pills_rect(app);
    if (s->damage_active &&
        (sp.x + sp.w + 2 <= s->damage.x ||
         pill.y + pill.h + 3 <= s->damage.y ||
         pill.x - 1 >= s->damage.x + s->damage.w ||
         pill.y - 1 >= s->damage.y + s->damage.h)) {
        return;
    }
    draw_widget_mode_pill(s, pill, app->widget_return_pressed ||
                              app->widget_pill_lit == DESK_PILL_MODE,
                          !app->widget_pill_flipped);
    draw_widget_snap_pill(s, desktop_widget_snap_rect(app),
                          app->widget_snap_pressed ||
                              app->widget_pill_lit == DESK_PILL_SNAP);
    draw_widget_screen_pill(s, app);
}

/** @brief Width of the theme pill: its switch and the widest theme name. */
static int
theme_pill_width(void)
{
    const tiku_font_t *bold = tiku_font_bold();
    int tw = tiku_text_width(bold, "Light");
    int w;

    if (tiku_text_width(bold, "Dark") > tw) {
        tw = tiku_text_width(bold, "Dark");
    }
    if (tiku_text_width(bold, "Mono") > tw) {
        tw = tiku_text_width(bold, "Mono");
    }
    w = tw + 58;
    return (w < 96) ? 96 : w;
}

tiku_rect_t
desktop_theme_pill_rect(const desktop_t *app)
{
    int w = theme_pill_width();
    int h = 28;
    int sw = (app != NULL && app->surf != NULL) ? app->surf->w : DESK_W;
    int sh = (app != NULL && app->surf != NULL) ? app->surf->h : DESK_H;
    int x = sw - w - 12;
    int y = sh - h - 12;

    if (app != NULL && !app->widget_mode && app->deskbar != NULL &&
        tiku_trk_deskbar_shown(app->deskbar)) {
        tiku_rect_t bar = tiku_trk_deskbar_frame(app->deskbar);
        int side = tiku_trk_deskbar_vertical(
            tiku_trk_deskbar_dock(app->deskbar));

        if (side) {
            if (bar.x >= sw / 2 && bar.y + bar.h > y - 4 &&
                bar.x - 12 < x + w) {
                x = bar.x - w - 12;
            }
        } else if (bar.y > sh / 2 && bar.y - h - 10 < y) {
            y = bar.y - h - 10;
        }
    }
    if (y < 12) {
        y = 12;
    }
    return (tiku_rect_t){ x, y, w, h };
}

void
desktop_draw_theme_pill(desktop_t *app)
{
    static const char *const names[] = { "Light", "Dark", "Mono" };
    const tiku_font_t *bold = tiku_font_bold();
    tiku_surface_t *s;
    tiku_rect_t pill, shadow, track, knob, label_box;
    tiku_rgb_t shadow_col, accent, bg, ink, border, track_bg;
    int shown, lit;

    if (app == NULL || app->surf == NULL) {
        return;
    }
    s = app->surf;
    pill = desktop_theme_pill_rect(app);
    if (s->damage_active &&
        (pill.x + pill.w + 2 <= s->damage.x ||
         pill.y + pill.h + 3 <= s->damage.y ||
         pill.x - 1 >= s->damage.x + s->damage.w ||
         pill.y - 1 >= s->damage.y + s->damage.h)) {
        return;
    }
    /* The theme asked for shows from the release, before it is applied. */
    shown = (app->theme_target >= 0 && app->theme_target <= 2)
                ? app->theme_target : app->theme_mode;
    if (shown < 0 || shown > 2) {
        shown = 0;
    }
    lit = app->theme_pill_pressed || app->widget_pill_lit == DESK_PILL_THEME;
    shadow = (tiku_rect_t){ pill.x + 1, pill.y + 2, pill.w, pill.h };
    track = (tiku_rect_t){ pill.x + 9, pill.y + (pill.h - 12) / 2, 32, 12 };
    /* The knob: light at the left, dark in the middle, monochrome at the
     * right, the order a release steps through. */
    knob = (tiku_rect_t){ track.x + 1 + 10 * shown, track.y + 1, 10, 10 };
    label_box = (tiku_rect_t){ track.x + track.w + 4, pill.y,
                               pill.x + pill.w - (track.x + track.w + 8),
                               pill.h };
    shadow_col = tiku_theme_is_dark() ? TIKU_RGB(0x0a, 0x0d, 0x12)
                                      : tiku_tint(TIKU_C_PANEL, 1.55f);
    accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                     : TIKU_C_SELECT;
    bg = lit ? accent : TIKU_C_PANEL;
    ink = lit ? TIKU_C_SELTEXT : TIKU_C_TEXT;
    border = lit ? TIKU_C_SELTEXT : tiku_tint(TIKU_C_PANEL, 1.48f);
    track_bg = lit ? tiku_tint(accent, 1.38f)
             : shown == 1 ? accent : tiku_tint(TIKU_C_PANEL, 1.28f);

    tiku_fill_round(s, shadow, 6, TIKU_CORNER_ALL, shadow_col);
    tiku_fill_round(s, pill, 6, TIKU_CORNER_ALL, bg);
    tiku_frame_round(s, pill, 6, TIKU_CORNER_ALL, border);
    tiku_fill_round(s, track, 6, TIKU_CORNER_ALL, track_bg);
    tiku_frame_round(s, track, 6, TIKU_CORNER_ALL, border);
    tiku_fill_round(s, knob, 5, TIKU_CORNER_ALL, TIKU_C_SELTEXT);
    tiku_text_centered(s, bold, label_box, names[shown], ink);
}

/** @brief Suppress alignment marks where a program covers the widget layer. */
static int
widget_mark_covered(desktop_t *app, tiku_rect_t mark)
{
    for (int i = tiku_workspace_count(app->desk) - 1; i >= 0; i--) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);
        if (w->auto_hide_tab) break;
        if (!w->minimized && !w->hidden && tiku_rect_overlaps(w->frame, mark))
            return 1;
    }
    return 0;
}

void
desktop_draw_widget_snap_guides(desktop_t *app)
{
    tiku_surface_t *s;
    tiku_rgb_t col, halo;

    if (app == NULL || app->surf == NULL || app->desk == NULL ||
        app->wsnap.win == NULL || !app->wsnap.win->open ||
        app->wsnap.win->generation != app->wsnap.generation ||
        tiku_workspace_moving(app->desk) != app->wsnap.win) {
        return;
    }
    s = app->surf;
    if (tiku_theme_achromatic()) {
        col = TIKU_RGB(0xff, 0xff, 0xff);
        halo = TIKU_RGB(0x00, 0x00, 0x00);
    } else if (tiku_theme_is_dark()) {
        col = TIKU_RGB(0xff, 0xc8, 0x45);
        halo = TIKU_RGB(0x0c, 0x10, 0x18);
    } else {
        col = TIKU_C_TAB;
        halo = TIKU_RGB(0x16, 0x24, 0x36);
    }
    for (int i = 0; i < 4; i++) {
        tiku_rect_t mark = app->wsnap.marks[i];

        if (!mark.w || widget_mark_covered(app, mark)) continue;
        if (mark.w < mark.h) {
            tiku_vline(s, mark.x + 1, mark.y, mark.h, halo);
            tiku_vline(s, mark.x, mark.y, mark.h, col);
        } else {
            tiku_hline(s, mark.x, mark.y + 1, mark.w, halo);
            tiku_hline(s, mark.x, mark.y, mark.w, col);
        }
    }
}

void
desktop_preview_theme(desktop_t *app, int mode)
{
    static const char *const messages[] = {
        "Switching desktop mode. Applying the light theme…",
        "Switching desktop mode. Applying the dark theme…",
        "Switching desktop mode. Applying the monochrome theme…"
    };
    tiku_rect_t pill = desktop_theme_pill_rect(app);

    app->theme_target = mode;
    app->theme_submitted = 0;
    app->widget_pill_lit = DESK_PILL_THEME;
    app->widget_pill_lit_until = 0;
    tiku_trk_deskbar_set_theme(app->deskbar, mode);
    tiku_alert_open(alert_model(app), TIKU_ALERT_INFO, TIKU_TRK_ALERT_TAG_THEME_SWITCH,
                    messages[mode], NULL);
    tiku_rect_t dialog = tiku_trk_status_overlay_alert_frame(&app->status_overlay);
    tiku_rect_t damage = tiku_rect_union(tiku_inset(pill, -4), dialog);
    draw_frame(app, &damage, tiku_trk_now());
    blit(app);
}

#if TIKU_SHELL_DAMAGE_CHECK
/** Comparisons made, after bounded frames and after input that drew no
 *  frame, and those a full frame differed from. */
static unsigned long damage_checked, damage_missed;

/** @brief Print the check's totals as the process ends. */
static void
damage_summary(void)
{
    fprintf(stderr, "damage check: %lu checks, %lu missed\n",
            damage_checked, damage_missed);
}

/**
 * @brief Draw the frame just drawn within @p damage again in full, at the
 *        same clock, and report the box of the pixels that differ.  The
 *        full frame stays on the surface and is the one presented.
 */
static void
damage_check(desktop_t *app, tiku_rect_t damage, int64_t started)
{
    tiku_surface_t *s = app->surf;
    int sc = s->scale > 0 ? s->scale : 1;
    size_t w = (size_t)s->w * sc, h = (size_t)s->h * sc, n = w * h;
    tiku_rgb_t *bounded = malloc(n * sizeof *bounded);
    int dirty = app->dirty, was_partial = app->frame_partial;
    tiku_rect_t asked = app->damage, was_damage = app->frame_damage;
    size_t x, y, differ = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;

    if (bounded == NULL) {
        return;
    }
    if (damage_checked == 0) {
        (void)atexit(damage_summary);
    }
    memcpy(bounded, s->px, n * sizeof *bounded);
    draw_frame(app, NULL, started);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            tiku_rect_t later = app->damage_next;
            int put_off = later.w > 0 &&
                (int)(x / sc) >= later.x && (int)(x / sc) < later.x + later.w &&
                (int)(y / sc) >= later.y && (int)(y / sc) < later.y + later.h;

            if (!put_off && bounded[y * w + x] != s->px[y * w + x]) {
                differ++;
                if (x < x0) { x0 = x; }
                if (x > x1) { x1 = x; }
                if (y < y0) { y0 = y; }
                if (y > y1) { y1 = y; }
            }
        }
    }
    damage_checked++;
    if (differ != 0) {
        damage_missed++;
        fprintf(stderr, "damage check: %zu pixels differ in %zu,%zu %zux%zu "
                "after a frame bounded to %d,%d %dx%d (last input event %d "
                "at %d,%d)\n", differ, x0 / sc, y0 / sc, (x1 - x0) / sc + 1,
                (y1 - y0) / sc + 1, damage.x, damage.y, damage.w, damage.h,
                (int)app->damage_check_event.type,
                app->damage_check_event.x, app->damage_check_event.y);
    }
    free(bounded);
    /* What the bounded frame asked of the next one, and what it drew,
     * stand as they were. */
    app->dirty = dirty;
    app->damage = asked;
    app->frame_partial = was_partial;
    app->frame_damage = was_damage;
}

void
desktop_damage_check_idle(desktop_t *app)
{
    tiku_surface_t *s = app->surf;
    int sc = s->scale > 0 ? s->scale : 1;
    size_t w = (size_t)s->w * sc, h = (size_t)s->h * sc, n = w * h;
    tiku_rgb_t *shown = malloc(n * sizeof *shown);
    size_t x, y, differ = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;

    if (shown == NULL) {
        return;
    }
    if (damage_checked == 0) {
        (void)atexit(damage_summary);
    }
    memcpy(shown, s->px, n * sizeof *shown);
    draw_frame(app, NULL, tiku_trk_now());
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            if (shown[y * w + x] != s->px[y * w + x]) {
                differ++;
                if (x < x0) { x0 = x; }
                if (x > x1) { x1 = x; }
                if (y < y0) { y0 = y; }
                if (y > y1) { y1 = y; }
            }
        }
    }
    damage_checked++;
    if (differ != 0) {
        damage_missed++;
        fprintf(stderr, "damage check: %zu pixels differ in %zu,%zu %zux%zu "
                "after input that drew no frame (event %d at %d,%d)\n",
                differ, x0 / sc, y0 / sc, (x1 - x0) / sc + 1,
                (y1 - y0) / sc + 1, (int)app->damage_check_event.type,
                app->damage_check_event.x, app->damage_check_event.y);
    }
    free(shown);
}
#endif

void
desktop_damage_later(desktop_t *app, tiku_rect_t rect)
{
    if (rect.w <= 0 || rect.h <= 0) return;
    rect = shadow_reach(rect);
    app->damage_next = app->damage_next.w > 0
        ? tiku_rect_union(app->damage_next, rect) : rect;
}

/** @brief Whether @p outer covers all of @p inner. */
static int
rect_covers(tiku_rect_t outer, tiku_rect_t inner)
{
    return inner.x >= outer.x && inner.y >= outer.y &&
           inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

/**
 * @brief Draw a frame: only the damaged region after bounded damage, else
 *        the whole screen; and record what the frame cost.
 */
void
draw_all(desktop_t *app)
{
    follow_font(app);
    int partial = app->dirty == 2;
    tiku_rect_t damage = app->damage;
    int64_t started = tiku_trk_now();
    /* The request is cleared before drawing, so an animation that asks
     * for the next frame while this one is drawn keeps its request. */
    app->dirty = 0;
    draw_frame(app, partial ? &damage : NULL, started);
#if TIKU_SHELL_DAMAGE_CHECK
    if (partial) {
        damage_check(app, damage, started);
    }
#endif
    /* Damage put off to the frame after this one is drawn next, unless
     * this frame covered it or a full frame is already asked for; it joins
     * whatever else the next frame draws, so it is not put off again. */
    if (app->damage_next.w > 0) {
        tiku_rect_t later = app->damage_next;

        app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
        if (partial && !rect_covers(app->frame_damage, later)) {
            if (!app->dirty) {
                app->damage = later;
                app->dirty = 2;
            } else if (app->dirty == 2) {
                app->damage = tiku_rect_union(app->damage, later);
            }
        }
    }
    int64_t elapsed = tiku_trk_now()-started;
    app->draw_us += elapsed;
    app->frame_samples[app->frame_sample_count++ % 128] = elapsed;
    if (elapsed > 16667) app->slow_frames++;
}

/**
 * @brief Take the screenshot asked for, if one is: the desk, compressed on a
 *        worker into Desktop/Screenshots.
 */
void
desktop_screenshot_tick(desktop_t *app)
{
    if (!app->shot_pending) {
        return;
    }
    if (app->shot_pressed) {
        app->shot_pressed = 0;
        desktop_damage_all(app);
        return;
    }
    app->shot_pending = 0;
    app->shot_pressed = 0;
    desktop_shot_desk(app);
    desktop_damage_all(app);
}

/**
 * @brief Draw every open navigation level, outermost first, each beside the
 *        row that opened it, so the path back stays on screen (CW-045).
 */
static void
draw_nav_levels(desktop_t *app, int px, int py)
{
    {
        const tiku_font_t *nf = tiku_font_plain();
        int k;

        for (k = 0; k < app->nav.depth; k++) {
            tiku_trk_nav_level_t *lv = &app->nav.level[k];
            tiku_rect_t r;
            int i;

            tiku_trk_nav_place(&app->nav, k, px, py, app->surf->w,
                               app->surf->h,
                               &r.x, &r.y, &r.w, &r.h);
            tiku_fill(app->surf, r, TIKU_C_PANEL);
            tiku_bevel(app->surf, r,
                tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_2),
                tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
            if (lv->n == 0) {
                tiku_text(app->surf, nf, r.x + 8,
                               r.y + 2 + nf->ascent, TIKU_TRK_NAV_EMPTY,
                               tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL));
            }
            for (i = 0; i < lv->n; i++) {
                int ty = r.y + 2 + i * TIKU_TRK_NAV_ROW;
                tiku_rect_t row2;

                row2.x = r.x + 1; row2.y = ty; row2.w = r.w - 2;
                row2.h = TIKU_TRK_NAV_ROW;
                if (i == lv->sel) {
                    tiku_fill(app->surf, row2, TIKU_C_SELECT);
                }
                tiku_text(app->surf, nf, r.x + 8, ty + nf->ascent + 2,
                               lv->item[i].name,
                               (i == lv->sel) ? TIKU_C_SELTEXT
                               : (lv->item[i].enabled ? TIKU_C_TEXT
                                  : tiku_dim(TIKU_C_TEXT,
                                             TIKU_C_PANEL)));
                if (lv->item[i].is_container) {
                    /* A container row gets a submenu arrow. */
                    tiku_ui_submenu_arrow(app->surf,
                        (tiku_rect_t){ r.x, row2.y, r.w, row2.h },
                        (i == lv->sel) ? TIKU_C_SELTEXT : TIKU_C_TEXT);
                }
            }
            /* The next level starts beside this level's chosen row. */
            px = r.x + r.w - 4;
            py = r.y + 2 + ((lv->sel >= 0) ? lv->sel : 0) *
                 TIKU_TRK_NAV_ROW;
        }
    }
}

/**
 * @brief Tell the remote applications which window has focus (none while
 *        an alert is open), and let only the focused folder window paint
 *        its selection; the others keep theirs unseen, unless inactive
 *        selections are set to show (PVS-023).
 */
void
desktop_focus_paint(desktop_t *app)
{
    int i;

    /* Run once per turn, so a change of focus is followed whatever made
     * it. */
    {
        tiku_window_t *fw = tiku_workspace_focused(app->desk);

        remote_focus(app, app->status_overlay.alert.open ? NULL : fw);
        for (i = 0; i < app->folder_count; i++) {
            folder_t *fl = &app->folders[i];

            if (fl->win == NULL || !fl->win->open) {
                continue;
            }
            tiku_trk_poseview_window_activated(fl->view,
                                               fl->win == fw);
        }
    }
}

/**
 * @brief One step of the background work, each turn: the activation sound,
 *        the sound and panel pumps, boards dialling in, the channels, a step
 *        of a folder-size walk, the next thumbnail, a slice of each live
 *        query, and the band's and the drag's timers.
 */
void
desktop_idle_work(desktop_t *app)
{
    tiku_window_t *front = tiku_workspace_focused(app->desk);
    int windows = tiku_workspace_count(app->desk);

    /* A window coming to the front plays the activation sound, unless it
     * came there by opening, which played its own. */
    if (front != NULL && front != app->sound_focused &&
        windows <= app->sound_windows) {
        tiku_sound_play(TIKU_SOUND_WINDOW_ACTIVATE);
    }
    app->sound_focused = front;
    app->sound_windows = windows;
    tiku_sound_pump();
    panels_pump(app);
#if TIKU_SHELL_BOARD_SERVICES

    boards_accept(app);
    channels_tend(app);
#endif

    /* One directory of one folder-size walk per turn, so a Get Info
     * window on a deep tree fills in while the desktop keeps answering. */
    (void)tiku_trk_info_windows_calc_step(&app->info_windows);
    /* One picture at a time, decoded on a worker: the window keeps
     * answering while a folder of images fills in (IV-031). */
    (void)desktop_wire_thumb(app);
    {
        /* A live query window's walk, sixteen directories per turn, so
         * the window fills as it goes (Q-045). */
        int k;

        for (k = 0; k < app->folder_count; k++) {
            if (tiku_trk_folder_lifecycle_step_results(
                    &app->folder_lifecycle, &app->folders[k], 16)) {
                desktop_damage_all(app);
            }
        }
    }
    (void)tiku_trk_band_controller_pulse(&app->band_controller,
                                         tiku_trk_now());
    (void)tiku_trk_drag_target_pulse(&app->drag_target,
                                     tiku_trk_now());

}

/**
 * @brief Draw the boot or the closing screen over the finished frame, and
 *        ask for the next frame while it shows.
 */
void
desktop_draw_splash(desktop_t *app)
{
    /* Drawn over the complete frame, so the fade uncovers a finished
     * picture. */
    if (tiku_trk_splash_visible(&app->splash, tiku_trk_now())) {
        tiku_trk_splash_draw(&app->splash, app->surf,
                             (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h },
                             tiku_trk_now());
        desktop_damage_all(app);         /* still showing: next frame */
    }
}

/**
 * @brief Draw the overlays: the opened icon's outline, the dragged query
 *        icon, the navigation levels, and the alert and progress overlay.
 */
void
desktop_draw_overlays(desktop_t *app)
{
    if (app->activation_motion.active) {
        /* Turning Reduce motion on while it runs passes a zero time, which
         * retires it on this frame. */
        int enabled = app->host != NULL &&
                      !tiku_trk_prefs_get(prefs_model(app), "ReduceMotion");
        float progress = tiku_motion_progress(&app->activation_motion,
                                              enabled ? tiku_trk_now() : 0);

        tiku_motion_outline(app->surf, app->activation_rect, progress);
        if (app->activation_motion.active) {
            desktop_damage(app,
                tiku_motion_outline_bounds(app->activation_rect));
        }
    }
    if (app->qdrag_on) {
        /* The dragged query icon, under the pointer (Q-034). */
        (void)tiku_icon_paint(app->surf, "query", app->ptr_x - 16,
                                  app->ptr_y - 16, 32);
    }
    if (app->nav_on && app->popup != NULL) {
        draw_nav_levels(app, app->popup_frame.x + app->popup_frame.w - 4,
                        app->popup_frame.y + 4);
    } else if (app->spring_nav_on) {
        /* The spring's levels start beside the sprung pose (PVS-051). */
        draw_nav_levels(app, app->spring_nav_x, app->spring_nav_y);
    }
    tiku_trk_status_overlay_draw(&app->status_overlay);
}

#define MENU_FADE_US TIKU_MOTION_MENU_US

/**
 * @brief One menu, fading in where it stands, so its rows take clicks
 *        from the first frame.
 *
 * With no display, or with Reduce motion on, the menu is drawn complete
 * at once.
 */
static void
draw_popup_menu(desktop_t *app, tiku_menu_t *menu, tiku_rect_t frame,
                int64_t since)
{
    int64_t age = tiku_trk_now() - since;
    tiku_rect_t reach = { frame.x - 12, frame.y - 12,
                          frame.w + 24, frame.h + 24 };
    tiku_rect_t captured = {0};
    tiku_surface_t *under;
    float t;

    if (app->host == NULL || age < 0 || age >= MENU_FADE_US ||
        tiku_trk_prefs_get(prefs_model(app), "ReduceMotion")) {
        tiku_menu_draw(menu, app->surf, frame);
        return;
    }
    t = (float)age / (float)MENU_FADE_US;
    under = tiku_motion_fade_begin(app->surf, reach, t, &captured);
    tiku_menu_draw(menu, app->surf, frame);
    tiku_motion_fade_end(app->surf, under, captured, t);
    desktop_damage(app, reach);
}

/**
 * @brief Draw the open menu and its open submenu, each fading in, over the
 *        bars.
 */
void
desktop_draw_popup(desktop_t *app)
{
    if (app->popup != NULL) {
        if (app->popup != app->popup_seen) {
            app->popup_seen = app->popup;
            app->popup_since = tiku_trk_now();
        }
        /* The menus are rebuilt on every draw, which clears the hot row,
         * so it is set again from the pointer here. */
        (void)tiku_menu_track(app->popup, app->popup_frame,
                                  app->ptr_x, app->ptr_y);
        draw_popup_menu(app, app->popup, app->popup_frame,
                        app->popup_since);
        if (app->popup_sub != NULL) {
            if (app->popup_sub != app->popup_sub_seen) {
                app->popup_sub_seen = app->popup_sub;
                app->popup_sub_since = tiku_trk_now();
            }
            (void)tiku_menu_track(app->popup_sub,
                                      app->popup_sub_frame, app->ptr_x,
                                      app->ptr_y);
            draw_popup_menu(app, app->popup_sub, app->popup_sub_frame,
                            app->popup_sub_since);
        } else {
            app->popup_sub_seen = NULL;
        }
    } else {
        app->popup_seen = NULL;
        app->popup_sub_seen = NULL;
    }
}

/**
 * @brief Draw the global bar from the focused folder's published menus, then
 *        rebuild the shared menu model for the folder that owns any open
 *        popup or per-window menu.
 */
void
desktop_draw_bars(desktop_t *app)
{
    int gbar_menu_open = (app->gbar_on == 1 && app->gbar_open >= 0);

    if (app->widget_mode) {
        return;
    }
    if (app->gbar_on == 1) {
        /* The focused folder's menus are rebuilt and published, and the
         * strip draws only what was published: the same data an
         * application's window sends. */
        tiku_rect_t strip;
        tiku_window_t *fw = tiku_workspace_focused(app->desk);
        folder_t *ffl = folder_of(app, fw);

        if (ffl != NULL) {
            tiku_trk_sc_ctx_t gc;

            build_open_with(app, ffl);
            build_per_type(app, ffl);
            gc = menu_ctx(app, ffl, 0u);
            tiku_trk_cwmenu_rebuild(&app->menus, &gc);
            publish_folder_menus(app, ffl);
        }
        rebuild_global_bar(app);
        strip = global_bar_rect(app);
        tiku_fill(app->surf, strip, TIKU_C_PANEL);
        tiku_hline(app->surf, strip.x, strip.y + strip.h - 1,
                        strip.w, tiku_tint(TIKU_C_PANEL, 1.40f));
        tiku_menubar_draw(&app->gbar, app->surf, strip);
        global_bar_status_draw(app, strip);
        if (app->gbar_open >= 0 && app->gbar_open < app->gbar.count) {
            app->popup = app->gbar.menu[app->gbar_open];
            app->popup_frame = tiku_menubar_panel(&app->gbar, strip,
                (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h });
        }
    }
    /* Drawing another folder or publishing the focused folder's menus
     * rebuilt the one shared menu model: rebuild it for the folder that owns
     * an open popup or per-window menu before it is drawn or hit. */
    if (!gbar_menu_open && app->bar_fl == NULL && app->bar_open < 0 &&
        app->popup != NULL && app->popup_fl != NULL) {
        tiku_trk_sc_ctx_t c;

        build_open_with(app, app->popup_fl);
        build_per_type(app, app->popup_fl);
        c = menu_ctx(app, app->popup_fl, 0u);
        tiku_trk_cwmenu_rebuild(&app->menus, &c);
    }
    if (!gbar_menu_open && app->bar_fl != NULL && app->bar_open >= 0) {
        tiku_trk_sc_ctx_t c;

        build_open_with(app, app->bar_fl);
        build_per_type(app, app->bar_fl);
        c = menu_ctx(app, app->bar_fl, 0u);
        tiku_trk_cwmenu_rebuild(&app->menus, &c);
        app->menus.bar.open = app->bar_open;
        if (app->bar_open < app->menus.bar.count) {
            app->popup = app->menus.bar.menu[app->bar_open];
        }
    }
}

/**
 * @brief Draw the drag in progress: up to four of the carried items' icons
 *        at the pointer, faded, and a plus badge when the drop would copy.
 */
void
desktop_draw_drag(desktop_t *app)
{
    if (tiku_trk_drag_active(&app->drag)) {
        /* The icons are translucent, and fainter for more than three
         * items, so what is under them stays readable (IV-053). */
        int i, shown = (app->drag.count < 4) ? app->drag.count : 4;
        int alpha = (app->drag.count > 3) ? 120 : 168;

        for (i = 0; i < shown; i++) {
            tiku_rect_t box;
            char art[TIKU_NAME_MAX];
            tiku_model_t dm;

            if (app->backend->ops->stat(app->backend, app->drag.path[i],
                                        &dm) != 0) {
                continue;
            }
            {
                const char *app_art = desktop_app_art(app, app->drag.path[i]);

                if (app_art != NULL) {
                    snprintf(art, sizeof art, "%s", app_art);
                } else {
                    (void)tiku_trk_nodeicon_resolve(&app->nicons, app->store,
                                                    &dm, art, sizeof art);
                }
            }
            box.x = app->drag.x - 16 + i * 6;
            box.y = app->drag.y - 16 + i * 6;
            box.w = 32;
            box.h = 32;
            (void)tiku_icon_paint(app->surf, art, box.x, box.y, 32);
            /* The fade is a tint of the backdrop colour over the icon's
             * own pixels. */
            tiku_paint_tint(app->surf, box, app->backdrop_color,
                                255 - alpha);
            if (app->drag.count > 3) {
                /* For more than three items, each 4-pixel edge band is
                 * tinted once more, the corners twice, so the picture's
                 * edge fades (PVS-034). */
                tiku_rect_t edge = box;
                edge.w = 4;
                tiku_paint_tint(app->surf, edge, app->backdrop_color, 96);
                edge.x = box.x + box.w - 4;
                tiku_paint_tint(app->surf, edge, app->backdrop_color, 96);
                edge = box;
                edge.h = 4;
                tiku_paint_tint(app->surf, edge, app->backdrop_color, 96);
                edge.y = box.y + box.h - 4;
                tiku_paint_tint(app->surf, edge, app->backdrop_color, 96);
            }
        }
        /* When the drop under the pointer would copy (onto another
         * store, or with Option held), a plus badge is drawn on the
         * picture (PVS-036). */
        if (app->drag_target.folder != NULL) {
            char dest[TIKU_PATH_MAX];
            unsigned dmods = 0u;
            int same;

            if (app->drag_target.row >= 0) {
                tiku_trk_pose_t *p = tiku_trk_poseview_at(
                    app->drag_target.folder->view, app->drag_target.row);

                snprintf(dest, sizeof dest, "%s",
                         (p != NULL) ? p->model.path : "");
            } else {
                snprintf(dest, sizeof dest, "%s",
                         app->drag_target.folder->path);
            }
            if ((app->drag_live_mods & TIKU_MOD_OPTION) != 0u) {
                dmods |= TIKU_TRK_DRAG_MOD_COPY;
            }
            if ((app->drag_live_mods & TIKU_MOD_CMD) != 0u) {
                dmods |= TIKU_TRK_DRAG_MOD_LINK;
            }
            same = dest[0] != '\0' &&
                   tiku_fs_drop_action(app->fs, app->drag.path[0],
                                           dest, 0) == TIKU_OP_MOVE;
            if (dest[0] != '\0' &&
                tiku_trk_drag_action(&app->drag, dest, dmods, same) ==
                    TIKU_TRK_DROP_COPY) {
                tiku_rect_t badge = { app->drag.x + 10,
                                           app->drag.y + 10, 13, 13 };
                tiku_rect_t stroke;

                tiku_fill(app->surf, badge,
                               TIKU_RGB(255, 255, 190));
                tiku_frame(app->surf, badge, TIKU_C_TEXT);
                stroke = (tiku_rect_t){ badge.x + 3, badge.y + 6,
                                             7, 1 };
                tiku_fill(app->surf, stroke, TIKU_C_TEXT);
                stroke = (tiku_rect_t){ badge.x + 6, badge.y + 3,
                                             1, 7 };
                tiku_fill(app->surf, stroke, TIKU_C_TEXT);
            }
        }
    }
}

/**
 * @brief Draw the touch lens while it is shown: the area it holds, each
 *        pixel as a square of the lens's scale, in a dark frame with a
 *        white edge.
 */
void
desktop_draw_lens(desktop_t *app)
{
    const desktop_lens_t *l = &app->lens;
    const int s = l->scale;
    tiku_rect_t in;
    int i, j;

    if (!l->shown) {
        return;
    }
    tiku_fill(app->surf, l->box, TIKU_C_TEXT);
    tiku_frame(app->surf, tiku_inset(l->box, 1), TIKU_RGB(255, 255, 255));
    in = tiku_inset(l->box, 2);
    for (j = 0; j < l->area.h; j++) {
        for (i = 0; i < l->area.w; i++) {
            tiku_fill(app->surf, (tiku_rect_t){ in.x + i * s, in.y + j * s,
                                                s, s },
                      l->px[j * l->area.w + i]);
        }
    }
}

/** @brief Draw @p text in @p font with its middle at @p cx and its
 *         baseline at @p y. */
static void
calibrate_line(desktop_t *app, const tiku_font_t *font, int cx, int y,
               const char *text)
{
    tiku_text(app->surf, font, cx - tiku_text_width(font, text) / 2, y, text,
              TIKU_C_TEXT);
}

/** @brief Draw a raised box with @p label in its middle. */
static void
calibrate_box(desktop_t *app, tiku_rect_t r, const char *label)
{
    const tiku_font_t *font = tiku_font_bold();

    tiku_fill(app->surf, r, TIKU_C_PANEL);
    tiku_bevel(app->surf, r, tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_2),
               tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    tiku_frame(app->surf, r, TIKU_C_TEXT);
    calibrate_line(app, font, r.x + r.w / 2,
                   r.y + (r.h - font->height) / 2 + font->ascent, label);
}

/**
 * @brief Draw the calibration page while it shows: a plain page with its
 *        title and one line of instruction, and by its phase the cross to
 *        tap with the Cancel box, the Keep box with the seconds left, or
 *        the closing line.
 */
void
desktop_draw_calibrate(desktop_t *app)
{
    const desktop_calibrate_t *c = &app->calibrate;
    int w = app->surf->w, h = app->surf->h, y = h * 24 / 100;
    char line[96];

    if (c->phase == DESKTOP_CALIBRATE_OFF) {
        return;
    }
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, w, h }, TIKU_C_PANEL);
    calibrate_line(app, tiku_font_bold(), w / 2, y, "Touch Calibration");
    y += tiku_font_plain()->height + 10;
    if (c->phase == DESKTOP_CALIBRATE_ASK) {
        int x, ty;

        snprintf(line, sizeof line, "Tap the centre of the cross (%d of %d)",
                 c->step + 1, DESKTOP_CALIBRATE_TAPS);
        calibrate_line(app, tiku_font_plain(), w / 2, y, line);
        desktop_calibrate_target(app, c->step, &x, &ty);
        tiku_frame(app->surf, (tiku_rect_t){ x - 16, ty - 16, 33, 33 },
                   TIKU_C_TEXT);
        tiku_fill(app->surf, (tiku_rect_t){ x - 24, ty - 1, 49, 3 },
                  TIKU_C_TEXT);
        tiku_fill(app->surf, (tiku_rect_t){ x - 1, ty - 24, 3, 49 },
                  TIKU_C_TEXT);
        calibrate_box(app, desktop_calibrate_cancel_box(app), "Cancel");
    } else if (c->phase == DESKTOP_CALIBRATE_CONFIRM) {
        snprintf(line, sizeof line,
                 "Tap the box within %d s to keep this calibration",
                 (c->left > 0) ? c->left : 0);
        calibrate_line(app, tiku_font_plain(), w / 2, y, line);
        calibrate_box(app, desktop_calibrate_keep_box(app), "Keep");
    } else if (c->note != NULL) {
        calibrate_line(app, tiku_font_plain(), w / 2, y, c->note);
    }
}

/**
 * @brief Draw a column being dragged off the title strip as a dotted
 *        outline at the pointer (TS-008).
 */
void
desktop_draw_strip_drag(desktop_t *app)
{
    if (tiku_trk_titleview_tracking(&app->tstrip) == TIKU_TRK_TRACK_DRAG &&
        app->tstrip.removed) {
        /* The outline uses the folder's column-strip height. */
        int wds = app->tstrip.removed_width;
        int x0 = app->strip_ptr_x - wds / 2;
        int y0 = app->strip_ptr_y - TIKU_TRK_TITLE_HEIGHT / 2;
        int d;

        for (d = 0; d < wds; d += 4) {
            tiku_rect_t dash = { x0 + d, y0, 2, 1 };

            tiku_fill(app->surf, dash, TIKU_RGB(0, 0, 0));
            dash.y = y0 + TIKU_TRK_TITLE_HEIGHT - 1;
            tiku_fill(app->surf, dash, TIKU_RGB(0, 0, 0));
        }
        for (d = 0; d < TIKU_TRK_TITLE_HEIGHT; d += 4) {
            tiku_rect_t dash = { x0, y0 + d, 1, 2 };

            tiku_fill(app->surf, dash, TIKU_RGB(0, 0, 0));
            dash.x = x0 + wds - 1;
            tiku_fill(app->surf, dash, TIKU_RGB(0, 0, 0));
        }
    }
}
