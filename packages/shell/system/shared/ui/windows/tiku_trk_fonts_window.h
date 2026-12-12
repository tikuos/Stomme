/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_fonts_window.h - the Fonts preferences window: family and size
 * tiles, a live specimen card, and Defaults and Revert.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_TRK_FONTS_WINDOW_H_
#define TIKU_TRK_FONTS_WINDOW_H_

#include "tiku_press.h"
#include "tiku_trk_deskbar.h"
#include "tiku_trk_fontprefs.h"
#include "tiku_window.h"

#define TIKU_TRK_FONTS_W 430    /**< the window's frame width */

/** @brief The Fonts preferences window and the settings it edits. */
typedef struct {
    tiku_trk_fontprefs_t       model;
    tiku_trk_fontprefs_offer_t offer;   /**< the families on offer */
    int                        page;    /**< first family tile shown */
    tiku_press_t               press;   /**< active tile or button press */
    tiku_workspace_t          *workspace;
    tiku_window_t             *window;
    tiku_trk_deskbar_t        *deskbar;
    tiku_store_t              *store;
    int                        screen_w;
    int                        screen_h;
    int                       *dirty;
    void                      *save_context;
    int                      (*submit_save)(void *);
    const char              *(*save_status)(void *);
} tiku_trk_fonts_window_t;

/**
 * @brief Bind the controller to its workspace, the bar the face is applied
 *        through, and the store.  Opens no window.
 */
void tiku_trk_fonts_window_init(tiku_trk_fonts_window_t *controller,
                                tiku_workspace_t *workspace,
                                tiku_trk_deskbar_t *deskbar,
                                tiku_store_t *store, int screen_w,
                                int screen_h, int *dirty);
/** @brief Close the window if open; nothing else is held. */
void tiku_trk_fonts_window_destroy(tiku_trk_fonts_window_t *controller);
/**
 * @brief Open the window, reloading the settings and re-reading the faces
 *        on offer; an open window is activated instead.
 */
void tiku_trk_fonts_window_open(tiku_trk_fonts_window_t *controller);
/** @brief Close the window and ask for a redraw. */
void tiku_trk_fonts_window_close(tiku_trk_fonts_window_t *controller);
/** @brief The window while it is open, else NULL. */
tiku_window_t *tiku_trk_fonts_window_handle(
    tiku_trk_fonts_window_t *controller);

#endif /* TIKU_TRK_FONTS_WINDOW_H_ */
