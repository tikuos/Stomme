/*
 * Desktop shell and file manager.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_desktop_windows.c - the workspace as a responder: every window's
 * frame (its tab, its close and zoom boxes, its resize corner), the windows
 * that answer their own content (preferences, panels, embedded and remote
 * applications, the Find window), their keys, and the wheel.
 *
 * A folder window's content belongs to the folders responder, and an Info
 * window's parts to the Info responder.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_shell_product.h"
#include "tiku_trk_desktop_private.h"
#include <limits.h>
#include <stdlib.h>

#define DESKTOP_WIDGET_SNAP_PX          11
#define DESKTOP_WIDGET_SNAP_GAP         12
#define DESKTOP_WIDGET_SNAP_MARGIN      12
#define DESKTOP_WIDGET_SNAP_SLACK       24
#define DESKTOP_WIDGET_SNAP_BRIDGE      14
#define DESKTOP_WIDGET_SNAP_PILL_BOTTOM 48

enum {
    DESKTOP_WSNAP_NONE   = 0,
    DESKTOP_WSNAP_GAP    = 1,
    DESKTOP_WSNAP_EDGE   = 2,
    DESKTOP_WSNAP_CENTER = 3
};

typedef struct {
    int            found;
    int            pos;
    int            dist;
    int            prio;
    int            kind;
    int            line;
    tiku_window_t *target;
} wsnap_best_t;

/** @brief Visible card top y for @p w (below the title tab when present). */
static int
wsnap_body_top(const tiku_window_t *w, int tab_h)
{
    return w->plain ? w->frame.y : (w->frame.y + tab_h - 1);
}

/** @brief Clamp an unsnapped drag origin to the workspace drag limits. */
static void
wsnap_clamp_origin(const desktop_t *app, const tiku_window_t *w,
                   int *rx, int *ry)
{
    int sw = app->surf->w;
    int sh = app->surf->h;
    int tab_h = tiku_window_tab_h();

    if (*ry < 0) { *ry = 0; }
    if (*rx + 40 > sw) { *rx = sw - 40; }
    if (*rx + w->frame.w < 40) { *rx = 40 - w->frame.w; }
    if (*ry + tab_h > sh) { *ry = sh - tab_h; }
}

/** @brief Evaluate one snap candidate along X (@p is_y == 0) or Y (@p is_y != 0). */
static void
wsnap_consider(wsnap_best_t *best, int raw, int cand, int size, int limit,
               int is_y, int tab_h, int prio, int kind, int line,
               tiku_window_t *target)
{
    int dist = abs(cand - raw);

    if (dist > DESKTOP_WIDGET_SNAP_PX) {
        return;
    }
    if (size <= limit) {
        if (cand < 0 || cand + size > limit) {
            return;
        }
    } else if (is_y) {
        if (cand < 0 || cand + tab_h > limit) {
            return;
        }
    } else {
        if (cand + 40 > limit || cand + size < 40) {
            return;
        }
    }
    if (!best->found || dist < best->dist ||
        (dist == best->dist && prio < best->prio)) {
        best->found = 1;
        best->pos = cand;
        best->dist = dist;
        best->prio = prio;
        best->kind = kind;
        best->line = line;
        best->target = target;
    }
}

/** @brief Compute the desktop work-area margins and lower-left pill right edge. */
static void
wsnap_work_area(desktop_t *app, int *x0, int *y0, int *x1, int *y1,
                int *pill_right)
{
    int sw = app->surf->w;
    int sh = app->surf->h;

    *x0 = DESKTOP_WIDGET_SNAP_MARGIN;
    *y0 = DESKTOP_WIDGET_SNAP_MARGIN;
    *x1 = sw - DESKTOP_WIDGET_SNAP_MARGIN;
    *y1 = sh - DESKTOP_WIDGET_SNAP_MARGIN;
    if (!app->widget_mode) {
        tiku_rect_t pr = desktop_widget_enter_rect(app);

        *pill_right = pr.x + pr.w;
        if (app->gbar_on == 1) {
            tiku_rect_t gb = global_bar_rect(app);

            if (gb.y + gb.h + DESKTOP_WIDGET_SNAP_MARGIN > *y0) {
                *y0 = gb.y + gb.h + DESKTOP_WIDGET_SNAP_MARGIN;
            }
        }
        if (app->deskbar != NULL && tiku_trk_deskbar_shown(app->deskbar)) {
            tiku_rect_t bf = tiku_trk_deskbar_frame(app->deskbar);

            if (bf.w > 0 && bf.h > 0) {
                if (bf.h > bf.w && bf.x > sw / 2) {
                    if (bf.x - DESKTOP_WIDGET_SNAP_MARGIN < *x1) {
                        *x1 = bf.x - DESKTOP_WIDGET_SNAP_MARGIN;
                    }
                } else if (bf.h > bf.w && bf.x <= sw / 2) {
                    if (bf.x + bf.w + DESKTOP_WIDGET_SNAP_MARGIN > *x0) {
                        *x0 = bf.x + bf.w + DESKTOP_WIDGET_SNAP_MARGIN;
                    }
                } else if (bf.w >= bf.h && bf.y < sh / 2) {
                    if (bf.y + bf.h + DESKTOP_WIDGET_SNAP_MARGIN > *y0) {
                        *y0 = bf.y + bf.h + DESKTOP_WIDGET_SNAP_MARGIN;
                    }
                } else if (bf.w >= bf.h && bf.y >= sh / 2) {
                    if (bf.y - DESKTOP_WIDGET_SNAP_MARGIN < *y1) {
                        *y1 = bf.y - DESKTOP_WIDGET_SNAP_MARGIN;
                    }
                }
            }
        }
    } else {
        tiku_rect_t sp = desktop_widget_snap_rect(app);

        *pill_right = sp.x + sp.w;
    }
    if (*x1 < *x0 + 64) {
        *x0 = DESKTOP_WIDGET_SNAP_MARGIN;
        *x1 = sw - DESKTOP_WIDGET_SNAP_MARGIN;
    }
    if (*y1 < *y0 + 64) {
        *y0 = DESKTOP_WIDGET_SNAP_MARGIN;
        *y1 = sh - DESKTOP_WIDGET_SNAP_MARGIN;
    }
}

void
desktop_widget_snap_clear(desktop_t *app)
{
    if (app != NULL) {
        memset(&app->wsnap, 0, sizeof app->wsnap);
    }
}

/** @brief Anchor magnetic drag snapping when starting a widget move at (@p px, @p py). */
static void
desktop_widget_snap_begin(desktop_t *app, tiku_window_t *w, int px, int py)
{
    if (app == NULL || w == NULL || !w->auto_hide_tab) {
        return;
    }
    memset(&app->wsnap, 0, sizeof app->wsnap);
    app->wsnap.win = w;
    app->wsnap.raw_x = w->frame.x;
    app->wsnap.raw_y = w->frame.y;
    app->wsnap.last_px = px;
    app->wsnap.last_py = py;
}

/** @brief End magnetic widget snapping and return any guide bounds to erase. */
static tiku_rect_t
desktop_widget_snap_end(desktop_t *app)
{
    tiku_rect_t gone = tiku_trk_damage_none();

    if (app == NULL) {
        return gone;
    }
    if (app->wsnap.guide_bounds.w > 0 && app->wsnap.guide_bounds.h > 0) {
        gone = app->wsnap.guide_bounds;
    }
    memset(&app->wsnap, 0, sizeof app->wsnap);
    return gone;
}

/**
 * @brief Apply magnetic neighbor and work-area snapping to widget @p w during
 *        a drag to (@p px, @p py), updating active alignment guides and
 *        returning the exact damage rectangle covering frame and guide changes.
 */
static tiku_rect_t
desktop_widget_snap_move(desktop_t *app, tiku_window_t *w, int px, int py,
                         tiku_rect_t before)
{
    wsnap_best_t bx, by;
    int x0, y0, x1, y1, pill_right;
    int sw, sh, fw, fh, tab_h, nx, ny, i, n;
    int prev_vk, prev_hk, prev_vx, prev_vy0, prev_vy1, prev_hy, prev_hx0, prev_hx1;
    tiku_rect_t prev_bounds, dmg;
    int moved, guides_changed;

    if (app == NULL || app->surf == NULL || app->desk == NULL ||
        w == NULL || !w->auto_hide_tab) {
        return (w != NULL && memcmp(&before, &w->frame, sizeof before) != 0)
                   ? tiku_rect_union(before, w->frame)
                   : tiku_trk_damage_none();
    }
    prev_vk = app->wsnap.v_kind;
    prev_hk = app->wsnap.h_kind;
    prev_vx = app->wsnap.vx;
    prev_vy0 = app->wsnap.vy0;
    prev_vy1 = app->wsnap.vy1;
    prev_hy = app->wsnap.hy;
    prev_hx0 = app->wsnap.hx0;
    prev_hx1 = app->wsnap.hx1;
    prev_bounds = app->wsnap.guide_bounds;

    if (app->wsnap.win != w) {
        memset(&app->wsnap, 0, sizeof app->wsnap);
        app->wsnap.win = w;
        app->wsnap.raw_x = w->frame.x;
        app->wsnap.raw_y = w->frame.y;
        app->wsnap.last_px = px;
        app->wsnap.last_py = py;
    } else {
        app->wsnap.raw_x += px - app->wsnap.last_px;
        app->wsnap.raw_y += py - app->wsnap.last_py;
        app->wsnap.last_px = px;
        app->wsnap.last_py = py;
        wsnap_clamp_origin(app, w, &app->wsnap.raw_x, &app->wsnap.raw_y);
    }

    sw = app->surf->w;
    sh = app->surf->h;
    fw = w->frame.w;
    fh = w->frame.h;
    tab_h = tiku_window_tab_h();
    wsnap_work_area(app, &x0, &y0, &x1, &y1, &pill_right);

    memset(&bx, 0, sizeof bx);
    memset(&by, 0, sizeof by);

    wsnap_consider(&bx, app->wsnap.raw_x, x0, fw, sw, 0, tab_h, 2,
                   DESKTOP_WSNAP_EDGE, x0, NULL);
    wsnap_consider(&bx, app->wsnap.raw_x, x1 - fw, fw, sw, 0, tab_h, 2,
                   DESKTOP_WSNAP_EDGE, x1 - 1, NULL);

    n = tiku_workspace_count(app->desk);
    for (i = 0; i < n; i++) {
        tiku_window_t *o = tiku_workspace_at(app->desk, i);
        tiku_rect_t of;

        if (o == NULL || o == w || !o->open || o->minimized || o->hidden ||
            !o->auto_hide_tab) {
            continue;
        }
        of = o->frame;
        if (app->wsnap.raw_y < of.y + of.h + DESKTOP_WIDGET_SNAP_SLACK &&
            app->wsnap.raw_y + fh > of.y - DESKTOP_WIDGET_SNAP_SLACK) {
            wsnap_consider(&bx, app->wsnap.raw_x,
                           of.x + of.w + DESKTOP_WIDGET_SNAP_GAP,
                           fw, sw, 0, tab_h, 0, DESKTOP_WSNAP_GAP,
                           of.x + of.w + DESKTOP_WIDGET_SNAP_GAP / 2, o);
            wsnap_consider(&bx, app->wsnap.raw_x,
                           of.x - DESKTOP_WIDGET_SNAP_GAP - fw,
                           fw, sw, 0, tab_h, 0, DESKTOP_WSNAP_GAP,
                           of.x - DESKTOP_WIDGET_SNAP_GAP / 2, o);
        }
        wsnap_consider(&bx, app->wsnap.raw_x, of.x,
                       fw, sw, 0, tab_h, 1, DESKTOP_WSNAP_EDGE, of.x, o);
        wsnap_consider(&bx, app->wsnap.raw_x, of.x + of.w - fw,
                       fw, sw, 0, tab_h, 1, DESKTOP_WSNAP_EDGE,
                       of.x + of.w - 1, o);
        wsnap_consider(&bx, app->wsnap.raw_x, of.x + (of.w - fw) / 2,
                       fw, sw, 0, tab_h, 3, DESKTOP_WSNAP_CENTER,
                       of.x + of.w / 2, o);
    }
    nx = bx.found ? bx.pos : app->wsnap.raw_x;

    wsnap_consider(&by, app->wsnap.raw_y, y0, fh, sh, 1, tab_h, 2,
                   DESKTOP_WSNAP_EDGE, w->plain ? y0 : (y0 + tab_h - 1), NULL);
    wsnap_consider(&by, app->wsnap.raw_y, y1 - fh, fh, sh, 1, tab_h, 2,
                   DESKTOP_WSNAP_EDGE, y1 - 1, NULL);
    if (nx < pill_right + DESKTOP_WIDGET_SNAP_GAP) {
        int pill_y1 = sh - DESKTOP_WIDGET_SNAP_PILL_BOTTOM;

        if (pill_y1 < y1 && pill_y1 >= y0 + fh) {
            wsnap_consider(&by, app->wsnap.raw_y, pill_y1 - fh, fh, sh, 1,
                           tab_h, 2, DESKTOP_WSNAP_EDGE, pill_y1 - 1, NULL);
        }
    }
    for (i = 0; i < n; i++) {
        tiku_window_t *o = tiku_workspace_at(app->desk, i);
        tiku_rect_t of;
        int o_body_top, w_body_off;

        if (o == NULL || o == w || !o->open || o->minimized || o->hidden ||
            !o->auto_hide_tab) {
            continue;
        }
        of = o->frame;
        o_body_top = wsnap_body_top(o, tab_h);
        w_body_off = w->plain ? 0 : (tab_h - 1);
        if (nx < of.x + of.w + DESKTOP_WIDGET_SNAP_SLACK &&
            nx + fw > of.x - DESKTOP_WIDGET_SNAP_SLACK) {
            wsnap_consider(&by, app->wsnap.raw_y,
                           of.y + of.h + DESKTOP_WIDGET_SNAP_GAP,
                           fh, sh, 1, tab_h, 0, DESKTOP_WSNAP_GAP,
                           of.y + of.h + DESKTOP_WIDGET_SNAP_GAP / 2, o);
            wsnap_consider(&by, app->wsnap.raw_y,
                           of.y - DESKTOP_WIDGET_SNAP_GAP - fh,
                           fh, sh, 1, tab_h, 0, DESKTOP_WSNAP_GAP,
                           of.y - DESKTOP_WIDGET_SNAP_GAP / 2, o);
        }
        wsnap_consider(&by, app->wsnap.raw_y, of.y,
                       fh, sh, 1, tab_h, 1, DESKTOP_WSNAP_EDGE,
                       o_body_top, o);
        wsnap_consider(&by, app->wsnap.raw_y, of.y + of.h - fh,
                       fh, sh, 1, tab_h, 1, DESKTOP_WSNAP_EDGE,
                       of.y + of.h - 1, o);
        wsnap_consider(&by, app->wsnap.raw_y, of.y + (of.h - fh) / 2,
                       fh, sh, 1, tab_h, 3, DESKTOP_WSNAP_CENTER,
                       of.y + w_body_off + (of.h - w_body_off) / 2, o);
    }
    ny = by.found ? by.pos : app->wsnap.raw_y;

    w->frame.x = nx;
    w->frame.y = ny;

    app->wsnap.v_kind = bx.found ? bx.kind : DESKTOP_WSNAP_NONE;
    app->wsnap.h_kind = by.found ? by.kind : DESKTOP_WSNAP_NONE;
    app->wsnap.guide_bounds = (tiku_rect_t){ 0, 0, 0, 0 };

    {
        int body_y0 = wsnap_body_top(w, tab_h);
        int body_y1 = ny + fh - 1;

        if (bx.found) {
            int gy0 = body_y0;
            int gy1 = body_y1;

            if (bx.kind == DESKTOP_WSNAP_GAP && bx.target != NULL) {
                int ob0 = wsnap_body_top(bx.target, tab_h);
                int ob1 = bx.target->frame.y + bx.target->frame.h - 1;
                int s0 = (body_y0 > ob0) ? body_y0 : ob0;
                int s1 = (body_y1 < ob1) ? body_y1 : ob1;

                if (s1 - s0 >= 16) {
                    gy0 = s0;
                    gy1 = s1;
                }
            } else if (bx.target != NULL) {
                int ob0 = wsnap_body_top(bx.target, tab_h);
                int ob1 = bx.target->frame.y + bx.target->frame.h - 1;

                if (ob1 < body_y0) {
                    int reach = ny - DESKTOP_WIDGET_SNAP_BRIDGE;

                    gy0 = (ob0 > reach) ? ob0 : reach;
                } else if (ob0 > body_y1) {
                    int reach = body_y1 + DESKTOP_WIDGET_SNAP_BRIDGE;

                    gy1 = (ob1 < reach) ? ob1 : reach;
                }
            } else {
                gy0 -= 8;
                gy1 += 8;
            }
            if (gy0 < 0) { gy0 = 0; }
            if (gy1 >= sh) { gy1 = sh - 1; }
            app->wsnap.vx = bx.line;
            app->wsnap.vy0 = gy0;
            app->wsnap.vy1 = gy1;
            if (gy1 >= gy0) {
                tiku_rect_t vr = { bx.line - 3, gy0 - 1, 7, gy1 - gy0 + 3 };

                app->wsnap.guide_bounds = vr;
            }
        }
        if (by.found) {
            int gx0 = nx;
            int gx1 = nx + fw - 1;

            if (by.kind == DESKTOP_WSNAP_GAP && by.target != NULL) {
                int s0 = (nx > by.target->frame.x) ? nx : by.target->frame.x;
                int tr = by.target->frame.x + by.target->frame.w - 1;
                int s1 = (nx + fw - 1 < tr) ? (nx + fw - 1) : tr;

                if (s1 - s0 >= 16) {
                    gx0 = s0;
                    gx1 = s1;
                }
            } else if (by.target != NULL) {
                int ox0 = by.target->frame.x;
                int ox1 = by.target->frame.x + by.target->frame.w - 1;

                if (ox1 < nx) {
                    int reach = nx - DESKTOP_WIDGET_SNAP_BRIDGE;

                    gx0 = (ox0 > reach) ? ox0 : reach;
                } else if (ox0 > nx + fw - 1) {
                    int reach = nx + fw - 1 + DESKTOP_WIDGET_SNAP_BRIDGE;

                    gx1 = (ox1 < reach) ? ox1 : reach;
                }
            } else {
                gx0 -= 8;
                gx1 += 8;
            }
            if (gx0 < 0) { gx0 = 0; }
            if (gx1 >= sw) { gx1 = sw - 1; }
            app->wsnap.hy = by.line;
            app->wsnap.hx0 = gx0;
            app->wsnap.hx1 = gx1;
            if (gx1 >= gx0) {
                tiku_rect_t hr = { gx0 - 1, by.line - 3, gx1 - gx0 + 3, 7 };

                app->wsnap.guide_bounds =
                    (app->wsnap.guide_bounds.w > 0 &&
                     app->wsnap.guide_bounds.h > 0)
                        ? tiku_rect_union(app->wsnap.guide_bounds, hr)
                        : hr;
            }
        }
    }

    moved = (before.x != w->frame.x || before.y != w->frame.y);
    guides_changed =
        prev_vk != app->wsnap.v_kind || prev_hk != app->wsnap.h_kind ||
        (app->wsnap.v_kind != DESKTOP_WSNAP_NONE &&
         (prev_vx != app->wsnap.vx || prev_vy0 != app->wsnap.vy0 ||
          prev_vy1 != app->wsnap.vy1)) ||
        (app->wsnap.h_kind != DESKTOP_WSNAP_NONE &&
         (prev_hy != app->wsnap.hy || prev_hx0 != app->wsnap.hx0 ||
          prev_hx1 != app->wsnap.hx1));
    if (!moved && !guides_changed) {
        return tiku_trk_damage_none();
    }
    dmg = moved ? tiku_rect_union(before, w->frame) : tiku_trk_damage_none();
    if (prev_bounds.w > 0 && prev_bounds.h > 0) {
        dmg = tiku_trk_damage_union(dmg, prev_bounds);
    }
    if (app->wsnap.guide_bounds.w > 0 && app->wsnap.guide_bounds.h > 0) {
        dmg = tiku_trk_damage_union(dmg, app->wsnap.guide_bounds);
    }
    return dmg;
}

/** @brief Keep visible windows' close controls clear of the display edges. */
void
desktop_keep_window_tabs_visible(desktop_t *app)
{
    if (!app->surf || !app->desk) return;
    tiku_rect_t area = tiku_trk_deskbar_work_area(app->deskbar,
                                               app->surf->w, app->surf->h);
    int tab_h = tiku_window_tab_h(), button = tiku_window_tab_button() + 6;
    int right = area.x + area.w - button, bottom = area.y + area.h - tab_h;
    if (right < area.x || bottom < area.y) return;

    for (int i = 0; i < tiku_workspace_count(app->desk); i++) {
        tiku_window_t *w = tiku_workspace_at(app->desk, i);
        if (!w || !w->open || w->plain || w->minimized) continue;

        int x = w->frame.x, y = w->frame.y;
        if (x < area.x) x = area.x;
        if (x > right) x = right;
        if (y < area.y) y = area.y;
        if (y > bottom) y = bottom;
        if (x == w->frame.x && y == w->frame.y) continue;

        w->frame.x = x;
        w->frame.y = y;
        tiku_workspace_cache_forget(app->desk, w);
        desktop_damage_all(app);
    }
}

/** @brief Send an embedded or remote application's window a resize event
 *         carrying its content size. */
static void
resize_deliver(desktop_t *app, tiku_window_t *w)
{
    tiku_rect_t rc = tiku_window_content(w);
    struct embed_win *ew = embed_win_of_window(app, w);
    tiku_event_t rev;

    memset(&rev, 0, sizeof rev);
    rev.type = TIKU_EVENT_RESIZE;
    rev.width = rc.w;
    rev.height = rc.h;
    if (ew != NULL) {
        (void)embed_deliver(ew, &rev);
    } else if (tiku_remote_owner(&app->remote, w) != NULL) {
        tiku_remote_event(&app->remote, w, &rev);
    }
}

#if TIKU_SHELL_TOUCH_KEYBOARD
/** Fit the window above the input panel. Restore its frame if the user has
 *  retained the size and position set by the shell. */
void desktop_keyboard_fit(desktop_t *app, tiku_window_t *target, int height)
{
    tiku_window_t *old = app->keyboard_window;
    if (target && old == target && target->generation == app->keyboard_generation) return;
    if (old) {
        for (int i = 0; i < tiku_workspace_count(app->desk); i++) {
            tiku_window_t *w = tiku_workspace_at(app->desk, i);
            if (w != old || w->generation != app->keyboard_generation || !w->open) continue;
            tiku_rect_t fit = app->keyboard_fitted, original = app->keyboard_original;
            if (fit.x == w->frame.x && fit.y == w->frame.y &&
                fit.w == w->frame.w && fit.h == w->frame.h) {
                w->frame = original;
                if (fit.h != original.h) resize_deliver(app, w);
                tiku_workspace_cache_forget(app->desk, w);
                desktop_damage_all(app);
            }
            break;
        }
    }
    app->keyboard_window = NULL;
    if (!target) return;
    tiku_rect_t area = tiku_trk_deskbar_work_area(app->deskbar, app->surf->w, app->surf->h - height);
    tiku_rect_t original = target->frame, fit = original;
    int bottom = area.y + area.h;
    if (fit.y + fit.h <= bottom) return;
    if (target->resizable && fit.h > area.h) fit.h = area.h;
    fit.y = bottom - fit.h;
    if (fit.y < area.y) fit.y = area.y;
    if (fit.y == original.y && fit.h == original.h) return;
    app->keyboard_window = target;
    app->keyboard_generation = target->generation;
    app->keyboard_fitted = fit;
    app->keyboard_original = original;
    target->frame = fit;
    if (fit.h != original.h) resize_deliver(app, target);
    tiku_workspace_cache_forget(app->desk, target);
    desktop_damage_all(app);
}
#endif

/**
 * @brief Act on a close or zoom box released over the box it was pressed in.
 *
 * Zoom fits a folder window to its content, and toggles an application's
 * window between the desk's area and its frame before.  Close closes the
 * window; with Cmd, every folder window and the Find window; with Option,
 * a folder window and every window on a folder inside it.
 */
static void
tab_box_act(desktop_t *app, tiku_window_t *w, int hit, unsigned mods)
{
    if (hit == TIKU_HIT_ZOOM) {
        folder_t *fl = folder_of(app, w);

        if (fl != NULL) {
            tiku_sound_play(TIKU_SOUND_WINDOW_ZOOM);
            (void)tiku_workspace_zoom(app->desk, w,
                                     tiku_trk_folder_window_fit_width(fl),
                                     tiku_trk_folder_window_fit_height(fl));
        } else if (w && w->zoomable) {
            tiku_rect_t area = tiku_trk_deskbar_work_area(app->deskbar,
                                                          app->surf->w, app->surf->h);
            if (w->zoom_valid) {
                w->frame = w->saved_zoom;
                w->zoom_valid = 0;
            } else {
                w->saved_zoom = w->frame;
                w->zoom_valid = 1;
                w->frame = area;
            }
            resize_deliver(app, w);
            tiku_sound_play(TIKU_SOUND_WINDOW_ZOOM);
        }
        return;
    }
    if (mods & TIKU_MOD_CMD) {
        int k;

        for (k = 0; k < app->folder_count; k++) {
            if (app->folders[k].win != NULL &&
                app->folders[k].win->open) {
                close_window(app, app->folders[k].win);
            }
        }
        if (tiku_trk_find_window_handle(&app->find_window) != NULL) {
            tiku_trk_find_window_close(&app->find_window);
        }
        return;
    }
    if (mods & TIKU_MOD_OPTION) {
        folder_t *cf = folder_of(app, w);

        if (cf != NULL) {
            close_windows_under(app, cf->path);
            return;
        }
    }
    close_window(app, w);
}

tiku_resource_error_t
desktop_window_resource_perform(void *opaque, tiku_window_t *window,
    tiku_trk_window_action_t action, int a, int b)
{
    desktop_t *app = opaque;
    struct embed_win *embedded = embed_win_of_window(app, window);
    int remote=tiku_remote_owner(&app->remote,window)!=NULL;
    if (action==TIKU_TRK_WINDOW_CLOSE) {
        tiku_event_t event = {.type = TIKU_EVENT_KEY_DOWN,
                              .key = 'w',
                              .modifiers = TIKU_MOD_CMD};
        if (remote)
            return tiku_remote_request_close(&app->remote, window)
                       ? TIKU_RESOURCE_OK
                       : TIKU_RESOURCE_BUSY;
        if (embedded) {
            (void)embed_deliver(embedded, &event);
            return TIKU_RESOURCE_OK;
        }
        uint64_t generation=window->generation;
        if (window->close_requested &&
            !window->close_requested(window, window->context))
            return TIKU_RESOURCE_OK;
        if (window->open && window->generation == generation)
            close_window(app, window);
    } else if (action==TIKU_TRK_WINDOW_FOCUS) {
        tiku_workspace_restore(app->desk, window);
        tiku_workspace_activate(app->desk, window);
    } else if (action==TIKU_TRK_WINDOW_MINIMIZE) {
        tiku_workspace_minimize(app->desk, window,
                                tiku_trk_deskbar_frame(app->deskbar));
        if (tiku_workspace_focused(app->desk) == window)
            tiku_workspace_deactivate(app->desk, window);
    } else if (action==TIKU_TRK_WINDOW_RESTORE) {
        if (window->zoom_valid) {
            window->frame = window->saved_zoom;
            window->zoom_valid = 0;
            resize_deliver(app, window);
        }
        tiku_workspace_restore(app->desk, window);
        tiku_workspace_activate(app->desk, window);
    } else if (action==TIKU_TRK_WINDOW_MAXIMIZE) {
        if (!window->zoom_valid) tab_box_act(app,window,TIKU_HIT_ZOOM,0);
    } else {
        int64_t dx =
            (int64_t)a - (action == TIKU_TRK_WINDOW_MOVE ? window->frame.x
                                                         : window->frame.w);
        int64_t dy =
            (int64_t)b - (action == TIKU_TRK_WINDOW_MOVE ? window->frame.y
                                                         : window->frame.h);
        if (dx < INT_MIN || dx > INT_MAX || dy < INT_MIN || dy > INT_MAX)
            return TIKU_RESOURCE_VALUE;
        tiku_workspace_begin_track(
            app->desk, window,
            action == TIKU_TRK_WINDOW_MOVE ? TIKU_HIT_TAB : TIKU_HIT_RESIZE, 0,
            0);
        (void)tiku_workspace_track(app->desk, (int)dx, (int)dy);
        tiku_workspace_end_track(app->desk);
        window->zoom_valid=0;
        if (action==TIKU_TRK_WINDOW_RESIZE) resize_deliver(app,window);
    }
    if (app->wsnap.win == window) {
        desktop_widget_snap_clear(app);
    }
    desktop_damage_all(app); return TIKU_RESOURCE_OK;
}

/** @brief Whether the pointer is over the box that was pressed. */
static int
tab_box_under(desktop_t *app, int x, int y)
{
    tiku_window_t *hw = NULL;
    int hit = tiku_workspace_hit(app->desk, x, y, &hw);

    return hw == app->box_press && hit == app->box_hit;
}

/**
 * @brief A pressed box is drawn raised while the pointer is off it and
 *        pressed while the pointer is over it.
 * @return whether a box is pressed at all.
 */
static int
tab_box_move(desktop_t *app, const tiku_event_t *ev, tiku_rect_t *damage)
{
    int on;

    if (app->box_press == NULL) {
        return 0;
    }
    on = tab_box_under(app, ev->x, ev->y);
    if ((app->box_press->pressed != 0) != on) {
        app->box_press->pressed = on ? app->box_hit : 0;
        *damage = app->box_press->frame;
    }
    return 1;
}

/**
 * @brief End a box press: the box acts only when released over itself.
 * @return whether a box was pressed.
 */
static int
tab_box_release(desktop_t *app, const tiku_event_t *ev, tiku_rect_t *damage)
{
    tiku_window_t *w = app->box_press;
    desktop_scope_t scope;
    int hit = app->box_hit, on;

    if (w == NULL) {
        return 0;
    }
    on = tab_box_under(app, ev->x, ev->y);
    desktop_scope_begin(app, &scope);
    w->pressed = 0;
    app->box_press = NULL;
    if (!on) {
        *damage = desktop_scope_bound(app, &scope, NULL, w->frame, 0);
        return 1;
    }
    /* Closing the last local folder or Desktop preferences exposes its
     * frame and changes the two bars. The controllers also serve callers
     * which request their own full repaint through the dirty flag. */
    int **request = NULL, local_dirty = 0, *saved = NULL;
    tiku_rect_t frame = w->frame, bar = tiku_trk_deskbar_frame(app->deskbar);
    if (hit == TIKU_HIT_CLOSE && scope.count == 1 && w->open &&
        app->dirty != 1 && !(app->box_mods & (TIKU_MOD_CMD | TIKU_MOD_OPTION))) {
        if (w == tiku_trk_desktop_prefs_window_handle(&app->desktop_prefs_window))
            request = &app->desktop_prefs_window.dirty;
        else if (folder_of(app, w))
            request = &app->folder_lifecycle.dirty;
    }
    if (request) {
        saved = *request;
        *request = &local_dirty;
    }
    if (w->open) tab_box_act(app, w, hit, app->box_mods);
    if (request) *request = saved;
    *damage = tiku_trk_damage_all();
    if (request && app->dirty != 1 && !w->open && !tiku_workspace_count(app->desk)) {
        desktop_scope_t after;
        desktop_scope_begin(app, &after);
        if (after.menus == scope.menus && after.overlays == scope.overlays) {
            desktop_publish_teams(app);
            desktop_damage_later(app, tiku_rect_union(bar, tiku_trk_deskbar_frame(app->deskbar)));
            desktop_damage_later(app, global_bar_rect(app));
            *damage = frame;
        }
    }
    return 1;
}

/**
 * @brief Offer a press to open window @p w, wherever the press is; while
 *        an alert is up nothing is offered.  A primary press the window
 *        takes is tracked to it until the release.
 * @return 1 when the window's handler took the press.
 */
static int
offer_press(desktop_t *app, tiku_window_t *w, const tiku_event_t *ev)
{
    tiku_event_t window_event = { 0 };

    if (w == NULL || !w->open || alert_model(app)->open) {
        return 0;
    }
    window_event.type = TIKU_EVENT_POINTER_DOWN;
    window_event.time_us = tiku_trk_now();
    window_event.x = ev->x;
    window_event.y = ev->y;
    window_event.button = ev->button;
    if (!tiku_window_send(w, &window_event)) {
        return 0;
    }
    if (ev->button == 1) {
        app->prefs_track = w;
    }
    return 1;
}

/**
 * @brief The wheel over a folder scrolls it, three rows in a list and three
 *        row heights in an icon mode.  Over the fonts window, or an
 *        embedded or remote application's window, it is sent as a wheel
 *        event, in window coordinates for an application.
 * @return 1.
 */
static int
wheel(desktop_t *app, const tiku_event_t *ev, tiku_rect_t *damage)
{
    tiku_window_t *ww = NULL;
    folder_t *wfl;

    (void)tiku_workspace_hit(app->desk, ev->x, ev->y, &ww);
    wfl = folder_of(app, ww);
    if (wfl != NULL) {
        int step = (ev->button == 4u) ? -1 : 1;

        if (tiku_trk_poseview_mode(wfl->view) != TIKU_TRK_MODE_LIST) {
            int ox = 0, oy = 0;

            tiku_trk_poseview_origin(wfl->view, &ox, &oy);
            tiku_trk_poseview_set_origin(wfl->view, ox,
                                         oy + step * 3 * app->row_h);
        } else {
            tiku_trk_poseview_scroll_to(wfl->view,
                tiku_trk_poseview_scroll(wfl->view) + step * 3);
        }
        *damage = tiku_trk_damage_all();
    } else if (ww != NULL) {
        struct embed_win *ew = embed_win_of_window(app, ww);
        tiku_rect_t rc = tiku_window_content(ww);
        tiku_event_t we;

        memset(&we, 0, sizeof we);
        we.type = TIKU_EVENT_WHEEL;
        we.x = ev->x - rc.x;
        we.y = ev->y - rc.y;
        we.dy = (ev->button == 4u) ? -3 : 3;
        we.modifiers = ev->modifiers;
        we.time_us = tiku_trk_now();
        if (ww == tiku_trk_fonts_window_handle(&app->fonts_window)) {
            we.x = ev->x;
            we.y = ev->y;
            (void)tiku_window_send(ww, &we);
            *damage = tiku_trk_damage_all();
        } else if (ew != NULL) {
            if (embed_deliver(ew, &we)) {
                embed_stop(ew->slot);
            }
        } else if (tiku_remote_owner(&app->remote, ww) != NULL) {
            tiku_remote_event(&app->remote, ww, &we);
            *damage = tiku_trk_damage_all();
        }
    }
    return 1;
}

/**
 * @brief Every point: an open preferences window is asked first wherever a
 *        press is, and a press no window takes is returned untaken.
 */
static int
windows_hit(void *self, int x, int y)
{
    (void)self; (void)x; (void)y;
    return 1;
}

/**
 * @brief A press: the device preferences popup, an open preferences
 *        window, then the window under the point: its frame, or its
 *        content when the window answers for itself.  A folder's content
 *        is left for the folders responder.
 */
static int
windows_press(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    desktop_t *app = self;
    tiku_window_t *w = NULL;
    tiku_hit_t hit;

    *damage = tiku_trk_damage_none();
#if TIKU_SHELL_BOARD_SERVICES

    if (!alert_model(app)->open && desktop_deviceprefs_popup(app)) {
        tiku_window_t *pw = desktop_deviceprefs_handle(app);
        tiku_event_t pe = *ev;

        if (ev->button == 1) app->prefs_track = pw;
        if (ev->button == 4 || ev->button == 5) {
            pe.type = TIKU_EVENT_WHEEL;
            pe.dy = ev->button == 4 ? -1 : 1;
        }
        (void)tiku_window_send(pw, &pe);
        *damage = tiku_trk_damage_all();
        return 1;
    }
#endif

    if (offer_press(app, tiku_trk_deskbar_prefs_window_handle(
                        &app->deskbar_prefs_window), ev) ||
        offer_press(app, tiku_trk_desktop_prefs_window_handle(
                        &app->desktop_prefs_window), ev)) {
        return 1;
    }
    {
        tiku_window_t *sounds =
            tiku_trk_sounds_window_handle(&app->sounds_window);
        tiku_window_t *under = NULL;

        (void)tiku_workspace_hit(app->desk, ev->x, ev->y, &under);
        if (under == sounds && offer_press(app, sounds, ev)) {
            return 1;
        }
    }
    if (offer_press(app, tiku_trk_prefs_window_handle(&app->prefs_window),
                    ev)) {
        return 1;
    }
    if (ev->button == 4u || ev->button == 5u) {
        return wheel(app, ev, damage);
    }
    hit = tiku_workspace_hit(app->desk, ev->x, ev->y, &w);
    if (tiku_trk_find_window_popup_open(&app->find_window)) {
        w = tiku_trk_find_window_handle(&app->find_window);
        hit = TIKU_HIT_CONTENT;
    }
    if (w == NULL) {
#if TIKU_SHELL_NOTE_TABS

        tiku_window_t *focused = tiku_workspace_focused(app->desk);
        if (ev->button == 1 && focused && focused->auto_hide_tab) {
            tiku_workspace_deactivate(app->desk, focused);
            *damage = focused->frame;
            if (!app->widget_mode) {
                desktop_damage_later(app, tiku_trk_deskbar_frame(app->deskbar));
                if (app->gbar_on == 1) {
                    desktop_damage_later(app, global_bar_rect(app));
                }
            }
        }
#endif

        return 0;               /* the desk itself is the folders' */
    }
    if (hit != TIKU_HIT_CONTENT) {
        desktop_scope_t scope;

        desktop_scope_begin(app, &scope);
        if (app->folder_edit.renaming &&
            app->folder_edit.rename_folder != NULL &&
            app->folder_edit.rename_folder->win != NULL &&
            app->folder_edit.rename_folder->win != w) {
            commit_rename(app, 1);
        }
        tiku_workspace_activate(app->desk, w);
        if (hit == TIKU_HIT_ZOOM || hit == TIKU_HIT_CLOSE) {
            w->pressed = hit;
            app->box_press = w;
            app->box_hit = hit;
            app->box_mods = ev->modifiers;
        } else if (hit == TIKU_HIT_TAB || hit == TIKU_HIT_RESIZE) {
            app->resize_track = (hit == TIKU_HIT_RESIZE) ? w : NULL;
            tiku_workspace_begin_track(app->desk, w, hit, ev->x, ev->y);
            if (hit == TIKU_HIT_TAB && w->auto_hide_tab) {
                desktop_widget_snap_begin(app, w, ev->x, ev->y);
            } else {
                desktop_widget_snap_clear(app);
            }
        }
        /* A press on a frame raises the window and may hold a tab box down:
         * the windows restacked and the two that traded the focus. */
        *damage = desktop_scope_bound(app, &scope, NULL, w->frame, 0);
        return 1;
    }
#if TIKU_SHELL_BOARD_SERVICES

    if (w == desktop_deviceprefs_handle(app) ||
        w == desktop_startup_handle(app) ||
        w == desktop_associations_handle(app) ||
        w == tiku_trk_open_with_window_handle(&app->open_with_window) ||
        w == desktop_forcequit_handle(app) ||
        w == tiku_trk_fonts_window_handle(&app->fonts_window)) {
#else

    if (w == desktop_startup_handle(app) ||
        w == desktop_associations_handle(app) ||
        w == tiku_trk_open_with_window_handle(&app->open_with_window) ||
        w == desktop_forcequit_handle(app) ||
        w == tiku_trk_fonts_window_handle(&app->fonts_window)) {
#endif

        tiku_workspace_activate(app->desk, w);
        if (ev->button == 1) app->prefs_track = w;
        (void)tiku_window_send(w, ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (w == tiku_trk_select_window_handle(&app->select_window) ||
        w == tiku_trk_panel_window_handle(&app->file_panel)) {
        if (ev->button == 1) app->prefs_track = w;
        (void)tiku_window_send(w, ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (panel_of_window(app, w) != NULL) {
        tiku_workspace_activate(app->desk, w);
        (void)tiku_window_send(w, ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (embed_win_of_window(app, w) != NULL) {
        struct embed_win *ew = embed_win_of_window(app, w);
        desktop_scope_t scope;
        tiku_event_t rev = *ev;
        tiku_rect_t rc = tiku_window_content(w);

        desktop_scope_begin(app, &scope);
        tiku_workspace_activate(app->desk, w);
        rev.x -= rc.x;
        rev.y -= rc.y;
        if (embed_deliver(ew, &rev)) {
            embed_stop(ew->slot);
        } else {
            app->embed_press = ew;
        }
        *damage = desktop_scope_bound(app, &scope, NULL,
                                      tiku_trk_damage_none(), 0);
        return 1;
    }
    if (tiku_remote_owner(&app->remote, w) != NULL) {
        desktop_scope_t scope;
        tiku_event_t rev = *ev;
        tiku_rect_t rc = tiku_window_content(w);

        desktop_scope_begin(app, &scope);
        tiku_workspace_activate(app->desk, w);
        rev.x -= rc.x;
        rev.y -= rc.y;
        tiku_remote_event(&app->remote, w, &rev);
        app->remote_press = w;
        *damage = desktop_scope_bound(app, &scope, NULL,
                                      tiku_trk_damage_none(), 0);
        return 1;
    }
    if (w == tiku_trk_find_window_handle(&app->find_window)) {
        if (ev->button == 1u &&
            tiku_trk_find_window_icon_at(&app->find_window, ev->x, ev->y)) {
            app->qdrag_on = 1;  /* the query's icon, picked up (Q-034) */
        } else {
            if (ev->button == 1) app->prefs_track = w;
            (void)tiku_window_send(w, ev);
        }
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (folder_of(app, w) == NULL && w->event != NULL) {
        /* A window with a handler of its own, a built-in application's,
         * takes its content's presses and its press's moves and release.
         * Floating widgets (auto_hide_tab) emit their own bounded content
         * damage and body-drag moves. */
        if (w->auto_hide_tab) {
            desktop_scope_t scope;

            desktop_scope_begin(app, &scope);
            tiku_workspace_activate(app->desk, w);
            if (ev->button == 1) app->prefs_track = w;
            (void)tiku_window_send(w, ev);
            *damage = desktop_scope_bound(app, &scope, NULL,
                                          tiku_trk_damage_none(), 0);
            return 1;
        }
        tiku_workspace_activate(app->desk, w);
        if (ev->button == 1) app->prefs_track = w;
        (void)tiku_window_send(w, ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    return 0;                   /* a folder's content, or nobody's */
}

/**
 * @brief A move: the window a press is tracked to gets it and nobody
 *        else; otherwise an application's window under the pointer is
 *        sent the move, and a tab or corner being dragged moves or resizes
 *        its window.
 */
static int
windows_move(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    desktop_t *app = self;

    *damage = tiku_trk_damage_none();
    if (tab_box_move(app, ev, damage)) {
        return 1;
    }
    if (app->prefs_track != NULL && app->prefs_track->open) {
        tiku_window_t *pw = app->prefs_track;
        tiku_rect_t before = pw->frame;
        tiku_event_t pe = *ev;

        if (alert_model(app)->open) pe.type = TIKU_EVENT_DEACTIVATED;
        (void)tiku_window_send(pw, &pe);
        if (alert_model(app)->open) {
            desktop_widget_snap_clear(app);
            app->prefs_track = NULL;
            *damage = tiku_trk_damage_all();
        } else if (tiku_workspace_moving(app->desk) == pw) {
            if (pw->auto_hide_tab) {
                *damage = desktop_widget_snap_move(app, pw, ev->x, ev->y,
                                                   before);
            } else {
                *damage = memcmp(&before, &pw->frame, sizeof before) != 0
                              ? tiku_rect_union(before, pw->frame)
                              : tiku_trk_damage_none();
            }
        } else if (pw->auto_hide_tab) {
            *damage = tiku_trk_damage_none();
        } else {
            *damage = tiku_trk_damage_all();
        }
        return 1;
    }
#if TIKU_SHELL_BOARD_SERVICES
    if (!alert_model(app)->open && desktop_deviceprefs_popup(app)) {
        (void)tiku_window_send(desktop_deviceprefs_handle(app), ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
#endif
    if (tiku_trk_sounds_window_tracking(&app->sounds_window)) {
        /* The volume knob is held: every move goes to it. */
        (void)tiku_window_send(
            tiku_trk_sounds_window_handle(&app->sounds_window), ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (panel_tracking(app) != NULL) {
        (void)tiku_window_send(panel_tracking(app)->window, ev);
        return 1;
    }
    if (app->embed_press != NULL && app->embed_press->window != NULL) {
        struct embed_win *ew = app->embed_press;
        tiku_event_t rev = *ev;
        tiku_rect_t rc = tiku_window_content(ew->window);

        rev.x -= rc.x;
        rev.y -= rc.y;
        if (embed_deliver(ew, &rev)) {
            embed_stop(ew->slot);
        }
        *damage = tiku_trk_damage_none();
        return 1;
    }
    if (app->remote_press != NULL &&
        tiku_remote_owner(&app->remote, app->remote_press) != NULL) {
        tiku_event_t rev = *ev;
        tiku_rect_t rc = tiku_window_content(app->remote_press);

        rev.x -= rc.x;
        rev.y -= rc.y;
        tiku_remote_event(&app->remote, app->remote_press, &rev);
        *damage = tiku_trk_damage_none();
        return 1;
    }
    if (!tiku_trk_drag_active(&app->drag)) {
        tiku_window_t *hw = NULL;

        if (tiku_workspace_hit(app->desk, ev->x, ev->y, &hw) ==
                TIKU_HIT_CONTENT && hw != NULL) {
            struct embed_win *hew = embed_win_of_window(app, hw);
            tiku_event_t rev = *ev;
            tiku_rect_t rc = tiku_window_content(hw);

            rev.x -= rc.x;
            rev.y -= rc.y;
            if (hew != NULL) {
                if (embed_deliver(hew, &rev)) {
                    embed_stop(hew->slot);
                }
            } else if (tiku_remote_owner(&app->remote, hw) != NULL) {
                tiku_remote_event(&app->remote, hw, &rev);
            }
        }
    }
    if (tiku_workspace_tracking(app->desk)) {
        tiku_window_t *moving = tiku_workspace_moving(app->desk);
        tiku_rect_t before = moving ? moving->frame : (tiku_rect_t){0};

        if (tiku_workspace_track(app->desk, ev->x, ev->y)) {
            if (app->resize_track != NULL) {
                /* The frame changed size: the window is told now, so its
                 * page follows the corner. */
                resize_deliver(app, app->resize_track);
            }
            if (moving != NULL && moving->auto_hide_tab) {
                *damage = desktop_widget_snap_move(app, moving, ev->x, ev->y,
                                                   before);
            } else {
                *damage = moving ? tiku_rect_union(before, moving->frame)
                                 : tiku_trk_damage_all();
            }
        }
    }
    return 0;
}

/**
 * @brief A release: a pressed box, the tracked window and the picked-up
 *        query icon each end what their press began; otherwise a tab or
 *        corner being dragged is released, and a resized window is told
 *        its new size.
 */
static int
windows_release(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    desktop_t *app = self;

    *damage = tiku_trk_damage_none();
    if (tab_box_release(app, ev, damage)) {
        return 1;
    }
    if (app->prefs_track != NULL) {
        tiku_window_t *pw = app->prefs_track;
        tiku_event_t pe = *ev;
        int was_moving = (tiku_workspace_moving(app->desk) == pw);
        int is_widget = pw->auto_hide_tab;
        tiku_rect_t snap_gone = tiku_trk_damage_none();

        if (alert_model(app)->open) pe.type = TIKU_EVENT_DEACTIVATED;
        if (ev->button == 1) app->prefs_track = NULL;
        if (pw->open) (void)tiku_window_send(pw, &pe);
        if (was_moving) {
            snap_gone = desktop_widget_snap_end(app);
        }
        if (was_moving || (is_widget && !alert_model(app)->open)) {
            *damage = snap_gone;
        } else {
            *damage = tiku_trk_damage_all();
        }
        return 1;
    }
    if (tiku_trk_sounds_window_tracking(&app->sounds_window)) {
        (void)tiku_window_send(
            tiku_trk_sounds_window_handle(&app->sounds_window), ev);
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (panel_tracking(app) != NULL) {
        (void)tiku_window_send(panel_tracking(app)->window, ev);
        return 1;
    }
    if (app->embed_press != NULL) {
        struct embed_win *ew = app->embed_press;

        app->embed_press = NULL;
        if (ew->slot->running && ew->window != NULL) {
            tiku_event_t rev = *ev;
            tiku_rect_t rc = tiku_window_content(ew->window);

            rev.x -= rc.x;
            rev.y -= rc.y;
            if (embed_deliver(ew, &rev)) {
                embed_stop(ew->slot);
            }
        }
        *damage = tiku_trk_damage_none();
        return 1;
    }
    if (app->remote_press != NULL) {
        if (tiku_remote_owner(&app->remote, app->remote_press) != NULL) {
            tiku_event_t rev = *ev;
            tiku_rect_t rc = tiku_window_content(app->remote_press);

            rev.x -= rc.x;
            rev.y -= rc.y;
            tiku_remote_event(&app->remote, app->remote_press, &rev);
        }
        app->remote_press = NULL;
        *damage = tiku_trk_damage_none();
        return 1;
    }
    if (app->qdrag_on) {
        /* The query's icon let go over a folder: a menu of what to do
         * with it there (Q-034). */
        tiku_window_t *tw = NULL;
        folder_t *tfl;

        (void)tiku_workspace_hit(app->desk, ev->x, ev->y, &tw);
        tfl = (tw != NULL) ? folder_of(app, tw) : desktop_folder(app);
        app->qdrag_on = 0;
        if (tfl != NULL && tfl->view != NULL &&
            (tw == NULL ||
             tw != tiku_trk_find_window_handle(&app->find_window))) {
            tiku_model_t dm;
            int ro = 1;

            if (app->backend->ops->stat(app->backend, tfl->path, &dm) == 0) {
                ro = !tiku_model_is_mutable_container(&dm);
            }
            snprintf(app->qdrop_dest, sizeof app->qdrop_dest, "%s",
                     tfl->path);
            app->popup = tiku_trk_cwmenu_query_drop(&app->menus, ro);
            app->popup_fl = tfl;
            app->popup_sub = NULL;
            app->popup_frame = tiku_menu_place(app->popup, ev->x, ev->y,
                (tiku_rect_t){ 0, 0, app->surf->w, app->surf->h });
        }
        *damage = tiku_trk_damage_all();
        return 1;
    }
    {
        tiku_rect_t snap_gone = desktop_widget_snap_end(app);

        tiku_workspace_end_track(app->desk);
        if (!tiku_trk_damage_is_none(snap_gone)) {
            *damage = snap_gone;
        }
    }
    if (app->resize_track != NULL) {
        resize_deliver(app, app->resize_track);
        app->resize_track = NULL;
        *damage = tiku_trk_damage_all();
    }
    return 0;
}

/**
 * @brief The focused window's keys: a panel's or a search's field, an
 *        application's or a remote window, the inline editor, and Cmd-Q
 *        closing a settings window or the desk.
 */
static int
windows_key(void *self, const tiku_event_t *ev, tiku_rect_t *damage)
{
    desktop_t *app = self;
    unsigned key = ev->key;
    tiku_window_t *w = tiku_workspace_focused(app->desk);
    folder_t *fl = folder_of(app, w);

    *damage = tiku_trk_damage_none();
    if (ev->type != TIKU_EVENT_KEY_DOWN) {
        return 0;
    }
    if (w && w == app->desktop_prefs_window.window &&
        app->desktop_prefs_window.editing_size && tiku_window_send(w, ev)) {
        *damage = tiku_trk_damage_all();
        return 1;
    }
    if (panel_key(app, key, key_char(ev))) {
        return 1;
    }
    if (tiku_trk_panel_window_key(&app->file_panel, key,
                                  ev->modifiers,
                                  key_char(ev))) {
        if (tiku_trk_panel_window_refused(&app->file_panel)) {
            snprintf(app->status, sizeof app->status,
                     "The clipboard does not fit this name.");
            desktop_damage_all(app);
        }
        return 1;
    }
    if (tiku_workspace_focused(app->desk) ==
            tiku_trk_find_window_handle(&app->find_window) &&
        app->find_window.model.focus ==
            TIKU_TRK_FIND_FOCUS_NAME &&
        key == ' ' && (ev->modifiers & TIKU_MOD_CMD)) {
        /* Cmd-Space completes the name against the first
         * scoped place, or home when the search is everywhere
         * (NeXT UIG ch3). */
        tiku_trk_find_t *fm = &app->find_window.model;
        char dir[TIKU_PATH_MAX];
        char full[TIKU_NAME_MAX];
        const char *home = getenv("HOME");
        int pi, chosen = -1;

        for (pi = 0; pi < fm->place_count; pi++) {
            if (fm->place_mask & (1u << pi)) {
                chosen = pi;
                break;
            }
        }
        if (chosen >= 0) {
            snprintf(dir, sizeof dir, "/%s", fm->place[chosen]);
        } else {
            snprintf(dir, sizeof dir, "%s",
                     (home != NULL && home[0] != '\0') ? home
                                                        : "/");
        }
        if (tiku_trk_panel_complete(app->backend, dir,
                fm->name_text, full, sizeof full) > 0) {
            snprintf(fm->name_text, sizeof fm->name_text,
                     "%s", full);
        }
        desktop_damage_all(app);
        return 1;
    }
    {
        tiku_window_t *rfw =
            tiku_workspace_focused(app->desk);

        if (embed_win_of_window(app, rfw) != NULL) {
            struct embed_win *ew =
                embed_win_of_window(app, rfw);
            tiku_event_t rev = *ev;

            /* Cmd-W closes the focused window before the
             * application sees the key, so no application can
             * keep its window open from the keyboard. */
            if (key == 'w' &&
                (ev->modifiers & TIKU_MOD_CMD)) {
                embed_drop_window(ew, 1);
                desktop_damage_all(app);
                return 1;
            }
            if (embed_deliver(ew, &rev)) {
                embed_stop(ew->slot);
            }
            return 1;
        }
        if (tiku_remote_owner(&app->remote, rfw) != NULL) {
            tiku_event_t rev = *ev;

            tiku_remote_event(&app->remote, rfw, &rev);
            return 1;
        }
    }
    if (tiku_trk_find_window_key(&app->find_window, key,
                                 key_char(ev))) {
        return 1;
    }
    if (app->finding) {
        if (key == TIKU_KEY_RETURN) {
            app->finding = 0;
            run_find(app, fl);
        } else if (key == TIKU_KEY_ESCAPE) {
            app->finding = 0;
            app->status[0] = '\0';
            desktop_damage_all(app);
        } else if (key == TIKU_KEY_BACKSPACE) {
            if (app->find_len > 0) {
                tiku_text_input_backspace(app->find_buf, sizeof app->find_buf);
                app->find_len = (int)strlen(app->find_buf);
            }
            desktop_damage_all(app);
        } else {
            char typed = key_char(ev);

            if (typed >= 0x20 && typed < 0x7F &&
                app->find_len < (int)sizeof app->find_buf - 1) {
                app->find_buf[app->find_len++] = typed;
                app->find_buf[app->find_len] = '\0';
                desktop_damage_all(app);
            }
        }
        return 1;
    }
    if (tiku_trk_select_window_key(&app->select_window, key,
                                   ev->modifiers,
                                   key_char(ev))) {
        return 1;
    }
    if (tiku_trk_open_with_window_key(&app->open_with_window,
                                      key, ev->modifiers)) {
        desktop_damage_all(app);
        return 1;
    }
    if (tiku_trk_folder_edit_key(&app->folder_edit, fl, key,
            ev->modifiers, key_char(ev))) {
        return 1;
    }
    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        tiku_workspace_focused(app->desk) ==
            tiku_trk_prefs_window_handle(&app->prefs_window)) {
        tiku_trk_prefs_window_close(&app->prefs_window);
        desktop_damage_all(app);
        return 1;
    }
    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        tiku_workspace_focused(app->desk) ==
            tiku_trk_deskbar_prefs_window_handle(
                &app->deskbar_prefs_window)) {
        /* Cmd-Q in the Deskbar preferences closes them; the
         * desktop keeps running (DB-053). */
        tiku_trk_deskbar_prefs_window_close(
            &app->deskbar_prefs_window);
        desktop_damage_all(app);
        return 1;
    }
    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        desktop_startup_handle(app) != NULL &&
        tiku_workspace_focused(app->desk) == desktop_startup_handle(app)) {
        /* Cmd-Q in the startup preferences closes them and drops the
         * draft; the desktop keeps running (DB-053). */
        desktop_startup_close(app);
        return 1;
    }
    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        desktop_forcequit_handle(app) != NULL &&
        tiku_workspace_focused(app->desk) == desktop_forcequit_handle(app)) {
        desktop_forcequit_close(app);
        return 1;
    }
    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        desktop_associations_handle(app) != NULL &&
        tiku_workspace_focused(app->desk) == desktop_associations_handle(app)) {
        desktop_associations_close(app);
        return 1;
    }
#if TIKU_SHELL_BOARD_SERVICES

    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD) &&
        desktop_deviceprefs_handle(app) != NULL &&
        tiku_workspace_focused(app->desk) == desktop_deviceprefs_handle(app)) {
        desktop_deviceprefs_close(app);
        return 1;
    }
#endif

    if (key == 'q' && (ev->modifiers & TIKU_MOD_CMD)) {
        begin_shutdown(app);
        return 1;
    }
    return 0;
}

/**
 * @brief Put the workspace's frames, and the windows that answer their own
 *        content, on the responder list.
 */
void
desktop_windows_attach(desktop_t *app)
{
    app->windows_responder = (tiku_trk_responder_t){
        .name = "windows", .self = app, .hit = windows_hit,
        .press = windows_press, .move = windows_move,
        .release = windows_release, .key = windows_key
    };
    (void)tiku_trk_responders_push(&app->responders, &app->windows_responder);
}
