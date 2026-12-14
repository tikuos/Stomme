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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails;

/** @brief One result line; a failure counts. */
static void
check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        fails++;
    }
}

/** @brief Main's file is not linked; nothing here has folders to sync. */
void sync_folder_preferences(desktop_t *app) { (void)app; }

/** @brief The menu and window closes in this fixture leave the theme alone. */
void desktop_save_theme(desktop_t *app) { (void)app; check(0, "unexpected theme change"); }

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
