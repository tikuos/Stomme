/* Native Fonts panel: family/size tiles, live refit, Revert, Defaults, and Escape. */
#include <assert.h>
#include "../../system/shared/ui/windows/tiku_trk_fonts_window.c"

/** @brief Send a press and optional release at the centre of @p r. */
static void click(tiku_trk_fonts_window_t *p, tiku_rect_t r, int complete)
{
    tiku_event_t ev = { .type = TIKU_EVENT_POINTER_DOWN, .button = 1,
                        .x = r.x + r.w / 2, .y = r.y + r.h / 2 };

    tiku_window_send(p->window, &ev);
    if (complete) {
        ev.type = TIKU_EVENT_POINTER_UP;
        tiku_window_send(p->window, &ev);
    }
}

int main(void)
{
    int dirty = 0;
    tiku_trk_fonts_window_t p;
    tiku_surface_t *s = tiku_surface_new(900, 700, TIKU_RGB(51, 102, 152));
    tiku_workspace_t *workspace = tiku_workspace_new(s);
    tiku_store_t *store = tiku_store_memory_open();

    tiku_trk_fonts_window_init(&p, workspace, NULL, store, 900, 700, &dirty);
    tiku_trk_fonts_window_open(&p);
    assert(p.window != NULL);
    tiku_workspace_draw(workspace);

    int initial = p.model.value.size;
    int pick_idx = (initial == 14) ? 1 : 2;
    int pick_size = font_sizes[pick_idx];
    font_layout_t l = panel_layout(tiku_window_content(p.window), 0);
    /* Dragging off a size tile cancels the press. */
    click(&p, cell(l.sizes, pick_idx, SIZE_COUNT), 0);
    assert(p.model.value.size == initial);
    tiku_event_t up = { .type = TIKU_EVENT_POINTER_UP, .button = 1, .x = 0, .y = 0 };
    tiku_window_send(p.window, &up);
    assert(p.model.value.size == initial);

    /* Picking another size applies immediately and Revert restores initial. */
    click(&p, cell(l.sizes, pick_idx, SIZE_COUNT), 1);
    assert(p.model.value.size == pick_size);
    tiku_workspace_draw(workspace);
    l = panel_layout(tiku_window_content(p.window), 0);
    click(&p, l.revert, 1);
    assert(p.model.value.size == initial);

    /* Every baked family and size fits cleanly inside the window. */
    for (int family = 0; family < 3; family++) {
        for (int size = 10; size <= 16; size += 2) {
            p.model.value.family = family;
            p.model.value.size = size;
            apply(&p);
            tiku_workspace_draw(workspace);
            l = panel_layout(tiku_window_content(p.window), 0);
            assert(l.families.y + l.families.h < l.sizes.y);
            assert(l.sizes.y + l.sizes.h < l.preview.y);
            assert(l.preview.y + l.preview.h < l.defaults.y);
            assert(l.defaults.x + l.defaults.w < l.revert.x);
            assert(l.revert.y + l.revert.h <= p.window->frame.y + p.window->frame.h);
        }
    }

    /* Pick Serif + 14 px, close via Escape, reopen and confirm persistence. */
    tiku_workspace_draw(workspace);
    l = panel_layout(tiku_window_content(p.window), 0);
    click(&p, cell(l.families, 1, visible_families(&p)), 1);
    click(&p, cell(l.sizes, 2, SIZE_COUNT), 1);
    assert(p.model.value.family == 1 && p.model.value.size == 14);
    tiku_event_t esc = { .type = TIKU_EVENT_KEY_DOWN, .key = TIKU_KEY_ESCAPE };
    tiku_window_send(p.window, &esc);
    assert(p.window == NULL);

    tiku_trk_fonts_window_open(&p);
    assert(p.window != NULL && p.model.value.family == 1 && p.model.value.size == 14);

    /* Extra dropped families paginate without changing window height. */
    tiku_workspace_draw(workspace);
    int h = p.window->frame.h;
    p.offer.count = 6;
    for (int i = 3; i < 6; i++) {
        snprintf(p.offer.name[i], sizeof p.offer.name[i], "Extra %d", i);
        p.offer.dropped[i] = 1;
    }
    tiku_workspace_draw(workspace);
    assert(p.window->frame.h == h);
    l = panel_layout(tiku_window_content(p.window), 0);
    click(&p, l.next, 1);
    assert(p.page == FAMILY_PAGE);
    click(&p, l.prev, 1);
    assert(p.page == 0);

    activate(&p, DEFAULTS);
    assert(p.model.value.family == 0 && p.model.value.size == initial);
    tiku_trk_fonts_window_close(&p);
    tiku_workspace_free(workspace);
    tiku_surface_free(s);
    tiku_store_free(store);
    puts("PASS: Fonts tiles, all families/sizes, drag-cancel, paging, Revert, Defaults and persistence");
    return 0;
}
