/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_deskbar_geometry.c - where the Deskbar's list, tray, popups and
 * hidden sliver go on each dock, how wide its menus are, and what a click
 * or a drop there finds.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>

#include "../../system/deskbar/bar/tiku_trk_deskbar_private.h"

static int fails;
void db_draw_tip(tiku_trk_deskbar_t *db, tiku_surface_t *s);
void db_draw_calendar(tiku_trk_deskbar_t *, tiku_surface_t *,
                      const tiku_font_t *, const tiku_font_t *, tiku_rgb_t);
void db_draw_leaf_menu(tiku_trk_deskbar_t *, tiku_surface_t *, const tiku_font_t *);

static void
check(int cond, const char *row, const char *what)
{
    printf("  [%s] %-6s %s\n", cond ? "PASS" : "FAIL", row, what);
    if (!cond) { fails++; }
}

/** @brief A bar on @p dock with @p teams applications, drawn once. */
static tiku_trk_deskbar_t *
fixture(tiku_surface_t *s, tiku_trk_db_dock_t dock, int teams)
{
    tiku_trk_deskbar_t *db = tiku_trk_deskbar_new(NULL);
    char name[16];

    tiku_trk_deskbar_set_dock(db, dock);
    for (int i = 0; i < teams; i++) {
        snprintf(name, sizeof name, "app%d", i);
        (void)tiku_trk_deskbar_add_team(db, name);
    }
    tiku_trk_deskbar_draw(db, s);
    return db;
}

/** @brief The height of one application row. */
static int
team_h(const tiku_trk_deskbar_t *db)
{
    return (db->settings.icon_size + 4 > db_team_row())
               ? db->settings.icon_size + 4 : db_team_row();
}

/** @brief A primary click at @p x, @p y.  @return what it picked. */
static tiku_trk_db_pick_t
click(tiku_trk_deskbar_t *db, int x, int y, unsigned mods, int button)
{
    tiku_trk_db_pick_t pick;

    memset(&pick, 0, sizeof pick);
    (void)tiku_trk_deskbar_click(db, x, y, mods, button, 1, &pick);
    return pick;
}

/** @brief D-062: a scrolled side dock draws, clicks and drops from the
 *         first row shown, and draws nothing past the list's bottom. */
static void
scrolled_list(void)
{
    tiku_surface_t *s = tiku_surface_new(400, 150, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 8);
    tiku_rect_t f;
    tiku_trk_db_pick_t pick;
    int ly, lb, which = -1, painted = 0;

    printf("a scrolled side dock (D-062)\n");
    check(tiku_trk_deskbar_scrollable(db) &&
          tiku_trk_deskbar_scroll(db, 2) == 1, "D-062",
          "eight applications overflow a 150 px screen and scroll");
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    ly = db_list_y(db);
    lb = db_list_bottom(db);
    pick = click(db, f.x + 20, ly + team_h(db) / 2, TIKU_TRK_MOD_CMD, 1);
    check(pick.what == TIKU_TRK_DB_SHOW_ALL && pick.team == db->order[2],
          "D-062", "a click on the top row picks the third application");
    check(tiku_trk_deskbar_drop_at(db, f.x + 20, ly + team_h(db) / 2,
                                   &which) == TIKU_TRK_DB_DROP_TEAM &&
          which == db->order[2], "D-062",
          "and a drop there is handed to the third application");
    for (int y = lb; y < f.y + f.h - 2; y++) {
        painted += tiku_peek(s, f.x + 3, y) != TIKU_C_PANEL;
    }
    check(painted == 0, "D-062",
          "no application row is painted below the list's bottom");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-063: a drop on a window row belongs to its application. */
static void
window_row_drop(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 2);
    tiku_trk_dbwin_t wins[2];
    tiku_rect_t f;
    int y, row_y = -1, which = -1;

    printf("\na drop on a window row (D-063)\n");
    memset(wins, 0, sizeof wins);
    snprintf(wins[0].title, sizeof wins[0].title, "%s", "one");
    wins[0].tag = (void *)1;
    snprintf(wins[1].title, sizeof wins[1].title, "%s", "two");
    wins[1].tag = (void *)2;
    tiku_trk_deskbar_set_windows(db, 0, wins, 2, 0);
    db->teams[0].expanded = 1;
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    for (y = f.y; y < f.y + f.h && row_y < 0; y++) {
        tiku_trk_db_pick_t pick = click(db, f.x + 20, y,
                                        TIKU_TRK_MOD_CMD, 1);

        if (pick.what == TIKU_TRK_DB_MINIMIZE_WINDOW &&
            pick.tag == (void *)2) {
            row_y = y;
        }
    }
    check(row_y >= 0, "D-063", "the second window's row was found");
    check(tiku_trk_deskbar_drop_at(db, f.x + 20, row_y, &which) ==
          TIKU_TRK_DB_DROP_TEAM && which == 0, "D-063",
          "a drop on it is handed to the application that owns it");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-064: on a left dock the window menu, the calendar and the
 *         clock menu open right of the bar. */
static void
left_dock_popups(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_LEFT_EXPANDED, 2);
    tiku_rect_t f = tiku_trk_deskbar_frame(db);
    tiku_rect_t r, cl, cm;
    tiku_trk_db_pick_t pick;
    int rowh = tiku_font_plain()->height + 6;

    printf("\npopups beside a bar docked left (D-064)\n");
    (void)click(db, f.x + 20, db_list_y(db) + team_h(db) / 2, 0u, 3);
    r = db_win_menu_rect(db, 4, rowh);
    check(db->win_menu_team >= 0 && r.x >= f.x + f.w && r.x + r.w <= 1000,
          "D-064", "the window menu opens right of the bar, on screen");
    tiku_trk_deskbar_close_menu(db);
    cl = db_clock_rect(db);
    (void)click(db, cl.x + cl.w / 2, cl.y + cl.h / 2, 0u, 1);
    r = db_calendar_rect(db);
    check(tiku_trk_deskbar_calendar_open(db) && r.x >= f.x + f.w &&
          r.x + r.w <= 1000, "D-064",
          "the calendar opens right of the bar, on screen");
    tiku_trk_deskbar_close_calendar(db);
    (void)click(db, cl.x + cl.w / 2, cl.y + cl.h / 2, 0u, 3);
    cm = db_clock_menu_rect(db);
    pick = click(db, cm.x + 20, cm.y + 10, 0u, 1);
    check(pick.what == TIKU_TRK_DB_CLOCK_HIDE, "D-064",
          "the clock menu's first row answers right of the bar");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-065: on a bottom dock the leaf menu opens above the bar. */
static void
bottom_dock_menu(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_BOTTOM, 2);
    tiku_rect_t f = tiku_trk_deskbar_frame(db);
    tiku_rect_t m;
    int x, y;

    printf("\nthe leaf menu on a bottom dock (D-065)\n");
    tiku_trk_deskbar_open_menu(db);
    m = db_leaf_menu_rect(db, tiku_font_plain()->height + 6,
                          db->leaf_count);
    check(m.y >= 0 && m.y + m.h <= f.y + 2, "D-065",
          "the menu opens above the leaf button, on screen");
    check(tiku_trk_deskbar_menu_point(db, db->leaf[0].label, &x, &y) &&
          y < f.y, "D-065", "and its first row is above the bar");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief On top and bottom docks, submenus open right of the leaf menu
 *         without overlapping it and stay within the vertical bounds
 *         (Stomme#33). */
static void
horizontal_dock_submenu(void)
{
    static const tiku_trk_db_dock_t docks[2] = {
        TIKU_TRK_DB_BOTTOM, TIKU_TRK_DB_TOP
    };
    tiku_surface_t *s = tiku_surface_new(1024, 600, TIKU_C_BACKDROP);
    int rowh = tiku_font_plain()->height + 6;
    int d;

    printf("\nsubmenus on horizontal docks (Stomme#33)\n");
    for (d = 0; d < 2; d++) {
        tiku_trk_deskbar_t *db = fixture(s, docks[d], 2);
        tiku_rect_t f, m, sm;
        tiku_trk_db_pick_t pick;
        int settings = -1, i, x, y, limit;

        tiku_trk_deskbar_set_top_inset(db, 22);
        tiku_trk_deskbar_draw(db, s);
        f = tiku_trk_deskbar_frame(db);
        tiku_trk_deskbar_open_menu(db);
        for (i = 0; i < db->leaf_count; i++) {
            if (db->leaf[i].kind == TIKU_TRK_DB_ITEM_EXPAND &&
                db->leaf[i].expand == TIKU_TRK_DB_EXPAND_SETTINGS) {
                settings = i;
                break;
            }
        }
        check(settings >= 0, "#33", "the Settings row is present");
        db_open_sub(db, settings);
        m = db_leaf_menu_rect(db, rowh, db->leaf_count);
        sm = db_sub_menu_rect(db, m, rowh);
        limit = (docks[d] == TIKU_TRK_DB_BOTTOM) ? f.y : s->h;
        check(sm.x >= m.x + m.w && sm.x + sm.w <= s->w, "#33",
              "the submenu opens right of the leaf menu on screen");
        check(sm.y >= db->top_inset && sm.y + sm.h <= limit, "#33",
              "the submenu stays between the top inset and bottom limit");
        check(tiku_trk_deskbar_menu_point(db, db->sub[0].label, &x, &y) &&
              x >= m.x + m.w && y >= sm.y && y < sm.y + sm.h, "#33",
              "a submenu item's point lies outside the leaf menu");
        pick = click(db, sm.x + 8, sm.y + 2 + rowh / 2, 0u, 1);
        check(pick.what == TIKU_TRK_DB_PREFERENCES, "#33",
              "clicking the submenu's first row picks Deskbar preferences");
        tiku_trk_deskbar_free(db);
    }
    tiku_surface_free(s);
}

/** @brief Open the Widgets submenu of @p db from its first row.
 *  @return the leaf row it hangs from. */
static int
open_widgets(tiku_trk_deskbar_t *db)
{
    int i, row = -1;

    tiku_trk_deskbar_open_menu(db);
    for (i = 0; i < db->leaf_count; i++) {
        if (db->leaf[i].kind == TIKU_TRK_DB_ITEM_EXPAND &&
            db->leaf[i].expand == TIKU_TRK_DB_EXPAND_APPS &&
            db->leaf[i].which == TIKU_TRK_DB_GROUP_WIDGETS) {
            row = i;
        }
    }
    db_open_sub(db, row);
    return row;
}

/** @brief A submenu with more rows than the screen holds stays between the
 *         top inset and the bottom limit and scrolls: a bar along its top
 *         and one along its bottom page the rows, and each row can be
 *         brought into view and chosen (Stomme#43). */
static void
long_submenu(void)
{
    enum { ROWS = 40, BAR = DB_SUB_BAR_H, REACH = DB_SUB_BAR_REACH };
    static const tiku_trk_db_dock_t docks[3] = {
        TIKU_TRK_DB_BOTTOM, TIKU_TRK_DB_TOP, TIKU_TRK_DB_LEFT_EXPANDED
    };
    tiku_surface_t *s = tiku_surface_new(1024, 400, TIKU_C_BACKDROP);
    int d;

    printf("\na submenu with more rows than the screen holds (Stomme#43)\n");
    for (d = 0; d < 3; d++) {
        tiku_trk_deskbar_t *db = fixture(s, docks[d], 2);
        tiku_rect_t f, m, sm;
        tiku_trk_db_pick_t pick;
        db_sub_view_t v, w;
        char label[32], command[32], hot[TIKU_TRK_DB_LABEL_MAX];
        int seen[ROWS], row, i, x, y, limit, rowh, room, ok, gap, end;
        int rows_y, up_y, down_y, cx;

        tiku_trk_deskbar_set_top_inset(db, 22);
        for (i = 0; i < ROWS; i++) {
            /* Row 20 has the one label that reaches the panel's right
             * half. */
            snprintf(label, sizeof label, i == 20 ? "Widget %02d of the long name"
                                                  : "Widget %02d", i);
            snprintf(command, sizeof command, "widget:%02d", i);
            (void)tiku_trk_deskbar_add_app_in(db, TIKU_TRK_DB_GROUP_WIDGETS,
                                              label, command, "");
        }
        tiku_trk_deskbar_draw(db, s);
        f = tiku_trk_deskbar_frame(db);
        row = open_widgets(db);
        rowh = db_menu_rowh(db);
        m = db_leaf_menu_rect(db, rowh, db->leaf_count);
        sm = db_sub_menu_rect(db, m, rowh);
        limit = (docks[d] == TIKU_TRK_DB_BOTTOM) ? f.y : s->h;
        room = (limit - 22 - 4 - 2 * BAR) / rowh;
        rows_y = sm.y + 2 + BAR;
        up_y = sm.y + 2 + BAR / 2;
        down_y = sm.y + sm.h - 2 - BAR / 2;
        cx = sm.x + sm.w / 2;
        check(row >= 0 && db->sub_count == ROWS, "#43",
              "the submenu has its 40 rows");
        check(sm.y >= db->top_inset && sm.y + sm.h <= limit, "#43",
              "the submenu stays between the top inset and bottom limit");
        db_sub_view(db, rowh, &v);
        check(v.bar == BAR && BAR < rowh &&
              sm.h == room * rowh + 4 + 2 * BAR, "#43",
              "its panel holds the rows that fit between two bars, each "
              "lower than a row");
        check(!v.up && v.down && v.first == 0 && v.shown == room, "#43",
              "from the first row there are rows below and none above");
        check(tiku_trk_deskbar_menu_point(db, "Widget 00", &x, &y) &&
              y == rows_y + rowh / 2, "#43",
              "the first row lies under the upper bar");
        snprintf(label, sizeof label, "Widget %02d", v.shown);
        check(!tiku_trk_deskbar_menu_point(db, label, &x, &y), "#43",
              "a row out of sight has no point");

        /* Each bar has an arrowhead: the lower one in the text colour, the
         * upper one dimmed while no row is above. */
        tiku_trk_deskbar_draw(db, s);
        check(tiku_peek(s, cx, down_y) == TIKU_C_TEXT, "#43",
              "the lower bar's arrowhead is drawn in the text colour");
        check(tiku_peek(s, cx, up_y) != TIKU_C_TEXT &&
              tiku_peek(s, cx, up_y) != tiku_peek(s, sm.x + 6, up_y), "#43",
              "the upper bar's arrowhead is drawn dimmed");
        check(tiku_peek(s, cx - 3, down_y - 2) == TIKU_C_TEXT &&
              tiku_peek(s, cx - 3, down_y + 1) != TIKU_C_TEXT, "#43",
              "the lower arrowhead points down");
        check(tiku_peek(s, sm.x + 6, rows_y - 1) !=
                  tiku_peek(s, sm.x + 6, up_y) &&
              tiku_peek(s, sm.x + 6, rows_y + room * rowh) !=
                  tiku_peek(s, sm.x + 6, down_y), "#43",
              "a rule parts each bar from the rows");

        /* The pointer on a bar makes no row hot. */
        (void)tiku_trk_deskbar_motion(db, sm.x + 20, down_y);
        check(!tiku_trk_deskbar_hot_label(db, hot, sizeof hot), "#43",
              "the lower bar is not a hot row");
        (void)tiku_trk_deskbar_motion(db, sm.x + 20, up_y);
        check(!tiku_trk_deskbar_hot_label(db, hot, sizeof hot), "#43",
              "nor is the upper bar");
        (void)tiku_trk_deskbar_motion(db, sm.x + 20, rows_y + rowh / 2);
        check(tiku_trk_deskbar_hot_label(db, hot, sizeof hot) &&
              strcmp(hot, "Widget 00") == 0, "#43",
              "the first row is hot under the pointer");

        /* A bar is hit over its height and a reach past the panel's edge;
         * the rows start and end where the bars do. */
        check(db_sub_at(db, sm, rowh, sm.x + 20, sm.y - REACH) == DB_SUB_UP &&
              db_sub_at(db, sm, rowh, sm.x + 20, rows_y - 1) == DB_SUB_UP &&
              db_sub_at(db, sm, rowh, sm.x + 20, rows_y) == 0, "#43",
              "the upper bar is hit from its reach down to the first row");
        check(db_sub_at(db, sm, rowh, sm.x + 20, sm.y + sm.h + REACH - 1) ==
                  DB_SUB_DOWN &&
              db_sub_at(db, sm, rowh, sm.x + 20, rows_y + room * rowh) ==
                  DB_SUB_DOWN &&
              db_sub_at(db, sm, rowh, sm.x + 20, rows_y + room * rowh - 1) ==
                  room - 1, "#43",
              "the lower bar is hit from the last row down to its reach");
        check(db_sub_at(db, sm, rowh, sm.x + 20, sm.y - REACH - 1) == -1 &&
              db_sub_at(db, sm, rowh, sm.x + 20, sm.y + sm.h + REACH) == -1 &&
              db_sub_at(db, sm, rowh, sm.x - 1, up_y) == -1 &&
              db_sub_at(db, sm, rowh, sm.x + sm.w, down_y) == -1, "#43",
              "and not past the reach or beside the panel");

        /* A click on the dimmed upper bar scrolls nothing and keeps the
         * menu. */
        pick = click(db, sm.x + 20, up_y, 0u, 1);
        db_sub_view(db, rowh, &w);
        check(pick.what == TIKU_TRK_DB_NONE && w.first == 0 &&
              tiku_trk_deskbar_menu_open(db) && db->sub_of == row, "#43",
              "a click on the upper bar at the first row changes nothing");

        /* A click on the lower bar pages: the menu stays open, nothing is
         * picked, and the rows go on from the first one out of sight. */
        pick = click(db, sm.x + 20, down_y, 0u, 1);
        db_sub_view(db, rowh, &w);
        check(pick.what == TIKU_TRK_DB_NONE &&
              tiku_trk_deskbar_menu_open(db) && db->sub_of == row, "#43",
              "a click on the lower bar picks nothing and keeps the menu");
        check(w.up && w.first == v.shown && w.shown == room, "#43",
              "and shows the rows after the last one shown");
        check(db_sub_menu_rect(db, m, rowh).h == sm.h &&
              db_sub_menu_rect(db, m, rowh).y == sm.y, "#43",
              "in a panel of the same place and height");
        check(tiku_trk_deskbar_menu_point(db, label, &x, &y) &&
              y == rows_y + rowh / 2 &&
              !tiku_trk_deskbar_menu_point(db, "Widget 00", &x, &y), "#43",
              "the first row shown lies under the upper bar; row 0 has no "
              "point");
        check(!tiku_trk_deskbar_hot_label(db, hot, sizeof hot), "#43",
              "the bar stays under the pointer: no row is hot");
        tiku_trk_deskbar_draw(db, s);
        check(tiku_peek(s, cx, up_y) == TIKU_C_TEXT &&
              tiku_peek(s, cx - 3, up_y + 1) == TIKU_C_TEXT &&
              tiku_peek(s, cx - 3, up_y - 2) != TIKU_C_TEXT, "#43",
              "the upper arrowhead is in the text colour and points up");
        (void)tiku_trk_deskbar_motion(db, sm.x + 20, rows_y + rowh / 2);
        check(tiku_trk_deskbar_hot_label(db, hot, sizeof hot) &&
              strcmp(hot, label) == 0, "#43",
              "the first row shown is hot under the pointer");
        tiku_trk_deskbar_draw(db, s);
        check(tiku_peek(s, sm.x + 3, rows_y + 2) == TIKU_C_SELECT &&
              tiku_peek(s, sm.x + 3, up_y) != TIKU_C_SELECT &&
              tiku_peek(s, sm.x + 3, rows_y + rowh + 2) != TIKU_C_SELECT,
              "#43", "and is the one row painted selected");

        /* A click in the reach below the panel pages as one on the bar. */
        (void)open_widgets(db);
        pick = click(db, sm.x + 20, sm.y + sm.h + REACH - 1, 0u, 1);
        db_sub_view(db, rowh, &w);
        check(pick.what == TIKU_TRK_DB_NONE && w.first == room &&
              tiku_trk_deskbar_menu_open(db), "#43",
              "a click just below the panel pages down");
        pick = click(db, sm.x + 20, sm.y - REACH, 0u, 1);
        db_sub_view(db, rowh, &w);
        check(pick.what == TIKU_TRK_DB_NONE && w.first == 0 &&
              tiku_trk_deskbar_menu_open(db), "#43",
              "and one just above it pages up");

        /* Paging down from the top passes over no row and ends with the
         * last row above the lower bar; paging up returns to the top. */
        (void)open_widgets(db);
        memset(seen, 0, sizeof seen);
        for (gap = 0, end = 0, x = 0; x < ROWS; x++) {
            db_sub_view(db, rowh, &w);
            gap = gap || w.first > end;
            end = w.first + w.shown;
            for (i = w.first; i < w.first + w.shown && i < ROWS; i++) {
                seen[i]++;
            }
            if (!w.down) break;
            (void)click(db, sm.x + 20, down_y, 0u, 1);
        }
        for (ok = 1, i = 0; i < ROWS; i++) ok = ok && seen[i] >= 1;
        check(ok && !gap && x >= 2, "#43",
              "paging down shows each row, in three pages or more");
        check(w.up && !w.down && w.first + w.shown == ROWS &&
              w.shown == room, "#43",
              "the last page ends on the last row, with none below");
        check(tiku_trk_deskbar_menu_point(db, "Widget 39", &x, &y) &&
              y == rows_y + (room - 1) * rowh + rowh / 2, "#43",
              "the last row lies above the lower bar");
        tiku_trk_deskbar_draw(db, s);
        check(tiku_peek(s, cx, down_y) != TIKU_C_TEXT &&
              tiku_peek(s, cx, up_y) == TIKU_C_TEXT, "#43",
              "the lower arrowhead is dimmed there, the upper one not");
        memset(seen, 0, sizeof seen);
        for (gap = 0, end = ROWS, i = 0; i < ROWS; i++) {
            db_sub_view(db, rowh, &w);
            gap = gap || w.first + w.shown < end;
            end = w.first;
            for (x = w.first; x < w.first + w.shown && x < ROWS; x++) {
                seen[x]++;
            }
            if (!w.up) break;
            (void)click(db, sm.x + 20, up_y, 0u, 1);
        }
        for (ok = 1, x = 0; x < ROWS; x++) ok = ok && seen[x] >= 1;
        check(ok && !gap && i >= 2 && w.first == 0 && !w.up &&
              tiku_trk_deskbar_menu_open(db), "#43",
              "paging up shows each row and returns to the first");

        /* A step of one row, and the stop at each end.  The row that was
         * hot has moved from under the pointer and is hot no longer. */
        (void)tiku_trk_deskbar_motion(db, sm.x + 20, rows_y + rowh / 2);
        check(tiku_trk_deskbar_menu_scroll(db, 1) == 1 &&
              !tiku_trk_deskbar_hot_label(db, hot, sizeof hot), "#43",
              "a step down scrolls and leaves no row hot");
        db_sub_view(db, rowh, &w);
        check(w.up && w.down && w.first == 1 && w.shown == room, "#43",
              "by one row");
        check(tiku_trk_deskbar_menu_scroll(db, -5) == 1 &&
              tiku_trk_deskbar_menu_scroll(db, -1) == 0, "#43",
              "steps up stop at the first row");
        check(tiku_trk_deskbar_menu_scroll(db, 100) == 1 &&
              tiku_trk_deskbar_menu_scroll(db, 1) == 0, "#43",
              "steps down stop at the last");
        db_sub_view(db, rowh, &w);
        check(!w.down && w.first == ROWS - room, "#43",
              "with the last row in view");
        (void)tiku_trk_deskbar_menu_scroll(db, -1);
        db_sub_view(db, rowh, &w);
        check(w.up && w.down && w.first == ROWS - room - 1 &&
              !tiku_trk_deskbar_menu_point(db, "Widget 39", &x, &y), "#43",
              "a step before the end the last row is out of sight");

        /* The rows painted are the rows shown: the one long label is
         * drawn in its own row and not in the row above it. */
        (void)open_widgets(db);
        (void)tiku_trk_deskbar_motion(db, 0, 0);
        (void)tiku_trk_deskbar_menu_show(db, "Widget 20");
        db_sub_view(db, rowh, &w);
        ok = w.up && w.first == 20 - room + 1 &&
             tiku_trk_deskbar_menu_point(db, "Widget 20", &x, &y) &&
             y == rows_y + (room - 1) * rowh + rowh / 2;
        tiku_trk_deskbar_draw(db, s);
        for (gap = 0, end = 0, i = cx; i < sm.x + sm.w - 4; i++) {
            for (x = y - rowh / 2 + 2; x < y + rowh / 2 - 2; x++) {
                gap += tiku_peek(s, i, x) == TIKU_C_TEXT;
                end += tiku_peek(s, i, x - rowh) == TIKU_C_TEXT;
            }
        }
        check(ok && gap > 0 && end == 0, "#43",
              "a row below the ones shown becomes the last, painted in "
              "its place");
        (void)tiku_trk_deskbar_menu_show(db, "Widget 02");
        db_sub_view(db, rowh, &w);
        check(w.first == 2 &&
              tiku_trk_deskbar_menu_point(db, "Widget 02", &x, &y) &&
              y == rows_y + rowh / 2, "#43",
              "a row above the ones shown becomes the first");

        /* Each row can be brought into view and chosen. */
        for (ok = 1, i = 0; i < ROWS; i++) {
            int j = (i * 17) % ROWS;    /* not in order */

            (void)open_widgets(db);
            (void)tiku_trk_deskbar_menu_scroll(db, (i * 7) % ROWS);
            snprintf(label, sizeof label, "Widget %02d", j);
            snprintf(command, sizeof command, "widget:%02d", j);
            (void)tiku_trk_deskbar_menu_show(db, label);
            if (!tiku_trk_deskbar_menu_point(db, label, &x, &y) ||
                y < rows_y || y >= rows_y + room * rowh) {
                ok = 0;
                continue;
            }
            pick = click(db, x, y, 0u, 1);
            ok = ok && pick.what == TIKU_TRK_DB_LAUNCH_APP &&
                 strcmp(pick.path, command) == 0 &&
                 !tiku_trk_deskbar_menu_open(db);
        }
        check(ok, "#43", "each row can be shown and chosen");
        (void)open_widgets(db);
        check(tiku_trk_deskbar_menu_show(db, "Widget 03") == 0 &&
              tiku_trk_deskbar_menu_show(db, "No such row") == 0, "#43",
              "showing a row in view, or none, scrolls nothing");

        /* A submenu opens from its first row each time, and one that
         * fits has no bar and no reach. */
        (void)tiku_trk_deskbar_menu_scroll(db, 9);
        (void)open_widgets(db);
        db_sub_view(db, rowh, &w);
        check(w.first == 0 && !w.up, "#43",
              "a scrolled submenu opened again starts at its first row");
        (void)tiku_trk_deskbar_menu_scroll(db, 9);
        for (i = 0; i < db->leaf_count; i++) {
            if (db->leaf[i].kind == TIKU_TRK_DB_ITEM_EXPAND &&
                db->leaf[i].expand == TIKU_TRK_DB_EXPAND_SETTINGS) {
                db_open_sub(db, i);
            }
        }
        db_sub_view(db, rowh, &w);
        sm = db_sub_menu_rect(db, m, rowh);
        check(db->sub_count > 0 && db->sub_count < room && w.bar == 0 &&
              !w.up && !w.down && w.first == 0 &&
              w.shown == db->sub_count &&
              sm.h == db->sub_count * rowh + 4, "#43",
              "a submenu that fits shows each row and no bar");
        check(db_sub_at(db, sm, rowh, sm.x + 20, sm.y + 2) == 0 &&
              db_sub_at(db, sm, rowh, sm.x + 20, sm.y + sm.h - 3) ==
                  db->sub_count - 1 &&
              db_sub_at(db, sm, rowh, sm.x + 20, sm.y - 1) == -1 &&
              db_sub_at(db, sm, rowh, sm.x + 20, sm.y + sm.h) == -1, "#43",
              "its rows fill the panel and nothing is hit outside it");
        check(tiku_trk_deskbar_menu_scroll(db, 3) == 0, "#43",
              "and does not scroll");
        tiku_trk_deskbar_free(db);
    }
    tiku_surface_free(s);
}

/** @brief A submenu one row longer than the screen holds without bars
 *         scrolls, and one that fits it does not (Stomme#43). */
static void
submenu_at_the_limit(void)
{
    tiku_surface_t *s = tiku_surface_new(1024, 400, TIKU_C_BACKDROP);
    int extra;

    printf("\na submenu at the screen's limit (Stomme#43)\n");
    for (extra = 0; extra < 2; extra++) {
        tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_TOP, 1);
        db_sub_view_t v;
        char label[32], command[32];
        int i, rowh, fit;

        tiku_trk_deskbar_set_top_inset(db, 22);
        tiku_trk_deskbar_draw(db, s);
        rowh = db_menu_rowh(db);
        fit = (400 - 22 - 4) / rowh;
        for (i = 0; i < fit + extra; i++) {
            snprintf(label, sizeof label, "Widget %02d", i);
            snprintf(command, sizeof command, "widget:%02d", i);
            (void)tiku_trk_deskbar_add_app_in(db, TIKU_TRK_DB_GROUP_WIDGETS,
                                              label, command, "");
        }
        (void)open_widgets(db);
        db_sub_view(db, rowh, &v);
        if (extra == 0) {
            check(db->sub_count == fit && v.bar == 0 && v.shown == fit,
                  "#43", "a submenu of the rows that fit has no bar");
        } else {
            check(db->sub_count == fit + 1 && v.bar > 0 && v.down &&
                  v.shown == (400 - 22 - 4 - 2 * DB_SUB_BAR_H) / rowh &&
                  v.shown < fit, "#43",
                  "one row more gives it bars and fewer rows shown");
        }
        tiku_trk_deskbar_free(db);
    }
    tiku_surface_free(s);
}

/** @brief The replicants toggle of a Settings submenu that scrolls: the
 *         click relabels its row and leaves the rows where they were
 *         (Stomme#43). */
static void
scrolled_toggle(void)
{
    tiku_surface_t *s = tiku_surface_new(1024, 150, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_TOP, 1);
    tiku_trk_db_pick_t pick;
    db_sub_view_t v, w;
    int i, x, y, rowh, shown_before;

    printf("\nthe replicants toggle in a scrolled submenu (Stomme#43)\n");
    tiku_trk_deskbar_set_top_inset(db, 22);
    tiku_trk_deskbar_draw(db, s);
    tiku_trk_deskbar_open_menu(db);
    for (i = 0; i < db->leaf_count; i++) {
        if (db->leaf[i].kind == TIKU_TRK_DB_ITEM_EXPAND &&
            db->leaf[i].expand == TIKU_TRK_DB_EXPAND_SETTINGS) {
            db_open_sub(db, i);
        }
    }
    rowh = db_menu_rowh(db);
    shown_before = db->settings.show_replicants;
    db_sub_view(db, rowh, &v);
    check(v.down && v.bar > 0 && v.shown < db->sub_count, "#43",
          "the Settings submenu scrolls on a 150 pixel screen");
    check(tiku_trk_deskbar_menu_show(db, "replicants") == 1 &&
          tiku_trk_deskbar_menu_point(db, "replicants", &x, &y), "#43",
          "its last row, the toggle, is brought into view");
    db_sub_view(db, rowh, &v);
    pick = click(db, x, y, 0u, 1);
    db_sub_view(db, rowh, &w);
    check(pick.what == TIKU_TRK_DB_TOGGLE_REPLICANTS &&
          db->settings.show_replicants != shown_before &&
          tiku_trk_deskbar_menu_open(db), "#43",
          "the click toggles and keeps the menu open");
    check(v.first > 0 && w.first == v.first, "#43",
          "with the rows where they were");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);

    /* A screen with no room for a row between the bars: the panel shows
     * one, and paging reaches the last row. */
    s = tiku_surface_new(1024, 70, TIKU_C_BACKDROP);
    db = fixture(s, TIKU_TRK_DB_TOP, 1);
    tiku_trk_deskbar_set_top_inset(db, 22);
    tiku_trk_deskbar_draw(db, s);
    tiku_trk_deskbar_open_menu(db);
    for (i = 0; i < db->leaf_count; i++) {
        if (db->leaf[i].kind == TIKU_TRK_DB_ITEM_EXPAND &&
            db->leaf[i].expand == TIKU_TRK_DB_EXPAND_SETTINGS) {
            db_open_sub(db, i);
        }
    }
    rowh = db_menu_rowh(db);
    for (x = 1, i = 0; i < db->sub_count; i++) {
        db_sub_view(db, rowh, &v);
        x = x && v.shown == 1 && v.first == i;
        if (!v.down) break;
        (void)db_sub_page(db, 1);
    }
    check((70 - 22 - 4 - 2 * DB_SUB_BAR_H) / rowh < 1 && x &&
          v.first + v.shown == db->sub_count, "#43",
          "a panel that scrolls shows one row at least");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief A menu row's icon: nothing drawn, but the menu lays out an icon
 *  column for it. */
static int
no_icon(void *context, tiku_surface_t *s, const tiku_trk_db_item_t *item,
        int x, int y, int size)
{
    (void)context; (void)s; (void)item; (void)x; (void)y; (void)size;
    return 0;
}

/** @brief The leaf menu and a submenu widen to their labels: an expanding
 *  row's label ends clear of the submenu arrow, and a long application
 *  name fits its submenu row (Stomme#23). */
static void
menus_fit_labels(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_TOP, 2);
    const tiku_font_t *f = tiku_font_plain();
    int rowh = f->height + 6, th = rowh / 2, arrow;
    tiku_rect_t m, sm;
    static const char group[] = "Graphics & Design and Tools";
    static const char name[] = "An Application With A Long Name Indeed";

    printf("\nmenus as wide as their labels (Stomme#23)\n");
    if ((th & 1) == 0) th--;
    if (th < 5) th = 5;
    arrow = 8 + th / 2 + 1;
    tiku_trk_deskbar_set_menu_icon_painter(db, no_icon, NULL);
    db->leaf_count = 2;
    db->leaf[0].kind = TIKU_TRK_DB_ITEM_ROW;
    strcpy(db->leaf[0].label, "Find");
    db->leaf[1].kind = TIKU_TRK_DB_ITEM_EXPAND;
    strcpy(db->leaf[1].label, group);
    m = db_leaf_menu_rect(db, rowh, db->leaf_count);
    check(m.x + 2 + 8 + 20 + tiku_text_width(f, group) + 6 <= m.x + m.w - arrow,
          "#23", "an expanding row's label ends clear of its arrow");
    check(m.x >= 0 && m.x + m.w <= 1000, "#23", "and the menu stays on screen");
    db->leaf[1].kind = TIKU_TRK_DB_ITEM_ROW;
    strcpy(db->leaf[1].label, "Shut down...");
    check(db_leaf_menu_rect(db, rowh, db->leaf_count).w == 176, "#23",
          "short labels keep the menu at its least width");
    db->sub_count = 1;
    db->sub_of = 0;
    strcpy(db->sub[0].label, name);
    sm = db_sub_menu_rect(db, m, rowh);
    check(sm.x + 2 + 8 + 20 + tiku_text_width(f, name) + 4 <= sm.x + sm.w - 2,
          "#23", "a long name fits its submenu row");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-066: a hidden top dock keeps its sliver below the global bar. */
static void
hidden_top_dock(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_TOP, 2);
    tiku_rect_t f;

    printf("\na hidden bar under the global menu bar (D-066)\n");
    tiku_trk_deskbar_set_top_inset(db, 20);
    tiku_trk_deskbar_set_autohide(db, 1);
    (void)tiku_trk_deskbar_pointer(db, 500, 300);
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    check(f.y == 20 && f.h == TIKU_TRK_DB_SLIVER, "D-066",
          "a top dock's sliver sits at the top inset");
    check(tiku_trk_deskbar_pointer(db, 500, 1) == 0 &&
          !tiku_trk_deskbar_shown(db), "Stomme#35",
          "a pointer above the top inset does not reveal a hidden top dock");
    check(tiku_trk_deskbar_pointer(db, 500, 22) == 1 &&
          tiku_trk_deskbar_shown(db), "Stomme#35",
          "touching the top dock's sliver below the top inset reveals it");
    (void)tiku_trk_deskbar_pointer(db, 500, 300);
    tiku_trk_deskbar_set_dock(db, TIKU_TRK_DB_BOTTOM);
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    check(f.y + f.h == 680 && f.h == TIKU_TRK_DB_SLIVER, "D-066",
          "a bottom dock's sliver sits on the bottom edge");
    tiku_trk_deskbar_set_dock(db, TIKU_TRK_DB_RIGHT_EXPANDED);
    (void)tiku_trk_deskbar_pointer(db, 500, 300);
    tiku_trk_deskbar_draw(db, s);
    check(!tiku_trk_deskbar_shown(db) &&
          tiku_trk_deskbar_pointer(db, 999, 80) == 1 &&
          tiku_trk_deskbar_shown(db), "Stomme#35",
          "touching the right sliver reveals the bar");
    check(tiku_trk_deskbar_pointer(db, 920, 80) == 0 &&
          tiku_trk_deskbar_shown(db), "Stomme#35",
          "moving inward into the bar width before redraw keeps it shown");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-204, D-205: the recessed tray well sits between the leaf button
 *         and the application list, with a dotted drag grip on the outer
 *         edge; secondary clicks on replicants open the clock menu while
 *         secondary clicks on the status row beside the clock do not. */
static void
tray_rows(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 2);
    tiku_rect_t f, well, grip, cl;
    int which = -1;

    printf("\nthe recessed tray well above the app list (D-204, D-205)\n");
    (void)tiku_trk_deskbar_add_replicant(db, "one", "/sys/one");
    (void)tiku_trk_deskbar_add_replicant(db, "two", "/sys/two");
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    well = db_tray_well_rect(db);
    grip = tiku_trk_deskbar_grip_rect(db);
    cl = db_clock_rect(db);
    check(well.y > f.y + db_leaf_row() && well.y + well.h < db_list_y(db),
          "D-204", "the recessed tray well sits below the leaf and above the app list");
    check(grip.x >= well.x + well.w && grip.x + grip.w <= f.x + f.w &&
          grip.y == well.y && grip.h == well.h, "D-204",
          "the dotted drag grip sits along the outer edge beside the tray well");
    check(tiku_trk_deskbar_drop_at(db, well.x + 20, well.y + 4, &which) ==
          TIKU_TRK_DB_DROP_TRAY, "D-204",
          "a drop on the tray well is a subscription");
    (void)click(db, well.x + 20, well.y + well.h - WELL_BORDER - TRAY_ROW / 2,
                0u, 3);
    check(db->clock_menu_open, "D-205",
          "a secondary click on a replicant row opens the clock menu");
    tiku_trk_deskbar_close_calendar(db);
    (void)click(db, cl.x - 3, cl.y + cl.h / 2, 0u, 3);
    check(cl.x - 3 > well.x + WELL_BORDER && !db->clock_menu_open, "D-205",
          "a secondary click on the status row beside the clock does not");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief The tray well holds the tray icons and the clock and no other
 *         control: where each sits down a side and along an edge, and how
 *         wide the well along an edge is with either, both or neither. */
static void
tray_layout(void)
{
    tiku_surface_t *s = tiku_surface_new(1000, 680, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 2);
    tiku_trk_deskbar_settings_t st;
    tiku_rect_t f, well, cl, ti;
    int icons_w, clock_w;

    printf("\nthe tray well's icons and clock\n");
    check(db_status_row() == db_clock_row() && db_status_row() >= 20,
          "D-204", "the status row is as tall as the clock row");
    (void)tiku_trk_deskbar_trayicon_set(db, 1, "t", "application", "",
                                        "a tip");
    tiku_trk_deskbar_draw(db, s);
    well = db_tray_well_rect(db);
    cl = db_clock_rect(db);
    ti = tiku_trk_deskbar_trayicon_rect(db, 0);
    check(ti.w > 0 && ti.x == well.x + WELL_BORDER + 3 &&
          ti.y >= well.y + WELL_BORDER &&
          ti.y + ti.h <= well.y + WELL_BORDER + db_status_row(), "D-204",
          "down a side the first tray icon begins the status row");
    check(cl.w > 0 && ti.x + ti.w <= cl.x &&
          cl.x + cl.w == well.x + well.w - WELL_BORDER, "D-204",
          "and the clock ends it, at the well's right");
    /* A clock wider than the row keeps to the row. */
    tiku_trk_deskbar_settings_default(&st);
    st.show_seconds = 1;
    st.show_day_of_week = 1;
    st.show_timezone = 1;
    tiku_trk_deskbar_apply_settings(db, &st);
    tiku_trk_deskbar_set_width(db, TIKU_TRK_DB_MIN_W);
    (void)tiku_trk_deskbar_trayicon_remove(db, 1, "t");
    tiku_trk_deskbar_draw(db, s);
    well = db_tray_well_rect(db);
    cl = db_clock_rect(db);
    check(db_vclock_w(db) > well.w - 2 * WELL_BORDER - 3 &&
          cl.x == well.x + WELL_BORDER + 3 &&
          cl.x + cl.w == well.x + well.w - WELL_BORDER, "D-204",
          "a clock wider than the row begins three pixels inside the well");

    /* Along an edge: the icons, a gap, the clock. */
    tiku_trk_deskbar_settings_default(&st);
    tiku_trk_deskbar_apply_settings(db, &st);
    (void)tiku_trk_deskbar_trayicon_set(db, 1, "t", "application", "",
                                        "a tip");
    tiku_trk_deskbar_set_dock(db, TIKU_TRK_DB_TOP);
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    well = db_tray_well_rect(db);
    cl = db_clock_rect(db);
    ti = tiku_trk_deskbar_trayicon_rect(db, 0);
    icons_w = db_trayicons_w(db);
    clock_w = db_hclock_w(db);
    check(icons_w > 0 && clock_w > 0 &&
          well.w == icons_w + 4 + clock_w + 2 * WELL_BORDER + 2 &&
          well.x + well.w == f.x + f.w - GRIP_W - 4, "DB-033",
          "along an edge the well is as wide as its icons, a gap and the "
          "clock, and ends at the drag grip");
    check(ti.x == well.x + WELL_BORDER + 2 && ti.x + ti.w <= cl.x &&
          cl.x + cl.w == well.x + well.w - WELL_BORDER, "DB-033",
          "the icons come first and the clock last");
    (void)tiku_trk_deskbar_trayicon_remove(db, 1, "t");
    tiku_trk_deskbar_draw(db, s);
    well = db_tray_well_rect(db);
    check(well.w == clock_w + 2 * WELL_BORDER + 2, "DB-033",
          "with the clock alone the well is the clock's width");
    st.show_clock = 0;
    tiku_trk_deskbar_apply_settings(db, &st);
    tiku_trk_deskbar_draw(db, s);
    well = db_tray_well_rect(db);
    check(well.w == 0 && db_clock_rect(db).w == 0 &&
          db_hstrip_right(db) == f.x + f.w - GRIP_W - 4 - 4, "DB-033",
          "with neither the well is empty and the buttons reach the grip");
    (void)tiku_trk_deskbar_trayicon_set(db, 1, "t", "application", "",
                                        "a tip");
    tiku_trk_deskbar_draw(db, s);
    well = db_tray_well_rect(db);
    ti = tiku_trk_deskbar_trayicon_rect(db, 0);
    check(well.w == icons_w + 2 * WELL_BORDER + 2 &&
          ti.x == well.x + WELL_BORDER + 2 &&
          ti.x + ti.w <= well.x + well.w - WELL_BORDER, "DB-033",
          "with the icons alone the well is their width");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief D-206: the down arrow sits at the list's bottom and clicks in the
 *         tray well above do not scroll the list. */
static void
down_arrow(void)
{
    tiku_surface_t *s = tiku_surface_new(400, 150, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 8);
    tiku_rect_t f;
    int top, lb, cx;

    printf("\nthe list's down arrow (D-206)\n");
    (void)tiku_trk_deskbar_add_replicant(db, "one", "/sys/one");
    tiku_trk_deskbar_draw(db, s);
    f = tiku_trk_deskbar_frame(db);
    top = db_tray_top(db);
    lb = db_list_bottom(db);
    cx = f.x + f.w / 2;
    check(tiku_trk_deskbar_scrollable(db) &&
          tiku_peek(s, cx, lb - 5) == TIKU_C_TEXT, "D-206",
          "the down arrow is drawn at the list's bottom");
    (void)click(db, cx, top + WELL_BORDER + db_status_row() + 4, 0u, 1);
    check(tiku_trk_deskbar_scroll_at(db) == 0, "D-206",
          "a click on a replicant row inside the tray well does not scroll the list");
    (void)tiku_trk_deskbar_scroll(db, -5);
    (void)click(db, cx, lb - 4, 0u, 1);
    check(tiku_trk_deskbar_scroll_at(db) == 1, "D-206",
          "a click just above the list's bottom does");
    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

/** @brief Record the icon size requested by Deskbar menu drawing. */
static int
record_icon(void *context, tiku_surface_t *s, const tiku_trk_db_item_t *item,
            int x, int y, int size)
{
    int *seen = context;

    (void)s;
    (void)item;
    (void)x;
    (void)y;
    *seen = size;
    return 1;
}

/** @brief Independent menu icon and font size scale row height, painted icon
 *         size, click hit-testing, and vertical screen clamping. */
static void
menu_icon_and_font_sizes(void)
{
    tiku_surface_t *s = tiku_surface_new(1024, 600, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_RIGHT_EXPANDED, 1);
    tiku_trk_deskbar_settings_t set;
    tiku_trk_db_pick_t pick;
    tiku_rect_t m, sm;
    int seen_size = 0, x = 0, y = 0, base_rowh, rowh24, rowh32;

    printf("\nmenu icon and font size preferences\n");
    tiku_trk_deskbar_set_top_inset(db, 21);
    tiku_trk_deskbar_set_menu_icon_painter(db, record_icon, &seen_size);
    tiku_trk_deskbar_draw(db, s);

    tiku_trk_deskbar_settings_default(&set);
    set.font_size = 12;
    set.menu_icon_size = 16;
    set.menu_font_size = 0;
    tiku_trk_deskbar_apply_settings(db, &set);
    base_rowh = db_menu_rowh(db);

    /* Changing menu_font_size enlarges the menu without changing UI font. */
    set.menu_font_size = 16;
    tiku_trk_deskbar_apply_settings(db, &set);
    check(tiku_font_size() == 12 && db_menu_font(db) == tiku_font_at(16) &&
          db_menu_rowh(db) > base_rowh, "DB-MENU",
          "menu font size scales menu rows independently of the UI font");

    /* 24 px menu icons enlarge rows, paint at 24 px, and hit-test accurately. */
    set.menu_icon_size = 24;
    set.menu_font_size = 14;
    tiku_trk_deskbar_apply_settings(db, &set);
    rowh24 = db_menu_rowh(db);
    check(rowh24 == 28, "DB-MENU", "24 px menu icons yield 28 px menu rows");
    tiku_trk_deskbar_open_menu(db);
    tiku_trk_deskbar_draw(db, s);
    check(seen_size == 24, "DB-MENU",
          "menu icon painter receives the configured 24 px size");
    check(tiku_trk_deskbar_menu_point(db, "Settings", &x, &y), "DB-MENU",
          "Settings row resolves using the sized row pitch");
    pick = click(db, x, y, 0u, 1);
    check(pick.what == TIKU_TRK_DB_NONE && db->sub_of >= 0 && db->sub_count > 0,
          "DB-MENU", "clicking Settings at 24 px opens its submenu");
    seen_size = 0;
    tiku_trk_deskbar_draw(db, s);
    check(seen_size == 24, "DB-MENU",
          "submenu icon painter also receives the 24 px size");
    m = db_leaf_menu_rect(db, rowh24, db->leaf_count);
    sm = db_sub_menu_rect(db, m, rowh24);
    pick = click(db, sm.x + 8, sm.y + 2 + rowh24 / 2, 0u, 1);
    check(pick.what == TIKU_TRK_DB_PREFERENCES, "DB-MENU",
          "clicking the first submenu row at 24 px picks Deskbar preferences");

    /* 32 px menu icons clamp a tall leaf menu inside the 600 px screen. */
    set.menu_icon_size = 32;
    set.menu_font_size = 16;
    tiku_trk_deskbar_apply_settings(db, &set);
    rowh32 = db_menu_rowh(db);
    check(rowh32 == 36, "DB-MENU", "32 px menu icons yield 36 px menu rows");
    tiku_trk_deskbar_open_menu(db);
    db->leaf_count = 15;
    for (int i = 0; i < db->leaf_count; i++) {
        db->leaf[i].kind = TIKU_TRK_DB_ITEM_ROW;
        db->leaf[i].command = TIKU_TRK_DB_FIND;
        snprintf(db->leaf[i].label, sizeof db->leaf[i].label, "Item %d", i);
    }
    m = db_leaf_menu_rect(db, rowh32, db->leaf_count);
    check(m.y >= db->top_inset && m.y + m.h <= s->h, "DB-MENU",
          "a tall 32 px leaf menu clamps inside the screen height");

    tiku_trk_deskbar_free(db);
    tiku_surface_free(s);
}

int
main(void)
{
    tiku_surface_t *s = tiku_surface_new(800, 600, TIKU_C_BACKDROP);
    tiku_trk_deskbar_t *db = fixture(s, TIKU_TRK_DB_LEFT_EXPANDED, 1);
    strcpy(db->tip, "Application name"); db->tip_y = 100;
    tiku_fill(s, (tiku_rect_t){0, 0, 800, 600}, TIKU_C_BACKDROP);
    db_draw_tip(db, s);
    tiku_rect_t f = db->frame;
    int outside = 0;
    for (int y = 100; y < 125; y++)
        for (int x = f.x + f.w + 2; x < f.x + f.w + 150; x++)
            outside += tiku_peek(s, x, y) != TIKU_C_BACKDROP;
    check(outside > 20, "D-211", "left-docked tooltip appears beside the bar");
    db->calendar_open = 1; db->calendar_year = 2026; db->calendar_month = 5;
    tiku_rect_t cal = db_calendar_rect(db);
    db_draw_calendar(db, s, tiku_font_plain(), tiku_font_bold(), TIKU_C_TEXT);
    check(tiku_peek(s, cal.x + 8, cal.y + 10) == TIKU_C_TEXT,
          "D-076", "calendar month stepper has a visible arrow");
    db->calendar_open = 0;
    db->menu_open = 1; db->dragging = 1;
    db->leaf_count = 1; db->leaf[0].kind = TIKU_TRK_DB_ITEM_ROW;
    db->leaf[0].command = TIKU_TRK_DB_FIND;
    strcpy(db->leaf[0].label, "Find");
    db->menu_seen = 1; db->motion_now = 100000000;
    db_draw_leaf_menu(db, s, tiku_font_plain());
    tiku_rect_t menu = db_leaf_menu_rect(db, tiku_font_plain()->height + 6, 1);
    int bright = 0;
    for (int y = menu.y + 3; y < menu.y + menu.h - 3; y++)
        for (int x = menu.x + 8; x < menu.x + menu.w - 8; x++)
            bright += tiku_peek(s, x, y) == TIKU_C_TEXT;
    check(bright == 0, "D-210", "fixed menu action is dimmed during a drag");
    tiku_trk_deskbar_free(db); tiku_surface_free(s);
    scrolled_list();
    window_row_drop();
    left_dock_popups();
    bottom_dock_menu();
    horizontal_dock_submenu();
    long_submenu();
    submenu_at_the_limit();
    scrolled_toggle();
    menus_fit_labels();
    hidden_top_dock();
    tray_rows();
    tray_layout();
    down_arrow();
    menu_icon_and_font_sizes();
    printf("\n%s: %d failure(s)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
