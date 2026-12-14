/* Corrected memory-map fixtures use the existing About parser unchanged;
 * this computer's own maps; the processor row's clock and name text and
 * its chip. */
#include <assert.h>
#include <time.h>
#include <stdio.h>
#include "tiku_shell_product.h"
#undef TIKU_SHELL_ABOUT_SYSTEM_RELEASE
/* The hosted and standalone paints read the same host facts. */
static int test_processor(char *out, size_t size, unsigned long *hz)
{
    snprintf(out, size, "Test CPU");
    *hz = 320000000;
    return 0;
}
static void test_memory(long *total, long *available)
{
    *total = 16384;
    *available = 8192;
}
#define tiku_sys_processor test_processor
#define tiku_sys_memory test_memory

static const char *release_text = "ExampleOS 2.7";
static void test_release(char *out, size_t size) { snprintf(out, size, "%s", release_text); }
#define TIKU_SHELL_ABOUT_SYSTEM_RELEASE test_release
#include "../../system/shared/ui/windows/tiku_trk_about_window.c"

/* The desktop's clock, for a build that links no task source; where
 * tiku_trk_task.c is linked, its own is used. */
__attribute__((weak)) int64_t tiku_trk_now(void)
{
    struct timespec ts;

    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/* What the fake host was asked for. */
static struct {
    int opened, drawn_opened, frames, redraws, sizeable;
    void (*draw)(void *app, uint32_t id, tiku_surface_t *s);
    void *app;
    int w, h;
} host;

static uint32_t fake_open(void *ctx, const char *title, int w, int h)
{ (void)ctx; (void)title; host.opened++; host.w = w; host.h = h; return 9; }
static int fake_frame(void *ctx, uint32_t id, const uint32_t *px, int w, int h)
{ (void)ctx; (void)id; (void)px; (void)w; (void)h; host.frames++; return 0; }
static int fake_sizeable(void *ctx, uint32_t id)
{ (void)ctx; assert(id); host.sizeable++; return 0; }
static void fake_close(void *ctx, uint32_t id) { (void)ctx; (void)id; }
static uint32_t fake_open_drawn(void *ctx, const char *title, int w, int h,
                                void (*draw)(void *, uint32_t, tiku_surface_t *), void *app)
{
    (void)ctx; (void)title;
    host.drawn_opened++; host.draw = draw; host.app = app; host.w = w; host.h = h;
    return 7;
}
static void fake_redraw(void *ctx, uint32_t id) { (void)ctx; (void)id; host.redraws++; }

static void row(about_state_t *st, const char *kind, const char *text)
{
    char line[128];
    snprintf(line, sizeof line, "%s", text);
    about_dev_estate(st, 0, kind, line);
}

int main(void)
{
    about_state_t st = {0};
    row(&st, "nvm", "kind\tFRAM");
    row(&st, "nvm", "total\t262144");
    row(&st, "nvm", "tier\t1024\t64");
    row(&st, "nvm", "store\t9316");
    assert(!strcmp(st.dev[0].lay[1].name, "FRAM"));
    assert(st.dev[0].lay[1].est[0].size == 1024);
    assert(st.dev[0].lay[1].est[0].used == 64);
    assert(st.dev[0].lay[1].est[1].size == 9316);
    assert(!st.dev[0].lay[1].est[1].live);
    row(&st, "nvm", "store\t9316\t4096");
    assert(st.dev[0].lay[1].est[2].live);
    assert(st.dev[0].lay[1].est[2].used == 4096);
    row(&st, "sram", "bank\t524288");
    row(&st, "sram", "static\t65536");
    row(&st, "sram", "stack\t36864\t8192");
    row(&st, "sram", "tier\t421888\t4096\t1");
    assert(st.dev[0].lay[0].est[0].size + st.dev[0].lay[0].est[1].size +
           st.dev[0].lay[0].est[2].size == st.dev[0].lay[0].total);
    assert(!strcmp(st.dev[0].lay[0].est[2].label, "tier"));
    row(&st, "sram", "tier\t65536\t128\t2");
    assert(!strcmp(st.dev[0].lay[0].est[3].label, "tier2"));
    memset(&st, 0, sizeof st);
    row(&st, "sram", "bank\t245760");
    row(&st, "sram", "static\t109616");
    row(&st, "sram", "tier\t261120\t64\t2");
    row(&st, "sram", "tier\t99264\t32\t1");
    row(&st, "sram", "guard\t4096");
    row(&st, "sram", "unassigned\t16");
    row(&st, "sram", "stack\t32768\t8192");
    row(&st, "sram", "bank2\t261120");
    assert(st.dev[0].lay[0].nest == 6);
    unsigned long primary = 0;
    for (int i = 0; i < st.dev[0].lay[0].nest; i++) {
        if (strcmp(st.dev[0].lay[0].est[i].label, "tier2"))
            primary += st.dev[0].lay[0].est[i].size;
    }
    assert(primary == st.dev[0].lay[0].total);
    assert(st.dev[0].lay[0].bank2 == 261120);
    assert(st.dev[0].lay[0].est[1].used == 64);
    assert(st.dev[0].lay[0].est[2].used == 32);
    tiku_rgb_t hue;
    assert(!strcmp(estate_look("guard", &hue), "Guard"));
    assert(!strcmp(estate_look("unassigned", &hue), "Unassigned"));
    /* Apollo: multi-MiB shared tier is separate from the TCM bank bar. */
    memset(&st, 0, sizeof st);
    row(&st, "sram", "bank\t524288");
    row(&st, "sram", "static\t280480");
    row(&st, "sram", "tier\t3112960\t4096\t2");
    row(&st, "sram", "tier\t206944\t32\t1");
    row(&st, "sram", "guard\t4096");
    row(&st, "sram", "unassigned\t0");
    row(&st, "sram", "stack\t32768\t8192");
    primary = 0;
    for (int i = 0; i < st.dev[0].lay[0].nest; i++) {
        if (strcmp(st.dev[0].lay[0].est[i].label, "tier2"))
            primary += st.dev[0].lay[0].est[i].size;
    }
    assert(primary == 524288);
    assert(st.dev[0].lay[0].est[1].size == 3112960);
    assert(st.dev[0].lay[0].est[1].used == 4096);
    puts("about_memory: map fixtures PASS");
    memset(&st, 0, sizeof st);
    row(&st, "sram", "bank\t100");
    row(&st, "sram", "tier\t100\t50");
    st.surface = tiku_surface_new(500, 120, 0);
    st.width = 500;
    paint_layout(&st, 0, 0, 0, 0);
    estate_look("tier", &hue);
    int bad_edge = st.surface->px[1 * 500 + 100] !=
                   tiku_tint(TIKU_C_PANEL, 1.18f);
    int bad_unused = st.surface->px[5 * 500 + 350] != tiku_tint(hue, 0.45f);
    tiku_surface_free(st.surface);
    if (bad_edge) puts("FAIL D-042: bar edge must be sunken");
    if (bad_unused) puts("FAIL D-043: unused capacity must be lighter");
    if (bad_edge || bad_unused) return 1;

    /* The local table includes each reported memory type, with space
     * available to allocators and file stores. */
    memset(&st, 0, sizeof st);
    about_host_refresh(&st);
    assert(host_h(&st) == 0);
    {
        static const char host_map[] =
            "sram\tbank\t393216\nsram\tbank2\t262144\n"
            "sram\tstatic\t196224\nsram\ttier\t180608\t0\t1\n"
            "sram\ttier\t65536\t16384\t2\nsram\tstack\t16384\t11812\n"
            "psram\tkind\tSDRAM\npsram\ttotal\t16777216\n"
            "psram\tfree\t121216\npsram\tstack\t2883584\t167164\n"
            "psram\theap\t8507392\t3600000\n"
            "nvm\tkind\tMRAM\nnvm\ttotal\t1048576\n"
            "nvm\tcode\t393216\t253952\nnvm\tpersist\t16384\n"
            "mem\tNOR\t58572800\t67108864\n";
        int width = about_content_w();
        int card_h = host_card_h();
        int hdr_h = 10 + tiku_font_bold()->height + 6;

        about_dev_facts(&st, ABOUT_HOST, host_map);
        assert(!strcmp(st.dev[ABOUT_HOST].lay[0].name, "SRAM"));
        assert(!strcmp(st.dev[ABOUT_HOST].lay[2].name, "SDRAM"));
        assert(!strcmp(st.dev[ABOUT_HOST].lay[1].name, "MRAM"));
        assert(host_free(&st, 0, 655360UL) == 180608UL + 65536UL - 16384UL);
        assert(host_free(&st, 2, 16777216UL) == 121216UL + 8507392UL - 3600000UL);
        assert(host_free(&st, 1, 1048576UL) == 393216UL - 253952UL);
        assert(!strcmp(st.dev[ABOUT_HOST].mem[0].label, "NOR"));
        assert(st.dev[ABOUT_HOST].mem[0].freeb == 58572800UL);
        assert(host_h(&st) == hdr_h + 4 * card_h + 3 * HOST_CARD_GAP + 12);
        assert(width == about_body_w() - 2 * TIKU_WINDOW_BORDER);
        st.surface = tiku_surface_new(width, host_h(&st), TIKU_C_PANEL);
        assert(st.surface);
        st.width = width;
        paint_host(&st, 0);
        /* Verify each memory card renders its card face and bar accent hue. */
        int bar_x = 18 + 8 + HOST_ICON + 10;
        int bar_y = hdr_h + HOST_CARD_PAD + tiku_font_plain()->height + 5 +
                    HOST_BAR_H / 2;
        assert(st.surface->px[bar_y * width + bar_x + 4] ==
               host_mem_hue(HOST_MEM_SRAM));
        int dram_y = bar_y + card_h + HOST_CARD_GAP;
        assert(st.surface->px[dram_y * width + bar_x + 4] ==
               host_mem_hue(HOST_MEM_DRAM));
        int nvm_y = dram_y + card_h + HOST_CARD_GAP;
        assert(st.surface->px[nvm_y * width + bar_x + 4] ==
               host_mem_hue(HOST_MEM_NVM));
        int flash_y = nvm_y + card_h + HOST_CARD_GAP;
        assert(st.surface->px[flash_y * width + bar_x + 4] ==
               host_mem_hue(HOST_MEM_FLASH));
        /* Right end of the NOR bar (13% used) shows the unfilled track. */
        int pct_col = tiku_text_width(tiku_font_plain(), "100%") + 8;
        int bar_end = width - 18 - 10 - pct_col - 4;
        assert(st.surface->px[flash_y * width + bar_end] ==
               tiku_tint(TIKU_C_PANEL, 1.06f));
        tiku_surface_free(st.surface);

        /* An unmounted store on NOR or NVM must not inflate used capacity to 100%. */
        memset(&st, 0, sizeof st);
        about_dev_facts(&st, ABOUT_HOST,
            "nvm\tkind\tFlash\nnvm\ttotal\t16777216\n"
            "nvm\tcode\t1048576\t524288\nnvm\tstore\t14680064\n"
            "mem\tNOR\t0\t67108864\t58679296\n");
        assert(host_unmounted(&st, 1, 16777216UL) == 14680064UL);
        assert(st.dev[ABOUT_HOST].mem[0].unmounted == 58679296UL);
        st.surface = tiku_surface_new(width, host_h(&st), TIKU_C_PANEL);
        assert(st.surface);
        st.width = width;
        paint_host(&st, 0);
        assert(st.surface->px[bar_y * width + bar_end] ==
               tiku_tint(TIKU_C_PANEL, 1.06f));
        assert(st.surface->px[dram_y * width + bar_end] ==
               tiku_tint(TIKU_C_PANEL, 1.06f));
        tiku_surface_free(st.surface);
    }
    puts("about_memory: local memory cards and bars PASS");

    /* A host that draws the window: the box keeps no surface, paints the
     * pixels it would paint on its own on the host's view, and asks for a
     * redraw where it would send a frame. */
    {
        tiku_app_services_t services = { 0 };
        void *state = NULL;
        about_state_t *box;
        tiku_surface_t *parent, *own, view;
        int ox = 17, oy = 11, bad = 0;

        services.open = fake_open;
        services.frame = fake_frame;
        services.sizeable = fake_sizeable;
        services.close = fake_close;
        services.open_drawn = fake_open_drawn;
        services.redraw = fake_redraw;
        assert(tiku_trk_about_app.start(&state, &services) == 0);
        box = state;
        assert(!strcmp(box->system_release, "ExampleOS 2.7"));
        int with_release = about_body_h(box);
        assert(host.drawn_opened == 1 && host.opened == 0 && host.frames == 0);
        assert(box->surface == NULL && host.redraws == 1 && host.app == box);
        assert(host.w == box->width && host.h == box->height);
        parent = tiku_surface_new(host.w + 40, host.h + 30, TIKU_RGB(1, 2, 3));
        own = tiku_surface_new(host.w, host.h, TIKU_C_PANEL);
        assert(parent && own);
        assert(tiku_surface_view(&view, parent, (tiku_rect_t){ ox, oy, host.w, host.h }) == 0);
        host.draw(host.app, 7, &view);
        assert(box->surface == NULL);
        box->surface = own;
        paint(box);
        box->surface = NULL;
        for (int y = 0; y < parent->h; y++)
            for (int x = 0; x < parent->w; x++) {
                int in = x >= ox && x < ox + host.w && y >= oy && y < oy + host.h;
                tiku_rgb_t want = in ? own->px[(y - oy) * own->w + x - ox] : TIKU_RGB(1, 2, 3);
                bad += parent->px[y * parent->w + x] != want;
            }
        assert(bad == 0);
        about_tick(state, tiku_trk_now() + 2000000);
        assert(host.redraws >= 2 && host.frames == 0);
        assert(host.sizeable == 1);
        tiku_event_t small = {.type = TIKU_EVENT_RESIZE, .width = 322, .height = 141};
        about_event(state, &small);
        about_tick(state, tiku_trk_now() + 3000000);
        assert(box->width == 322 && box->height == 141);
        tiku_surface_t *small_view = tiku_surface_new(322, 141, 0);
        host.draw(host.app, box->id, small_view);
        tiku_event_t wheel = {.type = TIKU_EVENT_WHEEL, .dy = 1};
        about_event(state, &wheel);
        assert(box->scroll.value > 0);
        tiku_surface_free(small_view);
        tiku_trk_about_app.stop(state);
        tiku_surface_free(own);
        tiku_surface_free(parent);

        /* Without those services: its own surface, sent as frames. */
        memset(&host, 0, sizeof host);
        services.open_drawn = NULL;
        services.redraw = NULL;
        release_text = "";
        assert(tiku_trk_about_app.start(&state, &services) == 0);
        box = state;
        assert(!box->system_release[0] && about_body_h(box) < with_release);
        assert(host.opened == 1 && host.frames == 1 && box->surface != NULL &&
               box->surface->w == box->width && box->surface->h == box->height);
        about_event(state, &small);
        assert(host.sizeable == 1 && box->surface->w == 322 && box->surface->h == 141);
        tiku_trk_about_app.stop(state);
    }
    puts("about_memory: a window the host draws PASS");

    /* The clock in MHz, from 1 GHz in GHz to the hundredth, none for 0. */
    char text[64];
    rate_text(320000000UL, text, sizeof text);
    assert(!strcmp(text, "320 MHz"));
    rate_text(159999800UL, text, sizeof text);
    assert(!strcmp(text, "160 MHz"));
    rate_text(2795000000UL, text, sizeof text);
    assert(!strcmp(text, "2.80 GHz"));
    rate_text(0UL, text, sizeof text);
    assert(text[0] == '\0');
    /* The name, with the count when there is more than one, or the count
     * alone. */
    processor_text(1, "ESP32-S31 rev 0.0", text, sizeof text);
    assert(!strcmp(text, "ESP32-S31 rev 0.0"));
    processor_text(2, "ESP32-S31 rev 0.0", text, sizeof text);
    assert(!strcmp(text, "2 x ESP32-S31 rev 0.0"));
    processor_text(1, "", text, sizeof text);
    assert(!strcmp(text, "1 processor"));
    processor_text(4, "", text, sizeof text);
    assert(!strcmp(text, "4 processors"));
    /* A name wider than the column ends in an ellipsis within it. */
    snprintf(text, sizeof text, "13th Gen Intel(R) Core(TM) i7-1360P with a long tail");
    fit_text(tiku_font_plain(), text, 120);
    assert(tiku_text_width(tiku_font_plain(), text) <= 120 &&
           !strcmp(text + strlen(text) - 3, "..."));
    snprintf(text, sizeof text, "short");
    fit_text(tiku_font_plain(), text, 400);
    assert(!strcmp(text, "short"));
    /* The chip: pins on each side, the graphite body, the gold die, and
     * nothing drawn outside its square. */
    {
        tiku_surface_t *s = tiku_surface_new(48, 48, TIKU_RGB(1, 2, 3));
        int inset = CHIP / 6, pitch = (CHIP - 2 * inset) / 6;

        paint_chip(s, 4, 4, CHIP);
        assert(s->px[(4 + CHIP / 2) * 48 + 4 + CHIP / 2] == TIKU_RGB(0xc9, 0xa2, 0x3f));
        assert(s->px[(4 + inset + 2) * 48 + 4 + CHIP - inset - 4] == TIKU_RGB(0x2a, 0x2e, 0x35));
        assert(s->px[(4 + 2) * 48 + 4 + inset + pitch] == TIKU_RGB(0xb8, 0xbe, 0xc8));
        assert(s->px[(4 + 2) * 48 + 4 + inset + 5 * pitch] == TIKU_RGB(0xb8, 0xbe, 0xc8));
        assert(s->px[(4 + CHIP - 3) * 48 + 4 + inset + 3 * pitch] == TIKU_RGB(0xb8, 0xbe, 0xc8));
        assert(s->px[(4 + inset + 2 * pitch) * 48 + 4 + 2] == TIKU_RGB(0xb8, 0xbe, 0xc8));
        assert(s->px[(4 + inset + 2 * pitch) * 48 + 4 + CHIP - 3] == TIKU_RGB(0xb8, 0xbe, 0xc8));
        for (int i = 0; i < 48; i++) {
            assert(s->px[1 * 48 + i] == TIKU_RGB(1, 2, 3) && s->px[i * 48 + 46] == TIKU_RGB(1, 2, 3));
        }
        tiku_surface_free(s);
    }
    return 0;
}
