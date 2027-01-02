/*
 * Desktop shell and file manager.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_builtin.h - applications linked into the desktop, whose windows
 * open in the desktop's own workspace.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_TRK_BUILTIN_H_
#define TIKU_TRK_BUILTIN_H_

#include "tiku_window.h"
#include "tiku_app.h"
#include <stdint.h>

/** @brief One application linked into the desktop. */
typedef struct {
    const char *id;         /**< its id, as a manifest's                */
    const char *name;       /**< its name in the Deskbar and Open With  */
    const char *types;      /**< document types it opens, comma-separated */
    const char *icon;       /**< its artwork's name, or NULL            */
    const char *category;   /**< its Deskbar category, or NULL          */
    /**
     * Open document @p path, or the application alone when @p path is NULL,
     * in a window of @p workspace placed within @p area; the application
     * sets @p *dirty to ask for a redraw.  Returns the window, or NULL.
     */
    tiku_window_t *(*open)(tiku_workspace_t *workspace, tiku_rect_t area,
                           int *dirty, const char *path);
    /** Each desktop turn, before its frame is drawn, with the monotonic
     *  time in microseconds; may be NULL.  A turn comes at least every
     *  10 ms. */
    void (*tick)(int64_t now);
    /** Start a registered program which publishes its own window, returning
     * nonzero on admission. Used when open is NULL. */
    int (*start)(void);
    /** Application hosted by the desktop, with an optional startup document. */
    const tiku_app_descriptor_t *descriptor;
} tiku_trk_builtin_t;

/**
 * @brief The applications linked into the desktop, @p *count of them.
 *
 * The product defines it; a desktop linked without a definition has none.
 */
const tiku_trk_builtin_t *tiku_trk_builtins(int *count);
/**
 * @brief Draw @p rect of built-in window @p window again in the desktop's
 *        next frame, through the window's draw callback; the rest of the
 *        screen keeps what it shows.  Nothing outside the window's frame is
 *        drawn for it.
 */
void tiku_trk_builtin_damage(tiku_window_t *window, tiku_rect_t rect);
/**
 * @brief Open the desktop's file panel for a built-in application to choose
 *        a file starting at @p start (or HOME when NULL); calls @p picked
 *        with the selected path.
 */
void tiku_trk_builtin_pick_file(const char *start,
                                void (*picked)(void *ctx, const char *path),
                                void *ctx);

/** @brief One open window captured by tiku_trk_builtin_shell_snapshot(). */
typedef struct {
    uint32_t    id;
    tiku_rect_t frame;
    tiku_rect_t home;      /**< where an expanded widget goes back to; the
                            *   frame of any other window */
    uint8_t     focused;
    uint8_t     minimized;
    uint8_t     resizable;
    uint8_t     zoomed;
    uint8_t     hidden;    /**< takes no part in drawing or hit testing */
    uint8_t     widget;    /**< sits in the widget layer behind programs */
    uint8_t     screen;    /**< a widget's screen in Widgets mode, from 0 */
    char        title[48];
} tiku_trk_builtin_win_t;

/** @brief Live snapshot of desktop shell state, read on the desktop thread. */
typedef struct {
    int                    theme;
    int                    widget_mode;
    int                    widget_screen;    /**< screen that Widgets mode shows, from 0 */
    int                    deskbar_dock;
    int                    deskbar_clock;
    tiku_rect_t            deskbar_frame;
    int                    screen_w;
    int                    screen_h;
    int                    font_size;
    int                    global_menubar;
    int                    reduce_motion;
    int                    icon_size;
    char                   font_family[40];
    char                   font_offers[160];
    char                   wallpaper[128];
    char                   wallpapers[256];
    char                   tray_text[384];
    char                   clipboard[256];
    uint32_t               focused_id;
    int                    win_count;
    tiku_trk_builtin_win_t wins[TIKU_WINDOW_MAX];
} tiku_trk_builtin_shell_snapshot_t;

/** @brief Optional per-turn product hook invoked on the desktop thread. */
void tiku_trk_builtin_turn_hook(void);
/** @brief Populate @p out with current desktop state; returns 1 on success. */
int tiku_trk_builtin_shell_snapshot(tiku_trk_builtin_shell_snapshot_t *out);
/** @brief Switch theme mode (0 light, 1 dark, 2 mono); returns 1 on success. */
int tiku_trk_builtin_shell_set_theme(int mode);
/** @brief Enter (nonzero) or exit (0) widgets-only mode; returns 1 on success. */
int tiku_trk_builtin_shell_set_widget_mode(int enabled);
/** @brief Put widget window @p id on screen @p screen of Widgets mode, from
 *         0; the screen that is shown stays.  Returns 1 on success. */
int tiku_trk_builtin_shell_widget_screen(uint32_t id, int screen);
/** @brief Show screen @p screen of the widgets, from 0, in Widgets mode.
 *         Returns 1 on success, 0 for a screen without widgets and on the
 *         Desktop. */
int tiku_trk_builtin_shell_show_widget_screen(int screen);
/** @brief Set desktop wallpaper image path, or "" / "none" for solid backdrop. */
int tiku_trk_builtin_shell_set_wallpaper(const char *path);
/** @brief Set Deskbar dock edge (0..5); returns 1 on success. */
int tiku_trk_builtin_shell_set_deskbar_dock(int dock);
/** @brief Show or hide the Deskbar clock; returns 1 on success. */
int tiku_trk_builtin_shell_set_deskbar_clock(int visible);
/** @brief Pin @p path into the Deskbar tray under @p label; returns 1 on success. */
int tiku_trk_builtin_shell_tray_add(const char *label, const char *path);
/** @brief Remove tray replicant @p id from the Deskbar; returns 1 on success. */
int tiku_trk_builtin_shell_tray_drop(int id);
/** @brief Launch a registered built-in application or widget by @p id. */
int tiku_trk_builtin_shell_launch(const char *id);
/** @brief Open folder or file @p path in Tracker or its registered app. */
int tiku_trk_builtin_shell_open_path(const char *path);
/** @brief Save the live desktop framebuffer as a PNG at @p path. */
int tiku_trk_builtin_shell_screenshot(const char *path);
/** @brief Set interface font size (10..16 even px); returns 1 on success. */
int tiku_trk_builtin_shell_set_font_size(int size);
/** @brief Set interface font family by offered name; returns 1 on success. */
int tiku_trk_builtin_shell_set_font_family(const char *name);
/** @brief Set GlobalMenuBar or ReduceMotion boolean preference. */
int tiku_trk_builtin_shell_set_pref(const char *key, int value);
/** @brief Set Desktop icon size in pixels; returns 1 on success. */
int tiku_trk_builtin_shell_set_icon_size(int size);
/** @brief Replace the desktop clipboard text; returns 1 on success. */
int tiku_trk_builtin_shell_set_clipboard(const char *text, size_t len);
/** @brief Show an informational desktop notification alert. */
int tiku_trk_builtin_shell_notify(const char *text);
/** @brief Move and resize window @p id to @p frame. */
int tiku_trk_builtin_shell_window_frame(uint32_t id, tiku_rect_t frame);
/** @brief Set where expanded widget @p id goes back to, and leave it as it
 *         is.  Returns 0 for a window that is not one. */
int tiku_trk_builtin_shell_widget_home(uint32_t id, int x, int y);
/** @brief Restore and activate window @p id. */
int tiku_trk_builtin_shell_window_focus(uint32_t id);
/** @brief Minimize (@p minimized != 0) or restore window @p id. */
int tiku_trk_builtin_shell_window_minimize(uint32_t id, int minimized);
/** @brief Maximize (@p zoomed != 0) or restore window @p id. */
int tiku_trk_builtin_shell_window_zoom(uint32_t id, int zoomed);
/** @brief Request close of window @p id. */
int tiku_trk_builtin_shell_window_close(uint32_t id);
/** @brief Set or update shell-owned Deskbar tray icon @p id; empty @p icon
 *         and @p text removes it.  Returns 1 when the tray changed. */
int tiku_trk_builtin_shell_trayicon_set(const char *id, const char *icon,
                                        const char *text, const char *tip);
/** @brief Remove shell-owned Deskbar tray icon @p id; returns 1 if removed. */
int tiku_trk_builtin_shell_trayicon_remove(const char *id);
/**
 * @brief Show built-in window @p window as the panel of the shell's tray
 *        icon @p id: beside the icon, without a tab and without a row in the
 *        Deskbar.
 *
 * Its content keeps its size.  Escape closes it, and so does a press
 * anywhere else, which does nothing more; it also closes when another window
 * takes the focus and in Widgets mode.  One panel is open at a time.
 *
 * @return 1, or 0 when the Deskbar does not show the icon; the window then
 *         stays as it was.
 */
int tiku_trk_builtin_shell_tray_panel(tiku_window_t *window, const char *id);
/** @brief Nonzero when an embedded application with @p descriptor_id runs. */
int tiku_trk_builtin_shell_embed_running(const char *descriptor_id);
/** @brief Restore and activate the running embedded application @p descriptor_id. */
int tiku_trk_builtin_shell_embed_raise(const char *descriptor_id);
/** @brief Damage client-local @p rect inside embedded window @p win_id of
 *         @p descriptor_id, clipped strictly to its content rectangle. */
int tiku_trk_builtin_shell_embed_damage(const char *descriptor_id,
                                        uint32_t win_id, tiku_rect_t rect);
/** @brief Restore and activate an open window matching @p title (exact when
 *         @p prefix is 0, prefix match otherwise).  Returns 1 if found. */
int tiku_trk_builtin_shell_focus_title(const char *title, int prefix);
/** @brief Optional product callback invoked when a shell-owned Deskbar tray
 *         icon @p id is clicked; returns nonzero if handled. */
int tiku_trk_builtin_tray_hit(const char *id);
/** @brief Optional product callback to arrange open desktop widgets into
 *         non-overlapping screen placement; returns nonzero if handled. */
int tiku_trk_builtin_arrange_widgets(void);
/** @brief Optional product preference for alignment guides and snapping on drop.
 *  @return Nonzero to align nearby widgets. The shell defaults to enabled. */
int tiku_trk_builtin_widget_snap_on_release(void);
/** @brief Optional preference: 0 keeps the widgets off the Desktop, which
 *         otherwise shows them behind the programs. */
int tiku_trk_builtin_widgets_on_desktop(void);

#endif /* TIKU_TRK_BUILTIN_H_ */
