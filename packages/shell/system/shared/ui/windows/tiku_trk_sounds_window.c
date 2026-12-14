/*
 * TikuTracker -- the file manager for TikuOS.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_trk_sounds_window.c - the Sounds preferences window: volume level
 * with mute, event toggle tiles, and Defaults, Revert and Test.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_font.h"
#include "tiku_gfx.h"
#include "tiku_state.h"
#include "tiku_strings.h"
#include "tiku_trk_sounds_window.h"
#include "tiku_ui.h"
#include <stdio.h>
#include <string.h>

#define PAD 12
#define GAP 6
#define EVENT_TILES 4
#define MUTE_W 44
#define VOL_H 38
#define KNOB_W 14

enum {
    MUTE_TILE = 1,
    EVENT_TILE,
    DEFAULTS = EVENT_TILE + EVENT_TILES,
    REVERT,
    TEST_BTN
};

static const char *const event_keys[EVENT_TILES] = {
    "prefs.sounds.startup",
    "prefs.sounds.alert",
    "prefs.sounds.windows",
    "prefs.sounds.shutdown"
};

typedef struct {
    tiku_rect_t volume_row, mute, bar, track, events, defaults, revert, test;
} sound_layout_t;

/** @brief Lay out the volume bar, event tiles and action buttons. */
static sound_layout_t
panel_layout(tiku_rect_t content)
{
    sound_layout_t r;
    int bold = tiku_font_bold()->height;
    int plain = tiku_font_plain()->height;
    int tile_h = 34 + plain + 8;
    int btn_h = tiku_ui_button_h();
    int x = content.x + PAD;
    int width = content.w - 2 * PAD;
    int y = content.y + PAD + bold + 4;
    int tw = tiku_ui_button_w(tiku_str("button.test"), 72);

    r.volume_row = (tiku_rect_t){ x, y, width, VOL_H };
    r.mute = (tiku_rect_t){ x, y, MUTE_W, VOL_H };
    r.bar = (tiku_rect_t){ x + MUTE_W + GAP, y, width - MUTE_W - GAP, VOL_H };
    r.track = (tiku_rect_t){ r.bar.x + 12, r.bar.y + (VOL_H - 10) / 2,
                             r.bar.w - 24, 10 };
    y += r.volume_row.h + PAD + bold + 4;
    r.events = (tiku_rect_t){ x, y, width, tile_h };
    y += r.events.h + PAD;
    r.defaults = (tiku_rect_t){
        x, y, tiku_ui_button_w(tiku_str("button.defaults"), 95), btn_h
    };
    r.revert = (tiku_rect_t){
        x + r.defaults.w + GAP, y,
        tiku_ui_button_w(tiku_str("button.revert"), 90), btn_h
    };
    r.test = (tiku_rect_t){ x + width - tw, y, tw, btn_h };
    return r;
}

/** @brief Divide a row into equal hit targets separated by gutters. */
static tiku_rect_t
cell(tiku_rect_t row, int i, int count)
{
    int stride = row.w + GAP;
    int x = stride * i / count;

    return (tiku_rect_t){
        row.x + x, row.y, stride * (i + 1) / count - x - GAP, row.h
    };
}

/** @brief Centre a rectangle of the requested dimensions inside @p box. */
static tiku_rect_t
center(tiku_rect_t box, int w, int h)
{
    return (tiku_rect_t){
        box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h
    };
}

/** @brief Whether (@p x, @p y) lies within @p r. */
static int
inside(tiku_rect_t r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

/** @brief Request a desktop repaint when a dirty flag is bound. */
static void
redraw(tiku_trk_sounds_window_t *c)
{
    if (c->dirty != NULL) {
        *c->dirty = 1;
    }
}

/** @brief Keep the leading edge reachable when a frame exceeds the space. */
static int
fit_origin(int position, int start, int space, int size)
{
    if (position > start + space - size) {
        position = start + space - size;
    }
    return position < start ? start : position;
}

/** @brief Compute the frame that fits the current controls and screen bounds. */
static tiku_rect_t
fitted_frame(const tiku_trk_sounds_window_t *c, const tiku_rect_t *previous)
{
    int top = tiku_trk_prefs_get(c->prefs, "GlobalMenuBar")
                  ? tiku_font_plain()->height + 8
                  : 0;
    tiku_rect_t area = { 0, top, c->screen_w, c->screen_h - top };
    sound_layout_t r = panel_layout(
        (tiku_rect_t){ 0, 0, TIKU_TRK_SOUNDS_W - TIKU_WINDOW_BORDER * 2, 0 });
    tiku_rect_t frame;

    if (area.w <= 0 || area.h <= 0) {
        area = (tiku_rect_t){ 0, 0, c->screen_w, c->screen_h };
    }
    frame.h = r.defaults.y + r.defaults.h + PAD + tiku_window_tab_h() +
              TIKU_WINDOW_BORDER;
    frame.w = area.w < TIKU_TRK_SOUNDS_W ? area.w : TIKU_TRK_SOUNDS_W;
    if (frame.h > area.h) {
        frame.h = area.h;
    }
    frame.x = previous != NULL ? previous->x : area.x + (area.w - frame.w) / 2;
    frame.y = previous != NULL ? previous->y : area.y + (area.h - frame.h) / 3;
    frame.x = fit_origin(frame.x, area.x, area.w, frame.w);
    frame.y = fit_origin(frame.y, area.y, area.h, frame.h);
    return frame;
}

/** @brief Refit after the font size or top bar changes while open. */
static void
refit(tiku_trk_sounds_window_t *c)
{
    tiku_rect_t old, frame;

    if (c->window == NULL || !c->window->open) {
        return;
    }
    old = c->window->frame;
    frame = fitted_frame(c, &old);
    if (old.x != frame.x || old.y != frame.y ||
        old.w != frame.w || old.h != frame.h) {
        c->window->frame = frame;
        redraw(c);
    }
}

/** @brief Map pointer coordinate @p x along the volume track to 0..100. */
static int
volume_at(tiku_rect_t track, int x)
{
    int span = track.w - KNOB_W;
    int v;

    if (span <= 0) {
        return 0;
    }
    v = (x - track.x - KNOB_W / 2) * 100 / span;
    return (v < 0) ? 0 : (v > 100) ? 100 : v;
}

/** @brief Whether any sound setting differs from the opened snapshot. */
static int
revertable(const tiku_trk_sounds_window_t *controller)
{
    for (int i = 0; i < TIKU_SOUND_EVENTS; i++) {
        if (tiku_trk_soundprefs_enabled(controller->prefs, i) !=
                controller->opened[i] ||
            strcmp(tiku_trk_soundprefs_clip(controller->prefs, i),
                   controller->opened_clip[i]) != 0) {
            return 1;
        }
    }
    return tiku_trk_soundprefs_volume(controller->prefs) !=
           controller->opened_volume;
}

/** @brief Put every sound setting back to the opened snapshot. */
static void
revert_all(tiku_trk_sounds_window_t *controller)
{
    for (int i = 0; i < TIKU_SOUND_EVENTS; i++) {
        tiku_trk_soundprefs_set_enabled(controller->prefs, i,
                                        controller->opened[i]);
        tiku_trk_soundprefs_set_clip(controller->prefs, i,
                                     controller->opened_clip[i]);
    }
    tiku_trk_prefs_set(controller->prefs, "sound.volume",
                       controller->opened_volume);
}

/** @brief Save the settings, push them into the sound kit, and redraw. */
static void
apply(tiku_trk_sounds_window_t *controller)
{
    if (controller->path[0] != '\0') {
        (void)tiku_trk_prefs_submit(controller->prefs, controller->path);
    }
    tiku_trk_soundprefs_apply(controller->prefs);
    redraw(controller);
}

/** @brief Play @p ev even when muted in preferences, restoring its enable. */
static void
preview_sound(tiku_sound_event_t ev)
{
    int on = tiku_sound_enabled(ev);

    tiku_sound_set_enabled(ev, 1);
    tiku_sound_play(ev);
    tiku_sound_set_enabled(ev, on);
}

/** @brief Place the section heading directly above its control row. */
static void
heading(tiku_surface_t *s, tiku_rect_t row, const char *label)
{
    const tiku_font_t *bold = tiku_font_bold();

    tiku_text(s, bold, row.x, row.y - 4 - bold->height + bold->ascent,
              label, TIKU_C_TEXT);
}

/** @brief Draw the selection border and pressed face of a choice tile. */
static void
tile(tiku_surface_t *s, tiku_rect_t r, int selected, int held)
{
    tiku_fill(s, r, selected ? TIKU_C_SELECT : TIKU_C_PANEL);
    tiku_frame(s, r, selected ? TIKU_C_FOCUS
                              : tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    tiku_fill(s, tiku_inset(r, 3), held ? TIKU_C_PANEL : TIKU_C_DOC);
}

/** @brief Draw a speaker icon with sound waves matching @p volume (0..100). */
static void
draw_speaker_glyph(tiku_surface_t *s, tiku_rect_t box, int volume)
{
    tiku_rect_t g = center(box, 28, 20);
    int cy = g.y + g.h / 2;

    /* Speaker box and flared cone. */
    tiku_fill(s, (tiku_rect_t){ g.x + 2, cy - 3, 5, 7 }, TIKU_C_TEXT);
    for (int k = 0; k < 6; k++) {
        tiku_vline(s, g.x + 7 + k, cy - 3 - k, 7 + 2 * k, TIKU_C_TEXT);
    }
    if (volume == 0) {
        /* Mute cross. */
        tiku_rgb_t dim = tiku_dim(TIKU_C_TEXT, TIKU_C_DOC);

        for (int k = 0; k < 8; k++) {
            tiku_fill(s, (tiku_rect_t){ g.x + 17 + k, cy - 4 + k, 2, 2 }, dim);
            tiku_fill(s, (tiku_rect_t){ g.x + 24 - k, cy - 4 + k, 2, 2 }, dim);
        }
        return;
    }
    /* One to three output waves. */
    tiku_vline(s, g.x + 16, cy - 3, 7, TIKU_C_TEXT);
    if (volume >= 34) {
        tiku_vline(s, g.x + 20, cy - 5, 11, TIKU_C_TEXT);
    }
    if (volume >= 67) {
        tiku_vline(s, g.x + 24, cy - 7, 15, TIKU_C_TEXT);
    }
}

/** @brief Draw a startup power-chime icon inside @p art. */
static void
draw_startup_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 24, 24);
    int cx = g.x + g.w / 2;

    tiku_fill_round(s, g, 12, TIKU_CORNER_ALL, TIKU_C_PANEL);
    tiku_frame_round(s, g, 12, TIKU_CORNER_ALL, TIKU_C_TEXT);
    tiku_fill_round(s, tiku_inset(g, 3), 9, TIKU_CORNER_ALL, TIKU_C_DOC);
    tiku_fill(s, (tiku_rect_t){ cx - 3, g.y, 7, 7 }, TIKU_C_DOC);
    tiku_fill(s, (tiku_rect_t){ cx - 1, g.y + 1, 3, 11 }, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ cx - 2, g.y + 1, 5, 3 }, TIKU_C_TAB);
}

/** @brief Draw a notification bell icon inside @p art. */
static void
draw_alert_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 24, 24);
    int cx = g.x + g.w / 2;
    tiku_rect_t dome = { cx - 7, g.y + 3, 14, 14 };

    tiku_fill(s, (tiku_rect_t){ cx - 1, g.y + 1, 3, 3 }, TIKU_C_TEXT);
    tiku_fill_round(s, dome, 7, TIKU_CORNER_TL | TIKU_CORNER_TR, TIKU_C_TAB);
    tiku_frame_round(s, dome, 7, TIKU_CORNER_TL | TIKU_CORNER_TR, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ cx - 10, g.y + 16, 20, 3 }, TIKU_C_TAB);
    tiku_frame(s, (tiku_rect_t){ cx - 10, g.y + 16, 20, 3 }, TIKU_C_TEXT);
    tiku_fill_round(s, (tiku_rect_t){ cx - 2, g.y + 19, 5, 4 }, 2,
                    TIKU_CORNER_ALL, TIKU_C_TEXT);
}

/** @brief Draw a mini window with sound waves for window sounds. */
static void
draw_windows_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 34, 24);
    tiku_rect_t tab = { g.x + 1, g.y + 2, 12, 5 };
    tiku_rect_t win = { g.x + 1, g.y + 6, 22, 16 };
    int cy = win.y + win.h / 2;

    tiku_fill(s, tab, TIKU_C_TAB);
    tiku_frame(s, tab, TIKU_C_TEXT);
    tiku_fill(s, win, TIKU_C_DOC);
    tiku_frame(s, win, TIKU_C_TEXT);
    tiku_fill(s, (tiku_rect_t){ win.x + 4, win.y + 5, 13, 2 },
              tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    tiku_fill(s, (tiku_rect_t){ win.x + 4, win.y + 10, 9, 2 },
              tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
    tiku_vline(s, g.x + 26, cy - 3, 7, TIKU_C_TEXT);
    tiku_vline(s, g.x + 30, cy - 6, 13, TIKU_C_TEXT);
}

/** @brief Draw a crescent sleep icon for the shutdown chime. */
static void
draw_shutdown_glyph(tiku_surface_t *s, tiku_rect_t art)
{
    tiku_rect_t g = center(art, 24, 24);

    tiku_fill_round(s, (tiku_rect_t){ g.x + 2, g.y + 2, 18, 18 }, 9,
                    TIKU_CORNER_ALL, TIKU_C_TAB);
    tiku_frame_round(s, (tiku_rect_t){ g.x + 2, g.y + 2, 18, 18 }, 9,
                     TIKU_CORNER_ALL, TIKU_C_TEXT);
    tiku_fill_round(s, (tiku_rect_t){ g.x + 8, g.y + 1, 15, 15 }, 7,
                    TIKU_CORNER_ALL, TIKU_C_DOC);
}

/** @brief Whether sound event tile @p which is enabled. */
static int
event_tile_on(tiku_trk_sounds_window_t *c, int which)
{
    if (which == 0) {
        return tiku_trk_soundprefs_enabled(c->prefs, TIKU_SOUND_STARTUP);
    }
    if (which == 1) {
        return tiku_trk_soundprefs_enabled(c->prefs, TIKU_SOUND_BEEP);
    }
    if (which == 2) {
        return tiku_trk_soundprefs_enabled(c->prefs, TIKU_SOUND_WINDOW_OPEN) ||
               tiku_trk_soundprefs_enabled(c->prefs, TIKU_SOUND_WINDOW_CLOSE);
    }
    return tiku_trk_soundprefs_enabled(c->prefs, TIKU_SOUND_SHUTDOWN);
}

/** @brief Draw the volume control, four event tiles and bottom buttons. */
static void
draw(tiku_window_t *window, tiku_surface_t *s, tiku_rect_t content,
     void *context)
{
    tiku_trk_sounds_window_t *c = context;
    const tiku_font_t *plain = tiku_font_plain();
    int volume = tiku_trk_soundprefs_volume(c->prefs);
    char label[64];
    sound_layout_t r;

    refit(c);
    content = tiku_window_content(window);
    r = panel_layout(content);
    tiku_fill(s, content, TIKU_C_PANEL);

    snprintf(label, sizeof label, "%s (%d%%)",
             tiku_str("prefs.sounds.volume"), volume);
    heading(s, r.volume_row, label);

    tile(s, r.mute, volume > 0, tiku_press_held(&c->press, MUTE_TILE));
    draw_speaker_glyph(s, tiku_inset(r.mute, 3), volume);

    /* Interactive volume level bar. */
    tiku_fill(s, r.bar, TIKU_C_DOC);
    tiku_frame(s, r.bar, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
    {
        int fill_w = (r.track.w - KNOB_W) * volume / 100 + KNOB_W / 2;
        tiku_rect_t fill = { r.track.x + 1, r.track.y + 1,
                             fill_w > 0 ? fill_w : 0, r.track.h - 2 };
        tiku_rect_t knob = { r.track.x + (r.track.w - KNOB_W) * volume / 100,
                             r.bar.y + 7, KNOB_W, VOL_H - 14 };

        tiku_fill(s, r.track, TIKU_C_PANEL);
        tiku_frame(s, r.track, tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2));
        if (fill.w > r.track.w - 2) { fill.w = r.track.w - 2; }
        if (volume > 0 && fill.w > 0) {
            tiku_fill(s, fill, TIKU_C_SELECT);
        }
        for (int q = 1; q <= 3; q++) {
            int tx = r.track.x + r.track.w * q / 4;

            tiku_vline(s, tx, r.track.y + r.track.h + 2, 3,
                       tiku_dim(TIKU_C_TEXT, TIKU_C_DOC));
        }
        tiku_ui_raised(s, knob);
        tiku_vline(s, knob.x + knob.w / 2, knob.y + 5, knob.h - 10,
                   tiku_dim(TIKU_C_TEXT, TIKU_C_PANEL));
    }

    heading(s, r.events, tiku_str("prefs.sounds.events"));
    for (int i = 0; i < EVENT_TILES; i++) {
        tiku_rect_t box = cell(r.events, i, EVENT_TILES);
        tiku_rect_t in = tiku_inset(box, 3);
        tiku_rect_t art = { in.x, in.y + 1, in.w, 33 };
        tiku_rect_t text = { in.x + 2, in.y + 34, in.w - 4, plain->height + 2 };

        tile(s, box, event_tile_on(c, i),
             tiku_press_held(&c->press, EVENT_TILE + i));
        if (i == 0) { draw_startup_glyph(s, art); }
        else if (i == 1) { draw_alert_glyph(s, art); }
        else if (i == 2) { draw_windows_glyph(s, art); }
        else { draw_shutdown_glyph(s, art); }
        (void)tiku_text_centered(s, plain, text, tiku_str(event_keys[i]),
                                 TIKU_C_TEXT);
    }

    tiku_ui_button(s, r.defaults, tiku_str("button.defaults"),
                   (tiku_trk_soundprefs_defaultable(c->prefs)
                        ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&c->press, DEFAULTS)
                            ? TIKU_S_PRESSED : 0u));
    tiku_ui_button(s, r.revert, tiku_str("button.revert"),
                   (revertable(c) ? 0u : TIKU_S_DISABLED) |
                       (tiku_press_held(&c->press, REVERT)
                            ? TIKU_S_PRESSED : 0u));
    tiku_ui_button(s, r.test, tiku_str("button.test"),
                   tiku_press_held(&c->press, TEST_BTN) ? TIKU_S_PRESSED : 0u);
}

/** @brief Identify the tile or button under (@p x, @p y), or 0. */
static int
hit_control(tiku_trk_sounds_window_t *c, sound_layout_t r, int x, int y)
{
    if (inside(r.mute, x, y)) {
        return MUTE_TILE;
    }
    for (int i = 0; i < EVENT_TILES; i++) {
        if (inside(cell(r.events, i, EVENT_TILES), x, y)) {
            return EVENT_TILE + i;
        }
    }
    if (inside(r.defaults, x, y) && tiku_trk_soundprefs_defaultable(c->prefs)) {
        return DEFAULTS;
    }
    if (inside(r.revert, x, y) && revertable(c)) {
        return REVERT;
    }
    if (inside(r.test, x, y)) {
        return TEST_BTN;
    }
    return 0;
}

/** @brief Apply a released tile or button action. */
static void
activate(tiku_trk_sounds_window_t *c, int id)
{
    if (id == MUTE_TILE) {
        int vol = tiku_trk_soundprefs_volume(c->prefs);

        if (vol > 0) {
            c->unmuted_volume = vol;
            tiku_trk_prefs_set(c->prefs, "sound.volume", 0);
        } else {
            int restore = (c->unmuted_volume > 0) ? c->unmuted_volume : 80;

            tiku_trk_prefs_set(c->prefs, "sound.volume", restore);
        }
        apply(c);
        return;
    }
    if (id >= EVENT_TILE && id < EVENT_TILE + EVENT_TILES) {
        int which = id - EVENT_TILE;
        int want = !event_tile_on(c, which);

        if (which == 0) {
            tiku_trk_soundprefs_set_enabled(c->prefs, TIKU_SOUND_STARTUP, want);
            apply(c);
            if (want) { preview_sound(TIKU_SOUND_STARTUP); }
        } else if (which == 1) {
            tiku_trk_soundprefs_set_enabled(c->prefs, TIKU_SOUND_BEEP, want);
            apply(c);
            if (want) { preview_sound(TIKU_SOUND_BEEP); }
        } else if (which == 2) {
            tiku_trk_soundprefs_set_enabled(c->prefs, TIKU_SOUND_WINDOW_OPEN,
                                            want);
            tiku_trk_soundprefs_set_enabled(c->prefs, TIKU_SOUND_WINDOW_CLOSE,
                                            want);
            apply(c);
            if (want) { preview_sound(TIKU_SOUND_WINDOW_OPEN); }
        } else {
            tiku_trk_soundprefs_set_enabled(c->prefs, TIKU_SOUND_SHUTDOWN,
                                            want);
            apply(c);
            if (want) { preview_sound(TIKU_SOUND_SHUTDOWN); }
        }
        return;
    }
    if (id == DEFAULTS) {
        tiku_trk_soundprefs_defaults(c->prefs);
        apply(c);
        return;
    }
    if (id == REVERT) {
        revert_all(c);
        apply(c);
        return;
    }
    if (id == TEST_BTN) {
        preview_sound(TIKU_SOUND_BEEP);
    }
}

/** @brief Handle volume dragging and press/release on tiles and buttons. */
static int
event(tiku_window_t *window, const tiku_event_t *ev, void *context)
{
    tiku_trk_sounds_window_t *c = context;
    tiku_rect_t content = tiku_window_content(window);
    sound_layout_t r = panel_layout(content);
    int target;

    if (c->tracking) {
        int v = volume_at(r.track, ev->x);

        if (v > 0) {
            c->unmuted_volume = v;
        }
        tiku_trk_prefs_set(c->prefs, "sound.volume", v);
        tiku_trk_soundprefs_apply(c->prefs);
        if (ev->type == TIKU_EVENT_POINTER_UP) {
            c->tracking = 0;
            apply(c);
        } else {
            redraw(c);
        }
        return 1;
    }
    if (ev->type == TIKU_EVENT_POINTER_DOWN && ev->button == 1 &&
        inside(r.bar, ev->x, ev->y)) {
        int v = volume_at(r.track, ev->x);

        c->tracking = 1;
        if (v > 0) {
            c->unmuted_volume = v;
        }
        tiku_trk_prefs_set(c->prefs, "sound.volume", v);
        tiku_trk_soundprefs_apply(c->prefs);
        redraw(c);
        return 1;
    }
    target = hit_control(c, r, ev->x, ev->y);
    if (ev->type == TIKU_EVENT_POINTER_DOWN) {
        if (ev->button != 1 || target == 0) {
            return 0;
        }
        (void)tiku_press_arm(&c->press, target);
        redraw(c);
        return 1;
    }
    if (ev->type == TIKU_EVENT_POINTER_MOVE) {
        if (tiku_press_track(&c->press, target)) {
            redraw(c);
        }
        return c->press.id != 0;
    }
    if (ev->type == TIKU_EVENT_POINTER_UP && c->press.id != 0) {
        int id = tiku_press_release(&c->press, target);

        redraw(c);
        if (id != 0) {
            activate(c, id);
        }
        return 1;
    }
    return 0;
}

/** @brief Copy the file at @p from to @p to.  @return 0 when done. */
static int
copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb"), *out = NULL;
    char buf[4096];
    size_t n;
    int bad = (in == NULL);

    if (in != NULL) {
        (void)tiku_state_mkparents(to);
        out = fopen(to, "wb");
        bad = (out == NULL);
    }
    while (!bad && (n = fread(buf, 1, sizeof buf, in)) > 0) {
        bad = fwrite(buf, 1, n, out) != n;
    }
    if (in != NULL) {
        fclose(in);
    }
    if (out != NULL) {
        fclose(out);
    }
    return bad ? -1 : 0;
}

void
tiku_trk_sounds_window_chosen(tiku_trk_sounds_window_t *controller,
                              tiku_sound_event_t ev, const char *path)
{
    const char *base;
    char dir[1024], to[1200];

    if (path == NULL || ev < 0 || ev >= TIKU_SOUND_EVENTS) {
        return;
    }
    base = strrchr(path, '/');
    base = (base != NULL) ? base + 1 : path;
    if (strlen(base) >= TIKU_TRK_PREF_TEXT_MAX) {
        return;
    }
    (void)tiku_sounds_dir(dir, sizeof dir);
    snprintf(to, sizeof to, "%s/%s", dir, base);
    if (strcmp(to, path) != 0 && copy_file(path, to) != 0) {
        return;
    }
    tiku_trk_soundprefs_set_clip(controller->prefs, ev, base);
    (void)tiku_trk_soundprefs_offer(&controller->offer);
    apply(controller);
    preview_sound(ev);
}

int
tiku_trk_sounds_window_tracking(const tiku_trk_sounds_window_t *controller)
{
    return controller->tracking;
}

void
tiku_trk_sounds_window_init(tiku_trk_sounds_window_t *controller,
                            tiku_workspace_t *workspace,
                            tiku_trk_prefs_t *prefs, const char *path,
                            int screen_w, int screen_h, int *dirty,
                            tiku_trk_sounds_choose_fn choose,
                            void *choose_ctx)
{
    memset(controller, 0, sizeof *controller);
    controller->workspace = workspace;
    controller->prefs = prefs;
    controller->choose = choose;
    controller->choose_ctx = choose_ctx;
    controller->unmuted_volume = 80;
    if (path != NULL) {
        snprintf(controller->path, sizeof controller->path, "%s", path);
    }
    controller->screen_w = screen_w;
    controller->screen_h = screen_h;
    controller->dirty = dirty;
}

void
tiku_trk_sounds_window_close(tiku_trk_sounds_window_t *controller)
{
    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_close(controller->workspace, controller->window);
    }
    controller->window = NULL;
    controller->tracking = 0;
    controller->press = (tiku_press_t){ 0 };
    redraw(controller);
}

void
tiku_trk_sounds_window_destroy(tiku_trk_sounds_window_t *controller)
{
    tiku_trk_sounds_window_close(controller);
}

void
tiku_trk_sounds_window_open(tiku_trk_sounds_window_t *controller)
{
    tiku_rect_t frame;

    if (controller->window != NULL && controller->window->open) {
        tiku_workspace_activate(controller->workspace, controller->window);
        return;
    }
    for (int i = 0; i < TIKU_SOUND_EVENTS; i++) {
        controller->opened[i] =
            tiku_trk_soundprefs_enabled(controller->prefs, i);
        snprintf(controller->opened_clip[i],
                 sizeof controller->opened_clip[i], "%s",
                 tiku_trk_soundprefs_clip(controller->prefs, i));
    }
    controller->opened_volume = tiku_trk_soundprefs_volume(controller->prefs);
    if (controller->opened_volume > 0) {
        controller->unmuted_volume = controller->opened_volume;
    }
    (void)tiku_trk_soundprefs_offer(&controller->offer);
    controller->tracking = 0;
    controller->press = (tiku_press_t){ 0 };

    frame = fitted_frame(controller, NULL);
    controller->window = tiku_workspace_open(controller->workspace,
        tiku_str("title.sounds"), frame, draw, controller, NULL);
    if (controller->window != NULL) {
        controller->window->min_width = controller->window->frame.w;
        controller->window->min_height = controller->window->frame.h;
        tiku_window_set_handlers(controller->window, event, NULL, NULL);
    }
    redraw(controller);
}

tiku_window_t *
tiku_trk_sounds_window_handle(tiku_trk_sounds_window_t *controller)
{
    return controller->window;
}
