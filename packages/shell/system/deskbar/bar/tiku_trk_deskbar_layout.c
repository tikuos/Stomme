/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_deskbar_layout.c - where the bar's parts go (the list, the tray
 * and its icons, the theme switch), the leaf menu's programs, and opening
 * and closing the bar's popups.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_trk_deskbar_private.h"

/**
 * @brief The height in pixels the application list wants: a team row per
 *        team, plus a window row per window of each expanded team, each
 *        with its seam.
 */
int
db_list_rows(const tiku_trk_deskbar_t *db)
{
    int i, h = 0;
    int team_h = (db->settings.icon_size + 4 > db_team_row())
                     ? db->settings.icon_size + 4 : db_team_row();

    for (i = 0; i < db->team_count; i++) {
        h += team_h + SEAM;
        if (db->teams[i].expanded) {
            h += db->teams[i].win_count * (db_win_row() + SEAM);
        }
    }
    return h;
}

/** @brief Height of the primary status row inside the recessed tray well. */
int
db_status_row(void)
{
    int h = db_clock_row();

    return (h > SWITCH_H + 8) ? h : SWITCH_H + 8;
}

/** @brief Height of the Deskbar widget action button row on side docks. */
int
db_action_row(void)
{
    int h = tiku_font_plain()->height + 8;

    return (h > 22) ? h : 22;
}

/** @brief Whether @p dock sits against the left screen edge. */
static int
dock_left(tiku_trk_db_dock_t dock)
{
    return dock == TIKU_TRK_DB_LEFT_EXPANDED || dock == TIKU_TRK_DB_LEFT_MINI;
}

/** @brief Where the recessed tray well starts: directly under the leaf
 *         button on side docks, or inset along a horizontal bar. */
int
db_tray_top(const tiku_trk_deskbar_t *db)
{
    if (!tiku_trk_deskbar_vertical(db->dock)) {
        return db->frame.y + 3;
    }
    return db->frame.y + db_leaf_row() + 6;
}

/** @brief Where the tray strip ends before the separator above the list. */
int
db_tray_bottom(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t well = db_tray_well_rect(db);

    if (!tiku_trk_deskbar_vertical(db->dock)) {
        return db->frame.y + db->frame.h - 3;
    }
    return well.y + well.h + 2;
}

/** @brief Where the application list starts: below the tray strip, the
 *         widget action row, and its lower groove on side docks. */
int
db_list_y(const tiku_trk_deskbar_t *db)
{
    if (!tiku_trk_deskbar_vertical(db->dock)) {
        return db->frame.y + 2;
    }
    return db_tray_bottom(db) + TRAY_GROOVE + 2 + db_action_row() + 2 +
           TRAY_GROOVE + 2;
}

/** @brief Alias for the tray's top coordinate. */
int
db_tray_y(const tiku_trk_deskbar_t *db)
{
    return db_tray_top(db);
}

/** @brief The width tray icon @p t takes: the icon, its text, the gap. */
static int
icon_cell_w(const tiku_trk_trayicon_t *t)
{
    int w = 16 + ICON_GAP;

    if (t->text[0] != '\0') {
        w += 3 + tiku_text_width(tiku_font_plain(), t->text);
    }
    return w;
}

/**
 * @brief Where tray icon @p i goes in a strip starting at @p x0, @p y0 and
 *        @p w wide: left to right, a new row where the next would not fit.
 * @return its box (empty for no such icon), and the rows all of them take
 *         into @p rows when given.
 */
static tiku_rect_t
icon_place(const tiku_trk_deskbar_t *db, int x0, int y0, int w, int i,
           int *rows)
{
    tiku_rect_t at = { 0, 0, 0, 0 };
    int x = x0, y = y0, n = db->trayicon_count > 0;

    for (int k = 0; k < db->trayicon_count; k++) {
        int cw = icon_cell_w(&db->trayicons[k]);

        if (x > x0 && x + cw - ICON_GAP > x0 + w) {
            x = x0;
            y += ICON_ROW;
            n++;
        }
        if (k == i) {
            at = (tiku_rect_t){ x, y, cw - ICON_GAP, ICON_ROW };
        }
        x += cw;
    }
    if (rows != NULL) {
        *rows = n;
    }
    return at;
}

/** @brief The width all the tray icons take in one row. */
int
db_trayicons_w(const tiku_trk_deskbar_t *db)
{
    int w = 0;

    for (int k = 0; k < db->trayicon_count; k++) {
        w += icon_cell_w(&db->trayicons[k]);
    }
    return w;
}

/** @brief How many replicant rows the tray shows: none while the
 *         replicants are hidden (DB-007). */
int
db_tray_rows(const tiku_trk_deskbar_t *db)
{
    return db->settings.show_replicants ? db->tray_count : 0;
}

/** @brief Horizontal bounds of the recessed tray well on side docks,
 *         independent of well height. */
static void
db_well_xbounds(const tiku_trk_deskbar_t *db, int *wx, int *ww)
{
    int w = tiku_trk_deskbar_width(db) - 7 - GRIP_W;

    if (w < 24) {
        w = 24;
    }
    *wx = dock_left(db->dock) ? db->frame.x + 2 + GRIP_W + 2
                              : db->frame.x + 3;
    *ww = w;
}

/**
 * @brief Place tray icon @p i inside a side-dock recessed tray well.
 *
 * Icons fill the primary status row between the theme switch and the clock
 * first; icons that do not fit wrap onto full-width rows below inside the
 * same well.  When @p extra_rows is non-NULL it receives the count of
 * wrapped rows below the primary status row.
 */
static tiku_rect_t
icon_place_vertical(const tiku_trk_deskbar_t *db, int i, int *extra_rows)
{
    tiku_rect_t at = { 0, 0, 0, 0 };
    int wx, ww, well_top, status_h;
    int row0_x0, row0_x1, row0_y;
    int full_x0, full_w, row1_y;
    int row = 0, x, y;

    db_well_xbounds(db, &wx, &ww);
    well_top = db_tray_top(db);
    status_h = db_status_row();
    row0_x0 = wx + WELL_BORDER + 3 + SWITCH_W + 4;
    row0_x1 = wx + ww - WELL_BORDER - db_vclock_w(db) - 2;
    row0_y = well_top + WELL_BORDER + (status_h - ICON_ROW) / 2;
    full_x0 = wx + WELL_BORDER + 3;
    full_w = ww - 2 * WELL_BORDER - 6;
    if (full_w < 16) {
        full_w = 16;
    }
    row1_y = well_top + WELL_BORDER + status_h;

    x = row0_x0;
    y = row0_y;
    for (int k = 0; k < db->trayicon_count; k++) {
        int cw = icon_cell_w(&db->trayicons[k]);
        int iw = cw - ICON_GAP;

        if (row == 0 && x + iw > row0_x1) {
            row = 1;
            x = full_x0;
            y = row1_y;
        } else if (row > 0 && x > full_x0 && x + iw > full_x0 + full_w) {
            row++;
            x = full_x0;
            y += ICON_ROW;
        }
        if (k == i) {
            at = (tiku_rect_t){ x, y, iw, ICON_ROW };
        }
        x += cw;
    }
    if (extra_rows != NULL) {
        *extra_rows = row;
    }
    return at;
}

/** @brief Extra tray height below the primary status row: wrapped icon rows
 *         (down a side edge only) plus shown replicant rows. */
int
db_tray_h(const tiku_trk_deskbar_t *db)
{
    int extra_rows = 0;

    if (tiku_trk_deskbar_vertical(db->dock)) {
        (void)icon_place_vertical(db, -1, &extra_rows);
    }
    return extra_rows * ICON_ROW + db_tray_rows(db) * TRAY_ROW;
}

/** @brief Bounding box of the recessed tray well holding the switch, clock,
 *         application tray icons, and replicants. */
tiku_rect_t
db_tray_well_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t r = { 0, 0, 0, 0 };

    if (db == NULL) {
        return r;
    }
    if (tiku_trk_deskbar_vertical(db->dock)) {
        int wx, ww;

        db_well_xbounds(db, &wx, &ww);
        r.x = wx;
        r.y = db_tray_top(db);
        r.w = ww;
        r.h = db_status_row() + db_tray_h(db) + 2 * WELL_BORDER;
    } else {
        int icons_w = db_trayicons_w(db);
        int clock_w = db_hclock_w(db);
        int content_w = icons_w + (icons_w > 0 ? 4 : 0) + SWITCH_W + 6 +
                        clock_w;

        r.w = content_w + 2 * WELL_BORDER + 2;
        r.x = db->frame.x + db->frame.w - GRIP_W - 4 - r.w;
        r.y = db->frame.y + 3;
        r.h = (db->frame.h > 6) ? db->frame.h - 6 : 0;
    }
    return r;
}

tiku_rect_t
tiku_trk_deskbar_grip_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t none = { 0, 0, 0, 0 };
    tiku_rect_t well;

    if (db == NULL || !tiku_trk_deskbar_shown(db)) {
        return none;
    }
    if (tiku_trk_deskbar_vertical(db->dock)) {
        well = db_tray_well_rect(db);
        return (tiku_rect_t){
            dock_left(db->dock) ? db->frame.x + 2
                                : db->frame.x + db->frame.w - GRIP_W - 2,
            well.y, GRIP_W, well.h
        };
    }
    return (tiku_rect_t){
        db->frame.x + db->frame.w - GRIP_W - 2, db->frame.y + 3,
        GRIP_W, (db->frame.h > 6) ? db->frame.h - 6 : 0
    };
}

tiku_rect_t
tiku_trk_deskbar_snap_btn_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t none = { 0, 0, 0, 0 };

    if (db == NULL || !tiku_trk_deskbar_shown(db)) {
        return none;
    }
    if (tiku_trk_deskbar_vertical(db->dock)) {
        int y = db_tray_bottom(db) + TRAY_GROOVE + 2;
        int h = db_action_row();
        int total_w = db->frame.w - 6;
        int gap = 4;
        int w1;

        if (total_w < 32) {
            return none;
        }
        w1 = (total_w - gap) * 58 / 100;
        return (tiku_rect_t){ db->frame.x + 3 + w1 + gap, y,
                              total_w - gap - w1, h };
    }
    {
        tiku_rect_t well = db_tray_well_rect(db);
        int h = (db->frame.h > 6) ? db->frame.h - 6 : 0;
        int w = tiku_text_width(tiku_font_plain(), "Snap") + 14;
        int x;

        if (w < 42) {
            w = 42;
        }
        x = well.x - 4 - w;
        if (h <= 0 || x < db->frame.x + 2 + HLEAF_W + 4) {
            return none;
        }
        return (tiku_rect_t){ x, db->frame.y + 3, w, h };
    }
}

tiku_rect_t
tiku_trk_deskbar_widget_btn_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t none = { 0, 0, 0, 0 };

    if (db == NULL || !tiku_trk_deskbar_shown(db)) {
        return none;
    }
    if (tiku_trk_deskbar_vertical(db->dock)) {
        int y = db_tray_bottom(db) + TRAY_GROOVE + 2;
        int h = db_action_row();
        int total_w = db->frame.w - 6;
        int gap = 4;

        if (total_w < 32) {
            return none;
        }
        return (tiku_rect_t){ db->frame.x + 3, y,
                              (total_w - gap) * 58 / 100, h };
    }
    {
        tiku_rect_t snap = tiku_trk_deskbar_snap_btn_rect(db);
        int h = (db->frame.h > 6) ? db->frame.h - 6 : 0;
        int w = tiku_text_width(tiku_font_plain(), "Widgets") + 14;
        int x;

        if (snap.w <= 0 || h <= 0) {
            return none;
        }
        if (w < 58) {
            w = 58;
        }
        x = snap.x - 4 - w;
        if (x < db->frame.x + 2 + HLEAF_W + 4) {
            return none;
        }
        return (tiku_rect_t){ x, db->frame.y + 3, w, h };
    }
}

/** @brief Right boundary for horizontal-dock application buttons. */
int
db_hstrip_right(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t wb = tiku_trk_deskbar_widget_btn_rect(db);

    if (wb.w > 0) {
        return wb.x - 4;
    }
    return db_tray_well_rect(db).x - 4;
}

/** @brief Bounding box of the clock inside the recessed tray well, or empty. */
tiku_rect_t
db_clock_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t none = { 0, 0, 0, 0 };
    tiku_rect_t well;

    if (db == NULL || !db->settings.show_clock) {
        return none;
    }
    well = db_tray_well_rect(db);
    if (tiku_trk_deskbar_vertical(db->dock)) {
        tiku_rect_t sw = tiku_trk_deskbar_switch_rect(db);
        int cw = db_vclock_w(db);
        int min_x = sw.x + sw.w + 3;
        int x1 = well.x + well.w - WELL_BORDER;
        int x0 = x1 - cw;

        if (x0 < min_x) {
            x0 = min_x;
        }
        return (tiku_rect_t){
            x0, well.y + WELL_BORDER, (x1 > x0) ? x1 - x0 : 0, db_status_row()
        };
    }
    {
        int cw = db_hclock_w(db);

        return (tiku_rect_t){
            well.x + well.w - WELL_BORDER - cw, well.y + WELL_BORDER,
            cw, (well.h > 2 * WELL_BORDER) ? well.h - 2 * WELL_BORDER : 0
        };
    }
}

/** @brief Bounding box of the mini dock's running-apps button. */
tiku_rect_t
db_mini_button_rect(const tiku_trk_deskbar_t *db)
{
    return (tiku_rect_t){
        db->frame.x + 2, db_list_y(db), db->frame.w - 4, db_team_row()
    };
}

/** @brief Where the application list ends on a bar docked down a side
 *         edge: PAD above the bar's bottom edge. */
int
db_list_bottom(const tiku_trk_deskbar_t *db)
{
    return db->frame.y + db->frame.h - PAD;
}

/** @brief The order[] index of the first application row shown: the
 *         scrolled-to row while the list overflows, else 0. */
int
db_list_first(const tiku_trk_deskbar_t *db)
{
    return db->overflow ? db->scroll : 0;
}

tiku_rect_t
tiku_trk_deskbar_trayicon_rect(const tiku_trk_deskbar_t *db, int i)
{
    tiku_rect_t none = { 0, 0, 0, 0 };
    tiku_rect_t well;

    if (db == NULL || i < 0 || i >= db->trayicon_count ||
        !tiku_trk_deskbar_shown(db)) {
        return none;
    }
    well = db_tray_well_rect(db);
    if (tiku_trk_deskbar_vertical(db->dock)) {
        return icon_place_vertical(db, i, NULL);
    }
    return icon_place(db, well.x + WELL_BORDER + 2,
                      well.y + (well.h - ICON_ROW) / 2, well.w, i, NULL);
}

/** @brief The tray icon under @p x, @p y, or -1. */
int
db_trayicon_at(const tiku_trk_deskbar_t *db, int x, int y)
{
    for (int i = 0; i < db->trayicon_count; i++) {
        tiku_rect_t r = tiku_trk_deskbar_trayicon_rect(db, i);

        if (x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h) {
            return i;
        }
    }
    return -1;
}

tiku_rect_t
tiku_trk_deskbar_frame(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t r = { 0, 0, 0, 0 };

    return (db != NULL) ? db->frame : r;
}

tiku_rect_t
tiku_trk_deskbar_work_area(const tiku_trk_deskbar_t *db, int width, int height)
{
    int top = db ? db->top_inset : 0;
    tiku_rect_t area = {0, top, width, height - top};
    if (!db || db->frame.w <= 0 || db->frame.h <= 0) {
        return area;
    }
    if (tiku_trk_deskbar_vertical(db->dock)) {
        area.w -= db->frame.w;
        if (db->dock == TIKU_TRK_DB_LEFT_EXPANDED ||
            db->dock == TIKU_TRK_DB_LEFT_MINI) {
            area.x = db->frame.w;
        }
    } else {
        area.h -= db->frame.h;
        if (db->dock == TIKU_TRK_DB_TOP) {
            area.y += db->frame.h;
        }
    }
    return area;
}

tiku_rect_t
tiku_trk_deskbar_fit_panel(const tiku_trk_deskbar_t *db, int width, int height,
                           tiku_rect_t panel)
{
    tiku_rect_t area = tiku_trk_deskbar_work_area(db, width, height);
    if (area.w <= 0 || area.h <= 0) return panel;

    if (panel.w > area.w) panel.w = area.w;
    if (panel.h > area.h) panel.h = area.h;
    if (panel.x > area.x + area.w - panel.w) panel.x = area.x + area.w - panel.w;
    if (panel.y > area.y + area.h - panel.h) panel.y = area.y + area.h - panel.h;
    if (panel.x < area.x) panel.x = area.x;
    if (panel.y < area.y) panel.y = area.y;
    return panel;
}

tiku_rect_t
tiku_trk_deskbar_switch_rect(const tiku_trk_deskbar_t *db)
{
    tiku_rect_t r = { 0, 0, SWITCH_W, SWITCH_H };
    tiku_rect_t well;

    if (db == NULL) {
        return r;
    }
    well = db_tray_well_rect(db);
    if (tiku_trk_deskbar_vertical(db->dock)) {
        /* Compact toggle on the left of the recessed tray well, beside the
         * clock. */
        r.x = well.x + WELL_BORDER + 3;
        r.y = well.y + WELL_BORDER + (db_status_row() - SWITCH_H) / 2;
    } else {
        int icons_w = db_trayicons_w(db);

        r.x = well.x + WELL_BORDER + 2 + icons_w + (icons_w > 0 ? 4 : 0);
        r.y = well.y + (well.h - SWITCH_H) / 2;
    }
    return r;
}

/**
 * @brief The theme switch: a recessed track, filled with the tab colour
 *        while the dark theme is on, and a raised knob with grip lines.
 *
 * The knob has three positions: light at the left, dark at the right, no
 * hue in the middle.
 */
/** @brief Soft highlight colour matching the active theme's panel luminance. */
static tiku_rgb_t
db_panel_hi(void)
{
    unsigned lum = (unsigned)(TIKU_C_PANEL & 0xFFu);

    return (lum < 128u) ? tiku_tint(TIKU_C_PANEL, 0.78f)
                        : tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_MAX);
}

void
db_draw_switch(const tiku_trk_deskbar_t *db, tiku_surface_t *s)
{
    tiku_rect_t t = tiku_trk_deskbar_switch_rect(db);
    tiku_rgb_t well = (db->theme == 1)
        ? TIKU_C_TAB
        : tiku_tint(TIKU_C_PANEL,
                         (db->theme == 2) ? 1.28f : 1.10f);
    tiku_rgb_t hi = db_panel_hi();
    tiku_rect_t knob;
    int slot;
    int k;

    /* The well: filled, framed, and shadowed along its top edge. */
    tiku_fill(s, t, well);
    tiku_frame(s, t, tiku_tint(TIKU_C_PANEL, 1.45f));
    tiku_hline(s, t.x + 1, t.y + 1, t.w - 2,
                    tiku_tint(well, TIKU_DARKEN_2));
    tiku_hline(s, t.x + 1, t.y + t.h, t.w, hi);

    /* The knob reaches one pixel past the track at the top and at the
     * bottom, and sits at the left end, the right end or the middle. */
    slot = (db->theme == 1) ? t.x + t.w - SWITCH_H - 1
         : (db->theme == 2) ? t.x + (t.w - SWITCH_H) / 2
                            : t.x + 1;
    knob = (tiku_rect_t){ slot, t.y - 1, SWITCH_H, t.h + 2 };
    tiku_fill(s, knob, TIKU_C_PANEL);
    tiku_frame(s, knob, tiku_tint(TIKU_C_PANEL, 1.45f));
    tiku_bevel(s, tiku_inset(knob, 1), hi,
                    tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    for (k = 0; k < 3; k++) {
        tiku_vline(s, knob.x + 3 + 3 * k, knob.y + 4, knob.h - 8,
                        tiku_tint(TIKU_C_PANEL,
                                       TIKU_DARKEN_2));
    }
}

void
tiku_trk_deskbar_set_theme(tiku_trk_deskbar_t *db, int which)
{
    if (db != NULL) {
        db->theme = (which >= 0 && which <= 2) ? which : 0;
    }
}

int
tiku_trk_deskbar_add_app(tiku_trk_deskbar_t *db, const char *label,
                         const char *command, const char *icon)
{
    return tiku_trk_deskbar_add_app_in(db, TIKU_TRK_DB_GROUP_APPS,
                                       label, command, icon);
}

int
tiku_trk_deskbar_add_app_in(tiku_trk_deskbar_t *db, int group,
                            const char *label, const char *command,
                            const char *icon)
{
    if (db == NULL || label == NULL || command == NULL ||
        group < 0 || group >= TIKU_TRK_DB_GROUP_COUNT ||
        db->app_count >= (int)(sizeof db->app / sizeof db->app[0])) {
        return 0;
    }
    snprintf(db->app[db->app_count].label,
             sizeof db->app[db->app_count].label, "%s", label);
    snprintf(db->app[db->app_count].command,
             sizeof db->app[db->app_count].command, "%s", command);
    snprintf(db->app[db->app_count].icon,
             sizeof db->app[db->app_count].icon, "%s",
             (icon != NULL) ? icon : "");
    db->app[db->app_count].group = group;
    db->app_count++;
    return 1;
}

void
tiku_trk_deskbar_remove_apps(tiku_trk_deskbar_t *db, const char *prefix)
{
    if (!db || !prefix || !*prefix) return;
    size_t length = strlen(prefix);
    int keep = 0;
    for (int i = 0; i < db->app_count; ++i) {
        if (!strncmp(db->app[i].command, prefix, length)) continue;
        if (keep != i) db->app[keep] = db->app[i];
        ++keep;
    }
    db->app_count = keep;
}

void
tiku_trk_deskbar_set_top_inset(tiku_trk_deskbar_t *db, int px)
{
    if (db != NULL) {
        db->top_inset = (px > 0) ? px : 0;
    }
}

int
tiku_trk_deskbar_hit(const tiku_trk_deskbar_t *db, int x, int y)
{
    tiku_rect_t f;

    if (db == NULL) {
        return 0;
    }
    f = db->frame;
    return (x >= f.x && x < f.x + f.w && y >= f.y && y < f.y + f.h);
}

int
tiku_trk_deskbar_menu_open(const tiku_trk_deskbar_t *db)
{
    return (db != NULL) ? (db->menu_open || db->calendar_open ||
                           db->clock_menu_open || db->win_menu_team >= 0 ||
                           db->apps_menu_open) : 0;
}

void
tiku_trk_deskbar_open_menu(tiku_trk_deskbar_t *db)
{
    if (db != NULL) {
        /* The same state a click on the leaf sets, for the Menu key
         * (DB-011). */
        db_build_leaf(db);         /* rebuilt from the namespace (DB-005) */
        db->menu_seen = 0;
        db->sub_seen = -1;
        db->menu_open = 1;
        db_reset_menu_hots(db);
        db->win_menu_team = -1;
    }
}

void
tiku_trk_deskbar_close_menu(tiku_trk_deskbar_t *db)
{
    if (db != NULL) {
        db->menu_open = 0;
        db->calendar_open = 0;
        db->clock_menu_open = 0;
        db->win_menu_team = -1;
        db->apps_menu_open = 0;
        db->sub_of = -1;
        db->sub_count = 0;
        db_reset_menu_hots(db);
    }
}

int
tiku_trk_deskbar_calendar_open(const tiku_trk_deskbar_t *db)
{
    return (db != NULL) ? db->calendar_open : 0;
}

int
tiku_trk_deskbar_clock_visible(const tiku_trk_deskbar_t *db)
{
    return db != NULL && db->settings.show_clock;
}

void
tiku_trk_deskbar_set_clock_visible(tiku_trk_deskbar_t *db, int visible)
{
    if (db == NULL) { return; }
    db->settings.show_clock = !!visible;
    if (!db->settings.show_clock) {
        db->calendar_open = 0;
    }
}

void
tiku_trk_deskbar_close_calendar(tiku_trk_deskbar_t *db)
{
    if (db != NULL) {
        db->calendar_open = 0;
        db->clock_menu_open = 0;
    }
}
