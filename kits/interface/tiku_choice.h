/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_choice.h - a popup choice: a bounded list of options, one of them
 * selected, picked from a scrollable popup under or over the control.
 *
 * Behaviour only, so it builds for a board without a display;
 * tiku_choice_paint.h draws it.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_CHOICE_H_
#define TIKU_CHOICE_H_

#include "tiku_event.h"
#include "tiku_geom.h"
#include "tiku_input.h"
#include "tiku_scroll.h"

/** @brief The most options a choice holds. */
#define TIKU_CHOICE_MAX 32
/** @brief Room for an option's label, its terminator included. */
#define TIKU_CHOICE_LABEL 64
/** @brief Room for an option's right-aligned secondary detail text. */
#define TIKU_CHOICE_DETAIL 24

/** @brief One option: its label, optional detail, and enabled flag. */
typedef struct {
    char label[TIKU_CHOICE_LABEL];
    char detail[TIKU_CHOICE_DETAIL];
    int  enabled;
} tiku_choice_item_t;

/** @brief A choice control's state, including optional scrolling and touch
 *         drag over its open popup. */
typedef struct {
    tiku_choice_item_t item[TIKU_CHOICE_MAX];
    int           count, selected, hot, top, open, enabled, pressed;
    int           marked;         /* committed/active row dot, or -1 */
    int           row_h;          /* 0 uses tiku_measure_row_h() */
    int           bar_w;          /* scrollbar width when overflowing */
    tiku_scroll_t scroll;
    int           drag_mode;      /* 0=none, 1=touch pan, 2=scrollbar */
    int           drag_y;
    int           drag_top;
} tiku_choice_t;

/** @brief What an event did: nothing, something, or changed the
 *         selection. */
typedef enum { TIKU_CHOICE_IGNORED, TIKU_CHOICE_HANDLED,
               TIKU_CHOICE_CHANGED } tiku_choice_result_t;

/** @brief Empty @p c: no options, none selected, the popup closed and the
 *         control enabled. */
void tiku_choice_init(tiku_choice_t *c);

/** @brief Append an option; the first enabled one becomes the selection
 *         while there is none.
 *  @return its index, or -1 when the list is full or the label does not
 *          fit (it is never cut short). */
int tiku_choice_add(tiku_choice_t *c, const char *label, int enabled);

/** @brief Set optional right-aligned @p detail text on option @p index.
 *  @return 0, or -1 when @p index is out of range or @p detail is too long. */
int tiku_choice_set_detail(tiku_choice_t *c, int index, const char *detail);

/** @brief Mark option @p index as the committed value (-1 for none). */
void tiku_choice_set_marked(tiku_choice_t *c, int index);

/** @brief Override popup row height in pixels (0 restores default). */
void tiku_choice_set_row_h(tiku_choice_t *c, int row_h);

/** @brief Select option @p index and close any popup.
 *  @return 1, or 0 when @p index is out of range or disabled. */
int tiku_choice_select(tiku_choice_t *c, int index);

/** @brief Close the popup and drop any press, keeping the selection. */
void tiku_choice_close(tiku_choice_t *c);

/** @brief Where the popup goes: under @p anchor when it fits there or
 *         there is more room below than above, else over it; at most
 *         eight rows tall, and inside @p screen. */
tiku_rect_t tiku_choice_popup(const tiku_choice_t *c, tiku_rect_t anchor,
                              tiku_rect_t screen);

/** @brief Split @p popup into rows and optional scrollbar rectangles. */
void tiku_choice_popup_layout(const tiku_choice_t *c, tiku_rect_t popup,
                              tiku_rect_t *rows_out, tiku_rect_t *bar_out);

/** @brief Feed @p ev to the choice at @p anchor within @p screen. */
tiku_choice_result_t tiku_choice_event(tiku_choice_t *c,
    const tiku_input_event_t *ev, tiku_rect_t anchor, tiku_rect_t screen,
    int focused);

#endif
