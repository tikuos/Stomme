/*
 * KintsugiOS v0.01 kits -- the foundation KintsugiDesktop and KintsugiTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@kinstugi-os.org>
 *
 * tiku_window.c - composited in-process windows.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_window.h"
#include "tiku_ui.h"

#include <string.h>

int
tiku_window_tab_h(void)
{
    int want = tiku_font_bold()->height + 6;   /* 21 at 12 px */
    int least = tiku_window_tab_button() + 6;

    return (want > least) ? want : least;
}

int
tiku_window_tab_button(void)
{
    int side = tiku_font_plain()->height - 3;  /* 12 at 12 px */

    return (side > 8) ? side : 8;
}

#define MIN_WIDTH 180
#define MIN_HEIGHT 90

struct tiku_workspace {
    uint64_t next_generation;
    tiku_surface_t *surface;
    int order[TIKU_WINDOW_MAX];  /**< Activation order, most recent last. */
    int count;
    int focused;
    tiku_rect_t reserved;
    tiku_hit_t track_what;
    int track_window;
    int track_x;
    int track_y;
    void (*backdrop)(tiku_surface_t *surface, void *context);
    void *backdrop_context;
    struct {
        tiku_surface_t *pixels;
        int valid, active;
        int changed;            /* forgotten since the content was drawn whole */
        int used;               /* a frame was drawn from the copy */
        int64_t whole_at;       /* the clock when it was drawn whole, or 0 */
    } cache[TIKU_WINDOW_MAX];
    int64_t now;                /* the clock, 0 when unset             */
    int animating;              /* the last draw left motion behind    */
    tiku_rect_t motion;         /* where that motion is, this frame and next */
    /* Ghosts: the last picture of a window just closed, shrinking and
     * fading where it was, or of one just minimized, moving to where it
     * went. */
    struct {
        tiku_surface_t *pixels;
        tiku_rect_t from, to;
        int widget;             /**< Draw this image below programs. */
        int64_t since;
        int64_t length;         /* how long it takes, microseconds     */
    } ghost[4];
    int cache_mode;
    int64_t cache_now;          /* the clock of the frame, 0 when not told */
    size_t cache_bytes;
    const tiku_theme_t *cache_theme;
    unsigned cache_font_gen;
    uint64_t content_draws, cache_hits;
    tiku_workspace_surfaces_t surfaces;
    tiku_window_t windows[TIKU_WINDOW_MAX];
};

/** @brief Retire a slot's pixel allocation before it is reused. */
static void cache_free(tiku_workspace_t *ws, int slot)
{
    tiku_surface_t *s = ws->cache[slot].pixels;
    if (s) {
        ws->cache_bytes -= (size_t)s->w*s->h*s->scale*s->scale*sizeof *s->px;
        ws->surfaces.release(ws->surfaces.context, s);
    }
    memset(&ws->cache[slot], 0, sizeof ws->cache[slot]);
}

void tiku_workspace_cache_forget(tiku_workspace_t *ws, tiku_window_t *w)
{
    if (!ws) return;
    for (int i = 0; i < TIKU_WINDOW_MAX; i++)
        if (!w || w == &ws->windows[i]) {
            ws->cache[i].valid = 0;
            ws->cache[i].changed = 1;
        }
}

void tiku_workspace_cache_mode(tiku_workspace_t *ws, int mode)
{
    if (!ws) return;
    ws->cache_mode = mode;
    if (mode == TIKU_CACHE_REFRESH) {
        /* Floating widgets invalidate their own cache when their content
         * changes, so a full-frame repaint keeps their pixels warm. */
        for (int i = 0; i < TIKU_WINDOW_MAX; i++) {
            if (!ws->windows[i].auto_hide_tab) ws->cache[i].valid = 0;
        }
    } else if (mode == TIKU_CACHE_OFF) {
        tiku_workspace_cache_forget(ws, NULL);
        for (int i = 0; i < TIKU_WINDOW_MAX; i++) cache_free(ws, i);
    }
}

size_t tiku_workspace_cache_release(tiku_workspace_t *ws)
{
    size_t bytes = ws ? ws->cache_bytes : 0;

    for (int i = 0; ws && i < TIKU_WINDOW_MAX; i++) {
        int64_t whole_at = ws->cache[i].whole_at;

        cache_free(ws, i);
        ws->cache[i].whole_at = whole_at;
    }
    return bytes;
}

void tiku_workspace_cache_clock(tiku_workspace_t *ws, int64_t now_us)
{
    if (ws) ws->cache_now = now_us;
}

void tiku_workspace_cache_stats(tiku_workspace_t *ws,
    uint64_t *draws, uint64_t *hits, size_t *bytes)
{
    if (draws) *draws = ws ? ws->content_draws : 0;
    if (hits) *hits = ws ? ws->cache_hits : 0;
    if (bytes) *bytes = ws ? ws->cache_bytes : 0;
}

/** @brief Whether @p x, @p y lies inside @p rect. */
static int
inside(tiku_rect_t rect, int x, int y)
{
    return x >= rect.x && x < rect.x + rect.w &&
           y >= rect.y && y < rect.y + rect.h;
}

/**
 * @brief List widgets below programs, keeping activation order in each layer.
 * @return The first program index, or the window count if there are none.
 * @note A window can acquire its widget role after opening.
 */
static int
stack_slots(const tiku_workspace_t *ws, uint8_t slots[TIKU_WINDOW_MAX])
{
    int count = 0;

    _Static_assert(TIKU_WINDOW_MAX <= UINT8_MAX + 1, "Window slot size");
    for (int i = 0; i < ws->count; i++) {
        int slot = ws->order[i];
        if (ws->windows[slot].auto_hide_tab) slots[count++] = slot;
    }
    int first_program = count;
    for (int i = 0; i < ws->count; i++) {
        int slot = ws->order[i];
        if (!ws->windows[slot].auto_hide_tab) slots[count++] = slot;
    }
    return first_program;
}

/** @brief Where slot @p slot stands in activation order, or -1. */
static int
order_index(tiku_workspace_t *workspace, int slot)
{
    int i;

    for (i = 0; i < workspace->count; i++) {
        if (workspace->order[i] == slot) {
            return i;
        }
    }
    return -1;
}

/**
 * @brief Where @p window's tab sits: flush with the frame's top-left, as
 *        wide as its parts, at most the frame's width and at least 60.
 */
static tiku_rect_t
tab_rect(const tiku_window_t *window)
{
    tiku_rect_t tab;
    /* The parts: the close button, the title in the bold face, the zoom
     * button when there is one, and the insets the draw uses. */
    int btn = tiku_window_tab_button();
    int width = btn + 16 +
                tiku_text_width(tiku_font_bold(), window->title) +
                (window->zoomable ? btn + 8 : 0) + 4;

    if (width > window->frame.w) { width = window->frame.w; }
    if (width < 60) { width = 60; }
    tab.x = window->frame.x;
    tab.y = window->frame.y;
    tab.w = width;
    tab.h = tiku_window_tab_h();
    return tab;
}

size_t tiku_workspace_size(void) { return sizeof(tiku_workspace_t); }
size_t tiku_workspace_align(void) { return _Alignof(tiku_workspace_t); }
tiku_workspace_t *tiku_workspace_init(void *storage, size_t bytes,
    tiku_surface_t *surface, const tiku_workspace_surfaces_t *surfaces)
{
    tiku_workspace_t *workspace = storage;
    if (!storage || bytes < sizeof *workspace ||
        (uintptr_t)storage % _Alignof(tiku_workspace_t) ||
        (surfaces && (surfaces->create || surfaces->capture) && !surfaces->release))
        return NULL;
    memset(workspace, 0, offsetof(tiku_workspace_t, windows));
    for (int i = 0; i < TIKU_WINDOW_MAX; ++i) workspace->windows[i].open = 0;
    workspace->surface = surface; workspace->focused = -1; workspace->track_window = -1;
    if (surfaces) workspace->surfaces = *surfaces;
    return workspace;
}
tiku_surface_t *tiku_workspace_surface(const tiku_workspace_t *workspace)
{ return workspace ? workspace->surface : NULL; }
void tiku_workspace_deinit(tiku_workspace_t *workspace)
{
    if (!workspace) return;
    workspace->now = 0;
    for (int g = 0; g < 4; ++g) {
        if (workspace->ghost[g].pixels) {
            workspace->surfaces.release(workspace->surfaces.context, workspace->ghost[g].pixels);
            workspace->ghost[g].pixels = NULL;
        }
    }
    while (workspace->count > 0)
        tiku_workspace_close(workspace, tiku_workspace_at(workspace, workspace->count - 1));
    tiku_workspace_end_track(workspace);
}

void
tiku_workspace_set_reserved(tiku_workspace_t *workspace,
                                 tiku_rect_t reserved)
{
    if (workspace != NULL) { workspace->reserved = reserved; }
}

int
tiku_workspace_count(const tiku_workspace_t *workspace)
{
    return (workspace != NULL) ? workspace->count : 0;
}

tiku_window_t *
tiku_workspace_at(tiku_workspace_t *workspace, int index)
{
    if (workspace == NULL || index < 0 || index >= workspace->count) {
        return NULL;
    }
    uint8_t slots[TIKU_WINDOW_MAX];
    stack_slots(workspace, slots);
    return &workspace->windows[slots[index]];
}

tiku_window_t *
tiku_workspace_focused(tiku_workspace_t *workspace)
{
    if (workspace == NULL || workspace->focused < 0) { return NULL; }
    return &workspace->windows[workspace->focused];
}

void
tiku_workspace_activate(tiku_workspace_t *workspace,
                             tiku_window_t *window)
{
    int slot, at, i;

    if (workspace == NULL || window == NULL) { return; }
    slot = (int)(window - workspace->windows);
    at = order_index(workspace, slot);
    if (at < 0) { return; }
    for (i = at; i < workspace->count - 1; i++) {
        workspace->order[i] = workspace->order[i + 1];
    }
    workspace->order[workspace->count - 1] = slot;
    workspace->focused = slot;
}

void
tiku_workspace_deactivate(tiku_workspace_t *workspace, tiku_window_t *window)
{
    if (workspace && tiku_workspace_focused(workspace) == window)
        workspace->focused = -1;
}

tiku_window_t *
tiku_workspace_find(tiku_workspace_t *workspace, void *tag)
{
    int i;

    for (i = 0; workspace != NULL && i < TIKU_WINDOW_MAX; i++) {
        if (workspace->windows[i].open && workspace->windows[i].tag == tag) {
            return &workspace->windows[i];
        }
    }
    return NULL;
}

tiku_window_t *
tiku_workspace_open(tiku_workspace_t *workspace, const char *title,
                         tiku_rect_t frame,
                         tiku_window_draw_fn draw, void *context,
                         void *tag)
{
    tiku_window_t *window;
    int slot;

    if (workspace == NULL) { return NULL; }
    window = (tag != NULL) ? tiku_workspace_find(workspace, tag) : NULL;
    if (window != NULL) {
        tiku_workspace_activate(workspace, window);
        return window;
    }
    for (slot = 0; slot < TIKU_WINDOW_MAX; slot++) {
        if (!workspace->windows[slot].open) { break; }
    }
    if (slot == TIKU_WINDOW_MAX) { return NULL; }
    window = &workspace->windows[slot];
    memset(window, 0, sizeof *window);
    window->generation = ++workspace->next_generation;
    size_t length = 0;
    if (title) while (length < sizeof window->title-1 && title[length]) ++length;
    if (length) memcpy(window->title, title, length);
    window->title[length] = 0;
    window->frame = frame;
    window->draw = draw;
    window->context = context;
    window->tag = tag;
    window->open = 1;
    window->opened_at = workspace->now;
    window->resizable = 1;
    window->zoomable = 1;
    workspace->order[workspace->count++] = slot;
    workspace->focused = slot;
    return window;
}

static float ease_out(float t);

#define GHOST_CLOSE_US    140000
#define GHOST_MINIMIZE_US 200000

/** @brief The band a window paints: its frame and the shadow past it. */
static tiku_rect_t
window_reach(const tiku_window_t *window)
{
    tiku_rect_t r = window->frame;

    r.x -= TIKU_WINDOW_SHADOW; r.y -= TIKU_WINDOW_SHADOW;
    r.w += 2 * TIKU_WINDOW_SHADOW; r.h += 2 * TIKU_WINDOW_SHADOW;
    return r;
}

/**
 * @brief Keep the last picture of @p window as a ghost bound for @p to.
 *
 * Taken off the surface as it stands, which holds the frame last shown,
 * since the compositor is called between frames.  Nothing is kept with
 * the clock at 0, for a minimized or hidden window, or when all four ghost
 * slots are in use.
 */
static void
ghost_take(tiku_workspace_t *ws, tiku_window_t *window, tiku_rect_t to,
           int64_t length)
{
    tiku_rect_t from = window_reach(window);
    int i;

    if (ws->now == 0 || ws->surface == NULL || window->minimized ||
        window->hidden || !ws->surfaces.capture) {
        return;
    }
    for (i = 0; i < 4; i++) {
        if (ws->ghost[i].pixels == NULL) { break; }
    }
    if (i == 4) {
        return;
    }
    ws->ghost[i].pixels = ws->surfaces.capture(ws->surfaces.context, ws->surface, from);
    if (ws->ghost[i].pixels == NULL) {
        return;
    }
    /* The grab may have been trimmed at the screen's edge. */
    if (from.x < 0) { from.w += from.x; from.x = 0; }
    if (from.y < 0) { from.h += from.y; from.y = 0; }
    if (from.x + from.w > ws->surface->w) { from.w = ws->surface->w - from.x; }
    if (from.y + from.h > ws->surface->h) { from.h = ws->surface->h - from.y; }
    ws->ghost[i].from = from;
    ws->ghost[i].to = to;
    ws->ghost[i].widget = window->auto_hide_tab != 0;
    ws->ghost[i].since = ws->now;
    ws->ghost[i].length = length;
}

/** @brief Note motion under @p r: this frame drew it there, the next may. */
static void
motion_add(tiku_workspace_t *ws, tiku_rect_t r)
{
    ws->motion = ws->animating ? tiku_rect_union(ws->motion, r) : r;
    ws->animating = 1;
}

/** @brief Draw closing and minimizing windows above their own layer. */
static void
ghosts_draw(tiku_workspace_t *ws, int widget)
{
    int i;

    for (i = 0; i < 4; i++) {
        int64_t age;
        float t;
        tiku_rect_t at;

        if (!ws->ghost[i].pixels || ws->ghost[i].widget != widget) continue;
        age = ws->now - ws->ghost[i].since;
        if (ws->now == 0 || age < 0 || age >= ws->ghost[i].length) {
            ws->surfaces.release(ws->surfaces.context, ws->ghost[i].pixels);
            ws->ghost[i].pixels = NULL;
            continue;
        }
        t = ease_out((float)age / (float)ws->ghost[i].length);
        at.x = ws->ghost[i].from.x +
               (int)((ws->ghost[i].to.x - ws->ghost[i].from.x) * t);
        at.y = ws->ghost[i].from.y +
               (int)((ws->ghost[i].to.y - ws->ghost[i].from.y) * t);
        at.w = ws->ghost[i].from.w +
               (int)((ws->ghost[i].to.w - ws->ghost[i].from.w) * t);
        at.h = ws->ghost[i].from.h +
               (int)((ws->ghost[i].to.h - ws->ghost[i].from.h) * t);
        if (at.w < 1) { at.w = 1; }
        if (at.h < 1) { at.h = 1; }
        tiku_blend_scaled(ws->surface, at, ws->ghost[i].pixels, 1.0f - t);
        motion_add(ws, tiku_rect_union(ws->ghost[i].from, ws->ghost[i].to));
    }
}

void
tiku_workspace_minimize(tiku_workspace_t *workspace, tiku_window_t *window,
                        tiku_rect_t to)
{
    if (workspace == NULL || window == NULL || !window->open) { return; }
    ghost_take(workspace, window, to, GHOST_MINIMIZE_US);
    window->minimized = 1;
}

void
tiku_workspace_restore(tiku_workspace_t *workspace, tiku_window_t *window)
{
    if (workspace == NULL || window == NULL || !window->open) { return; }
    if (window->minimized) {
        window->minimized = 0;
        window->opened_at = workspace->now;   /* it rises, as if new */
    }
}

void
tiku_workspace_close(tiku_workspace_t *workspace,
                          tiku_window_t *window)
{
    tiku_window_destroy_fn destroy;
    void *context;
    int slot, at, i;

    if (workspace == NULL || window == NULL || !window->open) { return; }
    {
        /* On its way out: the picture shrinks a little where it was. */
        tiku_rect_t to = window_reach(window);
        int dx = to.w / 24, dy = to.h / 24;

        to.x += dx; to.y += dy; to.w -= 2 * dx; to.h -= 2 * dy;
        ghost_take(workspace, window, to, GHOST_CLOSE_US);
    }
    slot = (int)(window - workspace->windows);
    at = order_index(workspace, slot);
    window->open = 0;
    cache_free(workspace, slot);
    if (at >= 0) {
        for (i = at; i < workspace->count - 1; i++) {
            workspace->order[i] = workspace->order[i + 1];
        }
        workspace->count--;
    }
    uint8_t slots[TIKU_WINDOW_MAX];
    stack_slots(workspace, slots);
    workspace->focused = -1;
    for (i = workspace->count - 1; i >= 0; i--) {
        tiku_window_t *next = &workspace->windows[slots[i]];
        if (!next->hidden && !next->minimized) {
            workspace->focused = slots[i];
            break;
        }
    }
    destroy = window->destroy;
    context = window->context;
    window->destroy = NULL;
    if (destroy != NULL) { destroy(window, context); }
}

void
tiku_window_set_plain(tiku_window_t *window, int plain)
{
    if (window != NULL) {
        window->plain = plain;
    }
}

void
tiku_window_set_opaque(tiku_window_t *window, int opaque)
{
    if (window != NULL) {
        window->opaque = opaque != 0;
    }
}

void
tiku_window_set_handlers(tiku_window_t *window,
                              tiku_window_event_fn event,
                              tiku_window_close_fn close_requested,
                              tiku_window_destroy_fn destroy)
{
    if (window != NULL) {
        window->event = event;
        window->close_requested = close_requested;
        window->destroy = destroy;
    }
}

int
tiku_window_send(tiku_window_t *window,
                      const tiku_event_t *event)
{
    if (window == NULL || !window->open || event == NULL ||
        window->event == NULL) {
        return 0;
    }
    return window->event(window, event, window->context);
}

int
tiku_workspace_request_close(tiku_workspace_t *workspace,
                                  tiku_window_t *window)
{
    if (workspace == NULL || window == NULL || !window->open) { return 0; }
    if (window->close_requested != NULL &&
        !window->close_requested(window, window->context)) {
        return 0;
    }
    tiku_workspace_close(workspace, window);
    return 1;
}

tiku_rect_t
tiku_window_content(const tiku_window_t *window)
{
    tiku_rect_t content;

    if (window->plain) {
        /* A plain window's content is inside its hairline. */
        content = tiku_inset(window->frame, 1);
        if (content.w < 0) { content.w = 0; }
        if (content.h < 0) { content.h = 0; }
        return content;
    }
    content.x = window->frame.x + TIKU_WINDOW_BORDER;
    content.y = window->frame.y + tiku_window_tab_h() +
                TIKU_WINDOW_BORDER;
    content.w = window->frame.w - 2 * TIKU_WINDOW_BORDER;
    content.h = window->frame.h - tiku_window_tab_h() -
                2 * TIKU_WINDOW_BORDER;
    if (content.w < 0) { content.w = 0; }
    if (content.h < 0) { content.h = 0; }
    return content;
}

tiku_rect_t
tiku_window_focus_area(const tiku_window_t *window)
{
    tiku_rect_t area;

    if (window->plain || !window->auto_hide_tab) { return window->frame; }
    area = tab_rect(window);
    area.h += TIKU_WINDOW_RADIUS;
    return area;
}

void
tiku_window_set_size_controls(tiku_window_t *window,
                                   int resizable, int zoomable)
{
    if (window != NULL) {
        window->resizable = resizable != 0;
        window->zoomable = zoomable != 0;
    }
}

void
tiku_window_set_tab_auto_hide(tiku_window_t *window, int enabled)
{
    if (window) window->auto_hide_tab = !!enabled;
}

tiku_hit_t
tiku_workspace_hit(tiku_workspace_t *workspace, int x, int y,
                        tiku_window_t **out)
{
    int i;

    if (out != NULL) { *out = NULL; }
    if (workspace == NULL) { return TIKU_HIT_NONE; }
    uint8_t slots[TIKU_WINDOW_MAX];
    stack_slots(workspace, slots);
    for (i = workspace->count - 1; i >= 0; i--) {
        tiku_window_t *window =
            &workspace->windows[slots[i]];
        tiku_rect_t tab, content;

        if (!window->open || window->minimized || window->hidden) { continue; }
        if (window->plain) {
            /* A plain window is all content. */
            if (!inside(window->frame, x, y)) { continue; }
            if (out != NULL) { *out = window; }
            return TIKU_HIT_CONTENT;
        }
        int show_tab = !window->auto_hide_tab ||
                       window == tiku_workspace_focused(workspace);
        if (!show_tab && y < window->frame.y + tiku_window_tab_h() - 1)
            continue;
        tab = tab_rect(window);
        if (show_tab && inside(tab, x, y)) {
            if (out != NULL) { *out = window; }
            int btn = tiku_window_tab_button();

            if (x < tab.x + btn + 6) {
                return TIKU_HIT_CLOSE;
            }
            if (window->zoomable && x > tab.x + tab.w - btn - 6) {
                return TIKU_HIT_ZOOM;
            }
            return TIKU_HIT_TAB;
        }
        if (!inside(window->frame, x, y)) { continue; }
        if (out != NULL) { *out = window; }
        if (window->resizable &&
            x > window->frame.x + window->frame.w - 16 &&
            y > window->frame.y + window->frame.h - 16) {
            return TIKU_HIT_RESIZE;
        }
        content = tiku_window_content(window);
        return inside(content, x, y) ? TIKU_HIT_CONTENT
                                     : TIKU_HIT_BORDER;
    }
    return TIKU_HIT_NONE;
}

void
tiku_workspace_begin_track(tiku_workspace_t *workspace,
                                tiku_window_t *window,
                                tiku_hit_t what, int x, int y)
{
    if (workspace == NULL || window == NULL) { return; }
    workspace->track_what = what;
    workspace->track_window = (int)(window - workspace->windows);
    workspace->track_x = x;
    workspace->track_y = y;
}

int
tiku_workspace_tracking(const tiku_workspace_t *workspace)
{
    return workspace != NULL && workspace->track_window >= 0;
}

tiku_window_t *tiku_workspace_moving(tiku_workspace_t *ws)
{
    return ws && ws->track_window >= 0 && ws->track_what == TIKU_HIT_TAB
        ? &ws->windows[ws->track_window] : NULL;
}

int
tiku_workspace_track(tiku_workspace_t *workspace, int x, int y)
{
    tiku_window_t *window;
    int dx, dy;

    if (workspace == NULL || workspace->track_window < 0) { return 0; }
    window = &workspace->windows[workspace->track_window];
    dx = x - workspace->track_x;
    dy = y - workspace->track_y;
    if (dx == 0 && dy == 0) { return 0; }
    workspace->track_x = x;
    workspace->track_y = y;
    if (workspace->track_what == TIKU_HIT_TAB) {
        window->frame.x += dx;
        window->frame.y += dy;
        if (window->frame.y < 0) { window->frame.y = 0; }
        if (window->frame.x + 40 > workspace->surface->w) {
            window->frame.x = workspace->surface->w - 40;
        }
        if (window->frame.x + window->frame.w < 40) {
            window->frame.x = 40 - window->frame.w;
        }
        if (window->frame.y + tiku_window_tab_h() >
            workspace->surface->h) {
            window->frame.y = workspace->surface->h -
                              tiku_window_tab_h();
        }
    } else if (workspace->track_what == TIKU_HIT_RESIZE) {
        window->frame.w += dx;
        window->frame.h += dy;
        if (window->frame.w < MIN_WIDTH) { window->frame.w = MIN_WIDTH; }
        if (window->frame.h < MIN_HEIGHT) { window->frame.h = MIN_HEIGHT; }
        if (window->frame.w < window->min_width) window->frame.w = window->min_width;
        if (window->frame.h < window->min_height) window->frame.h = window->min_height;
        window->zoom_valid = 0;
    } else {
        return 0;
    }
    return 1;
}

void
tiku_workspace_end_track(tiku_workspace_t *workspace)
{
    if (workspace != NULL) {
        workspace->track_window = -1;
        workspace->track_what = TIKU_HIT_NONE;
    }
}

int
tiku_workspace_zoom(tiku_workspace_t *workspace,
                         tiku_window_t *window, int fit_width,
                         int fit_height)
{
    tiku_rect_t was, wanted, content;
    int max_width, max_height;

    if (workspace == NULL || window == NULL) { return 0; }
    was = window->frame;
    wanted = was;
    content = tiku_window_content(window);
    wanted.w = fit_width + (was.w - content.w);
    wanted.h = fit_height + (was.h - content.h);
    max_width = workspace->surface->w - 10 - wanted.x;
    max_height = workspace->surface->h - 10 - wanted.y -
                 tiku_window_tab_h();
    if (workspace->reserved.w > 0 && wanted.x < workspace->reserved.x) {
        int room = workspace->reserved.x - wanted.x - 5;

        if (room < max_width) { max_width = room; }
    }
    if (wanted.w > max_width) { wanted.w = max_width; }
    if (wanted.h > max_height) { wanted.h = max_height; }
    if (wanted.w < 120) { wanted.w = 120; }
    if (wanted.h < 80) { wanted.h = 80; }
    if (wanted.w == was.w && wanted.h == was.h) {
        if (!window->zoom_valid) { return 0; }
        window->frame = window->saved_zoom;
        window->zoom_valid = 0;
        return 1;
    }
    window->saved_zoom = was;
    window->zoom_valid = 1;
    window->frame = wanted;
    return 1;
}

/** @brief Draw a tab's close or (@p zoom) zoom button at @p x, @p y. */
static void
draw_button(tiku_surface_t *surface, int x, int y, int zoom, int active,
            int down)
{
    int side = tiku_window_tab_button();
    tiku_rect_t button = { x, y, side, side };
    tiku_rgb_t face = active ? TIKU_C_TAB : TIKU_C_TAB_IDLE;

    tiku_ui_tab_widget(surface, button,
        zoom ? TIKU_TAB_ZOOM : TIKU_TAB_CLOSE, face, down);
}

/* The window content caches together stay within this many bytes; a
 * build may define a smaller budget. */
#ifndef TIKU_WINDOW_CACHE_BYTES
#define TIKU_WINDOW_CACHE_BYTES (64u * 1024u * 1024u)
#endif

/* A content drawn whole again this soon after the last time, changed in
 * between and with no frame drawn from its copy, is changing with the
 * frames: a video's, or a page following its window's corner. */
#define CACHE_STEADY_US 250000

/**
 * @brief Whether the content of slot @p slot, drawn whole in this frame,
 *        is left uncopied: its window is being resized, or it is changing
 *        with the frames.  Without the frame's clock only a resize leaves
 *        it uncopied.
 */
static int cache_passed(tiku_workspace_t *ws, int slot)
{
    int64_t since = ws->cache_now - ws->cache[slot].whole_at;
    int changing = ws->cache_now != 0 && ws->cache[slot].whole_at != 0 &&
        ws->cache[slot].changed && !ws->cache[slot].used &&
        since >= 0 && since < CACHE_STEADY_US;

    ws->cache[slot].whole_at = ws->cache_now;
    ws->cache[slot].changed = 0;
    ws->cache[slot].used = 0;
    return changing || (ws->track_window == slot &&
                        ws->track_what == TIKU_HIT_RESIZE);
}

/**
 * @brief Copy the content just drawn in @p r into slot @p slot's cache,
 *        when all of @p r is inside the clip, cache_passed() does not
 *        leave it uncopied and the caches stay within
 *        TIKU_WINDOW_CACHE_BYTES.
 */
static void cache_capture(tiku_workspace_t *ws, int slot, tiku_rect_t r,
                           int active)
{
    tiku_surface_t *s = ws->surface, *p = ws->cache[slot].pixels;
    int sc = s->scale > 0 ? s->scale : 1;
    size_t bytes = (size_t)r.w*r.h*sc*sc*sizeof *s->px;
    ws->cache[slot].valid = 0;
    if (r.x < s->clip.x || r.y < s->clip.y ||
        r.x+r.w > s->clip.x+s->clip.w ||
        r.y+r.h > s->clip.y+s->clip.h) return;
    if (cache_passed(ws, slot)) return;
    if (p && (p->w != r.w || p->h != r.h || p->scale != sc)) {
        int64_t whole_at = ws->cache[slot].whole_at;

        cache_free(ws, slot); p = NULL;
        ws->cache[slot].whole_at = whole_at;
    }
    if (!p) {
        if (!ws->surfaces.create) return;
        if (bytes > (size_t)TIKU_WINDOW_CACHE_BYTES - ws->cache_bytes) return;
        p = ws->surfaces.create(ws->surfaces.context, r.w, r.h, sc, 0);
        if (!p) return;
        ws->cache[slot].pixels = p; ws->cache_bytes += bytes;
    }
    for (int y = 0; y < r.h*sc; y++)
        memcpy(p->px+(size_t)y*r.w*sc,
            s->px+((size_t)r.y*sc+y)*(size_t)tiku_surface_stride(s)+(size_t)r.x*sc,
            (size_t)r.w*sc*sizeof *p->px);
    ws->cache[slot].valid = 1; ws->cache[slot].active = active;
}

/** @brief Whether this frame can copy the complete client from its cache. */
static int
cached_client(tiku_workspace_t *ws, tiku_window_t *w, tiku_rect_t r, int active)
{
    int slot = (int)(w - ws->windows);
    const tiku_surface_t *p = ws->cache[slot].pixels;
    int mode_ok = ws->cache_mode == TIKU_CACHE_REUSE ||
        (ws->cache_mode == TIKU_CACHE_REFRESH && w->auto_hide_tab);
    int active_ok = ws->cache[slot].active == active || w->auto_hide_tab;

    return w->draw && !ws->surface->record && mode_ok &&
           ws->cache[slot].valid && active_ok && p &&
           p->w == r.w && p->h == r.h &&
           p->scale == (ws->surface->scale > 0 ? ws->surface->scale : 1);
}

/** @brief Partition the part of the clip outside an opaque client into bands. */
static int
exposed_bands(tiku_rect_t clip, tiku_rect_t client, tiku_rect_t bands[4])
{
    int left = client.x > clip.x ? client.x : clip.x;
    int top = client.y > clip.y ? client.y : clip.y;
    int right = client.x + client.w < clip.x + clip.w ? client.x + client.w : clip.x + clip.w;
    int bottom = client.y + client.h < clip.y + clip.h ? client.y + client.h : clip.y + clip.h;
    int count = 0;

    if (left >= right || top >= bottom) {
        bands[0] = clip;
        return 1;
    }
    if (top > clip.y)
        bands[count++] = (tiku_rect_t){ clip.x, clip.y, clip.w, top - clip.y };
    if (bottom < clip.y + clip.h)
        bands[count++] = (tiku_rect_t){ clip.x, bottom, clip.w, clip.y + clip.h - bottom };
    if (left > clip.x)
        bands[count++] = (tiku_rect_t){ clip.x, top, left - clip.x, bottom - top };
    if (right < clip.x + clip.w)
        bands[count++] = (tiku_rect_t){ right, top, clip.x + clip.w - right, bottom - top };
    return count;
}

/**
 * @brief Draw window @p w's content in @p r: from its cache under
 *        TIKU_CACHE_REUSE when the cache matches, otherwise through its
 *        draw callback, caching the result unless caching is off.  A
 *        recording surface always draws.
 * @note The callback draws with the repaint region narrowed to @p r, so a
 *       clip it sets or resets stays inside the rectangle the cache holds.
 */
static void draw_content(tiku_workspace_t *ws, tiku_window_t *w,
                          tiku_rect_t r, int active)
{
    tiku_surface_t *s = ws->surface;
    int slot = (int)(w-ws->windows);
    tiku_surface_t *p = ws->cache[slot].pixels;
    if (!w->draw || r.w <= 0 || r.h <= 0) return;
    tiku_clip_set(s, r);
    if (s->clip.w <= 0 || s->clip.h <= 0) { tiku_clip_reset(s); return; }
    if (cached_client(ws, w, r, active)) {
        tiku_blit(s, r.x, r.y, p); ws->cache_hits++;
        ws->cache[slot].used = 1;
    } else {
        int bounded = s->damage_active;
        tiku_rect_t region = s->damage, inside = s->clip;

        ws->content_draws++;
        if (!s->record) tiku_clip_damage(s, &inside);
        w->draw(w, s, r, w->context);
        if (!s->record) tiku_clip_damage(s, bounded ? &region : NULL);
        tiku_clip_set(s, r);
        if (!s->record && ws->cache_mode != TIKU_CACHE_OFF)
            cache_capture(ws, slot, r, active);
    }
    tiku_clip_reset(s);
}

#define RISE_US 150000          /* a window opening lifts into place  */
#define RISE_PX 8

/** @brief Cubic ease-out of @p t. */
static float
ease_out(float t)
{
    float u = 1.0f - t;

    return 1.0f - u * u * u;
}

/**
 * @brief Draw @p window's shadow, frame, tab and content: rounded corners
 *        where no tab stands and a hairline edge.  @p lift scales the
 *        shadow's strength.
 */
static void
draw_window_at(tiku_workspace_t *workspace, tiku_window_t *window,
               int active, float lift)
{
    tiku_surface_t *surface = workspace->surface;
    const tiku_font_t *font = tiku_font_bold();
    int tab_h = tiku_window_tab_h();
    int show_tab = !window->auto_hide_tab || active;
    tiku_rect_t body = { window->frame.x,
        window->frame.y + tab_h - 1, window->frame.w,
        window->frame.h - tab_h + 1 };
    tiku_rect_t content = tiku_window_content(window);
    tiku_rgb_t tab_color = active ? TIKU_C_TAB
                                       : TIKU_C_TAB_IDLE;
    tiku_rgb_t dark = tiku_tint(TIKU_C_PANEL, 1.40f);
    int radius = TIKU_WINDOW_RADIUS;

    if (window->plain) {
        /* A plain window: a shadow, the panel and a hairline. */
        (void)active;
        tiku_shadow(surface, window->frame, TIKU_WINDOW_SHADOW_RADIUS,
                    radius + 1, 0.45f * lift);
        tiku_fill_round(surface, window->frame, radius + 1, TIKU_CORNER_ALL,
                        TIKU_C_PANEL);
        tiku_frame_round(surface, window->frame, radius + 1, TIKU_CORNER_ALL,
                         dark);
        draw_content(workspace, window, content, active);
        return;
    }
    /* The shadow is the body's; the tab stands in the band above it.  A
     * window that hides its tab casts the same shadow with the focus and
     * without: tiku_window_focus_area() leaves the shadow out. */
    tiku_shadow(surface, body, TIKU_WINDOW_SHADOW_RADIUS, radius,
                (active && !window->auto_hide_tab ? 0.45f : 0.30f) * lift);
    unsigned corners = show_tab ? TIKU_CORNER_ALL & ~TIKU_CORNER_TL : TIKU_CORNER_ALL;
    int covered = cached_client(workspace, window, content, active);
#if TIKU_WINDOW_OPAQUE_BANDS
    /* An opaque callback also supplies the pixels beneath the clip. */
    covered |= window->opaque && window->draw && !surface->record;
#endif
    if (covered) {
        tiku_rect_t clip = surface->clip, bands[4];
        int count = exposed_bands(clip, content, bands);

        for (int i = 0; i < count; i++) {
            tiku_clip_set(surface, bands[i]);
            tiku_fill_round(surface, body, radius, corners, TIKU_C_PANEL);
        }
        tiku_clip_set(surface, clip);
    } else {
        tiku_fill_round(surface, body, radius, corners, TIKU_C_PANEL);
    }
    tiku_frame_round(surface, body, radius,
                     show_tab ? TIKU_CORNER_ALL & ~TIKU_CORNER_TL :
                                TIKU_CORNER_ALL, dark);
    if (show_tab && (surface->record || !surface->damage_active ||
        (window->frame.y < surface->damage.y + surface->damage.h &&
         window->frame.y + tab_h > surface->damage.y))) {
        tiku_rect_t tab = tab_rect(window);
        int btn = tiku_window_tab_button();
        tiku_fill_round(surface, tab, radius, TIKU_CORNER_TOP, tab_color);
        tiku_frame_round(surface, tab, radius, TIKU_CORNER_TOP, dark);
        /* The tab meets the body along one row of its fill. */
        tiku_hline(surface, tab.x + 1, tab.y + tab.h - 1, tab.w - 2,
                        tab_color);
        draw_button(surface, tab.x + 4, tab.y + (tab_h - btn) / 2, 0, active,
                    window->pressed == TIKU_HIT_CLOSE);
        if (window->zoomable) {
            draw_button(surface, tab.x + tab.w - btn - 4,
                        tab.y + (tab_h - btn) / 2, 1, active,
                        window->pressed == TIKU_HIT_ZOOM);
        }
        tiku_rect_t label = { tab.x + btn + 8, tab.y,
            tab.w - btn - 16 - (window->zoomable ? btn + 8 : 0), tab_h };

        tiku_clip_set(surface, label);
        (void)tiku_text_centered(surface, font, label, window->title,
                                      TIKU_C_TABTEXT);
        tiku_clip_reset(surface);
    }
    draw_content(workspace, window, content, active);
    if (window->resizable) {
        /* The resize grip, inside the rounded corner. */
        int right = window->frame.x + window->frame.w - 5;
        int bottom = window->frame.y + window->frame.h - 5;
        tiku_rgb_t shade = tiku_tint(TIKU_C_PANEL, TIKU_DARKEN_2);
        tiku_rgb_t light = tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_MAX);
        for (int length = 10; length >= 4; length -= 3) {
            for (int j = 0; j < length; ++j) {
                int y = bottom - length + 1 + j;
                tiku_hline(surface, right - j, y, 1, shade);
                tiku_hline(surface, right - j, y + 1, 1, light);
            }
        }
    }
}

/** @brief Whether the opening animation offsets the window's drawn frame. */
static int
window_rising(const tiku_workspace_t *ws, const tiku_window_t *w)
{
    int64_t age = ws->now - w->opened_at;

    return ws->now != 0 && w->opened_at != 0 && age >= 0 && age < RISE_US;
}

/**
 * @brief Draw @p window; one opened within RISE_US rises the last
 *        RISE_PX pixels into place as its shadow deepens.  Only the
 *        picture moves: the frame that hit tests use stays put.
 */
static void
draw_window(tiku_workspace_t *workspace, tiku_window_t *window,
            int active)
{
    if (window_rising(workspace, window)) {
        int64_t age = workspace->now - window->opened_at;
        tiku_rect_t kept = window->frame;
        float t = ease_out((float)age / (float)RISE_US);

        window->frame.y += (int)((1.0f - t) * RISE_PX + 0.5f);
        draw_window_at(workspace, window, active, t);
        window->frame = kept;
        kept.h += RISE_PX;
        motion_add(workspace, kept);
        return;
    }
    draw_window_at(workspace, window, active, 1.0f);
}

void
tiku_workspace_set_now(tiku_workspace_t *workspace, int64_t now_us)
{
    if (workspace != NULL) {
        workspace->now = now_us;
    }
}

int
tiku_workspace_animating(const tiku_workspace_t *workspace)
{
    return workspace != NULL && workspace->animating;
}

tiku_rect_t
tiku_workspace_motion(const tiku_workspace_t *workspace)
{
    return (workspace != NULL && workspace->animating)
        ? workspace->motion : (tiku_rect_t){ 0, 0, 0, 0 };
}

void
tiku_workspace_set_backdrop(tiku_workspace_t *workspace,
    void (*draw)(tiku_surface_t *surface, void *context), void *context)
{
    if (workspace != NULL) {
        workspace->backdrop = draw;
        workspace->backdrop_context = context;
    }
}

/**
 * @brief The order index of the highest shown window that is opaque, stands
 *        still and holds all of @p clip in its content; -1 when there is
 *        none.  Nothing under it shows through the clip.
 */
static int
covering(const tiku_workspace_t *workspace, const uint8_t *slots, tiku_rect_t clip)
{
    for (int i = workspace->count - 1; i >= 0; i--) {
        const tiku_window_t *w = &workspace->windows[slots[i]];
        tiku_rect_t c;

        if (!w->open || w->minimized || w->hidden || !w->opaque) continue;
        if (window_rising(workspace, w)) continue;
        c = tiku_window_content(w);
        if (clip.x >= c.x && clip.y >= c.y && clip.x + clip.w <= c.x + c.w &&
            clip.y + clip.h <= c.y + c.h) {
            return i;
        }
    }
    return -1;
}

/** @brief Paint the desktop within the current clip. */
static void
draw_backdrop(tiku_workspace_t *ws)
{
    tiku_surface_t *s = ws->surface;

    tiku_fill(s, (tiku_rect_t){0, 0, s->w, s->h}, TIKU_C_BACKDROP);
    if (ws->backdrop) ws->backdrop(s, ws->backdrop_context);
}

/**
 * @brief Leave the moving widget's opaque client for its cached blit.
 * @note Its tab, border and shadow expose parts of the desktop. A window
 *       still rising draws at an offset from its frame.
 */
static void
draw_exposed_backdrop(tiku_workspace_t *ws)
{
    tiku_surface_t *s = ws->surface;
    tiku_window_t *w = tiku_workspace_moving(ws);
    tiku_rect_t bands[4], damage = s->damage, clip = s->clip, client;
    int count;

    if (!s->damage_active || !w || !w->open || !w->auto_hide_tab ||
        !w->opaque || w->hidden || w->minimized || window_rising(ws, w)) {
        draw_backdrop(ws);
        return;
    }
    client = tiku_window_content(w);
    if (!cached_client(ws, w, client, ws->track_window == ws->focused)) {
        draw_backdrop(ws);
        return;
    }
    count = exposed_bands(clip, client, bands);
    for (int i = 0; i < count; i++) {
        /* An icon may reset its clip while painting the desktop. */
        tiku_clip_damage(s, &bands[i]);
        draw_backdrop(ws);
    }
    tiku_clip_damage(s, &damage);
    tiku_clip_set(s, clip);
}

/** @brief Paint the visible windows from @p first up to but excluding @p end. */
static void
draw_layer(tiku_workspace_t *workspace, const uint8_t *slots, int first, int end)
{
    for (int i = first; i < end; i++) {
        tiku_window_t *window = &workspace->windows[slots[i]];

        tiku_rect_t clip = workspace->surface->clip;
        tiku_rect_t f = window->frame;
        /* The shadow reaches past the frame, so a window just outside
         * the clip may still lay something inside it. */
        f.x -= TIKU_WINDOW_SHADOW; f.y -= TIKU_WINDOW_SHADOW;
        f.w += 2 * TIKU_WINDOW_SHADOW; f.h += 2 * TIKU_WINDOW_SHADOW;
        if (window->open && !window->minimized && !window->hidden &&
            f.x < clip.x+clip.w && f.y < clip.y+clip.h &&
            f.x+f.w > clip.x && f.y+f.h > clip.y) {
            draw_window(workspace, window,
                        slots[i] == workspace->focused);
        }
    }
}

void
tiku_workspace_draw(tiku_workspace_t *workspace)
{
    int first, first_program;
    uint8_t slots[TIKU_WINDOW_MAX];

    if (workspace == NULL || workspace->surface == NULL) { return; }
    {
        const tiku_theme_t *th = tiku_theme();
        unsigned fg = tiku_font_generation();

        if (th != workspace->cache_theme || fg != workspace->cache_font_gen) {
            tiku_workspace_cache_forget(workspace, NULL);
            workspace->cache_theme = th;
            workspace->cache_font_gen = fg;
        }
    }
    first_program = stack_slots(workspace, slots);
    first = covering(workspace, slots, workspace->surface->clip);
    if (first < 0) {
        draw_exposed_backdrop(workspace);
        first = 0;
    }
    workspace->animating = 0;
    draw_layer(workspace, slots, first, first_program);
    ghosts_draw(workspace, 1);
    if (first < first_program) first = first_program;
    draw_layer(workspace, slots, first, workspace->count);
    ghosts_draw(workspace, 0);
}

void
tiku_workspace_draw_window(tiku_workspace_t *workspace,
                           tiku_window_t *window, tiku_surface_t *out)
{
    tiku_surface_t *shown;

    if (workspace == NULL || window == NULL || out == NULL || !window->open)
        return;
    shown = workspace->surface;
    workspace->surface = out;       /* drawn as shown, onto out */
    draw_window_at(workspace, window, 1, 0.0f);
    workspace->surface = shown;
}


void
tiku_window_publish_menus(struct tiku_window *window,
                               const tiku_menuset_t *menus,
                               tiku_menu_pick_fn pick, void *context)
{
    if (window == NULL) {
        return;
    }
    if (menus == NULL) {
        window->has_menus = 0;
        window->menu_pick = NULL;
        window->menu_pick_context = NULL;
        return;
    }
    window->menus = *menus;
    window->has_menus = 1;
    window->menu_pick = pick;
    window->menu_pick_context = context;
}

const tiku_menuset_t *
tiku_window_menus(struct tiku_window *window)
{
    return (window != NULL && window->has_menus) ? &window->menus : NULL;
}
