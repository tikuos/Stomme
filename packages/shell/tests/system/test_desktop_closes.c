#include "tiku_shell_product.h"
/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_desktop_closes.c - folder windows closed by Cmd-click on a close
 * box, by the Deskbar's Close all, and by their folder being removed.
 *
 * Each close empties the folder's slot, so a window object the workspace
 * hands out again is not matched to the closed folder.  The two closes a
 * person asks for also save the window's frame.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "../../system/desktop/tiku_trk_desktop_windows.c"
#include "../../system/desktop/tiku_trk_desktop_deskbar.c"
#include "../../system/desktop/tiku_trk_builtin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;

static int snap_on_release = 1;

/** @brief Read the product preference for the active test. */
int tiku_trk_builtin_widget_snap_on_release(void)
{
    return snap_on_release;
}

static int on_desktop = 1;

/** @brief Whether the Desktop shows widgets in the active test. */
int tiku_trk_builtin_widgets_on_desktop(void)
{
    return on_desktop;
}

/** @brief One result line; a failure counts. */
static void
check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        fails++;
    }
}

/** @brief Main's file is not linked; sync theme mode only for widget-mode checks. */
void sync_folder_preferences(desktop_t *app)
{
    int mode = tiku_trk_prefs_get(prefs_model(app), "DarkMode");

    if (mode < 0 || mode > 2) {
        mode = 0;
    }
    app->theme_mode = mode;
    tiku_theme_set(mode == 1 ? tiku_theme_dark()
                 : mode == 2 ? tiku_theme_mono() : NULL);
    if (app->deskbar != NULL) {
        tiku_trk_deskbar_set_theme(app->deskbar, mode);
    }
}

static int allow_theme_change;
static int theme_save_calls;

/** @brief The menu and window closes in this fixture leave the theme alone. */
void desktop_save_theme(desktop_t *app)
{
    if (!allow_theme_change) {
        (void)app;
        check(0, "unexpected theme change");
        return;
    }
    theme_save_calls++;
    alert_model(app)->open = 0;
    if (app->theme_target >= 0 && app->theme_target <= 2) {
        desktop_apply_theme_now(app, app->theme_target);
    }
}

/** @brief A last-folder close exposes its frame and keeps pending full damage. */
static void last_folder_close(desktop_t *app, const char *path, int pending)
{
    folder_t *folder = open_folder(app, path);
    if (!folder) { check(0, "last folder opens"); return; }
    tiku_rect_t frame = folder->win->frame, damage;
    tiku_event_t event = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
                           .x = frame.x + 10, .y = frame.y + tiku_window_tab_h() / 2 };

    desktop_windows_attach(app);
    app->dirty = 0;
    app->windows_responder.press(app, &event, &damage);
    app->dirty = pending;
    event.type = TIKU_EVENT_POINTER_UP;
    app->windows_responder.release(app, &event, &damage);
    check(tiku_workspace_count(app->desk) == 0, "the last folder closes");
    if (pending) {
        check(tiku_trk_damage_is_all(damage) && app->dirty == 1,
              "closing preserves a pending full repaint");
    } else {
        check(damage.x == frame.x && damage.y == frame.y &&
              damage.w == frame.w && damage.h == frame.h && app->dirty != 1,
              "closing repaints the exposed frame");
        check(app->damage_next.w > 0, "closing schedules the bars");
    }
}

/** @brief Opening and dismissing the leaf menu damage the same bounded area. */
static void leaf_dismissal(desktop_t *app)
{
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    desktop_bar_attach(app);
    tiku_rect_t bar = tiku_trk_deskbar_frame(app->deskbar), opened, closed;
    tiku_event_t tap = {.type = TIKU_EVENT_POINTER_DOWN, .button = 1,
                        .x = bar.x + bar.w / 2, .y = bar.y + 8};
    app->bar_responder.press(app, &tap, &opened);
    tiku_rect_t popup = tiku_trk_deskbar_leaf_bounds(app->deskbar);
    check(popup.w > 0 && opened.w > 0 && opened.w < app->surf->w &&
          opened.x <= popup.x && opened.y <= popup.y &&
          opened.x + opened.w >= popup.x + popup.w &&
          opened.y + opened.h >= popup.y + popup.h, "opening repaints the leaf popup");
    tap.x = 0;
    tap.y = app->surf->h - 1;
    app->bar_responder.press(app, &tap, &closed);
    check(!tiku_trk_deskbar_menu_open(app->deskbar) && closed.x == opened.x &&
          closed.y == opened.y && closed.w == opened.w && closed.h == opened.h,
          "dismissal restores the previous popup bounds");
}

/** @brief Every surface of the desktop is asked for a press, and the page of
 *         the screen's calibration first. */
static void surfaces_attached(desktop_t *app)
{
    const tiku_trk_responders_t *r = &app->responders;
    int forcequit = 0;

    printf("The surfaces that a press is offered to\n");
    desktop_responders_attach(app);
    for (int i = 0; i < r->count; i++) {
        forcequit |= r->at[i] == &app->forcequit_responder;
    }
    check(forcequit, "the force-quit banner is among them");
    check(r->at[r->count - 1] == &app->calibrate_responder,
          "the calibration page is above the others");
}

/** @brief A desktop-owned application uses the same work area and restore frame as a client. */
static void native_zoom(desktop_t *app)
{
    tiku_rect_t frame = {22, 34, 320, 200};
    tiku_rect_t area = tiku_trk_deskbar_work_area(app->deskbar, app->surf->w, app->surf->h);
    tiku_window_t *w = tiku_workspace_open(app->desk, "Application", frame, NULL, NULL, NULL);
    check(w != NULL, "desktop-owned window opened");
    if (!w) return;
    desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_MAXIMIZE, 0, 0);
    check(w->zoom_valid && !memcmp(&w->frame, &area, sizeof area),
          "desktop-owned window zooms beside the Deskbar");
    desktop_window_resource_perform(app, w, TIKU_TRK_WINDOW_RESTORE, 0, 0);
    check(!w->zoom_valid && !memcmp(&w->frame, &frame, sizeof frame),
          "desktop-owned window restores its original frame");
    tiku_workspace_close(app->desk, w);
}

/** @brief Whether every folder slot is empty. */
static int
slots_empty(desktop_t *app)
{
    int i;

    for (i = 0; i < app->folder_count; i++) {
        if (app->folders[i].win != NULL) {
            return 0;
        }
    }
    return 1;
}

/** @brief Open a plain window; the workspace may hand out a closed
 *         folder window's object.  @return whether no folder claims it. */
static int
stranger_unclaimed(desktop_t *app)
{
    tiku_window_t *w = tiku_workspace_open(app->desk, "Other",
        (tiku_rect_t){ 10, 10, 100, 80 }, NULL, NULL, NULL);
    int ok = w != NULL && folder_of(app, w) == NULL;

    if (w != NULL) {
        tiku_workspace_close(app->desk, w);
    }
    return ok;
}

/** @brief Whether the store holds a frame for @p path at x @p x. */
static int
frame_saved_at(desktop_t *app, const char *path, int x)
{
    tiku_trk_frame_t f;

    return tiku_trk_frame_load(app->store, path, &f) && f.x == x;
}

/** @brief One application's quit decision and delivered shortcut receipt. */
typedef struct {int allow,events,stops;unsigned key;} embedded_fixture_t;
/** @brief Retain the normal owner decision without closing its host window. */
static int embedded_event(void *context,uint32_t id,const tiku_event_t *event)
{
    embedded_fixture_t *fixture=context;(void)id;fixture->events++;fixture->key=event->key;
    return fixture->allow;
}
/** @brief Count releases requested by the embedded host after owner consent. */
static void embedded_stopped(void *context){((embedded_fixture_t *)context)->stops++;}
/** @brief Exercise the real embedded dispatcher and native resource-close controller. */
static void embedded_decisions(desktop_t *app)
{
    const tiku_app_descriptor_t descriptor={.id="test.embedded",.name="Embedded fixture",.event_in=embedded_event,.stop=embedded_stopped};
    embedded_fixture_t fixture={0};struct desktop_embed *slot=&app->embeds[0];struct embed_win *window=&slot->win[0];
    slot->app=app;slot->descriptor=&descriptor;slot->state=&fixture;slot->running=1;window->slot=slot;window->id=1;
    window->window=tiku_workspace_open(app->desk,"Embedded fixture",(tiku_rect_t){10,10,100,80},NULL,NULL,NULL);
    tiku_window_t *native=window->window;tiku_event_t event={.type=TIKU_EVENT_KEY_DOWN,.key='q',.modifiers=TIKU_MOD_CMD};
    check(native!=NULL,"embedded fixture has a native window");if(!native)return;
    check(!embed_deliver(window,&event)&&slot->running&&native->open&&fixture.events==1&&fixture.key=='q'&&!fixture.stops,"embedded quit veto retains owner and window");
    fixture.allow=1;
    check(embed_deliver(window,&event)&&!slot->running&&!native->open&&fixture.stops==1,"embedded quit consent stops owner and retires window");
    slot->state=&fixture;slot->running=1;fixture.allow=0;
    window->window=tiku_workspace_open(app->desk,"Embedded replacement",(tiku_rect_t){10,10,100,80},NULL,NULL,NULL);native=window->window;
    check(!desktop_window_resource_perform(app,native,TIKU_TRK_WINDOW_CLOSE,0,0)&&slot->running&&native->open&&fixture.key=='w',"resource close retains embedded owner veto");
    fixture.allow=1;
    check(!desktop_window_resource_perform(app,native,TIKU_TRK_WINDOW_CLOSE,0,0)&&!slot->running&&!native->open&&fixture.stops==2,"resource close honors embedded owner completion");
}

/** @brief Whether menu @p menu contains an item labelled @p label. */
static int
menu_has_label(const tiku_menu_t *menu, const char *label)
{
    int i;

    for (i = 0; menu != NULL && i < menu->count; i++) {
        if (strcmp(menu->item[i].label, label) == 0) {
            return 1;
        }
    }
    return 0;
}

/** @brief Right-clicking or holding on the desktop while a list-view folder
 *         window is focused keeps the desktop menu intact under the global bar. */
static void
desktop_context_menu(desktop_t *app, const char *path)
{
    folder_t *fl;
    tiku_rect_t damage;
    tiku_event_t ev;
    int before_count, before_h, hold_h;

    tiku_trk_cwmenu_init(&app->menus);
    tiku_trk_types_init(&app->types);
    tiku_trk_folder_menu_init(&app->folder_menu, &app->menus, &app->clip,
                              app->backend, app->fs, &app->types, NULL,
                              &app->bar_fl, &app->bar_open);
    app->gbar_on = 1;
    app->gbar_open = -1;
    app->bar_fl = NULL;
    app->bar_open = -1;
    desktop_folders_attach(app);

    fl = open_folder(app, path);
    check(fl != NULL && fl->win != NULL, "focused folder window opens");
    if (fl == NULL || fl->win == NULL) {
        app->gbar_on = 0;
        return;
    }
    fl->win->frame = (tiku_rect_t){ 200, 80, 240, 180 };
    tiku_trk_poseview_set_mode(fl->view, TIKU_TRK_MODE_LIST);

    ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_DOWN, .button = 3u,
                         .x = 10, .y = DESK_H - 10 };
    (void)app->folders_responder.press(app, &ev, &damage);
    ev.type = TIKU_EVENT_POINTER_UP;
    (void)app->folders_responder.release(app, &ev, &damage);

    before_count = (app->popup != NULL) ? app->popup->count : 0;
    before_h = app->popup_frame.h;
    check(app->popup == &app->menus.window_ctx &&
          app->popup_fl == desktop_folder(app) && before_count > 0 &&
          menu_has_label(app->popup, "Icon size") &&
          menu_has_label(app->popup, "Mount"),
          "desktop right-click opens the desktop context menu");

    desktop_draw_bars(app);
    tiku_menu_measure(app->popup);
    check(app->popup == &app->menus.window_ctx &&
          app->popup->count == before_count &&
          app->popup->height + 2 == before_h &&
          menu_has_label(app->popup, "Icon size") &&
          menu_has_label(app->popup, "Mount"),
          "drawing the global bar preserves the desktop context menu and height");
    check(app->gbar.count >= 3,
          "drawing the global bar publishes the focused folder menus");

    app->popup = NULL;
    app->popup_sub = NULL;
    app->popup_fl = NULL;
    app->press.down = 1;
    app->press.menu = 0;
    app->press.folder = desktop_folder(app);
    app->press.window = NULL;
    app->press.row = -1;
    app->press.x = 10;
    app->press.y = DESK_H - 10;
    app->press.at = tiku_trk_now() - TIKU_TRK_CLICK_SPEED_US - 10000;
    desktop_press_hold(app);
    hold_h = app->popup_frame.h;
    check(app->popup == &app->menus.window_ctx &&
          app->popup_fl == desktop_folder(app),
          "long press on the desktop records the desktop as popup owner");
    desktop_draw_bars(app);
    tiku_menu_measure(app->popup);
    check(app->popup == &app->menus.window_ctx &&
          app->popup->count == before_count &&
          app->popup->height + 2 == hold_h,
          "drawing the global bar preserves a long-press desktop menu");

    app->popup = NULL;
    app->popup_sub = NULL;
    app->popup_fl = NULL;
    app->gbar_open = 1;
    desktop_draw_bars(app);
    check(app->popup == app->gbar.menu[1],
          "an open global bar menu stays bound to the global bar");

    app->gbar_open = -1;
    app->gbar.open = -1;
    app->popup = NULL;
    app->popup_sub = NULL;
    app->popup_fl = NULL;
    app->gbar_on = 0;
    close_window(app, fl->win);
}

/** @brief Stomme#35: tapping an auto-hidden Deskbar reveals it without opening
 *         the touch lens, and tapping away hides it again. */
static void
deskbar_autohide_tap(desktop_t *app)
{
    desktop_loop_t lp;
    tiku_event_t down, up;
    tiku_rect_t f;
    int saved_lens = app->lens.used;

    memset(&lp, 0, sizeof lp);
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    tiku_trk_deskbar_set_autohide(app->deskbar, 1);
    (void)tiku_trk_deskbar_pointer(app->deskbar, 200, 200);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    check(!tiku_trk_deskbar_shown(app->deskbar),
          "auto-hide retracts the Deskbar when the pointer is away");

    /* Tap directly on the hidden sliver with the touch lens enabled. */
    app->lens.used = 1;
    f = tiku_trk_deskbar_frame(app->deskbar);
    down = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN,
        .x = f.x + f.w - 1, .y = f.y + 40, .button = 1
    };
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    desktop_pointer_down(app, &down, &lp);
    desktop_pointer_up(app, &up, &lp);
    check(tiku_trk_deskbar_shown(app->deskbar) && !app->lens.shown &&
          !tiku_trk_deskbar_menu_open(app->deskbar),
          "tapping the hidden sliver reveals the bar without opening the lens or clicking through");

    /* Redraw revealed, then tap away on the desktop to dismiss it again. */
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    down.x = 200;
    down.y = 200;
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    desktop_pointer_down(app, &down, &lp);
    desktop_pointer_up(app, &up, &lp);
    check(!tiku_trk_deskbar_shown(app->deskbar),
          "tapping away on the desktop dismisses the auto-hidden Deskbar");

    /* Redraw hidden, then tap 20 px inside the right edge near the bar. */
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    f = tiku_trk_deskbar_frame(app->deskbar);
    down.x = app->surf->w - 20;
    down.y = f.y + 40;
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    desktop_pointer_down(app, &down, &lp);
    desktop_pointer_up(app, &up, &lp);
    check(tiku_trk_deskbar_shown(app->deskbar) && !app->lens.shown,
          "a touch tap near the hidden edge reveals the Deskbar");

    app->lens.used = saved_lens;
    tiku_trk_deskbar_set_autohide(app->deskbar, 0);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
}

/** @brief Check that a mode change redraws the view and keeps the selected theme. */
static void
check_widget_switch(desktop_t *app, int widgets, int theme)
{
    tiku_trk_builtin_shell_snapshot_t snap;
    const tiku_theme_t *palette = tiku_theme();

    app->dirty = 0;
    check(tiku_trk_builtin_shell_set_widget_mode(widgets) == 1 &&
          app->dirty && tiku_trk_builtin_shell_snapshot(&snap) == 1 &&
          snap.widget_mode == widgets && snap.theme == theme &&
          app->theme_mode == theme && tiku_theme() == palette &&
          tiku_trk_prefs_get(prefs_model(app), "DarkMode") == theme,
          widgets ? "opening Widgets keeps the selected theme"
                  : "returning to Desktop keeps the selected theme");
}

/** @brief Whether the shell snapshot lists @p w with these hidden and widget flags. */
static int
snapshot_flags(const tiku_window_t *w, int hidden, int widget)
{
    tiku_trk_builtin_shell_snapshot_t snap;

    if (tiku_trk_builtin_shell_snapshot(&snap) != 1) {
        return 0;
    }
    for (int i = 0; i < snap.win_count; i++) {
        if (snap.wins[i].id == (uint32_t)w->generation) {
            return snap.wins[i].hidden == hidden && snap.wins[i].widget == widget;
        }
    }
    return 0;
}

/** @brief Exercise the theme step, the two mode pills and the Snap pill. */
static void
widget_mode_cycle(desktop_t *app)
{
    tiku_window_t *w_app, *w_prehid, *w_widget, *w_widget2;
    tiku_rect_t enter_pill, pill, snap_pill, bar;
    tiku_event_t down, up;
    desktop_loop_t lp;
    int saved_lens = app->lens.used;
    int px, py, painted = 0, enter_painted = 0;
    tiku_rgb_t bg;

    printf("Lower-left mode pill, floating Snap pill, and the return pill\n");
    memset(&lp, 0, sizeof lp);
    desktop_responders_attach(app);
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    tiku_trk_deskbar_set_autohide(app->deskbar, 1);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    bar = tiku_trk_deskbar_frame(app->deskbar);

    w_app = tiku_workspace_open(app->desk, "App",
                                (tiku_rect_t){ 40, 40, 220, 140 },
                                NULL, NULL, NULL);
    w_prehid = tiku_workspace_open(app->desk, "HiddenApp",
                                   (tiku_rect_t){ 80, 80, 180, 120 },
                                   NULL, NULL, NULL);
    w_widget = tiku_workspace_open(app->desk, "Clock",
                                   (tiku_rect_t){ 120, 120, 180, 120 },
                                   NULL, NULL, NULL);
    w_widget2 = tiku_workspace_open(app->desk, "Weather",
                                    (tiku_rect_t){ 140, 130, 220, 140 },
                                    NULL, NULL, NULL);
    check(w_app != NULL && w_prehid != NULL && w_widget != NULL &&
          w_widget2 != NULL,
          "opened app, pre-hidden app, and overlapping widget windows");
    if (w_app == NULL || w_prehid == NULL || w_widget == NULL ||
        w_widget2 == NULL) {
        return;
    }
    w_prehid->hidden = 1;
    w_widget->auto_hide_tab = 1;
    w_widget2->auto_hide_tab = 1;
    tiku_window_t *hit;
    tiku_workspace_activate(app->desk, w_app);
    tiku_workspace_activate(app->desk, w_widget2);
    check(tiku_workspace_hit(app->desk, 195, 169, &hit) == TIKU_HIT_CONTENT &&
          hit == w_app, "the program receives taps over an activated widget");
    tiku_workspace_activate(app->desk, w_app);

    /* The theme steps from Monochrome (2) back to Light (0) without widget mode. */
    desktop_apply_theme_now(app, 2);
    check(app->theme_mode == 2 && !app->widget_mode,
          "starts in Monochrome desktop mode");
    allow_theme_change = 1;
    theme_save_calls = 0;
    check(desktop_step_theme(app) == 1, "a theme step begins");
    allow_theme_change = 0;
    check(!app->widget_mode && theme_save_calls == 1 && app->theme_mode == 0,
          "the theme past Monochrome steps back to Light");
    desktop_apply_theme_now(app, 2);

    /* The desktop's mode pill renders in the bottom-left corner and enters widget mode. */
    bg = TIKU_C_BACKDROP;
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h }, bg);
    app->surf->damage = (tiku_rect_t){ 0, 0, 0, 0 };
    desktop_draw_widget_enter(app);
    enter_pill = desktop_widget_enter_rect(app);
    for (py = enter_pill.y; py < enter_pill.y + enter_pill.h && !enter_painted; py++) {
        for (px = enter_pill.x; px < enter_pill.x + enter_pill.w; px++) {
            if (app->surf->px[py * app->surf->w + px] != bg) {
                enter_painted = 1;
                break;
            }
        }
    }
    check(enter_painted && enter_pill.x == 12 &&
          enter_pill.y + enter_pill.h == app->surf->h - 12,
          "the desktop's mode pill renders in the bottom-left corner");

    app->lens.used = 1;
    down = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = enter_pill.x + enter_pill.w / 2,
        .y = enter_pill.y + enter_pill.h / 2, .time_us = 1000
    };
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    up.time_us = 1020;
    desktop_pointer_down(app, &down, &lp);
    check(app->widget_enter_pressed == 1 && !app->lens.shown,
          "tapping the desktop's mode pill presses it directly without touch lens");
    desktop_pointer_up(app, &up, &lp);
    check(app->widget_mode == 1 && app->widget_enter_pressed == 0,
          "releasing the desktop's mode pill enters Widgets-only mode");
    check(app->theme_mode == 2 && tiku_theme() == tiku_theme_mono() &&
          tiku_trk_prefs_get(prefs_model(app), "DarkMode") == 2,
          "the desktop's mode pill keeps Monochrome selected");
    check(app->desktop_view.hide_icons == 1,
          "Widgets-only mode hides desktop icons");
    check(w_app->hidden == 1 && w_prehid->hidden == 1 && w_widget->hidden == 0,
          "Widgets-only mode hides app windows and keeps widgets visible");
    check(!app->bar_responder.hit(app, bar.x + 10, bar.y + 10) &&
          !app->folders_responder.hit(app, 10, 10) &&
          !app->gbar_responder.hit(app, 10, 4),
          "Deskbar, desktop folders, and global bar refuse hits in widget mode");

    check(tiku_workspace_hit(app->desk, 195, 169, &hit) == TIKU_HIT_CONTENT &&
          hit == w_widget2, "hidden programs let taps reach Weather");
    tiku_workspace_activate(app->desk, w_widget2);

    /* Paint the floating Desktop and Snap pills and verify pixels change. */
    bg = TIKU_C_BACKDROP;
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h },
              bg);
    desktop_draw_widget_return(app);
    pill = desktop_widget_return_rect(app);
    snap_pill = desktop_widget_snap_rect(app);
    for (py = pill.y; py < pill.y + pill.h && !painted; py++) {
        for (px = pill.x; px < pill.x + pill.w; px++) {
            if (app->surf->px[py * app->surf->w + px] != bg) {
                painted = 1;
                break;
            }
        }
    }
    check(painted && pill.w >= 104 &&
          pill.x == enter_pill.x && pill.y == enter_pill.y &&
          pill.w == enter_pill.w && pill.h == enter_pill.h &&
          snap_pill.w >= 78 && snap_pill.x == pill.x + pill.w + 8 &&
          snap_pill.y == pill.y,
          "Desktop toggle keeps same bottom-left spot and Snap sits beside it");

    /* Tap the floating Snap pill to separate overlapping widgets. */
    app->lens.used = 1;
    down = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = snap_pill.x + snap_pill.w / 2, .y = snap_pill.y + snap_pill.h / 2,
        .time_us = 1500
    };
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    up.time_us = 1520;
    desktop_pointer_down(app, &down, &lp);
    check(app->widget_snap_pressed == 1 && !app->lens.shown,
          "tapping Snap pill presses it directly without touch lens");
    desktop_pointer_up(app, &up, &lp);
    check(app->widget_snap_pressed == 0 &&
          w_widget2->frame.x >= w_widget->frame.x + w_widget->frame.w,
          "releasing Snap pill separates overlapping widgets without overlap");

    /* Tap the floating return pill with touch lens + Deskbar autohide active. */
    down = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = pill.x + pill.w / 2, .y = pill.y + pill.h / 2, .time_us = 2000
    };
    up = down;
    up.type = TIKU_EVENT_POINTER_UP;
    up.time_us = 2020;
    desktop_pointer_down(app, &down, &lp);
    check(app->widget_return_pressed == 1 && !app->lens.shown,
          "tapping the return pill presses it directly without touch lens or autohide wake");
    desktop_pointer_up(app, &up, &lp);
    check(app->widget_mode == 0 && app->widget_return_pressed == 0,
          "releasing the return pill exits Widgets-only mode");
    check(app->theme_mode == 2 && tiku_theme() == tiku_theme_mono() &&
          tiku_trk_prefs_get(prefs_model(app), "DarkMode") == 2,
          "the return pill keeps Monochrome selected");
    check(app->desktop_view.hide_icons == 0,
          "returning to Desktop mode restores desktop icons");
    check(w_app->hidden == 0 && w_prehid->hidden == 1 && w_widget->hidden == 0,
          "returning restores only windows hidden by widget mode");

    w_widget2->frame = w_app->frame;
    check(tiku_workspace_hit(app->desk, 195, 169, &hit) == TIKU_HIT_CONTENT &&
          hit == w_app, "the restored program covers the arranged widget");

    /* Verify builtin shell bridge API for /surface/widget_mode. */
    desktop_offer_builtins(app);
    check(snapshot_flags(w_app, 0, 0) && snapshot_flags(w_prehid, 1, 0) &&
          snapshot_flags(w_widget, 0, 1) && snapshot_flags(w_widget2, 0, 1),
          "the shell snapshot reports hidden programs and widgets");
    check(tiku_trk_builtin_shell_set_widget_mode(1) == 1 &&
          snapshot_flags(w_app, 1, 0) && snapshot_flags(w_prehid, 1, 0) &&
          snapshot_flags(w_widget, 0, 1),
          "the shell snapshot reports the programs Widgets-only mode hides");
    (void)tiku_trk_builtin_shell_set_widget_mode(0);
    for (int theme = 0; theme <= 2; theme++) {
        desktop_apply_theme_now(app, theme);
        check_widget_switch(app, 1, theme);
        check_widget_switch(app, 0, theme);
    }
    check_widget_switch(app, 1, 2);
    check(tiku_trk_builtin_shell_set_theme(0) == 1 && app->theme_mode == 0,
          "Light can be selected while Widgets is open");
    check_widget_switch(app, 0, 0);
    desktop_offer_builtins(NULL);

    tiku_workspace_close(app->desk, w_app);
    tiku_workspace_close(app->desk, w_prehid);
    tiku_workspace_close(app->desk, w_widget);
    tiku_workspace_close(app->desk, w_widget2);
    tiku_trk_deskbar_set_autohide(app->deskbar, 0);
    app->lens.used = saved_lens;
}

/** @brief Press or release button 1 at the middle of number @p number of the
 *         screen pill. */
static void
tap_screen(desktop_t *app, desktop_loop_t *lp, int number, int down)
{
    tiku_rect_t pill = desktop_widget_screens_rect(app);
    tiku_event_t ev = {
        .type = down ? TIKU_EVENT_POINTER_DOWN : TIKU_EVENT_POINTER_UP,
        .button = 1, .x = pill.x + (number - 1) * DESK_SCREEN_PILL_W + 22,
        .y = pill.y + pill.h / 2, .time_us = down ? 1000 : 1020
    };

    if (down) {
        desktop_pointer_down(app, &ev, lp);
    } else {
        desktop_pointer_up(app, &ev, lp);
    }
}

/** @brief Whether the close box of a window is at (@p x, @p y). */
static int
close_box_at(desktop_t *app, int x, int y)
{
    tiku_window_t *under = NULL;

    return tiku_workspace_hit(app->desk, x, y, &under) == TIKU_HIT_CLOSE;
}

/** @brief The fill of number @p number of the screen pill, in a new frame. */
static tiku_rgb_t
screen_fill(desktop_t *app, int number)
{
    tiku_rect_t pill = desktop_widget_screens_rect(app);

    desktop_damage_all(app);
    draw_all(app);
    return tiku_peek(app->surf, pill.x + (number - 1) * DESK_SCREEN_PILL_W + 8,
                     pill.y + pill.h / 2);
}

/** @brief The screens of widgets, their pill, and the windows it leaves out. */
static void
widget_screens_cycle(desktop_t *app)
{
    tiku_window_t *program, *one, *two, *opened;
    tiku_trk_builtin_shell_snapshot_t snap;
    tiku_rect_t pill, damage;
    desktop_loop_t lp;
    uint32_t first, second;
    int saved_lens = app->lens.used, area[6];

    printf("The screens of widgets in Widgets mode\n");
    memset(&lp, 0, sizeof lp);
    app->lens.used = 1;
    desktop_responders_attach(app);
    desktop_offer_builtins(app);
    program = tiku_workspace_open(app->desk, "App",
                                  (tiku_rect_t){ 40, 40, 220, 140 },
                                  NULL, NULL, NULL);
    one = tiku_workspace_open(app->desk, "Clock",
                              (tiku_rect_t){ 120, 120, 180, 120 },
                              NULL, NULL, NULL);
    two = tiku_workspace_open(app->desk, "Weather",
                              (tiku_rect_t){ 120, 120, 180, 120 },
                              NULL, NULL, NULL);
    check(program != NULL && one != NULL && two != NULL,
          "opened a program and two widgets at one place");
    if (program == NULL || one == NULL || two == NULL) {
        return;
    }
    one->auto_hide_tab = two->auto_hide_tab = 1;
    first = (uint32_t)one->generation;
    second = (uint32_t)two->generation;

    /* The Desktop shows the widgets of every screen. */
    check(tiku_trk_builtin_shell_widget_screen(second, 1) == 1 &&
          !two->hidden && !one->hidden,
          "a widget given the second screen stays on the Desktop");
    check(tiku_trk_builtin_shell_widget_screen((uint32_t)program->generation,
                                               1) == 0 &&
          tiku_trk_builtin_shell_widget_screen(second, -1) == 0 &&
          tiku_trk_builtin_shell_widget_screen(second, TIKU_WINDOW_MAX) == 0 &&
          tiku_trk_builtin_shell_widget_screen(0u, 1) == 0,
          "programs, unknown windows and other numbers are refused");

    (void)tiku_trk_builtin_shell_set_widget_mode(1);
    check(app->widget_screen == 0 && !one->hidden && two->hidden &&
          program->hidden, "Widgets mode shows the first screen");
    (void)tiku_trk_builtin_shell_snapshot(&snap);
    check(snapshot_flags(one, 0, 1) && snapshot_flags(two, 1, 1),
          "the snapshot reports the widget of the other screen as hidden");
    pill = desktop_widget_screens_rect(app);
    check(pill.w == 2 * DESK_SCREEN_PILL_W &&
          pill.x == desktop_widget_snap_rect(app).x +
                    desktop_widget_snap_rect(app).w + 8 &&
          pill.y == desktop_widget_snap_rect(app).y,
          "the pill of two numbers is beside Snap");
    wsnap_work_area(app, &area[0], &area[1], &area[2], &area[3], &area[4],
                    &area[5]);
    check(area[4] == pill.x + pill.w && desktop_widget_pills_rect(app).w ==
                                            pill.x + pill.w - 12,
          "a dragged widget aligns beside it");
    check(screen_fill(app, 1) == TIKU_C_SELECT &&
          screen_fill(app, 2) == TIKU_C_PANEL,
          "the number of the screen shown is filled");

    /* A held number is filled at once, and the release changes the screen.
     * The close box of the focused widget under it does not call the lens. */
    tiku_workspace_activate(app->desk, one);
    for (int i = 0; i < 80 * 80; i++) {
        one->frame.x = pill.x + 30 + i % 80;
        one->frame.y = pill.y - 40 + i / 80;
        if (close_box_at(app, pill.x + 66, pill.y + 14)) {
            break;
        }
    }
    check(close_box_at(app, pill.x + 66, pill.y + 14),
          "a widget's close box is under the second number");
    tap_screen(app, &lp, 2, 1);
    check(app->widget_screen_pressed == 2 && app->widget_screen == 0 &&
          !app->lens.shown && screen_fill(app, 2) == TIKU_C_SELECT &&
          screen_fill(app, 1) == TIKU_C_PANEL,
          "a held number is filled before its screen shows");
    app->dirty = 0;
    tap_screen(app, &lp, 2, 0);
    check(app->widget_screen == 1 && one->hidden && !two->hidden &&
          program->hidden && app->widget_screen_pressed == 0,
          "its release shows the second screen alone");
    (void)tiku_trk_builtin_shell_snapshot(&snap);
    check(snap.win_count >= 3 && snap.widget_screen == 1 &&
          snapshot_flags(one, 1, 1) && snapshot_flags(two, 0, 1),
          "the snapshot follows");
    for (int i = 0; i < snap.win_count; i++) {
        if (snap.wins[i].id == first || snap.wins[i].id == second) {
            check(snap.wins[i].screen == (snap.wins[i].id == second),
                  "the snapshot has each widget's screen");
        }
    }

    /* The number of the shown screen leads to the next, around the end. */
    tap_screen(app, &lp, 2, 1);
    tap_screen(app, &lp, 2, 0);
    check(app->widget_screen == 0 && !one->hidden && two->hidden,
          "a tap on the shown number shows the next screen");
    tap_screen(app, &lp, 2, 1);
    {
        tiku_event_t ev = { .type = TIKU_EVENT_POINTER_MOVE,
                            .x = pill.x + 40, .y = pill.y - 60 };

        (void)app->widget_screen_responder.move(app, &ev, &damage);
        check(app->widget_screen_pressed == 0 && damage.w == pill.w + 8,
              "a number is let go when the pointer leaves the pill");
        ev.type = TIKU_EVENT_POINTER_UP;
        ev.button = 1;
        desktop_pointer_up(app, &ev, &lp);
    }
    check(app->widget_screen == 0 && !one->hidden, "and no screen changes");

    /* A widget opened on the second screen stays on it. */
    desktop_show_widget_screen(app, 1);
    opened = tiku_workspace_open(app->desk, "Stocks",
                                 (tiku_rect_t){ 300, 120, 180, 120 },
                                 NULL, NULL, NULL);
    opened->auto_hide_tab = 1;
    check(desktop_widget_screens(app) == 2, "a new widget adds no screen");
    desktop_show_widget_screen(app, 0);
    check(opened->hidden && opened->widget_screen == 1 && !one->hidden,
          "a new widget belongs to the screen it was opened on");
    check(tiku_trk_builtin_shell_show_widget_screen(2) == 0 &&
          tiku_trk_builtin_shell_show_widget_screen(-1) == 0 &&
          app->widget_screen == 0 && !one->hidden,
          "a screen without widgets is not shown");

    /* Moving the focused widget to another screen takes the focus away. */
    desktop_show_widget_screen(app, 1);
    tiku_workspace_activate(app->desk, opened);
    desktop_show_widget_screen(app, 0);
    check(tiku_workspace_focused(app->desk) != opened,
          "a hidden widget has no focus after a change of screen");
    tiku_workspace_activate(app->desk, one);
    (void)tiku_trk_builtin_shell_widget_screen(first, 1);
    check(one->hidden && tiku_workspace_focused(app->desk) != one,
          "nor after it is given another screen");
    (void)tiku_trk_builtin_shell_widget_screen(first, 0);
    check(!one->hidden, "a widget given the shown screen shows");

    /* The Desktop and a second entry. */
    check(tiku_trk_builtin_shell_show_widget_screen(1) == 1 && one->hidden,
          "the shell call changes the screen");
    (void)tiku_trk_builtin_shell_set_widget_mode(0);
    check(!one->hidden && !two->hidden && !opened->hidden && !program->hidden,
          "the Desktop shows the widgets of every screen again");
    check(tiku_trk_builtin_shell_show_widget_screen(0) == 0 &&
          tiku_trk_builtin_shell_show_widget_screen(1) == 0 &&
          app->widget_screen == 1, "and has no other to show");
    (void)tiku_trk_builtin_shell_set_widget_mode(1);
    check(app->widget_screen == 1 && one->hidden && !two->hidden,
          "Widgets mode comes back to the screen it was left on");

    /* The last screen goes with its last widget, and the pill with it. */
    tiku_workspace_close(app->desk, two);
    tiku_workspace_close(app->desk, opened);
    check(app->widget_enter_responder.tick(app, 5000, &damage) == 1 &&
          app->widget_screen == 0 && !one->hidden,
          "without a widget on it the last screen gives way to the one before");
    pill = desktop_widget_screens_rect(app);
    check(pill.w == 0 && !app->widget_screen_responder.hit(
                              app, pill.x + 2, pill.y + 14) &&
          app->widget_enter_responder.tick(app, 6000, &damage) == 0,
          "one screen has no pill");
    check(desktop_widget_pills_rect(app).w ==
              desktop_widget_snap_rect(app).x +
              desktop_widget_snap_rect(app).w - 12,
          "the space of the pills ends with Snap");

    (void)tiku_trk_builtin_shell_set_widget_mode(0);
    tiku_workspace_close(app->desk, one);
    tiku_workspace_close(app->desk, program);
    desktop_offer_builtins(NULL);
    app->lens.used = saved_lens;
}

/** How many of the built-in applications of the test are offered. */
static int g_offer_embed_builtin;
static int modes_clock_starts;

/** @brief Count a start of the Clock, one of the default widgets. */
static int
modes_clock_start(void)
{
    return ++modes_clock_starts;
}

/** @brief Open a window titled @p title, a widget when @p widget is set. */
static tiku_window_t *
modes_open(desktop_t *app, const char *title, int x, int widget)
{
    tiku_window_t *w = tiku_workspace_open(
        app->desk, title, (tiku_rect_t){ x, 60, 180, 120 }, NULL, NULL, NULL);

    if (w == NULL) {
        printf("  [FAIL] no window for %s\n", title);
        exit(1);
    }
    w->auto_hide_tab = widget;
    return w;
}

/** @brief How many windows the desktop's row in the Deskbar lists. */
static int
modes_rows(desktop_t *app)
{
    desktop_publish_teams(app);
    return tiku_trk_deskbar_team_windows(app->deskbar, app->team, NULL, NULL);
}

/** @brief Send @p ev through the surfaces; whether one took it. */
static int
panel_event(desktop_t *app, int type, int x, int y, int key)
{
    tiku_event_t ev = { .type = type, .button = 1, .x = x, .y = y,
                        .key = key };
    tiku_rect_t damage;

    return tiku_trk_responders_deliver(&app->responders, &ev, &damage);
}

/** @brief Open a window of @p w by @p h content as the panel of icon "test". */
static tiku_window_t *
panel_open(desktop_t *app, int w, int h)
{
    tiku_window_t *panel = tiku_workspace_open(app->desk, "Panel",
        (tiku_rect_t){ 5, 5, w + 2 * TIKU_WINDOW_BORDER,
                       h + tiku_window_tab_h() + 2 * TIKU_WINDOW_BORDER },
        NULL, NULL, NULL);

    if (panel == NULL ||
        !tiku_trk_builtin_shell_tray_panel(panel, "test")) {
        printf("  [FAIL] no panel\n");
        exit(1);
    }
    return panel;
}

/** @brief A tray icon's panel: its place, its row and what closes it. */
static void
tray_panel(desktop_t *app)
{
    static const tiku_trk_db_dock_t docks[] = {
        TIKU_TRK_DB_RIGHT_EXPANDED, TIKU_TRK_DB_LEFT_EXPANDED,
        TIKU_TRK_DB_RIGHT_MINI, TIKU_TRK_DB_LEFT_MINI, TIKU_TRK_DB_TOP,
        TIKU_TRK_DB_BOTTOM
    };
    tiku_trk_db_dock_t dock = tiku_trk_deskbar_dock(app->deskbar);
    tiku_window_t *program, *panel, *other;
    tiku_rect_t at;
    int rows;

    printf("The panel of a tray icon\n");
    desktop_offer_builtins(app);
    desktop_responders_attach(app);
    program = modes_open(app, "App", 40, 0);
    other = modes_open(app, "Other", 300, 0);
    rows = modes_rows(app);
    at = other->frame;
    check(!tiku_trk_builtin_shell_tray_panel(other, "test") && !other->plain &&
          memcmp(&at, &other->frame, sizeof at) == 0,
          "without the icon a window stays as it was");
    check(tiku_trk_builtin_shell_trayicon_set("test", "application", "",
                                              "Test") == 1, "the icon");
    for (size_t i = 0; i < sizeof docks / sizeof docks[0]; i++) {
        tiku_rect_t bar, icon, content;
        int n;

        tiku_trk_deskbar_set_dock(app->deskbar, docks[i]);
        tiku_trk_deskbar_draw(app->deskbar, app->surf);
        panel = panel_open(app, 200, 50);
        at = panel->frame;
        bar = tiku_trk_deskbar_frame(app->deskbar);
        n = tiku_trk_deskbar_trayicons(app->deskbar, -1, NULL);
        icon = tiku_trk_deskbar_trayicon_rect(app->deskbar, n - 1);
        content = tiku_window_content(panel);
        check(panel->plain && content.w == 200 && content.h == 50 &&
              tiku_workspace_focused(app->desk) == panel,
              "a panel has no tab, its content's size and the focus");
        check(!tiku_rect_overlaps(at, bar) && at.x >= 0 && at.y >= 0 &&
              at.x + at.w <= DESK_W && at.y + at.h <= DESK_H,
              "it is beside the Deskbar and on the screen");
        check(tiku_trk_deskbar_vertical(docks[i])
                  ? at.y < icon.y + icon.h && at.y + at.h > icon.y &&
                        (at.x + at.w <= bar.x
                             ? bar.x - at.x - at.w : at.x - bar.x - bar.w) < 8
                  : at.x < icon.x + icon.w && at.x + at.w > icon.x,
              "level with its icon");
        desktop_builtins_turn(app);
        check(panel->open && modes_rows(app) == rows,
              "it stays open, without a row");
        (void)panel_event(app, TIKU_EVENT_POINTER_DOWN, content.x + 5,
                          content.y + 5, 0);
        check(desktop_tray_panel(app) == panel,
              "a press on it does not close it");
        (void)panel_event(app, TIKU_EVENT_POINTER_UP, content.x + 5,
                          content.y + 5, 0);
        check(panel_event(app, TIKU_EVENT_POINTER_DOWN, icon.x + 2,
                          icon.y + 2, 0) && desktop_tray_panel(app) == NULL,
              "a press on its icon closes it");
        (void)panel_event(app, TIKU_EVENT_POINTER_UP, icon.x + 2, icon.y + 2,
                          0);
    }
    tiku_trk_deskbar_set_dock(app->deskbar, dock);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);

    panel = panel_open(app, 200, 300);
    check(panel->frame.y > 0 && panel->frame.y + panel->frame.h < DESK_H,
          "a tall one stays on the screen");

    /* A press on a window under it goes no further. */
    tiku_workspace_activate(app->desk, other);
    panel = panel_open(app, 200, 50);
    at = program->frame;
    check(panel_event(app, TIKU_EVENT_POINTER_DOWN, at.x + 20,
                      at.y + at.h - 20, 0) &&
          desktop_tray_panel(app) == NULL &&
          tiku_workspace_focused(app->desk) == other,
          "a press on a program closes it and does nothing more");
    (void)panel_event(app, TIKU_EVENT_POINTER_UP, at.x + 20, at.y + at.h - 20,
                      0);

    panel = panel_open(app, 200, 50);
    check(panel_event(app, TIKU_EVENT_KEY_DOWN, 0, 0, TIKU_KEY_ESCAPE) &&
          desktop_tray_panel(app) == NULL, "Escape closes it");

    panel = panel_open(app, 200, 50);
    tiku_workspace_activate(app->desk, program);
    desktop_builtins_turn(app);
    check(desktop_tray_panel(app) == NULL &&
          tiku_workspace_focused(app->desk) == program,
          "so does a program that takes the focus");

    (void)panel_open(app, 200, 50);
    panel = panel_open(app, 100, 40);
    rows = tiku_workspace_count(app->desk);
    check(desktop_tray_panel(app) == panel && rows == 3,
          "a second panel takes the place of the first");
    desktop_set_widget_mode(app, 1);
    desktop_builtins_turn(app);
    check(desktop_tray_panel(app) == NULL, "and Widgets mode closes it");
    check(!tiku_trk_builtin_shell_tray_panel(program, "test") &&
          !program->plain, "which has no panels");
    desktop_set_widget_mode(app, 0);

    (void)tiku_trk_builtin_shell_trayicon_remove("test");
    tiku_workspace_close(app->desk, program);
    tiku_workspace_close(app->desk, other);
    desktop_offer_builtins(NULL);
}

/** @brief Pick @p path from the Deskbar's applications. */
static void
modes_pick(desktop_t *app, const char *path)
{
    tiku_trk_db_pick_t pick;

    memset(&pick, 0, sizeof pick);
    pick.what = TIKU_TRK_DB_LAUNCH_APP;
    snprintf(pick.path, sizeof pick.path, "%s", path);
    (void)deskbar_pick_system(app, &pick);
}

/** @brief The Desktop shows the programs alone, Widgets mode the widgets. */
static void
widget_modes_apart(desktop_t *app)
{
    static uint32_t frame[1];
    static tiku_trk_apps_t saved;
    tiku_window_t *program, *late, *clock, *weather;
    tiku_remote_window_t *rw = &app->remote.session[0].win[0];
    int at, rows, windows;

    printf("The Desktop without widgets\n");
    saved = app->apps;
    on_desktop = 0;
    g_offer_embed_builtin = 2;
    desktop_offer_builtins(app);
    program = modes_open(app, "App", 40, 0);
    app->input_focus = program;
    rows = modes_rows(app);

    /* A widget opens on the Desktop. */
    clock = modes_open(app, "Clock", 300, 1);
    weather = modes_open(app, "Weather", 500, 1);
    desktop_mode_settle(app);
    check(clock->hidden && weather->hidden && !program->hidden,
          "the Desktop hides the widgets that open and no program");
    check(tiku_workspace_focused(app->desk) == program,
          "the program has the focus back");
    check(modes_rows(app) == rows, "the Deskbar lists no widget");
    check(tiku_trk_builtin_shell_widget_screen((uint32_t)weather->generation,
                                               1) == 1 &&
          weather->hidden && weather->widget_screen == 1,
          "a widget given a screen stays hidden");
    app->dirty = 0;
    tiku_trk_builtin_damage(clock, clock->frame);
    check(!app->dirty, "a hidden widget's redraw draws no frame");
    clock->hidden = 0;
    tiku_trk_builtin_damage(clock, clock->frame);
    check(app->dirty, "and a shown one's does");
    clock->hidden = 1;
    app->input_focus = NULL;
    tiku_workspace_activate(app->desk, clock);
    desktop_mode_settle(app);
    check(tiku_workspace_focused(app->desk) == NULL,
          "a hidden widget given the focus loses it");

    /* Widgets mode and back. */
    desktop_set_widget_mode(app, 1);
    desktop_mode_settle(app);
    check(app->widget_mode && !clock->hidden && weather->hidden &&
          program->hidden, "Widgets mode shows the widgets of its screen");
    tiku_workspace_activate(app->desk, clock);
    desktop_set_widget_mode(app, 0);
    check(clock->hidden && weather->hidden && !program->hidden &&
          tiku_workspace_focused(app->desk) == NULL,
          "leaving it hides the widgets and the focus goes");
    desktop_set_widget_mode(app, 1);
    check(!clock->hidden && weather->hidden && weather->widget_screen == 1,
          "each widget keeps its screen");

    /* Programs in Widgets mode. */
    tiku_workspace_activate(app->desk, program);
    desktop_mode_settle(app);
    check(!app->widget_mode && !program->hidden && clock->hidden &&
          tiku_workspace_focused(app->desk) == program,
          "a program raised in Widgets mode brings the Desktop back");
    desktop_set_widget_mode(app, 1);
    late = modes_open(app, "Late", 200, 0);
    late->plain = 1;
    desktop_mode_settle(app);
    check(app->widget_mode && !late->hidden,
          "an announcement shows over the widgets");
    late->plain = 0;
    app->file_panel.window = late;
    desktop_mode_settle(app);
    check(app->widget_mode, "and so does the file panel");
    app->file_panel.window = NULL;
    app->remote.session[0].used = 1;
    rw->window = late;
    desktop_mode_settle(app);
    check(app->widget_mode, "a session's window waits for its first frame");
    rw->frame = frame;
    desktop_mode_settle(app);
    check(!app->widget_mode && !late->hidden && !program->hidden &&
          clock->hidden && tiku_workspace_focused(app->desk) == late,
          "a program that opens in Widgets mode brings the Desktop back");
    for (int hidden = 0; hidden <= 1; hidden++) {
        late->hidden = hidden;
        rw->opened = 1;
        rw->damage = (tiku_rect_t){ 0, 0, 10, 10 };
        app->dirty = 0;
        remote_reconcile(app);
        check(!app->dirty == hidden && rw->damage.w == 0,
              hidden ? "a session's frame for a hidden window draws none"
                     : "a session's frame for a shown window is drawn");
    }
    late->hidden = 0;
    memset(rw, 0, sizeof *rw);
    app->remote.session[0].used = 0;

    /* The Deskbar's applications. */
    at = tiku_trk_launch_add(&app->apps, "Gauge", "", "");
    snprintf(app->apps.app[at].module, sizeof app->apps.app[at].module,
             "builtin:gauge");
    snprintf(app->apps.app[at].category, sizeof app->apps.app[at].category,
             "tools");
    modes_pick(app, "builtin:gauge");
    check(!app->widget_mode, "a program picked in the Deskbar stays there");
    snprintf(app->apps.app[at].category, sizeof app->apps.app[at].category,
             "widgets");
    on_desktop = 1;
    modes_pick(app, "builtin:gauge");
    check(!app->widget_mode, "as does a widget the Desktop shows");
    on_desktop = 0;
    tiku_workspace_close(app->desk, clock);
    tiku_workspace_close(app->desk, weather);
    windows = tiku_workspace_count(app->desk);
    app->widget_screen = 1;
    modes_pick(app, "builtin:gauge");
    check(app->widget_mode && app->widget_screen == 0 &&
          tiku_workspace_count(app->desk) == windows &&
          modes_clock_starts == 0,
          "another widget opens in Widgets mode, and no default ones do");
    desktop_set_widget_mode(app, 0);
    desktop_set_widget_mode(app, 1);
    check(modes_clock_starts == 1,
          "Widgets mode entered without a widget opens the default ones");
    desktop_set_widget_mode(app, 0);
    app->apps = saved;
    g_offer_embed_builtin = 0;
    tiku_trk_deskbar_remove_apps(app->deskbar, "builtin:clock");
    tiku_trk_deskbar_remove_apps(app->deskbar, "builtin:embed-scroll");

    /* The preference takes effect on the Desktop at once. */
    clock = modes_open(app, "Clock", 300, 1);
    desktop_mode_settle(app);
    on_desktop = 1;
    app->dirty = 0;
    desktop_mode_settle(app);
    check(!clock->hidden && app->dirty && modes_rows(app) == rows + 2,
          "turned on, the Desktop shows and lists the widgets");
    on_desktop = 0;
    desktop_mode_settle(app);
    check(clock->hidden, "and turned off it hides them");

    on_desktop = 1;
    tiku_workspace_close(app->desk, clock);
    tiku_workspace_close(app->desk, late);
    tiku_workspace_close(app->desk, program);
    desktop_offer_builtins(NULL);
}

/** @brief Whether the surface's pixel at (@p x, @p y) is @p colour. */
static int
px_is(desktop_t *app, int x, int y, tiku_rgb_t colour)
{
    return tiku_peek(app->surf, x, y) == colour;
}

/**
 * @brief Whether the pill at @p r is drawn on the surface lit (@p lit) or
 *        plain, by the pixel four in from its left edge at mid height.
 */
static int
pill_body(desktop_t *app, tiku_rect_t r, int lit)
{
    tiku_rgb_t accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                                : TIKU_C_SELECT;

    return px_is(app, r.x + 4, r.y + r.h / 2, lit ? accent : TIKU_C_PANEL);
}

/**
 * @brief Whether the switch of the mode pill at @p r is drawn with its knob
 *        on the right (@p on) or the left: the knob's centre in the
 *        selection's text colour and the other side's centre not.
 */
static int
pill_knob(desktop_t *app, tiku_rect_t r, int on)
{
    int y = r.y + r.h / 2, left = r.x + 15, right = r.x + 25;

    return px_is(app, on ? right : left, y, TIKU_C_SELTEXT) &&
           !px_is(app, on ? left : right, y, TIKU_C_SELTEXT);
}

/**
 * @brief Whether the mode pill at @p r, drawn lit (@p lit) or plain, has
 *        @p text as its label: right of the switch and inside the outline,
 *        the surface equals @p text drawn alone where the pill centres its
 *        label.
 */
static int
pill_label(desktop_t *app, tiku_rect_t r, int lit, const char *text)
{
    tiku_rgb_t accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                                : TIKU_C_SELECT;
    tiku_rect_t box = { 35, 0, r.w - 39, r.h };
    tiku_surface_t *want = tiku_surface_new(r.w, r.h,
                                            lit ? accent : TIKU_C_PANEL);
    int same = 1;

    if (want == NULL) {
        return 0;
    }
    tiku_text_centered(want, tiku_font_bold(), box, text,
                       lit ? TIKU_C_SELTEXT : TIKU_C_TEXT);
    for (int y = 3; y < r.h - 3; y++) {
        for (int x = box.x; x < r.w - 8; x++) {
            if (tiku_peek(app->surf, r.x + x, r.y + y) !=
                tiku_peek(want, x, y)) {
                same = 0;
            }
        }
    }
    tiku_surface_free(want);
    return same;
}

/** @brief Press or release button 1 at the centre of @p r. */
static void
pill_pointer(desktop_t *app, desktop_loop_t *lp, tiku_rect_t r, int down)
{
    tiku_event_t ev = {
        .type = down ? TIKU_EVENT_POINTER_DOWN : TIKU_EVENT_POINTER_UP,
        .button = 1, .x = r.x + r.w / 2, .y = r.y + r.h / 2, .time_us = 3000
    };

    if (down) {
        desktop_pointer_down(app, &ev, lp);
    } else {
        desktop_pointer_up(app, &ev, lp);
    }
}

/** @brief Draw and present a whole frame. */
static void
whole_frame(desktop_t *app)
{
    desktop_damage_all(app);
    draw_all(app);
    blit(app);
}

/**
 * @brief Tick the responders at @p now and return 1 when they report a
 *        change whose damage is @p r grown by four pixels, 0 when the
 *        damage is another or comes without a change, -1 when they report
 *        neither.
 */
static int
pill_ticked(desktop_t *app, int64_t now, tiku_rect_t r)
{
    tiku_rect_t damage, want = tiku_inset(r, -4);
    int changed = tiku_trk_responders_tick(&app->responders, now, &damage);

    if (tiku_trk_damage_is_none(damage)) {
        return changed ? 0 : -1;
    }
    if (!changed) {
        return 0;
    }
    return damage.x == want.x && damage.y == want.y && damage.w == want.w &&
           damage.h == want.h;
}

/**
 * @brief The desktop's mode pill, the mode pill of Widgets mode and the
 *        Snap pill are lit while held and from the release that acts until
 *        their time is over.  A mode pill is labelled with the mode its
 *        switch shows, Desktop with the knob left and Widgets with it
 *        right, and shows the switch thrown and the new label before the
 *        mode changes.
 */
static void
widget_pills_light(desktop_t *app, int theme)
{
    tiku_rect_t enter, back, snap, apart;
    tiku_window_t *w_app, *w_one, *w_two;
    tiku_event_t out;
    desktop_loop_t lp;
    tiku_trk_db_dock_t saved_dock = tiku_trk_deskbar_dock(app->deskbar);
    int saved_lens = app->lens.used;
    int64_t until;
    uint64_t partial;

    printf("Lit mode and Snap pills, theme %d\n", theme);
    memset(&lp, 0, sizeof lp);
    desktop_responders_attach(app);
    desktop_set_widget_mode(app, 0);
    desktop_apply_theme_now(app, theme);
    /* A Deskbar along the bottom lifts the desktop's mode pill above it,
     * so the two mode pills are in two places. */
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_BOTTOM);
    app->lens.used = 1;
    w_app = tiku_workspace_open(app->desk, "App",
                                (tiku_rect_t){ 400, 60, 220, 140 },
                                NULL, NULL, NULL);
    w_one = tiku_workspace_open(app->desk, "Clock",
                                (tiku_rect_t){ 320, 120, 180, 120 },
                                NULL, NULL, NULL);
    w_two = tiku_workspace_open(app->desk, "Weather",
                                (tiku_rect_t){ 340, 130, 220, 140 },
                                NULL, NULL, NULL);
    check(w_app != NULL && w_one != NULL && w_two != NULL,
          "a program and two overlapping widgets open");
    if (w_app == NULL || w_one == NULL || w_two == NULL) {
        return;
    }
    w_one->auto_hide_tab = 1;
    w_two->auto_hide_tab = 1;
    /* A pill an earlier test lit and presented goes out here. */
    (void)pill_ticked(app, INT64_MAX, desktop_widget_enter_rect(app));
    until = app->widget_pill_lit_until = 1;

    whole_frame(app);
    enter = desktop_widget_enter_rect(app);
    back = desktop_widget_return_rect(app);
    check(enter.y + enter.h < back.y,
          "the desktop's pill is above the place of the pill of Widgets mode");
    check(pill_body(app, enter, 0) && pill_knob(app, enter, 0) &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "the desktop's pill at rest is plain with its switch off");
    check(pill_label(app, enter, 0, "Desktop") &&
          !pill_label(app, enter, 0, "Widgets"),
          "and is labelled Desktop");

    /* Held: lit, the switch where it was. */
    pill_pointer(app, &lp, enter, 1);
    whole_frame(app);
    check(pill_body(app, enter, 1) && pill_knob(app, enter, 0) &&
          pill_label(app, enter, 1, "Desktop"),
          "the desktop's pill is lit while it is held, its label as before");
    check(app->widget_pill_lit == DESK_PILL_NONE &&
          app->widget_pill_lit_until == until,
          "a held pill starts no time");
    out = (tiku_event_t){ .type = TIKU_EVENT_POINTER_MOVE,
                          .x = enter.x + enter.w + 40, .y = enter.y - 40,
                          .time_us = 3010 };
    desktop_pointer_move(app, &out, &lp);
    whole_frame(app);
    check(pill_body(app, enter, 0), "moving off the pill puts it out");
    out.type = TIKU_EVENT_POINTER_UP;
    out.button = 1;
    desktop_pointer_up(app, &out, &lp);
    check(!app->widget_mode && app->widget_pill_lit == DESK_PILL_NONE,
          "a release off the pill neither enters Widgets mode nor lights it");

    /* A release on it: the frame on the surface is the one drawn before
     * the mode changed, with the desktop's pill lit, its switch thrown, the
     * label Widgets and the program not yet hidden. */
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h },
              TIKU_RGB(0x11, 0x22, 0x33));
    partial = app->partial_frames;
    pill_pointer(app, &lp, enter, 1);
    pill_pointer(app, &lp, enter, 0);
    check(app->widget_mode == 1 && w_app->hidden == 1,
          "a release on the desktop's pill enters Widgets mode");
    check(pill_body(app, enter, 1) && pill_knob(app, enter, 1),
          "the pill was drawn lit with its switch thrown");
    check(pill_label(app, enter, 1, "Widgets") &&
          !pill_label(app, enter, 1, "Desktop"),
          "and labelled Widgets");
    check(app->partial_frames == partial + 1 && app->frame_partial &&
          app->frame_damage.x == enter.x - 4 &&
          app->frame_damage.y == enter.y - 4 &&
          app->frame_damage.w == enter.w + 8 &&
          app->frame_damage.h == enter.h + 8 &&
          px_is(app, enter.x + enter.w + 8, enter.y + enter.h / 2,
                TIKU_RGB(0x11, 0x22, 0x33)),
          "in one frame bounded to the pill");
    check(app->widget_pill_lit == DESK_PILL_MODE && !app->widget_pill_flipped &&
          app->widget_pill_lit_until > tiku_trk_now() &&
          app->widget_pill_lit_until <= tiku_trk_now() + DESK_PILL_LIT_US,
          "that frame was presented and started the pill's time");

    /* The frame of the action: the pill of Widgets mode, lit, its switch
     * on, labelled Widgets; its time starts again there. */
    snap = desktop_widget_snap_rect(app);
    until = app->widget_pill_lit_until;
    app->widget_pill_lit_until = 1;
    whole_frame(app);
    check(pill_body(app, back, 1) && pill_knob(app, back, 1) &&
          pill_body(app, snap, 0),
          "the pill of Widgets mode is lit in the frame that shows the mode");
    check(pill_label(app, back, 1, "Widgets"), "and labelled Widgets");
    check(app->widget_pill_lit_until >= until,
          "a whole frame starts the lit pill's time again");
    until = app->widget_pill_lit_until;
    apart = (tiku_rect_t){ 600, 20, 40, 40 };
    desktop_damage(app, apart);
    draw_all(app);
    blit(app);
    check(app->frame_partial && app->widget_pill_lit_until == until,
          "a bounded frame does not");
    check(pill_ticked(app, until - 1, back) == -1 &&
          app->widget_pill_lit == DESK_PILL_MODE,
          "the pill stays lit until its time");
    check(pill_ticked(app, until, back) == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "at its time the pill of Widgets mode goes out and damages its place");
    check(pill_ticked(app, until + DESK_PILL_LIT_US, back) == -1,
          "and is not put out twice");
    app->widget_pill_lit = DESK_PILL_MODE;
    app->widget_pill_lit_until = 0;
    check(pill_ticked(app, INT64_MAX, back) == -1 &&
          app->widget_pill_lit == DESK_PILL_MODE,
          "a lit pill no frame has shown is not put out");
    app->widget_pill_lit = DESK_PILL_NONE;
    whole_frame(app);
    check(pill_body(app, back, 0) && pill_knob(app, back, 1),
          "the pill of Widgets mode at rest is plain with its switch on");
    check(pill_label(app, back, 0, "Widgets") &&
          !pill_label(app, back, 0, "Desktop"),
          "and is labelled Widgets");

    /* Snap: lit while held, lit after the release that arranges. */
    pill_pointer(app, &lp, snap, 1);
    whole_frame(app);
    check(pill_body(app, snap, 1) && pill_body(app, back, 0),
          "the Snap pill is lit while it is held");
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h },
              TIKU_RGB(0x11, 0x22, 0x33));
    app->widget_pill_lit_until = 1;
    pill_pointer(app, &lp, snap, 0);
    check(w_two->frame.x >= w_one->frame.x + w_one->frame.w ||
          w_one->frame.x >= w_two->frame.x + w_two->frame.w,
          "a release on the Snap pill arranges the widgets");
    check(pill_body(app, snap, 1) && app->frame_partial &&
          app->frame_damage.x == snap.x - 4 &&
          app->frame_damage.w == snap.w + 8 &&
          px_is(app, back.x + 4, back.y + back.h / 2,
                TIKU_RGB(0x11, 0x22, 0x33)),
          "the Snap pill was drawn lit in one frame bounded to it");
    check(app->widget_pill_lit == DESK_PILL_SNAP &&
          app->widget_pill_lit_until > 1,
          "that frame was presented and started the pill's time");
    whole_frame(app);
    check(pill_body(app, snap, 1) && pill_body(app, back, 0) &&
          pill_knob(app, back, 1),
          "the Snap pill is lit in the frame that shows the arrangement");
    until = app->widget_pill_lit_until;
    check(pill_ticked(app, until, snap) == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "at its time the Snap pill goes out and damages its place");
    whole_frame(app);
    check(pill_body(app, snap, 0), "the Snap pill at rest is plain");

    /* Leaving: the switch thrown to off and the label Desktop before the
     * mode changes. */
    pill_pointer(app, &lp, back, 1);
    whole_frame(app);
    check(pill_body(app, back, 1) && pill_knob(app, back, 1) &&
          pill_label(app, back, 1, "Widgets"),
          "the pill of Widgets mode is lit while it is held, its label as before");
    tiku_fill(app->surf, (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h },
              TIKU_RGB(0x11, 0x22, 0x33));
    app->widget_pill_lit_until = 1;
    pill_pointer(app, &lp, back, 0);
    check(app->widget_mode == 0 && w_app->hidden == 0,
          "a release on the pill of Widgets mode leaves the mode");
    check(pill_body(app, back, 1) && pill_knob(app, back, 0) &&
          app->frame_partial && app->frame_damage.x == back.x - 4 &&
          app->frame_damage.w == back.w + 8,
          "that pill was drawn lit with its switch thrown");
    check(pill_label(app, back, 1, "Desktop") &&
          !pill_label(app, back, 1, "Widgets"),
          "and labelled Desktop");
    check(app->widget_pill_lit == DESK_PILL_MODE &&
          app->widget_pill_lit_until > 1,
          "that frame was presented and started the pill's time");
    whole_frame(app);
    check(pill_body(app, enter, 1) && pill_knob(app, enter, 0) &&
          pill_label(app, enter, 1, "Desktop"),
          "the desktop's pill is lit in the frame that shows the desktop");
    until = app->widget_pill_lit_until;
    check(pill_ticked(app, until, enter) == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "at its time the desktop's pill goes out and damages its place");
    whole_frame(app);
    check(pill_body(app, enter, 0) && pill_knob(app, enter, 0) &&
          pill_label(app, enter, 0, "Desktop"),
          "the desktop's pill is plain again");

    /* A mode set without a press lights nothing. */
    desktop_set_widget_mode(app, 1);
    whole_frame(app);
    check(app->widget_pill_lit == DESK_PILL_NONE &&
          app->widget_pill_lit_until == until &&
          pill_body(app, back, 0) && pill_body(app, snap, 0),
          "Widgets mode set without a press lights no pill");
    desktop_set_widget_mode(app, 0);

    tiku_workspace_close(app->desk, w_app);
    tiku_workspace_close(app->desk, w_one);
    tiku_workspace_close(app->desk, w_two);
    tiku_trk_deskbar_set_dock(app->deskbar, saved_dock);
    app->lens.used = saved_lens;
}

/**
 * @brief Widgets mode with no widget open draws a line across the middle
 *        of the screen that names the pill to tap by its label.
 */
static void
widget_mode_hint(desktop_t *app)
{
    static const char text[] = "Widgets mode - tap Widgets to leave";
    tiku_surface_t *s = app->surf, *want;
    tiku_rect_t band = { 0, s->h / 2 - 14, s->w, 28 };
    tiku_window_t *w;
    int same = 1, plain = 1;

    printf("Line shown in Widgets mode with no widget open\n");
    desktop_set_widget_mode(app, 1);
    w = tiku_workspace_open(app->desk, "Clock",
                            (tiku_rect_t){ 40, 40, 120, 80 },
                            NULL, NULL, NULL);
    want = tiku_surface_new(band.w, band.h, TIKU_C_BACKDROP);
    check(w != NULL && want != NULL, "a widget opens away from the line");
    if (w == NULL || want == NULL) {
        desktop_set_widget_mode(app, 0);
        return;
    }
    /* With a widget open the band is drawn without the line: the line is
     * expected on that band. */
    w->auto_hide_tab = 1;
    whole_frame(app);
    tiku_blit(want, 0, -band.y, s);
    tiku_workspace_close(app->desk, w);
    whole_frame(app);
    for (int y = 0; y < band.h; y++) {
        for (int x = 0; x < band.w; x++) {
            if (tiku_peek(s, x, band.y + y) != tiku_peek(want, x, y)) {
                plain = 0;
            }
        }
    }
    tiku_text_centered(want, tiku_font_plain(),
                       (tiku_rect_t){ 0, 0, band.w, band.h }, text,
                       tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL));
    for (int y = 0; y < band.h; y++) {
        for (int x = 0; x < band.w; x++) {
            if (tiku_peek(s, x, band.y + y) != tiku_peek(want, x, y)) {
                same = 0;
            }
        }
    }
    check(!plain, "with no widget open a line is drawn across the middle");
    check(same, "the line names the pill to tap by its label, Widgets");
    tiku_surface_free(want);
    desktop_set_widget_mode(app, 0);
}

/**
 * @brief Whether the theme pill at @p r is drawn with its knob at @p place
 *        (0 left, 1 middle, 2 right) in @p knob: that place's centre in the
 *        colour and the other two not.
 */
static int
theme_knob(desktop_t *app, tiku_rect_t r, int place, tiku_rgb_t knob)
{
    int y = r.y + r.h / 2;

    for (int k = 0; k < 3; k++) {
        if (px_is(app, r.x + 15 + 10 * k, y, knob) != (k == place)) {
            return 0;
        }
    }
    return 1;
}

/** @brief A sum over the pixels of @p colour right of the switch of the
 *         theme pill at @p r, which differs when the name drawn there does. */
static unsigned
theme_label(desktop_t *app, tiku_rect_t r, tiku_rgb_t colour)
{
    unsigned sum = 0;

    for (int y = r.y + 2; y < r.y + r.h - 2; y++) {
        for (int x = r.x + 45; x < r.x + r.w - 4; x++) {
            if (px_is(app, x, y, colour)) {
                sum += (unsigned)((x - r.x) * 131 + (y - r.y) * 7 + 1);
            }
        }
    }
    return sum;
}

/** @brief Whether @p a and @p b are the same rectangle. */
static int
rect_is(tiku_rect_t a, tiku_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

/**
 * @brief The theme pill sits in the lower-right corner clear of the
 *        Deskbar, names the theme with its knob and its label, is lit
 *        while held and after the release that steps the theme, and steps
 *        it in Widgets mode as well.
 */
static void
theme_pill(desktop_t *app)
{
    static const int place[3] = { 0, 1, 2 };
    tiku_rect_t pill, corner, bar, enter, low_pill, back, snap;
    tiku_surface_t *full = app->surf, *low;
    tiku_event_t ev;
    desktop_loop_t lp;
    tiku_trk_db_dock_t saved_dock = tiku_trk_deskbar_dock(app->deskbar);
    tiku_rgb_t accent, seltext, backdrop = TIKU_RGB(0x11, 0x22, 0x33);
    unsigned label[3];
    int saved_lens = app->lens.used;
    int64_t until;
    uint64_t partial;

    printf("Lower-right theme pill\n");
    memset(&lp, 0, sizeof lp);
    desktop_responders_attach(app);
    desktop_set_widget_mode(app, 0);
    desktop_apply_theme_now(app, 0);
    app->lens.used = 1;
    app->widget_pill_lit = DESK_PILL_NONE;
    app->theme_pill_pressed = 0;

    /* Its place: the corner, above a bar along the bottom, left of a bar
     * down the right edge that reaches its rows. */
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    whole_frame(app);
    pill = desktop_theme_pill_rect(app);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    enter = desktop_widget_enter_rect(app);
    corner = (tiku_rect_t){ full->w - pill.w - 12, full->h - 40, pill.w, 28 };
    check(pill.w >= 96 && rect_is(pill, corner) &&
          bar.y + bar.h <= pill.y - 4,
          "the theme pill is twelve pixels in from the lower-right corner");
    check(enter.x + enter.w < pill.x && enter.y == pill.y,
          "level with the desktop's mode pill and apart from it");
    low = tiku_surface_new(full->w, bar.y + bar.h + 20, TIKU_C_BACKDROP);
    app->surf = low;
    tiku_trk_deskbar_draw(app->deskbar, low);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    low_pill = desktop_theme_pill_rect(app);
    check(bar.x > low->w / 2 && bar.y + bar.h > low->h - 44 &&
          low_pill.x + low_pill.w == bar.x - 12 &&
          low_pill.y + low_pill.h == low->h - 12,
          "left of a Deskbar down the right edge that reaches its rows");
    tiku_surface_free(low);
    /* With no room above a bar along the bottom the pill keeps twelve
     * pixels from the screen's top edge. */
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_BOTTOM);
    low = tiku_surface_new(full->w, 84, TIKU_C_BACKDROP);
    app->surf = low;
    tiku_trk_deskbar_draw(app->deskbar, low);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    low_pill = desktop_theme_pill_rect(app);
    check(bar.y > low->h / 2 && bar.y - 10 - low_pill.h < 12 &&
          low_pill.y == 12 && low_pill.x + low_pill.w == low->w - 12,
          "a screen too low keeps it twelve pixels from the top edge");
    app->surf = full;
    tiku_surface_free(low);
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_LEFT_EXPANDED);
    tiku_trk_deskbar_draw(app->deskbar, full);
    check(rect_is(desktop_theme_pill_rect(app), corner),
          "a Deskbar down the left edge leaves it in the corner");
    bar = tiku_trk_deskbar_frame(app->deskbar);
    low = tiku_surface_new(full->w, bar.y + bar.h + 20, TIKU_C_BACKDROP);
    app->surf = low;
    tiku_trk_deskbar_draw(app->deskbar, low);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    low_pill = desktop_theme_pill_rect(app);
    check(bar.x == 0 && bar.y + bar.h > low->h - 44 &&
          low_pill.x + low_pill.w == low->w - 12 &&
          low_pill.y + low_pill.h == low->h - 12,
          "also when that bar reaches the pill's rows");
    app->surf = full;
    tiku_surface_free(low);
    tiku_trk_deskbar_draw(app->deskbar, full);
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_TOP);
    tiku_trk_deskbar_draw(app->deskbar, full);
    check(rect_is(desktop_theme_pill_rect(app), corner),
          "so does one along the top");
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_BOTTOM);
    whole_frame(app);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    pill = desktop_theme_pill_rect(app);
    check(bar.w > bar.h && pill.x == corner.x &&
          pill.y + pill.h == bar.y - 10,
          "a Deskbar along the bottom lifts it ten pixels above the bar");
    tiku_trk_deskbar_set_autohide(app->deskbar, 1);
    check(!tiku_trk_deskbar_shown(app->deskbar) &&
          rect_is(desktop_theme_pill_rect(app), corner),
          "a hidden Deskbar leaves it in the corner");
    tiku_trk_deskbar_set_autohide(app->deskbar, 0);
    check(tiku_trk_deskbar_shown(app->deskbar) &&
          rect_is(desktop_theme_pill_rect(app), pill),
          "the bar shown again lifts it");

    /* At rest: plain, the knob at the theme's place, the theme's name. */
    for (int t = 0; t < 3; t++) {
        desktop_apply_theme_now(app, t);
        whole_frame(app);
        label[t] = theme_label(app, pill, TIKU_C_TEXT);
        check(pill_body(app, pill, 0) &&
              theme_knob(app, pill, place[t], TIKU_C_SELTEXT),
              t == 0 ? "in Light the pill is plain with its knob at the left"
            : t == 1 ? "in Dark the knob is in the middle"
                     : "in Monochrome the knob is at the right");
        /* The track's ground beside the knob: the selection colour in
         * Dark, the panel's in the others. */
        accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT)
                                         : TIKU_C_SELECT;
        check(px_is(app, pill.x + 9 + (t == 0 ? 27 : 6), pill.y + 14,
                    accent) == (t == 1),
              t == 1 ? "in Dark the track is in the selection colour"
                     : "out of Dark the track is not");
    }
    check(label[0] != 0 && label[1] != 0 && label[2] != 0 &&
          label[0] != label[1] && label[1] != label[2] &&
          label[0] != label[2],
          "the label differs with each theme");
    desktop_apply_theme_now(app, 0);

    /* Held: lit, the knob where it was, no theme change. */
    theme_save_calls = 0;
    pill_pointer(app, &lp, pill, 1);
    whole_frame(app);
    check(app->theme_pill_pressed == 1 && pill_body(app, pill, 1) &&
          theme_knob(app, pill, 0, TIKU_C_SELTEXT) &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "the theme pill is lit while it is held");
    ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_MOVE,
                         .x = pill.x - 60, .y = pill.y - 60,
                         .time_us = 3010 };
    desktop_pointer_move(app, &ev, &lp);
    whole_frame(app);
    check(app->theme_pill_pressed == 0 && pill_body(app, pill, 0),
          "moving off the pill puts it out");
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    desktop_pointer_up(app, &ev, &lp);
    check(theme_save_calls == 0 && app->theme_mode == 0 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "a release off the pill leaves the theme as it is");
    pill_pointer(app, &lp, tiku_inset(pill, 0), 1);
    ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_UP, .button = 1,
                         .x = pill.x - 7, .y = pill.y + 14, .time_us = 3020 };
    desktop_pointer_up(app, &ev, &lp);
    check(theme_save_calls == 0 && app->theme_pill_pressed == 0,
          "nor does one seven pixels left of it");
    {
        tiku_rect_t damage;

        allow_theme_change = 1;
        ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_UP, .button = 1,
                             .x = pill.x + 4, .y = pill.y + 4,
                             .time_us = 3025 };
        check(app->theme_pill_responder.release(app, &ev, &damage) == 0 &&
              theme_save_calls == 0 && app->theme_mode == 0 &&
              tiku_trk_damage_is_none(damage),
              "a release on a pill that was not held changes nothing");
        allow_theme_change = 0;
    }

    /* A release on it: the frame on the surface is the one drawn before
     * the theme changed, with the pill lit and its knob at Dark. */
    accent = tiku_theme_achromatic() ? tiku_grey(TIKU_C_SELECT) : TIKU_C_SELECT;
    seltext = TIKU_C_SELTEXT;
    tiku_fill(full, (tiku_rect_t){ 0, 0, full->w, full->h }, backdrop);
    partial = app->partial_frames;
    app->widget_pill_lit_until = 1;
    allow_theme_change = 1;
    pill_pointer(app, &lp, pill, 1);
    ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_UP, .button = 1,
                         .x = pill.x - 6, .y = pill.y + 14, .time_us = 3030 };
    desktop_pointer_up(app, &ev, &lp);
    allow_theme_change = 0;
    check(theme_save_calls == 1 && app->theme_mode == 1 &&
          app->theme_target < 0,
          "a release within six pixels of the pill steps Light to Dark");
    check(px_is(app, pill.x + 4, pill.y + pill.h / 2, accent) &&
          theme_knob(app, pill, 1, seltext),
          "the pill was drawn lit with its knob at Dark before the change");
    check(app->partial_frames == partial + 1 && app->frame_partial &&
          app->frame_damage.x <= pill.x - 4 &&
          app->frame_damage.y <= pill.y - 4 &&
          app->frame_damage.x + app->frame_damage.w >= pill.x + pill.w + 4 &&
          app->frame_damage.y + app->frame_damage.h >= pill.y + pill.h + 4 &&
          px_is(app, 5, 5, backdrop) &&
          px_is(app, 5, pill.y + pill.h / 2, backdrop),
          "in one frame bounded to the pill and the notice");
    check(app->widget_pill_lit == DESK_PILL_THEME &&
          app->widget_pill_lit_until > 1 &&
          app->widget_pill_lit_until <= tiku_trk_now() + DESK_PILL_LIT_US,
          "that frame was presented and started the pill's time");
    whole_frame(app);
    check(pill_body(app, pill, 1) && theme_knob(app, pill, 1, TIKU_C_SELTEXT),
          "the pill is lit in the frame that shows the Dark theme");
    until = app->widget_pill_lit_until;
    check(pill_ticked(app, until - 1, pill) == -1 &&
          app->widget_pill_lit == DESK_PILL_THEME,
          "the pill stays lit until its time");
    check(pill_ticked(app, until, pill) == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "at its time the theme pill goes out and damages its place");
    whole_frame(app);
    check(pill_body(app, pill, 0) && theme_knob(app, pill, 1, TIKU_C_SELTEXT),
          "the theme pill at rest in Dark is plain with its knob in the middle");

    /* Dark to Monochrome to Light: each release moves the knob one place
     * to the right, and from the right back to the left. */
    allow_theme_change = 1;
    pill_pointer(app, &lp, pill, 1);
    pill_pointer(app, &lp, pill, 0);
    check(theme_save_calls == 2 && app->theme_mode == 2,
          "the next release steps Dark to Monochrome");
    whole_frame(app);
    check(theme_knob(app, pill, 2, TIKU_C_SELTEXT),
          "and moves the knob from the middle to the right");
    pill_pointer(app, &lp, pill, 1);
    pill_pointer(app, &lp, pill, 0);
    allow_theme_change = 0;
    check(theme_save_calls == 3 && app->theme_mode == 0,
          "and the next Monochrome to Light");
    whole_frame(app);
    check(theme_knob(app, pill, 0, TIKU_C_SELTEXT),
          "and moves the knob from the right back to the left");
    (void)pill_ticked(app, INT64_MAX, pill);

    /* A theme asked for and not yet applied: the pill shows it, and a
     * release starts no second change. */
    app->theme_target = 1;
    whole_frame(app);
    check(app->theme_mode == 0 && theme_knob(app, pill, 1, TIKU_C_SELTEXT),
          "the pill shows the theme asked for while it is applied");
    pill_pointer(app, &lp, pill, 1);
    pill_pointer(app, &lp, pill, 0);
    check(theme_save_calls == 3 && app->theme_target == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "a release during a theme change starts no other");
    app->theme_target = -1;

    /* Not the pill's: the secondary button, a press while the Deskbar's
     * menu shows, a press while an alert is open. */
    ev = (tiku_event_t){ .type = TIKU_EVENT_POINTER_DOWN, .button = 3,
                         .x = pill.x + pill.w / 2, .y = pill.y + pill.h / 2,
                         .time_us = 3040 };
    {
        tiku_rect_t damage;

        check(app->theme_pill_responder.press(app, &ev, &damage) == 0 &&
              app->theme_pill_pressed == 0 && tiku_trk_damage_is_none(damage),
              "the secondary button does not hold the pill");
    }
    check(app->theme_pill_responder.hit(app, pill.x + 4, pill.y + 4) == 1,
          "the pill takes a press on it");
    tiku_trk_deskbar_open_menu(app->deskbar);
    check(tiku_trk_deskbar_menu_open(app->deskbar) &&
          app->theme_pill_responder.hit(app, pill.x + 4, pill.y + 4) == 0,
          "not while the Deskbar's menu shows");
    tiku_trk_deskbar_close_menu(app->deskbar);
    alert_model(app)->open = 1;
    check(app->theme_pill_responder.hit(app, pill.x + 4, pill.y + 4) == 0,
          "nor while an alert is open");
    allow_theme_change = 1;
    check(desktop_step_theme(app) == 0 && theme_save_calls == 3 &&
          app->theme_mode == 0 && app->theme_target < 0,
          "the theme does not step while an alert is open");
    allow_theme_change = 0;
    alert_model(app)->open = 0;
    {
        tiku_menu_t menu;

        memset(&menu, 0, sizeof menu);
        app->popup = &menu;
        check(app->theme_pill_responder.hit(app, pill.x + 4, pill.y + 4) == 0,
              "nor while a menu shows");
        app->popup = NULL;
    }

    /* Widgets mode: the corner, whatever the Deskbar's dock, and the
     * theme steps there too. */
    desktop_set_widget_mode(app, 1);
    whole_frame(app);
    check(rect_is(desktop_theme_pill_rect(app), corner),
          "in Widgets mode the pill is in the corner");
    back = desktop_widget_return_rect(app);
    snap = desktop_widget_snap_rect(app);
    check(pill_body(app, corner, 0) &&
          theme_knob(app, corner, 0, TIKU_C_SELTEXT) &&
          snap.x + snap.w < corner.x,
          "drawn there, clear of the Desktop and Snap pills");
    tiku_trk_deskbar_open_menu(app->deskbar);
    check(app->theme_pill_responder.hit(app, corner.x + 4, corner.y + 4) == 1,
          "the Deskbar's menu, out of sight in Widgets mode, does not stop it");
    tiku_trk_deskbar_close_menu(app->deskbar);
    allow_theme_change = 1;
    pill_pointer(app, &lp, corner, 1);
    pill_pointer(app, &lp, corner, 0);
    allow_theme_change = 0;
    check(theme_save_calls == 4 && app->theme_mode == 1 &&
          app->widget_mode == 1,
          "a release on it steps the theme and stays in Widgets mode");
    whole_frame(app);
    check(pill_body(app, corner, 1) && pill_body(app, back, 0) &&
          pill_body(app, snap, 0),
          "the theme pill alone is lit");
    until = app->widget_pill_lit_until;
    check(pill_ticked(app, until, corner) == 1 &&
          app->widget_pill_lit == DESK_PILL_NONE,
          "and goes out at its time, damaging the corner");
    desktop_set_widget_mode(app, 0);
    desktop_apply_theme_now(app, 0);
    tiku_trk_deskbar_set_dock(app->deskbar, saved_dock);
    whole_frame(app);
    app->lens.used = saved_lens;
}

typedef struct {
    tiku_workspace_t *ws;
    int down;
    int dragging;
    int sx;
    int sy;
} test_wdrag_t;

/** @brief Minimal body-drag handler matching floating desktop widgets. */
static int
test_widget_drag_event(tiku_window_t *w, const tiku_event_t *ev, void *ctx)
{
    test_wdrag_t *d = ctx;

    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1) {
        d->down = 1;
        d->dragging = 0;
        d->sx = ev->x;
        d->sy = ev->y;
        return 0;
    }
    if (ev->type == TIKU_EVENT_POINTER_MOVE && d->down) {
        if (!d->dragging && (abs(ev->x - d->sx) >= 5 || abs(ev->y - d->sy) >= 5)) {
            tiku_workspace_begin_track(d->ws, w, TIKU_HIT_TAB, d->sx, d->sy);
            d->dragging = 1;
        }
        if (d->dragging) {
            (void)tiku_workspace_track(d->ws, ev->x, ev->y);
        }
        return 0;
    }
    if ((ev->type == TIKU_EVENT_POINTER_UP ||
         ev->type == TIKU_EVENT_DEACTIVATED) && d->down) {
        if (d->dragging && tiku_workspace_moving(d->ws) == w) {
            tiku_workspace_end_track(d->ws);
        }
        d->down = 0;
        d->dragging = 0;
        return 0;
    }
    return 0;
}

/** @brief No-op handler representing a non-widget preferences window. */
static int
test_plain_event(tiku_window_t *w, const tiku_event_t *ev, void *ctx)
{
    (void)w;
    (void)ev;
    (void)ctx;
    return 0;
}

/** @brief Body-dragging a floating widget emits bounded damage like tab drag. */
static void
widget_body_drag_bounded(desktop_t *app)
{
    tiku_window_t *w;
    tiku_window_t *other;
    test_wdrag_t drag = { .ws = app->desk };
    tiku_rect_t dmg, before, want;
    tiku_event_t ev;

    printf("Floating widget body drag uses bounded partial damage\n");
    w = tiku_workspace_open(app->desk, "Widget",
                            (tiku_rect_t){ 120, 100, 220, 180 },
                            NULL, &drag, NULL);
    check(w != NULL, "opened floating widget window");
    if (w == NULL) {
        return;
    }
    w->auto_hide_tab = 1;
    tiku_window_set_opaque(w, 1);
    tiku_window_set_handlers(w, test_widget_drag_event, NULL, NULL);
    tiku_workspace_activate(app->desk, w);
    app->dirty = 0;

    /* Press in widget body while already focused: no full-screen damage. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 200, .y = 180
    };
    check(windows_press(app, &ev, &dmg) == 1, "widget press is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "pressing focused widget body does not force full-screen repaint");

    /* Small sub-slop move: no full-screen damage. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 202, .y = 181
    };
    check(windows_move(app, &ev, &dmg) == 1, "sub-slop move is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "sub-slop move inside widget body does not force full-screen repaint");

    /* Move past slop: transitions to workspace move with bounded union rect. */
    before = w->frame;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 240, .y = 200
    };
    check(windows_move(app, &ev, &dmg) == 1, "drag move is handled");
    want = tiku_rect_union(before, w->frame);
    check(w->frame.x == before.x + 40 && w->frame.y == before.y + 20,
          "widget frame moves by pointer delta");
    check(!tiku_trk_damage_is_all(dmg) &&
          dmg.x == want.x && dmg.y == want.y &&
          dmg.w == want.w && dmg.h == want.h,
          "body-drag move damages only old+new widget frame union");

    /* Second drag step: still bounded. */
    before = w->frame;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 265, .y = 215
    };
    check(windows_move(app, &ev, &dmg) == 1, "second drag move is handled");
    want = tiku_rect_union(before, w->frame);
    check(!tiku_trk_damage_is_all(dmg) &&
          dmg.x == want.x && dmg.y == want.y &&
          dmg.w == want.w && dmg.h == want.h,
          "subsequent body-drag moves remain bounded");

    /* Release after drag: ends tracking without full-screen repaint. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_UP, .button = 1, .x = 265, .y = 215
    };
    check(windows_release(app, &ev, &dmg) == 1, "drag release is handled");
    check(!tiku_workspace_tracking(app->desk) &&
          !tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "releasing body drag ends tracking without full-screen damage");

    /* Non-widget built-in window keeps existing full-damage contract. */
    other = tiku_workspace_open(app->desk, "Prefs",
                                (tiku_rect_t){ 40, 40, 200, 140 },
                                NULL, NULL, NULL);
    check(other != NULL, "opened non-widget window");
    if (other != NULL) {
        tiku_window_set_handlers(other, test_plain_event, NULL, NULL);
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 80, .y = 100
        };
        (void)windows_press(app, &ev, &dmg);
        check(tiku_trk_damage_is_all(dmg),
              "non-widget window press keeps full damage");
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_MOVE, .x = 90, .y = 105
        };
        (void)windows_move(app, &ev, &dmg);
        check(tiku_trk_damage_is_all(dmg),
              "non-widget window move keeps full damage");
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_UP, .button = 1, .x = 90, .y = 105
        };
        (void)windows_release(app, &ev, &dmg);
        check(tiku_trk_damage_is_all(dmg),
              "non-widget window release keeps full damage");
        tiku_workspace_close(app->desk, other);
    }
    tiku_workspace_close(app->desk, w);
}

/** @brief Minimal embedded app fixture to verify opaque content and bounded damage. */
typedef struct {
    const tiku_app_services_t *svc;
    uint32_t                   win_id;
    int                        events;
    int                        paints; /**< paint calls since damage_clear() */
    tiku_rect_t                clip;   /**< the last paint call's clip */
    tiku_event_t               last;
} test_embed_scroll_t;

static test_embed_scroll_t g_embed_scroll;

static void test_embed_scroll_paint(void *app, uint32_t id, tiku_surface_t *s)
{
    test_embed_scroll_t *st = app;

    (void)id;
    st->clip = s->clip;
    st->paints++;
    tiku_fill(s, (tiku_rect_t){ 0, 0, s->w, s->h }, TIKU_C_DOC);
}

static int test_embed_scroll_start(void **state, const tiku_app_services_t *svc)
{
    memset(&g_embed_scroll, 0, sizeof g_embed_scroll);
    g_embed_scroll.svc = svc;
    g_embed_scroll.win_id = svc->open_drawn(svc->ctx, "EmbedScroll", 320, 220,
                                            test_embed_scroll_paint, &g_embed_scroll);
    *state = &g_embed_scroll;
    return g_embed_scroll.win_id ? 0 : -1;
}

static void test_embed_scroll_stop(void *state)
{
    (void)state;
}

static int test_embed_scroll_event(void *state, const tiku_event_t *ev)
{
    test_embed_scroll_t *st = state;

    st->last = *ev;
    st->events++;
    return 0;
}

static const tiku_app_descriptor_t test_embed_scroll_desc = {
    .id    = "test.embed.scroll",
    .name  = "EmbedScroll",
    .start = test_embed_scroll_start,
    .stop  = test_embed_scroll_stop,
    .event = test_embed_scroll_event
};

const tiku_trk_builtin_t *tiku_trk_builtins(int *count)
{
    static const tiku_trk_builtin_t list[] = {
        { .id = "embed-scroll", .name = "EmbedScroll",
          .category = "applications", .descriptor = &test_embed_scroll_desc },
        { .id = "clock", .name = "Clock", .category = "widgets",
          .start = modes_clock_start }
    };
    *count = g_offer_embed_builtin;
    return g_offer_embed_builtin ? list : NULL;
}

/** @brief Whether the desktop is asked for exactly @p rect in one bounded frame. */
static int
damage_is(const desktop_t *app, tiku_rect_t rect)
{
    return app->dirty == 2 && app->damage.x == rect.x &&
           app->damage.y == rect.y && app->damage.w == rect.w &&
           app->damage.h == rect.h && app->damage_next.w == 0;
}

/** @brief Clear the damage asked for and the clip the fixture last painted. */
static void
damage_clear(desktop_t *app)
{
    app->dirty = 0;
    app->damage = app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
    g_embed_scroll.clip = (tiku_rect_t){ 0, 0, 0, 0 };
    g_embed_scroll.paints = 0;
}

/** @brief An alert from another program beeps, and a hosted application's
 *         ring plays the timer sound. */
static void
embed_sounds(desktop_t *app)
{
    const tiku_app_services_t *svc = g_embed_scroll.svc;
    unsigned beeps = tiku_sound_count(TIKU_SOUND_BEEP);
    unsigned rings = tiku_sound_count(TIKU_SOUND_TIMER);

    check(tiku_trk_builtin_shell_notify("") == 0 &&
          tiku_sound_count(TIKU_SOUND_BEEP) == beeps, "an empty alert is silent");
    check(tiku_trk_builtin_shell_notify("Tea is ready") == 1 &&
          alert_model(app)->open && tiku_sound_count(TIKU_SOUND_BEEP) == beeps + 1u,
          "an alert opens with one beep");
    tiku_alert_reset(alert_model(app));
    check(svc->ring != NULL, "the services offer ring()");
    if (svc->ring == NULL) return;
    svc->ring(svc->ctx);
    check(tiku_sound_count(TIKU_SOUND_TIMER) == rings + 1u &&
          tiku_sound_count(TIKU_SOUND_BEEP) == beeps + 1u,
          "ring() plays the timer sound");
}

/** @brief A drawn window's redraw covers its content, and a part only itself. */
static void
embed_redraw_bounded(desktop_t *app, tiku_window_t *w)
{
    const tiku_app_services_t *svc = g_embed_scroll.svc;
    uint32_t id = g_embed_scroll.win_id;
    tiku_rect_t content = tiku_window_content(w);
    tiku_rect_t part = { 40, 30, 52, 44 };

    draw_all(app);
    damage_clear(app);
    svc->redraw(svc->ctx, id);
    check(damage_is(app, content), "redraw() damages the window's content");
    draw_all(app);
    check(g_embed_scroll.paints == 1 && g_embed_scroll.clip.w == content.w &&
          g_embed_scroll.clip.h == content.h,
          "redraw() paints the whole content once");

    check(svc->redraw_part != NULL, "the services offer redraw_part()");
    if (svc->redraw_part == NULL) return;
    damage_clear(app);
    svc->redraw_part(svc->ctx, id, part);
    check(damage_is(app, (tiku_rect_t){ content.x + 40, content.y + 30, 52, 44 }),
          "redraw_part() damages the part");
    draw_all(app);
    check(g_embed_scroll.paints == 1 && g_embed_scroll.clip.x == part.x &&
          g_embed_scroll.clip.y == part.y && g_embed_scroll.clip.w == part.w &&
          g_embed_scroll.clip.h == part.h,
          "redraw_part() paints with the part as the clip");

    damage_clear(app);
    svc->redraw_part(svc->ctx, id,
                     (tiku_rect_t){ -10, content.h - 6, content.w + 90, 40 });
    check(damage_is(app, (tiku_rect_t){ content.x, content.y + content.h - 6,
                                        content.w, 6 }),
          "a part past the content is cut to it");

    damage_clear(app);
    svc->redraw_part(svc->ctx, id, (tiku_rect_t){ content.w, 0, 20, 20 });
    svc->redraw_part(svc->ctx, id, (tiku_rect_t){ 10, 10, 0, 20 });
    svc->redraw_part(svc->ctx, id + 1u, part);
    check(app->dirty == 0, "a part outside, an empty one or another window draws nothing");
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(app->desk);
    g_embed_scroll.paints = 0;
    svc->redraw_part(svc->ctx, id, (tiku_rect_t){ content.w, 0, 20, 20 });
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REUSE);
    tiku_workspace_draw(app->desk);
    check(g_embed_scroll.paints == 0, "and the window's kept content stays valid");

    /* A hidden window draws nothing, and its new content once it shows. */
    w->hidden = 1;
    svc->redraw_part(svc->ctx, id, part);
    svc->redraw(svc->ctx, id);
    check(app->dirty == 0, "a hidden window's redraw asks for no frame");
    w->hidden = 0;
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REUSE);
    tiku_workspace_draw(app->desk);
    check(g_embed_scroll.paints == 1, "the window paints again when it shows");
}

/** @brief A frame sent for a hidden window is kept and draws nothing. */
static void
embed_frame_hidden(desktop_t *app, tiku_window_t *w)
{
    static uint32_t px[8 * 8];
    const tiku_app_services_t *svc = g_embed_scroll.svc;

    (void)svc->frame(svc->ctx, g_embed_scroll.win_id, px, 8, 8);
    for (int hidden = 0; hidden <= 1; hidden++) {
        w->hidden = hidden;
        px[9] ^= 0xffffffu;
        app->dirty = 0;
        check(svc->frame(svc->ctx, g_embed_scroll.win_id, px, 8, 8) == 0 &&
              !app->dirty == hidden,
              hidden ? "an application's frame for a hidden window draws none"
                     : "an application's frame for a shown window is drawn");
    }
    w->hidden = 0;
}

/** @brief Return the shell snapshot's row of window @p w. */
static tiku_trk_builtin_win_t
embed_row(const tiku_window_t *w)
{
    static tiku_trk_builtin_shell_snapshot_t snap;
    tiku_trk_builtin_win_t none;

    memset(&none, 0, sizeof none);
    (void)tiku_trk_builtin_shell_snapshot(&snap);
    for (int i = 0; i < snap.win_count; i++) {
        if (snap.wins[i].id == (uint32_t)w->generation) return snap.wins[i];
    }
    return none;
}

/** @brief A widget that asks for a larger window gets the middle of the room
 *         for widgets, and its place back with its first size. */
static void
embed_widget_expands(desktop_t *app, tiku_window_t *w)
{
    const tiku_app_services_t *svc = g_embed_scroll.svc;
    uint32_t id = g_embed_scroll.win_id, win = (uint32_t)w->generation;
    int across = 2 * TIKU_WINDOW_BORDER;
    int down = tiku_window_tab_h() + 2 * TIKU_WINDOW_BORDER;
    int mode = app->widget_mode;
    tiku_rect_t was = w->frame, moved = { 41, 52, was.w, was.h };
    tiku_rect_t room = { 0, 0, app->surf->w,
                         desktop_theme_pill_rect(app).y - 4 };
    tiku_rect_t want = { was.x, was.y, 340 + across, 240 + down };

    app->widget_mode = 1;
    check(svc->resize(svc->ctx, id, 340, 240) == 0 &&
          rect_is(w->frame, want) &&
          tiku_trk_builtin_shell_widget_home(win, 1, 2) == 0,
          "a window that is no widget keeps its corner in another size");
    w->frame = was;
    w->auto_hide_tab = 1;
    check(svc->resize(svc->ctx, id, room.w - across, room.h - down + 1) < 0 &&
          svc->resize(svc->ctx, id, room.w - across + 1, room.h - down) < 0 &&
          rect_is(w->frame, was) && !w->zoom_valid,
          "a widget is refused more than the room above the theme pill");
    app->dirty = 0;
    check(svc->resize(svc->ctx, id, room.w - across, room.h - down) == 0 &&
          rect_is(w->frame, room) && app->dirty == 1,
          "a widget expands to all of the room and the screen is redrawn");
    check(embed_row(w).zoomed && rect_is(embed_row(w).home, was) &&
          rect_is(embed_row(w).frame, room),
          "the snapshot has the expanded widget's place as well");
    check(tiku_trk_builtin_shell_widget_home(win, moved.x, moved.y) == 1 &&
          rect_is(w->frame, room) && rect_is(embed_row(w).home, moved),
          "its place can change while it is expanded");
    app->dirty = 0;
    check(svc->resize(svc->ctx, id, was.w - across, was.h - down) == 0 &&
          rect_is(w->frame, moved) && app->dirty == 1 &&
          !embed_row(w).zoomed && rect_is(embed_row(w).home, moved),
          "with its first size the widget goes back to its place");
    check(tiku_trk_builtin_shell_widget_home(win, 1, 2) == 0,
          "a widget that is not expanded has no other place");

    app->widget_mode = 0;
    want = tiku_trk_deskbar_work_area(app->deskbar, app->surf->w,
                                      app->surf->h);
    if (want.y + want.h > room.h) want.h = room.h - want.y;
    want = (tiku_rect_t){ want.x + (want.w - was.w - 100) / 2,
                          want.y + (want.h - was.h - 60) / 2,
                          was.w + 100, was.h + 60 };
    check(svc->resize(svc->ctx, id, want.w - across, want.h - down) == 0 &&
          rect_is(w->frame, want),
          "on the Desktop it expands beside the Deskbar");
    (void)svc->resize(svc->ctx, id, was.w - across, was.h - down);
    w->auto_hide_tab = 0;
    w->frame = was;
    app->widget_mode = mode;
}

/** @brief Embedded apps stay opaque with bounded content damage during drags and scrolls. */
/** @brief A pinch goes to the window that its first finger pressed, wherever
 *         the fingers are, and to nobody when that finger pressed none. */
static void
embed_pinch(desktop_t *app, tiku_window_t *w)
{
    tiku_rect_t content = tiku_window_content(w), dmg;
    tiku_event_t down = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
                          .x = content.x + 20, .y = content.y + 20 };
    tiku_event_t up = { .type = TIKU_EVENT_POINTER_UP, .button = 1,
                        .x = content.x + 20, .y = content.y + 20 };
    tiku_event_t pinch = { .type = TIKU_EVENT_PINCH, .button = 1,
                           .time_us = 1234, .x = content.x + 90,
                           .y = content.y - 30, .dx = 210, .dy = 140 };
    int events = g_embed_scroll.events;

    printf("A pinch reaches the application that its first finger pressed\n");
    desktop_pinch(app, &pinch);
    check(g_embed_scroll.events == events, "a pinch without a press is dropped");
    (void)windows_press(app, &down, &dmg);
    events = g_embed_scroll.events;
    desktop_pinch(app, &pinch);
    check(g_embed_scroll.events == events + 1 &&
              g_embed_scroll.last.type == TIKU_EVENT_PINCH,
          "the pressed application gets the pinch");
    check(g_embed_scroll.last.x == 90 && g_embed_scroll.last.y == -30,
          "the pinch is in the window's coordinates");
    check(g_embed_scroll.last.dx == 210 && g_embed_scroll.last.dy == 140 &&
              g_embed_scroll.last.button == 1 &&
              g_embed_scroll.last.time_us == 1234,
          "the distances, the button and the time are unchanged");
    (void)windows_release(app, &up, &dmg);
    events = g_embed_scroll.events;
    desktop_pinch(app, &pinch);
    check(g_embed_scroll.events == events, "a pinch after the release is dropped");
}

static void
embed_scroll_damage_bounded(desktop_t *app)
{
    tiku_window_t *w;
    tiku_rect_t content, dmg;
    tiku_event_t ev;

    printf("Embedded app press/move/release/wheel/key stay on bounded partial damage\n");
    g_offer_embed_builtin = 1;
    desktop_offer_builtins(app);
    check(tiku_trk_builtin_shell_launch("embed-scroll") == 1,
          "launched embedded scroll fixture");
    w = tiku_workspace_focused(app->desk);
    check(w != NULL && strcmp(w->title, "EmbedScroll") == 0,
          "embedded scroll window is focused");
    if (w == NULL) {
        g_offer_embed_builtin = 0;
        desktop_offer_builtins(NULL);
        return;
    }
    content = tiku_window_content(w);
    check(w->opaque == 1, "embedded window is marked opaque");

    embed_redraw_bounded(app, w);
    embed_frame_hidden(app, w);
    embed_widget_expands(app, w);
    embed_pinch(app, w);
    embed_sounds(app);

    /* Press, drag-move, release, wheel, and key on focused embedded window must
     * not force full-screen tiku_trk_damage_all() / TIKU_CACHE_REFRESH. */
    app->dirty = 0;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = content.x + 20, .y = content.y + 20
    };
    check(windows_press(app, &ev, &dmg) == 1, "embedded press is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "focused embedded press does not force full-screen damage");

    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE,
        .x = content.x + 20, .y = content.y + 44
    };
    check(windows_move(app, &ev, &dmg) == 1, "embedded drag move is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "embedded drag move does not force full-screen damage");

    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_UP, .button = 1,
        .x = content.x + 20, .y = content.y + 44
    };
    check(windows_release(app, &ev, &dmg) == 1, "embedded release is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "embedded release does not force full-screen damage");

    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 4,
        .x = content.x + 20, .y = content.y + 20
    };
    check(windows_press(app, &ev, &dmg) == 1, "embedded wheel is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w == 0,
          "embedded wheel does not force full-screen damage");

    app->dirty = 0;
    ev = (tiku_event_t){ .type = TIKU_EVENT_KEY_DOWN, .key = TIKU_KEY_DOWN };
    check(windows_key(app, &ev, &dmg) == 1, "embedded key is handled");
    check(app->dirty == 0 && !tiku_trk_damage_is_all(dmg),
          "embedded key does not force full-screen damage");

    /* Sub-rectangle damage helper clips strictly inside client content. */
    app->dirty = 0;
    app->damage = (tiku_rect_t){ 0, 0, 0, 0 };
    check(tiku_trk_builtin_shell_embed_damage("test.embed.scroll",
              g_embed_scroll.win_id, (tiku_rect_t){ 8, 10, 120, 180 }) == 1,
          "embed sub-rect damage succeeds");
    check(app->dirty == 2 &&
          app->damage.x == content.x + 8 && app->damage.y == content.y + 10 &&
          app->damage.w == 120 && app->damage.h == 180,
          "embed sub-rect damage bounds to exact content slice");

    close_window(app, w);
    g_offer_embed_builtin = 0;
    desktop_offer_builtins(NULL);
}

/** @brief Count widget content draws for cache-retention verification. */
static void
test_widget_count_draw(tiku_window_t *w, tiku_surface_t *s, tiku_rect_t r,
                       void *ctx)
{
    int *draws = ctx;

    (void)w;
    if (draws != NULL) (*draws)++;
    tiku_fill(s, r, TIKU_C_PANEL);
}

/** @brief Minimal event handler so a test floating widget accepts presses. */
static int
test_widget_noop_event(tiku_window_t *w, const tiku_event_t *ev, void *ctx)
{
    (void)w;
    (void)ev;
    (void)ctx;
    return 1;
}

/**
 * @brief Floating widget caches stay warm across full-frame refreshes and
 *        focus toggles, invalidate on theme/font changes, and bound damage
 *        when focusing or unfocusing away from the Deskbar.
 */
static void
widget_cache_and_focus_bounded(desktop_t *app)
{
    tiku_window_t *w;
    tiku_rect_t dmg;
    tiku_event_t ev;
    int draws = 0;

    printf("Floating widget cache retention and bounded focus damage\n");
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    tiku_trk_deskbar_draw(app->deskbar, app->surf);
    w = tiku_workspace_open(app->desk, "CacheWidget",
                            (tiku_rect_t){ 20, 60, 200, 140 },
                            test_widget_count_draw, &draws, NULL);
    check(w != NULL, "opened cached floating widget");
    if (w == NULL) return;
    w->auto_hide_tab = 1;
    tiku_window_set_opaque(w, 1);
    tiku_window_set_handlers(w, test_widget_noop_event, NULL, NULL);
    tiku_workspace_activate(app->desk, w);

    /* Initial full frame populates the cache. */
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(app->desk);
    check(draws == 1, "first full frame draws widget once");

    /* Subsequent full-frame refresh reuses the floating widget's cache. */
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(app->desk);
    check(draws == 1, "TIKU_CACHE_REFRESH reuses floating widget cache");

    /* Deactivating the widget keeps its cache and bounds damage. */
#if TIKU_SHELL_NOTE_TABS
    app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 400, .y = 300
    };
    check(windows_press(app, &ev, &dmg) == 0, "background tap passes through");
    check(!tiku_trk_damage_is_all(dmg) &&
          dmg.x == w->frame.x && dmg.y == w->frame.y &&
          dmg.w > 0 && dmg.y + dmg.h <= tiku_window_content(w).y,
          "unfocusing floating widget bounds damage to its tab");
    check(app->damage_next.w > 0, "unfocusing defers Deskbar repaint");
#else
    tiku_workspace_deactivate(app->desk, w);
#endif

    /* Drawing unfocused reuses cached client pixels without redrawing. */
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REUSE);
    tiku_workspace_draw(app->desk);
    check(draws == 1, "focus deactivation reuses floating widget cache");

    /* Focusing left-side widget splits right-side Deskbar into damage_next. */
    app->dirty = 0;
    app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 80, .y = 120
    };
    check(windows_press(app, &ev, &dmg) == 1, "refocusing widget is handled");
    check(!tiku_trk_damage_is_all(dmg) && dmg.w < app->surf->w / 2,
          "focusing left-side widget does not stretch damage to right Deskbar");
    check(app->damage_next.w > 0,
          "focusing left-side widget schedules Deskbar in damage_next");
    app->prefs_track = NULL;

    /* Theme switch invalidates the cached floating widget automatically. */
    tiku_theme_set(tiku_theme_dark());
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(app->desk);
    check(draws == 2, "theme change invalidates floating widget cache");
    tiku_theme_set(NULL);
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(app->desk);
    check(draws == 3, "restoring theme invalidates floating widget cache");

    /* Explicit cache forget forces a single redraw. */
    tiku_workspace_cache_forget(app->desk, w);
    tiku_workspace_cache_mode(app->desk, TIKU_CACHE_REUSE);
    tiku_workspace_draw(app->desk);
    check(draws == 4, "explicit cache forget redraws floating widget");

    tiku_workspace_close(app->desk, w);
}

/**
 * @brief The desktop's mode pill stays visible on full frames after a
 *        partial frame elsewhere, and floating widget tabs auto-hide after
 *        idle timeout without affecting normal windows.
 */
static void
widget_enter_persistent_and_tab_timeout(desktop_t *app)
{
    tiku_rect_t top_right = { app->surf->w - 120, 0, 120, 120 };
    tiku_rect_t pill = desktop_widget_enter_rect(app);
    tiku_rgb_t sentinel = TIKU_RGB(0x11, 0x22, 0x33);
    tiku_window_t *w, *normal;
    int64_t t0 = 10000000LL;
    int painted = 0;

    printf("Persistent desktop mode pill and floating widget tab auto-hide\n");
    app->widget_mode = 0;
    /* Simulate a partial frame on the far top-right, leaving stale s->damage
     * before a full frame redraws the entire screen. */
    tiku_clip_damage(app->surf, &top_right);
    tiku_clip_damage(app->surf, NULL);
    tiku_fill(app->surf, pill, sentinel);
    desktop_draw_widget_enter(app);
    for (int y = pill.y; y < pill.y + pill.h && !painted; y++) {
        for (int x = pill.x; x < pill.x + pill.w; x++) {
            if (tiku_peek(app->surf, x, y) != sentinel) {
                painted = 1;
                break;
            }
        }
    }
    check(painted, "the desktop's mode pill draws on a full frame after an unrelated partial frame");

    /* Floating widget auto-hides its top tab after DESKTOP_WIDGET_TAB_IDLE_US. */
    w = tiku_workspace_open(app->desk, "TimedWidget",
                            (tiku_rect_t){ 40, 80, 200, 140 },
                            test_widget_count_draw, NULL, NULL);
    check(w != NULL, "opened timed floating widget");
    if (w == NULL) return;
    w->auto_hide_tab = 1;
    tiku_workspace_activate(app->desk, w);

    desktop_widget_tab_tick(app, t0);
    desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US - 100000LL);
    check(tiku_workspace_focused(app->desk) == w,
          "floating widget keeps focus before idle timeout");

    /* Dragging pauses and resets the idle timeout. */
    tiku_workspace_begin_track(app->desk, w, TIKU_HIT_TAB, 60, 88);
    desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US * 2);
    check(tiku_workspace_focused(app->desk) == w,
          "floating widget tab stays visible while dragging");
    tiku_workspace_end_track(app->desk);

    desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US * 3 - 100000LL);
    check(tiku_workspace_focused(app->desk) == w,
          "idle timer resets when drag ends");

    app->dirty = 0;
    app->damage = (tiku_rect_t){ 0, 0, 0, 0 };
    app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
    desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US * 3);
    check(tiku_workspace_focused(app->desk) == NULL,
          "floating widget deactivates after idle timeout to hide its tab");
    check(app->dirty == 2 && app->damage.w > 0 &&
          app->damage.y + app->damage.h <=
              tiku_window_content(w).y + TIKU_WINDOW_SHADOW,
          "widget tab auto-hide repaints the tab and not the widget");
    check(app->damage_next.w > 0,
          "widget tab auto-hide defers Deskbar repaint");

    /* Normal non-widget windows never auto-hide on idle timeout. */
    normal = tiku_workspace_open(app->desk, "NormalApp",
                                 (tiku_rect_t){ 280, 80, 220, 160 },
                                 NULL, NULL, NULL);
    check(normal != NULL, "opened normal non-widget window");
    if (normal != NULL) {
        tiku_workspace_activate(app->desk, normal);
        desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US * 4);
        desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US * 10);
        check(tiku_workspace_focused(app->desk) == normal,
              "normal non-widget window stays focused past widget idle timeout");
        tiku_workspace_close(app->desk, normal);
    }
    tiku_workspace_close(app->desk, w);
}

/** @brief Check that a partial repaint covers a complete window frame. */
static int
covers_frame(tiku_rect_t damage, tiku_rect_t frame)
{
    return !tiku_trk_damage_is_all(damage) &&
           damage.x <= frame.x && damage.y <= frame.y &&
           damage.x + damage.w >= frame.x + frame.w &&
           damage.y + damage.h >= frame.y + frame.h;
}

/** @brief A content that tells its window's part of the screen from others'. */
static void
test_pattern_draw(tiku_window_t *w, tiku_surface_t *s, tiku_rect_t r, void *ctx)
{
    const tiku_rgb_t *color = ctx;

    (void)w;
    tiku_fill(s, r, *color);
    for (int y = r.y; y < r.y + r.h; y += 7) {
        tiku_hline(s, r.x, y, r.w, TIKU_RGB(0x20, 0x60, 0xa0));
    }
}

/**
 * @brief Draw the frames asked for, then a full one.
 * @return the pixels outside the Deskbar that the full frame changes, or -1
 *         when the frames asked for are full ones or none.
 */
static long
bounded_differs(desktop_t *app)
{
    tiku_surface_t *s = app->surf;
    size_t n = (size_t)tiku_surface_stride(s) * s->h, i;
    tiku_rect_t bar = tiku_trk_deskbar_frame(app->deskbar);
    tiku_rgb_t *was = malloc(n * sizeof *was);
    long differ = app->dirty == 2 && was != NULL ? 0 : -1;

    for (int turns = 0; app->dirty == 2 && turns < 4; turns++) {
        draw_all(app);
    }
    if (differ < 0 || app->dirty) {
        free(was);
        return -1;
    }
    memcpy(was, s->px, n * sizeof *was);
    desktop_damage_all(app);
    draw_all(app);
    for (i = 0; i < n; i++) {
        if (was[i] != s->px[i] &&
            !tiku_rect_contains(bar, (int)(i % (size_t)tiku_surface_stride(s)),
                                (int)(i / (size_t)tiku_surface_stride(s)))) {
            differ++;
        }
    }
    free(was);
    return differ;
}

/** @brief Press at @p x, @p y and take the damage as the desktop does. */
static tiku_rect_t
press_at(desktop_t *app, int x, int y)
{
    tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
                        .x = x, .y = y };
    tiku_rect_t dmg;

    app->dirty = 0;
    app->damage = app->damage_next = (tiku_rect_t){ 0, 0, 0, 0 };
    (void)windows_press(app, &ev, &dmg);
    desktop_take_damage(app, dmg);
    app->prefs_track = NULL;
    return dmg;
}

/** @brief Open a window with a plain handler and a content of @p color. */
static tiku_window_t *
open_pattern(desktop_t *app, const char *title, tiku_rect_t frame,
             tiku_rgb_t *color, int widget)
{
    tiku_window_t *w = tiku_workspace_open(app->desk, title, frame,
                                           test_pattern_draw, color, NULL);

    if (w != NULL) {
        tiku_window_set_tab_auto_hide(w, widget);
        tiku_window_set_opaque(w, 1);
        tiku_window_set_handlers(w, test_widget_noop_event, NULL, NULL);
    }
    return w;
}

/**
 * @brief A widget's focus repaints its tab, a widget brought to the front
 *        what it overlaps, and every bounded frame equals a full one.
 */
static void
widget_focus_repaints_tab(desktop_t *app)
{
    static tiku_rgb_t red = TIKU_RGB(0xc0, 0x40, 0x40);
    static tiku_rgb_t green = TIKU_RGB(0x40, 0xa0, 0x40);
    static tiku_rgb_t sand = TIKU_RGB(0xd0, 0xc0, 0x90);
    tiku_window_t *left, *right, *over, *one, *two, *three;
    tiku_rect_t dmg, content;
    int64_t t0 = 50000000LL;

    printf("A widget's focus repaints its tab and not its content\n");
    left = open_pattern(app, "Left", (tiku_rect_t){ 40, 90, 200, 160 }, &red, 1);
    right = open_pattern(app, "Right", (tiku_rect_t){ 300, 90, 200, 160 }, &green, 1);
    check(left != NULL && right != NULL, "opened two widgets side by side");
    if (left == NULL || right == NULL) return;
    tiku_workspace_deactivate(app->desk, right);
    app->widget_mode = 1;   /* no Deskbar to repaint beside the widgets */
    desktop_damage_all(app);
    draw_all(app);

    content = tiku_window_content(right);
    dmg = press_at(app, content.x + 20, content.y + 60);
    check(tiku_workspace_focused(app->desk) == right, "a press focuses a widget");
    check(dmg.w > 0 && dmg.y == right->frame.y && dmg.y + dmg.h <= content.y,
          "the press repaints the widget's tab");
    check(bounded_differs(app) == 0, "the tab's frame equals a full frame");

    dmg = press_at(app, content.x + 20, content.y + 60);
    check(tiku_trk_damage_is_none(dmg) && app->dirty == 0,
          "a press on the focused widget repaints nothing");

    /* Left is below right in the stack and apart from it on the screen. */
    content = tiku_window_content(left);
    dmg = press_at(app, content.x + 20, content.y + 60);
    check(tiku_workspace_focused(app->desk) == left, "a press moves the focus");
    check(dmg.w > 0 && dmg.y + dmg.h <= content.y &&
          app->damage_next.y + app->damage_next.h <=
              content.y + TIKU_WINDOW_SHADOW,
          "raising a widget apart from the others repaints the two tabs");
    check(bounded_differs(app) == 0, "both tabs' frames equal a full frame");

    app->widget_tab_win = NULL;
    desktop_widget_tab_tick(app, t0);
    app->dirty = 0;
    desktop_widget_tab_tick(app, t0 + DESKTOP_WIDGET_TAB_IDLE_US);
    check(tiku_workspace_focused(app->desk) == NULL, "the widget's tab hides");
    check(bounded_differs(app) == 0, "hiding the tab equals a full frame");

    /* A hidden widget above does not count as overlapped. */
    over = open_pattern(app, "Over", (tiku_rect_t){ 150, 130, 220, 160 }, &sand, 1);
    check(over != NULL, "opened a widget over both");
    if (over == NULL) return;
    tiku_workspace_deactivate(app->desk, over);
    over->hidden = 1;
    dmg = press_at(app, content.x + 20, content.y + 60);
    check(dmg.w > 0 && dmg.y + dmg.h <= content.y,
          "raising a widget over a hidden one repaints its tab");
    tiku_workspace_deactivate(app->desk, left);
    tiku_workspace_activate(app->desk, over);
    tiku_workspace_deactivate(app->desk, over);
    over->hidden = 0;
    desktop_damage_all(app);
    draw_all(app);

    /* Raised from under another, a widget shows where they overlap. */
    dmg = press_at(app, content.x + 10, content.y + 60);
    check(tiku_workspace_focused(app->desk) == left &&
          tiku_peek(app->surf, 200, 180) != red, "the overlapped widget is raised");
    check(dmg.x + dmg.w >= left->frame.x + left->frame.w &&
          dmg.y + dmg.h >= left->frame.y + left->frame.h,
          "raising it repaints the overlap");
    check(bounded_differs(app) == 0, "the raised widget's frames equal a full frame");
    check(tiku_peek(app->surf, 200, 180) == red, "the raised widget covers the other");

    /* Left and Over keep their order while Right is raised over Over. */
    content = tiku_window_content(right);
    dmg = press_at(app, content.x + content.w - 20, content.y + 60);
    check(dmg.x >= right->frame.x - TIKU_WINDOW_SHADOW &&
          (app->damage_next.w == 0 ||
           app->damage_next.y + app->damage_next.h <=
               content.y + TIKU_WINDOW_SHADOW),
          "windows that keep their order repaint nothing where they overlap");
    check(bounded_differs(app) == 0, "and the frames equal a full frame");
    tiku_workspace_close(app->desk, over);
    tiku_workspace_close(app->desk, left);
    tiku_workspace_close(app->desk, right);

    /* Program windows keep their tabs; the focus changes tab and shadow. */
    app->widget_mode = 0;
    one = open_pattern(app, "One", (tiku_rect_t){ 40, 130, 200, 160 }, &red, 0);
    two = open_pattern(app, "Two", (tiku_rect_t){ 160, 90, 200, 160 }, &green, 0);
    three = open_pattern(app, "Three", (tiku_rect_t){ 300, 130, 180, 160 }, &sand, 0);
    check(one != NULL && two != NULL && three != NULL, "opened three program windows");
    if (one == NULL || two == NULL || three == NULL) return;
    desktop_damage_all(app);
    draw_all(app);
    for (int turn = 0; turn < 2; turn++) {
        tiku_window_t *raised = turn ? two : one;

        dmg = press_at(app, raised->frame.x + 30,
                       raised->frame.y + tiku_window_tab_h() + 1);
        check(tiku_workspace_focused(app->desk) == raised &&
              covers_frame(dmg, raised->frame),
              "a press on a program window's border repaints the window");
        check(bounded_differs(app) == 0, "its frames equal a full frame");
    }
    tiku_workspace_close(app->desk, three);
    tiku_workspace_close(app->desk, two);
    tiku_workspace_close(app->desk, one);
}

/** @brief Check the guide pixels against a uniform window and background. */
static void
check_widget_guides(desktop_t *app, tiku_window_t *w, int vertical)
{
    tiku_surface_t *s = app->surf;
    tiku_rect_t frame = w->frame;
    tiku_rgb_t background = TIKU_RGB(0x46, 0x56, 0x67);
    int inside = 0, visible = 0;

    tiku_fill(s, (tiku_rect_t){0, 0, s->w, s->h}, background);
    desktop_draw_widget_snap_guides(app);
    for (int y = 0; y < s->h; y++) {
        for (int x = 0; x < s->w; x++) {
            if (s->px[y * tiku_surface_stride(s) + x] == background) continue;
            if (tiku_rect_contains(frame, x, y)) inside++;
            if (vertical ? (y < frame.y || y >= frame.y + frame.h) :
                           (x < frame.x || x >= frame.x + frame.w)) visible++;
        }
    }
    check(!inside, "alignment guides leave the moving window intact");
    check(visible > 0, "alignment marks appear outside the moving window");
}

/** @brief Each step of a corner drag repaints the frame before and after. */
static void
resize_repaints_the_window(desktop_t *app)
{
    tiku_window_t *w;
    tiku_rect_t dmg, before, want;
    tiku_event_t ev;
    int bounded = 1;

    printf("A corner drag repaints the window it resizes\n");
    w = tiku_workspace_open(app->desk, "Sized",
                            (tiku_rect_t){ 120, 90, 240, 180 },
                            NULL, NULL, NULL);
    check(w != NULL, "opened a window to resize");
    if (w == NULL) return;
    tiku_window_set_size_controls(w, 1, 0);
    tiku_workspace_activate(app->desk, w);
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = w->frame.x + w->frame.w - 4, .y = w->frame.y + w->frame.h - 4
    };
    check(windows_press(app, &ev, &dmg) == 1 && app->resize_track == w &&
          tiku_workspace_tracking(app->desk),
          "a press on the corner starts a resize");
    /* Twelve steps larger, then twelve smaller. */
    for (int i = 0; i < 24; i++) {
        int dx = i < 12 ? 3 : -3, dy = i < 12 ? 2 : -2;

        before = w->frame;
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_MOVE, .x = ev.x + dx, .y = ev.y + dy
        };
        (void)windows_move(app, &ev, &dmg);
        want = tiku_rect_union(before, w->frame);
        if (w->frame.w != before.w + dx || w->frame.h != before.h + dy ||
            tiku_trk_damage_is_all(dmg) ||
            dmg.x != want.x || dmg.y != want.y ||
            dmg.w != want.w || dmg.h != want.h)
            bounded = 0;
    }
    check(bounded, "a resize step repaints the frame before and the frame after");
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    check(app->resize_track == NULL && !tiku_workspace_tracking(app->desk),
          "the release ends the resize");
    tiku_workspace_close(app->desk, w);
}

/** @brief Widget tabs and bodies follow the pointer until a nearby drop. */
static void
widget_magnetic_drag_snap(desktop_t *app)
{
    tiku_window_t *anchor, *dragged, *normal;
    test_wdrag_t drag_ctx = { .ws = app->desk };
    tiku_rect_t dmg, before, bar;
    tiku_event_t ev;
    int px, py, tab_h, follows;

    printf("Widget drag follows the pointer and snaps on release\n");
    /* The Deskbar laid out where it is docked: down the right edge, and
     * with no application row wider than tall. */
    tiku_trk_deskbar_set_dock(app->deskbar, TIKU_TRK_DB_RIGHT_EXPANDED);
    desktop_damage_all(app);
    draw_all(app);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    check(bar.w > bar.h && bar.x > app->surf->w / 2 && bar.y == 0,
          "the Deskbar down the right edge is wider than tall");
    anchor = tiku_workspace_open(app->desk, "Anchor",
                                 (tiku_rect_t){ 40, 60, 200, 140 },
                                 NULL, NULL, NULL);
    dragged = tiku_workspace_open(app->desk, "Dragged",
                                  (tiku_rect_t){ 350, 120, 180, 140 },
                                  NULL, &drag_ctx, NULL);
    check(anchor != NULL && dragged != NULL, "opened two floating widgets");
    if (anchor == NULL || dragged == NULL) {
        if (anchor != NULL) tiku_workspace_close(app->desk, anchor);
        if (dragged != NULL) tiku_workspace_close(app->desk, dragged);
        return;
    }
    anchor->auto_hide_tab = 1;
    dragged->auto_hide_tab = 1;
    tiku_window_set_handlers(dragged, test_widget_drag_event, NULL, NULL);
    tiku_workspace_activate(app->desk, dragged);

    tab_h = tiku_window_tab_h();
    px = dragged->frame.x + 50;
    py = dragged->frame.y + tab_h / 2;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = px, .y = py
    };
    check(windows_press(app, &ev, &dmg) == 1, "widget tab press starts tracking");
    check(tiku_workspace_moving(app->desk) == dragged,
          "workspace is moving dragged widget");

    /* Cross both edges of the 11-pixel snap range one pixel at a time. */
    follows = 1;
    for (int x = 239; x <= 265; x++) {
        before = dragged->frame;
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_MOVE, .x = px + x - 350, .y = py - 54
        };
        (void)windows_move(app, &ev, &dmg);
        if (dragged->frame.x != x || dragged->frame.y != 66 ||
            !covers_frame(dmg, before) || !covers_frame(dmg, dragged->frame))
            follows = 0;
    }
    check(follows, "tab drag crosses the gutter without sticking or jumping");
    ev.x = px - 102;
    (void)windows_move(app, &ev, &dmg);
    before = dragged->frame;
    check(before.x == 248 && before.y == 66, "tab keeps the pointer offset");
    check_widget_guides(app, dragged, 0);
    tiku_rect_t mark = app->wsnap.marks[2];
    normal = tiku_workspace_open(app->desk, "Program",
                                 (tiku_rect_t){mark.x - 100, mark.y - 40, 180, 100},
                                 NULL, NULL, NULL);
    if (normal) {
        tiku_rgb_t paper = TIKU_RGB(0x80, 0x50, 0x30);
        tiku_fill(app->surf, normal->frame, paper);
        desktop_draw_widget_snap_guides(app);
        check(mark.w && app->surf->px[mark.y * tiku_surface_stride(app->surf) +
                                       mark.x] == paper,
              "alignment marks stay behind the program");
        tiku_workspace_close(app->desk, normal);
    }
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    check(dragged->frame.x == 252 && dragged->frame.y == 60,
          "tab release applies the gutter and top edge");
    check(covers_frame(dmg, before) && covers_frame(dmg, dragged->frame),
          "release repaints both positions with bounded damage");
    check(app->wsnap.win == NULL, "tab release clears the preview");

    /* The selected centre line crosses the card at x=140. */
    px = dragged->frame.x + 80;
    py = dragged->frame.y + 80;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = px, .y = py
    };
    check(windows_press(app, &ev, &dmg) == 1, "widget body press handled");
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 52 + 80, .y = 260 + 80
    };
    check(windows_move(app, &ev, &dmg) == 1, "body drag handled");
    check(dragged->frame.x == 52 && dragged->frame.y == 260,
          "body follows the pointer near a centre alignment");
    check_widget_guides(app, dragged, 1);
    before = dragged->frame;
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    check(windows_release(app, &ev, &dmg) == 1, "body release handled");
    check(dragged->frame.x == 50 && dragged->frame.y == 260,
          "release aligns the horizontal centre and preserves the free axis");
    check(app->wsnap.win == NULL && covers_frame(dmg, before) &&
          covers_frame(dmg, dragged->frame),
          "body release repaints both frames");

    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 130, .y = 340
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){.type = TIKU_EVENT_POINTER_MOVE, .x = 96, .y = 97};
    (void)windows_move(app, &ev, &dmg);
    check(dragged->frame.x == 16 && dragged->frame.y == 17,
          "movement near a screen edge keeps the finger offset");
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    check(dragged->frame.x == 12 && dragged->frame.y == 12,
          "release snaps to the work area margins");

    /* The last sample leaves the preview range before another move. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 92, .y = 92
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){.type = TIKU_EVENT_POINTER_MOVE, .x = 102, .y = 150};
    (void)windows_move(app, &ev, &dmg);
    check(dragged->frame.x == 22 && dragged->frame.y == 70,
          "a second drag starts from the previous drop");
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_UP, .button = 1, .x = 104, .y = 152
    };
    (void)windows_release(app, &ev, &dmg);
    check(dragged->frame.x == 24 && dragged->frame.y == 72,
          "release twelve pixels from alignment leaves both axes free");

    /* With alignment off, the final pointer sample still moves the card. */
    snap_on_release = 0;
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 104, .y = 152
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){.type = TIKU_EVENT_POINTER_MOVE, .x = 96, .y = 97};
    (void)windows_move(app, &ev, &dmg);
    check(!app->wsnap.marks[0].w && !app->wsnap.marks[2].w,
          "free placement hides both alignment previews");
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_UP, .button = 1, .x = 98, .y = 99
    };
    (void)windows_release(app, &ev, &dmg);
    check(dragged->frame.x == 18 && dragged->frame.y == 19,
          "free placement follows the last sample inside the snap range");
    snap_on_release = 1;

    /* Programmatic moves bypass magnetic snapping so session restore/Snap stay exact. */
    check(desktop_window_resource_perform(app, dragged, TIKU_TRK_WINDOW_MOVE,
                                          248, 66) == TIKU_RESOURCE_OK,
          "programmatic window move succeeds");
    check(dragged->frame.x == 248 && dragged->frame.y == 66,
          "programmatic move lands at exact coordinates without magnetic snap");

    /* Beside the Deskbar the work area ends a margin left of the bar. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = 328, .y = 146
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE,
        .x = bar.x - 12 - 180 + 4 + 80, .y = 300 + 80
    };
    (void)windows_move(app, &ev, &dmg);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    bar = tiku_trk_deskbar_frame(app->deskbar);
    check(bar.w > bar.h && dragged->frame.x == bar.x - 12 - 180 &&
          dragged->frame.y == 300,
          "a release beside the Deskbar snaps a margin left of the bar");

    /* Over the theme pill's columns a widget's bottom has a place above
     * the pills' band, as it has over the desktop's mode pill. */
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = dragged->frame.x + 80, .y = dragged->frame.y + 80
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 800 + 80, .y = 495 + 80
    };
    (void)windows_move(app, &ev, &dmg);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    check(desktop_theme_pill_rect(app).x == app->surf->w - 12 -
                                             desktop_theme_pill_rect(app).w &&
          800 + 180 > desktop_theme_pill_rect(app).x - 12 &&
          dragged->frame.x == 800 &&
          dragged->frame.y == app->surf->h - 48 - 140,
          "a release over the theme pill's columns snaps above the pills");
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
        .x = dragged->frame.x + 80, .y = dragged->frame.y + 80
    };
    (void)windows_press(app, &ev, &dmg);
    ev = (tiku_event_t){
        .type = TIKU_EVENT_POINTER_MOVE, .x = 500 + 80, .y = 495 + 80
    };
    (void)windows_move(app, &ev, &dmg);
    ev.type = TIKU_EVENT_POINTER_UP;
    ev.button = 1;
    (void)windows_release(app, &ev, &dmg);
    check(dragged->frame.x == 500 && dragged->frame.y == 495,
          "between the pills it stays where it is let go");
    /* The columns begin twelve pixels left of the pill. */
    for (int step = 0; step < 2; step++) {
        int nx = desktop_theme_pill_rect(app).x - 12 - 180 + step;

        (void)desktop_window_resource_perform(app, dragged,
                                              TIKU_TRK_WINDOW_MOVE, 500, 300);
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
            .x = dragged->frame.x + 80, .y = dragged->frame.y + 80
        };
        (void)windows_press(app, &ev, &dmg);
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_MOVE, .x = nx + 80, .y = 495 + 80
        };
        (void)windows_move(app, &ev, &dmg);
        ev.type = TIKU_EVENT_POINTER_UP;
        ev.button = 1;
        (void)windows_release(app, &ev, &dmg);
        check(dragged->frame.x == nx &&
              dragged->frame.y == (step ? app->surf->h - 48 - 140 : 495),
              step ? "one pixel further right it snaps above the pills"
                   : "a widget ending twelve pixels left of the pill stays");
    }

    /* Regular non-widget windows do not magnetically snap during tab drag. */
    normal = tiku_workspace_open(app->desk, "Regular",
                                 (tiku_rect_t){ 350, 120, 180, 140 },
                                 NULL, NULL, NULL);
    check(normal != NULL, "opened regular non-widget window");
    if (normal != NULL) {
        px = normal->frame.x + 50;
        py = normal->frame.y + tab_h / 2;
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_DOWN, .button = 1, .x = px, .y = py
        };
        (void)windows_press(app, &ev, &dmg);
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_MOVE, .x = px - 102, .y = py - 54
        };
        (void)windows_move(app, &ev, &dmg);
        check(normal->frame.x == 248 && normal->frame.y == 66,
              "non-widget window moves freely without magnetic widget snap");
        check(app->wsnap.win == NULL,
              "non-widget drag does not activate widget snap guides");
        ev = (tiku_event_t){
            .type = TIKU_EVENT_POINTER_UP, .button = 1,
            .x = px - 102, .y = py - 54
        };
        (void)windows_release(app, &ev, &dmg);
        tiku_workspace_close(app->desk, normal);
    }

    tiku_workspace_close(app->desk, dragged);
    tiku_workspace_close(app->desk, anchor);
}

int
main(void)
{
    char home[] = "/tmp/tiku-closes-XXXXXX";
    char a[64], b[64], c[64], cmd[96];
    desktop_t *app = calloc(1, sizeof *app);
    desktop_loop_t lp;
    folder_t *fa, *fb, *fc;
    int team, i;

    if (app == NULL || mkdtemp(home) == NULL) {
        return 2;
    }
    (void)setenv("HOME", home, 1);
    snprintf(a, sizeof a, "%s/a", home);
    snprintf(b, sizeof b, "%s/b", home);
    snprintf(c, sizeof c, "%s/c", home);
    (void)mkdir(a, 0755);
    (void)mkdir(b, 0755);
    (void)mkdir(c, 0755);

    app->surf = tiku_surface_new(DESK_W, DESK_H, TIKU_C_BACKDROP);
    app->desk = tiku_workspace_new(app->surf);
    app->backend = tiku_mount_open();
    (void)tiku_mount_add(app->backend, "/", tiku_backend_posix_open(), 1);
    app->store = tiku_store_memory_open();
    app->fs = tiku_fs_new(app->backend);
    app->deskbar = tiku_trk_deskbar_new(NULL);
    app->row_h = 18;
    tiku_trk_prefs_init(prefs_model(app));
    app->folder_render = (tiku_trk_folder_render_t){
        .workspace = app->desk, .menus = &app->menus,
        .prefs = prefs_model(app), .backend = app->backend,
        .store = app->store, .row_h = app->row_h, .screen_w = DESK_W,
        .screen_h = DESK_H, .edit = &app->folder_edit, .press = &app->press
    };
    tiku_trk_folder_lifecycle_init(&app->folder_lifecycle, app->folders,
        TIKU_WINDOW_MAX, &app->folder_count, &app->cascade_x,
        &app->cascade_y, app->desk, app->backend, app->store,
        prefs_model(app), &app->folder_render, app->status,
        sizeof app->status, &app->dirty, DESK_W, DESK_H);
    (void)tiku_trk_desktop_view_init(&app->desktop_view, app->backend,
        app->fs, prefs_model(app), app->deskbar, &app->folder_render,
        DESK_W, DESK_H);
    team = tiku_trk_deskbar_add_team(app->deskbar, TIKU_SHELL_TRACKER_NAME);
    if (app->desk == NULL || app->deskbar == NULL || team < 0) {
        printf("  [FAIL] a desk and a Deskbar\n");
        return 1;
    }

    printf("Cmd-click on a close box closes every folder window (D-054)\n");
    surfaces_attached(app);
    leaf_dismissal(app);
    native_zoom(app);
    last_folder_close(app, a, 0);
    last_folder_close(app, a, 1);
    fa = open_folder(app, a);
    fb = open_folder(app, b);
    check(fa != NULL && fb != NULL, "two folder windows open");
    if (fa == NULL || fb == NULL) {
        return 1;
    }
    fa->win->frame.x = 123;
    tab_box_act(app, fb->win, TIKU_HIT_CLOSE, TIKU_MOD_CMD);
    check(slots_empty(app), "each folder slot lets go of its window");
    check(frame_saved_at(app, a, 123), "the moved window's frame is saved");
    check(stranger_unclaimed(app),
          "a window reusing the object is no folder's");

    printf("The Deskbar's Close all on the desktop's row (D-054)\n");
    fa = open_folder(app, a);
    fb = open_folder(app, b);
    check(fa != NULL && fb != NULL, "two folder windows open again");
    if (fa == NULL || fb == NULL) {
        return 1;
    }
    fa->win->frame.x = 77;
    team_close(app, team);
    check(slots_empty(app), "each folder slot lets go of its window");
    check(frame_saved_at(app, a, 77), "the moved window's frame is saved");
    check(stranger_unclaimed(app),
          "a window reusing the object is no folder's");

    printf("A folder removed while its window is open (D-054)\n");
    fc = open_folder(app, c);
    check(fc != NULL, "a folder window opens");
    if (fc == NULL) {
        return 1;
    }
    fc->win->frame.x = 55;
    (void)rmdir(c);
    memset(&lp, 0, sizeof lp);
    lp.last_requery = tiku_trk_now();
    desktop_notice_pump(app, &lp);
    check(fc->gone, "the poll finds the folder gone");
    check(slots_empty(app), "its slot lets go of its window");
    check(!frame_saved_at(app, c, 55), "and its frame is not saved");
    check(stranger_unclaimed(app),
          "a window reusing the object is no folder's");

    embedded_decisions(app);
    desktop_context_menu(app, a);
    deskbar_autohide_tap(app);
    widget_mode_cycle(app);
    widget_screens_cycle(app);
    widget_modes_apart(app);
    tray_panel(app);
    for (i = 0; i <= 2; i++) {
        widget_pills_light(app, i);
    }
    widget_mode_hint(app);
    desktop_apply_theme_now(app, 0);
    theme_pill(app);
    widget_body_drag_bounded(app);
    embed_scroll_damage_bounded(app);
    widget_cache_and_focus_bounded(app);
    widget_enter_persistent_and_tab_timeout(app);
    widget_focus_repaints_tab(app);
    resize_repaints_the_window(app);
    widget_magnetic_drag_snap(app);
    for (i = 0; i < app->folder_count; i++) {
        tiku_trk_poseview_free(app->folders[i].view);
    }
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", home);
    if (system(cmd) != 0) {
        printf("  (could not remove %s)\n", home);
    }
    printf("%s\n", fails ? "FAILURES" : "all passed");
    return fails ? 1 : 0;
}
