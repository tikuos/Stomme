/*
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * workspace.c - borrowed workspace storage, stacking, damage and teardown.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_window.h"
#include "tiku_ui.h"
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;} } while(0)
static union { max_align_t align; unsigned char bytes[256*1024]; } storage;
static tiku_rgb_t pixels[320*240], reference[320*240];
static unsigned destroyed, captured, released;
extern unsigned tiku_service_heap_calls;
static tiku_surface_t snapshot;
/** @brief Paint each window with its supplied content colour. */
static void paint(tiku_window_t *w,tiku_surface_t *s,tiku_rect_t r,void *context)
{ (void)w;tiku_fill(s,r,*(tiku_rgb_t *)context); }
/** @brief Paint the content, then, after a clip ended by a reset, a band
 *  reaching 8 pixels below the content. */
static void overhang(tiku_window_t *w,tiku_surface_t *s,tiku_rect_t r,void *context)
{
    (void)w;tiku_fill(s,r,*(tiku_rgb_t *)context);
    tiku_clip_set(s,(tiku_rect_t){r.x,r.y,10,10});tiku_clip_reset(s);
    tiku_fill(s,(tiku_rect_t){r.x,r.y+r.h-4,r.w,12},0x20c040);
}
/** @brief Count the desktop pixels exposed during a move. */
static void backdrop(tiku_surface_t *s, void *context)
{
    int *area = context;
    tiku_clip_reset(s);
    *area += s->clip.w * s->clip.h;
    tiku_fill(s, s->clip, 0x124a84);
}
/** @brief Count close notifications without changing workspace state. */
static void destroy(tiku_window_t *w,void *context)
{ (void)w;(void)context;++destroyed; }
/** @brief Keep the window open when its owner refuses a close. */
static int refuse(tiku_window_t *w,void *context)
{ (void)w;(void)context;return 0; }
/** @brief Lend one test snapshot to the workspace. */
static tiku_surface_t *capture(void *context,const tiku_surface_t *s,tiku_rect_t r)
{ (void)context;(void)s;(void)r;++captured;return &snapshot; }
/** @brief Count release of the test snapshot. */
static void release(void *context,tiku_surface_t *s)
{ (void)context;if(s==&snapshot)++released; }
/** @brief Lend pixels for the single window's client cache. */
static tiku_surface_t *client_cache(void *context, int width, int height,
                                    int scale, tiku_rgb_t ground)
{
    static tiku_rgb_t client_pixels[200 * 120];
    static tiku_surface_t client;
    (void)context;
    (void)ground;
    if (scale != 1 || width > 200 || height > 120) return NULL;
    client = (tiku_surface_t){ .w = width, .h = height, .scale = scale, .px = client_pixels };
    tiku_clip_reset(&client);
    return &client;
}

/**
 * @brief Draw a window with the focus and without, and check that the pixels
 *        that change lie in its focus area, shadow included.  A program's
 *        shadow changes, a widget's does not.
 * @return the pixels that change, or -1 when one lies outside.
 */
static long focus_changes(tiku_surface_t *s, int widget, int plain)
{
    static tiku_rgb_t red = 0xc04040;
    tiku_rect_t frame = { 60, 50, 180, 130 }, area;
    long changed = 0, cast = 0;
    tiku_workspace_t *ws = tiku_workspace_init(storage.bytes, sizeof storage.bytes, s, NULL);
    tiku_window_t *w = tiku_workspace_open(ws, "Clock", frame, paint, &red, NULL);

    if (!w) return -1;
    tiku_window_set_tab_auto_hide(w, widget);
    tiku_window_set_plain(w, plain);
    area = tiku_window_focus_area(w);
    if (!widget || plain) {
        if (memcmp(&area, &frame, sizeof area)) return -1;
        area = (tiku_rect_t){ area.x - TIKU_WINDOW_SHADOW, area.y - TIKU_WINDOW_SHADOW,
                              area.w + 2 * TIKU_WINDOW_SHADOW, area.h + 2 * TIKU_WINDOW_SHADOW };
    }
    tiku_workspace_activate(ws, w);
    tiku_workspace_draw(ws);
    memcpy(reference, pixels, sizeof pixels);
    tiku_workspace_deactivate(ws, w);
    tiku_workspace_draw(ws);
    for (int i = 0; i < 320 * 240; i++) {
        if (pixels[i] == reference[i]) continue;
        if (!tiku_rect_contains(area, i % 320, i / 320)) return -1;
        cast += !tiku_rect_contains(frame, i % 320, i / 320);
        changed++;
    }
    tiku_workspace_deinit(ws);
    return plain || (cast == 0) == widget ? changed : -1;
}
/** @brief Program windows cover widgets in the frame and in pointer dispatch. */
static int widget_layers(tiku_surface_t *s)
{
    tiku_workspace_t *ws = tiku_workspace_init(storage.bytes, sizeof storage.bytes, s, NULL);
    tiku_rect_t frame = { 32, 24, 200, 160 }, overlap = { 112, 96, 12, 12 };
    tiku_rgb_t blue = 0x1040ff, red = 0xff2010;
    tiku_window_t *app, *widget, *clock, *panel, *hit;

    CHECK(ws);
    app = tiku_workspace_open(ws, "Settings", frame, paint, &blue, NULL);
    widget = tiku_workspace_open(ws, "Weather", frame, paint, &red, &red);
    CHECK(app && widget);
    tiku_window_set_tab_auto_hide(widget, 1);
    tiku_window_set_opaque(widget, 1);
    tiku_window_set_opaque(app, 1);
    tiku_workspace_draw(ws);
    CHECK(pixels[96 * 320 + 112] == blue);
    CHECK(tiku_workspace_hit(ws, 112, 96, &hit) == TIKU_HIT_CONTENT && hit == app);
    CHECK(tiku_workspace_at(ws, 0) == widget && tiku_workspace_at(ws, 1) == app);
    clock = tiku_workspace_open(ws, "Clock", frame, paint, &red, NULL);
    panel = tiku_workspace_open(ws, "Panel", frame, paint, &blue, NULL);
    CHECK(clock && panel);
    tiku_window_set_tab_auto_hide(clock, 1);
    CHECK(tiku_workspace_open(ws, "Weather", frame, paint, &red, &red) == widget);
    CHECK(tiku_workspace_focused(ws) == widget);
    CHECK(tiku_workspace_at(ws, 0) == clock && tiku_workspace_at(ws, 1) == widget);
    CHECK(tiku_workspace_at(ws, 2) == app && tiku_workspace_at(ws, 3) == panel);
    tiku_workspace_activate(ws, app);
    tiku_workspace_activate(ws, widget);
    widget->frame.x += 36;
    tiku_workspace_begin_track(ws, widget, TIKU_HIT_TAB, 90, 30);
    CHECK(tiku_workspace_track(ws, 100, 30));
    tiku_clip_damage(s, &overlap);
    tiku_workspace_draw(ws);
    tiku_clip_damage(s, NULL);
    CHECK(pixels[96 * 320 + 112] == blue);
    CHECK(tiku_workspace_hit(ws, 112, 96, &hit) == TIKU_HIT_CONTENT && hit == app);
    CHECK(tiku_workspace_hit(ws, 260, 96, &hit) == TIKU_HIT_CONTENT && hit == widget);
    tiku_workspace_end_track(ws);
    tiku_workspace_minimize(ws, app, frame);
    CHECK(tiku_workspace_hit(ws, 112, 96, &hit) == TIKU_HIT_CONTENT && hit == panel);
    panel->hidden = 1;
    CHECK(tiku_workspace_hit(ws, 112, 96, &hit) == TIKU_HIT_CONTENT && hit == widget);
    tiku_workspace_restore(ws, app);
    CHECK(tiku_workspace_hit(ws, 112, 96, &hit) == TIKU_HIT_CONTENT && hit == app);
    tiku_workspace_close(ws, clock);
    CHECK(tiku_workspace_focused(ws) == app);
    tiku_workspace_deinit(ws);
    return 0;
}

/** @brief A window that is not on the screen leaves no picture as it closes. */
static int hidden_close(tiku_surface_t *s)
{
    tiku_workspace_surfaces_t ops = { .capture = capture, .release = release };
    tiku_workspace_t *ws = tiku_workspace_init(storage.bytes, sizeof storage.bytes, s, &ops);
    tiku_rect_t frame = { 32, 24, 200, 160 };
    tiku_window_t *shown, *hidden;
    unsigned before = captured;

    CHECK(ws);
    tiku_workspace_set_now(ws, 1000);
    shown = tiku_workspace_open(ws, "Shown", frame, paint, NULL, NULL);
    hidden = tiku_workspace_open(ws, "Hidden", frame, paint, NULL, NULL);
    CHECK(shown && hidden);
    hidden->hidden = 1;
    tiku_workspace_close(ws, hidden);
    CHECK(captured == before);
    tiku_workspace_close(ws, shown);
    CHECK(captured == before + 1);
    tiku_workspace_deinit(ws);
    return 0;
}

/** @brief Exercise native window behavior without native heap entry points. */
int main(void)
{
    tiku_surface_t s={.w=320,.h=240,.scale=1,.px=pixels};
    tiku_clip_reset(&s);memset(storage.bytes,0xa5,sizeof storage.bytes);
    CHECK(tiku_workspace_size()<=sizeof storage.bytes);
    CHECK((uintptr_t)storage.bytes%tiku_workspace_align()==0);
    CHECK(!tiku_workspace_init(storage.bytes,1,&s,NULL));
    CHECK(!tiku_workspace_init(storage.bytes+1,sizeof storage.bytes-1,&s,NULL));
    tiku_workspace_surfaces_t ops={.capture=capture};
    CHECK(!tiku_workspace_init(storage.bytes,sizeof storage.bytes,&s,&ops));
    CHECK(storage.bytes[0]==0xa5);
    tiku_workspace_t *ws=tiku_workspace_init(storage.bytes,sizeof storage.bytes,NULL,NULL);
    CHECK(ws&&tiku_workspace_count(ws)==0&&!tiku_workspace_surface(ws));
    tiku_workspace_draw(ws);tiku_workspace_deinit(ws);
    ws=tiku_workspace_init(storage.bytes,sizeof storage.bytes,&s,NULL);
    tiku_rgb_t red=0xff2010,blue=0x2040ff;
    tiku_window_t *a=tiku_workspace_open(ws,"Folder",(tiku_rect_t){10,10,200,150},paint,&red,&red);
    tiku_window_t *b=tiku_workspace_open(ws,"Information",(tiku_rect_t){100,70,200,150},paint,&blue,&blue);
    CHECK(a&&b&&tiku_workspace_count(ws)==2&&tiku_workspace_focused(ws)==b);
    CHECK(tiku_workspace_open(ws,"Ignored",(tiku_rect_t){0},NULL,NULL,&red)==a);
    CHECK(tiku_workspace_count(ws)==2&&tiku_workspace_focused(ws)==a);
    tiku_workspace_activate(ws,b);tiku_workspace_draw(ws);
    CHECK(pixels[120*320+140]==blue);
    /* Count the lit bevels crossing a column inside the resize corner. */
    int bevels = 0;
    for (int y = b->frame.y + b->frame.h - 16; y < b->frame.y + b->frame.h - 3; ++y)
        bevels += pixels[y * 320 + b->frame.x + b->frame.w - 7] ==
                  tiku_tint(TIKU_C_PANEL, TIKU_LIGHTEN_MAX);
    CHECK(bevels == 3);
    memcpy(reference,pixels,sizeof pixels);memset(pixels,0x55,sizeof pixels);
    /* Compare opaque, clipped callbacks with the complete uncached frame. */
    tiku_window_set_opaque(a,1);
    tiku_window_set_opaque(b,1);
    for(int y=0;y<240;y+=7){tiku_rect_t damage={0,y,320,y+7>240?240-y:7};
        tiku_clip_damage(&s,&damage);tiku_workspace_draw(ws);
        for(int yy=y+damage.h;yy<240;++yy)for(int x=0;x<320;++x)CHECK(pixels[yy*320+x]==0x55555555);
    }
    tiku_clip_damage(&s,NULL);CHECK(!memcmp(reference,pixels,sizeof pixels));
    tiku_window_t *hit=NULL;CHECK(tiku_workspace_hit(ws,140,120,&hit)==TIKU_HIT_CONTENT&&hit==b);
    tiku_workspace_minimize(ws,b,(tiku_rect_t){300,0,20,20});
    CHECK(b->minimized);
    CHECK(tiku_workspace_hit(ws,140,120,&hit)==TIKU_HIT_CONTENT&&hit==a);
    tiku_workspace_activate(ws,a);
    tiku_workspace_restore(ws,b);tiku_workspace_activate(ws,b);
    CHECK(!b->minimized&&tiku_workspace_focused(ws)==b);
    tiku_workspace_begin_track(ws,b,TIKU_HIT_TAB,140,75);
    CHECK(tiku_workspace_tracking(ws)&&tiku_workspace_track(ws,160,95));
    CHECK(b->frame.x==120&&b->frame.y==90);tiku_workspace_end_track(ws);
    CHECK(!tiku_workspace_tracking(ws));
    tiku_workspace_begin_track(ws,b,TIKU_HIT_RESIZE,320,240);
    CHECK(tiku_workspace_track(ws,280,200));CHECK(b->frame.w==180&&b->frame.h==110);
    tiku_workspace_end_track(ws);
    tiku_rect_t saved=b->frame;tiku_workspace_set_reserved(ws,(tiku_rect_t){260,0,60,240});
    CHECK(tiku_workspace_zoom(ws,b,310,200));CHECK(b->frame.x+b->frame.w<=260);
    CHECK(tiku_workspace_zoom(ws,b,310,200));CHECK(!memcmp(&saved,&b->frame,sizeof saved));
    tiku_window_set_handlers(b,NULL,refuse,destroy);CHECK(!tiku_workspace_request_close(ws,b));
    tiku_window_set_handlers(a,NULL,NULL,destroy);
    tiku_workspace_set_now(ws,1000);tiku_workspace_cache_mode(ws,TIKU_CACHE_REFRESH);
    tiku_workspace_draw(ws);tiku_workspace_deinit(ws);CHECK(destroyed==2);
    tiku_workspace_deinit(ws);CHECK(destroyed==2);
    ops.release=release;ws=tiku_workspace_init(storage.bytes,sizeof storage.bytes,&s,&ops);
    a=tiku_workspace_open(ws,"Folder",(tiku_rect_t){10,10,200,150},paint,&red,NULL);
    tiku_workspace_set_now(ws,1000);tiku_workspace_close(ws,a);
    CHECK(captured==1&&released==0);
    CHECK(tiku_workspace_open(ws,"Second",(tiku_rect_t){10,10,200,150},paint,&red,NULL));
    tiku_workspace_deinit(ws);CHECK(captured==1&&released==1);
    /* A callback that resets its own clip still draws only in its content,
     * so a frame that reuses the window's cache matches a full frame. */
    ops=(tiku_workspace_surfaces_t){.create=client_cache,.release=release};
    ws=tiku_workspace_init(storage.bytes,sizeof storage.bytes,&s,&ops);
    a=tiku_workspace_open(ws,"Overhang",(tiku_rect_t){40,40,200,120},overhang,&red,NULL);
    tiku_rect_t content=tiku_window_content(a),below={content.x,content.y+content.h-4,content.w,12};
    tiku_workspace_cache_mode(ws,TIKU_CACHE_REFRESH);tiku_workspace_draw(ws);
    CHECK(pixels[(content.y+content.h-1)*320+content.x+5]==0x20c040);
    CHECK(pixels[(content.y+content.h+2)*320+content.x+5]!=0x20c040);
    memcpy(reference,pixels,sizeof pixels);
    tiku_workspace_cache_mode(ws,TIKU_CACHE_REUSE);tiku_clip_damage(&s,&below);tiku_workspace_draw(ws);
    tiku_clip_damage(&s,NULL);CHECK(!memcmp(reference,pixels,sizeof pixels));
    tiku_workspace_begin_track(ws,a,TIKU_HIT_TAB,60,50);
    CHECK(tiku_workspace_track(ws,76,57));
    tiku_workspace_draw(ws);
    memcpy(reference,pixels,sizeof pixels);
    uint64_t hits;
    tiku_workspace_cache_stats(ws,NULL,&hits,NULL);
    CHECK(hits >= 2);
    tiku_workspace_cache_mode(ws,TIKU_CACHE_OFF);
    tiku_workspace_draw(ws);
    CHECK(!memcmp(reference,pixels,sizeof pixels));
    /* The moving widget covers the middle of a partial repaint. */
    int area = 0;
    tiku_rect_t damage = { 6, 8, 288, 198 };
    a->auto_hide_tab = 1;
    tiku_window_set_opaque(a, 1);
    tiku_workspace_set_backdrop(ws, backdrop, &area);
    tiku_workspace_cache_mode(ws, TIKU_CACHE_REFRESH);
    tiku_workspace_draw(ws);
    CHECK(tiku_workspace_track(ws, 81, 60));
    content = tiku_window_content(a);
    tiku_clip_damage(&s, &damage);
    tiku_workspace_cache_mode(ws, TIKU_CACHE_REUSE);
    area = 0;
    tiku_workspace_draw(ws);
    CHECK(area == damage.w * damage.h - content.w * content.h);
    CHECK(s.damage_active && !memcmp(&s.clip, &damage, sizeof damage));
    memcpy(reference, pixels, sizeof pixels);
    tiku_workspace_end_track(ws);
    tiku_clip_damage(&s, NULL);
    tiku_workspace_cache_mode(ws, TIKU_CACHE_OFF);
    tiku_workspace_draw(ws);
    CHECK(!memcmp(reference, pixels, sizeof pixels));
    tiku_workspace_deinit(ws);
    /* A content that changes between whole frames less than a quarter of a
     * second apart is drawn each time and not copied; one that stays the
     * same, changes slowly or is drawn without a clock is copied. */
    uint64_t drawn, drawn_now, used, used_now;
    ops = (tiku_workspace_surfaces_t){ .create = client_cache, .release = release };
    ws = tiku_workspace_init(storage.bytes, sizeof storage.bytes, &s, &ops);
    a = tiku_workspace_open(ws, "Film", (tiku_rect_t){ 40, 40, 200, 120 }, paint, &red, NULL);
    CHECK(a);
    tiku_clip_damage(&s, NULL);
    tiku_workspace_cache_mode(ws, TIKU_CACHE_REUSE);
    tiku_workspace_cache_clock(ws, 1000000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn, &used, NULL);
    tiku_workspace_cache_clock(ws, 1050000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn && used_now == used + 1);
    /* Changed after a frame was drawn from its copy: copied again. */
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 1100000); tiku_workspace_draw(ws);
    tiku_workspace_cache_clock(ws, 1120000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 1 && used_now == used + 2);
    /* Changed twice with no frame drawn from the copy between. */
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 1150000); tiku_workspace_draw(ws);
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 1200000); tiku_workspace_draw(ws);
    tiku_workspace_cache_clock(ws, 1250000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 4 && used_now == used + 2);
    tiku_workspace_cache_clock(ws, 1300000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 4 && used_now == used + 3);
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 1650000); tiku_workspace_draw(ws);
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 2050000); tiku_workspace_draw(ws);
    tiku_workspace_cache_clock(ws, 2100000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 6 && used_now == used + 4);
    tiku_workspace_cache_clock(ws, 0);
    tiku_workspace_cache_forget(ws, a); tiku_workspace_draw(ws);
    tiku_workspace_cache_forget(ws, a); tiku_workspace_draw(ws);
    tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 8 && used_now == used + 5);
    /* A window is not copied while its corner is dragged. */
    tiku_workspace_begin_track(ws, a, TIKU_HIT_RESIZE, 240, 160);
    CHECK(tiku_workspace_track(ws, 230, 150)); tiku_workspace_draw(ws);
    tiku_workspace_end_track(ws); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 10 && used_now == used + 5);
    tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 10 && used_now == used + 6);
    /* A content copied at a new size and changed again within the quarter
     * of a second is not copied the second time. */
    a->frame.w -= 10;
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 3000000); tiku_workspace_draw(ws);
    tiku_workspace_cache_forget(ws, a);
    tiku_workspace_cache_clock(ws, 3050000); tiku_workspace_draw(ws);
    tiku_workspace_cache_clock(ws, 3100000); tiku_workspace_draw(ws);
    tiku_workspace_cache_stats(ws, &drawn_now, &used_now, NULL);
    CHECK(drawn_now == drawn + 13 && used_now == used + 6);
    tiku_workspace_deinit(ws);
    /* The shrinking image of a closed widget stays under a program. */
    ops = (tiku_workspace_surfaces_t){ .capture = capture, .release = release };
    ws = tiku_workspace_init(storage.bytes, sizeof storage.bytes, &s, &ops);
    tiku_rect_t frame = { 32, 24, 200, 160 };
    a = tiku_workspace_open(ws, "Clock", frame, paint, &red, NULL);
    b = tiku_workspace_open(ws, "Editor", frame, paint, &blue, NULL);
    CHECK(a && b);
    tiku_window_set_tab_auto_hide(a, 1);
    snapshot = (tiku_surface_t){ .w = 320, .h = 240, .scale = 1, .px = reference };
    tiku_clip_reset(&snapshot);
    tiku_fill(&snapshot, snapshot.clip, red);
    tiku_workspace_set_now(ws, 1000);
    tiku_workspace_close(ws, a);
    tiku_workspace_draw(ws);
    CHECK(tiku_workspace_animating(ws) && pixels[96 * 320 + 112] == blue);
    tiku_workspace_deinit(ws);
    CHECK(widget_layers(&s) == 0);
    CHECK(hidden_close(&s) == 0);
    CHECK(focus_changes(&s, 0, 0) > 0 && focus_changes(&s, 1, 0) > 0);
    CHECK(focus_changes(&s, 1, 1) >= 0);
    ws=tiku_workspace_init(storage.bytes,sizeof storage.bytes,&s,NULL);
    for(int i=0;i<TIKU_WINDOW_MAX;++i)CHECK(tiku_workspace_open(ws,"Window",(tiku_rect_t){0,0,180,90},NULL,NULL,NULL));
    CHECK(!tiku_workspace_open(ws,"Full",(tiku_rect_t){0},NULL,NULL,NULL));
    tiku_workspace_deinit(ws);CHECK(!tiku_service_heap_calls);puts("PASS: borrowed window workspace");return 0;
}
