/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_doc_paint.c - what tiku_doc.h laid out, drawn.
 *
 * Rectangles use the piece and line tables. Links use the link ink and
 * a default underline; CSS can override their colour and decorations.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "tiku_doc_paint.h"

#include <string.h>

#include "tiku_font.h"
#include "tiku_text_layout.h"
#include "tiku_text_layout_paint.h"
#include "tiku_ui.h"

/** @brief The face a piece is drawn in. */
static const tiku_font_t *face_of(int face)
{
#ifndef TIKU_DISPLAYLESS
    return tiku_font_for_measure(face);
#else
    switch (face) {
    case TIKU_MEASURE_BOLD: return tiku_font_bold();
    case TIKU_MEASURE_MONO: return tiku_font_mono(0);
    default:
#ifndef TIKU_DISPLAYLESS
        if (face >= 10) return tiku_font_at(face);
#endif
        return tiku_font_plain();
    }
#endif
}

tiku_rgb_t tiku_doc_ink(int doc_ink)
{
    switch (doc_ink) {
    case TIKU_DOC_INK_FAINT:    return tiku_ink(TIKU_INK_FAINT);
    /* Code in a sentence takes the reserved-word ink. */
    case TIKU_DOC_INK_CODE:     return tiku_ink(TIKU_INK_WORD);
    /* The proportional faces have no italic cut, so emphasis takes the
     * path ink. */
    case TIKU_DOC_INK_EMPHASIS: return tiku_ink(TIKU_INK_PATH);
    case TIKU_DOC_INK_LINK:     return tiku_ink(TIKU_INK_LINK);
    default:                    return tiku_ink(TIKU_INK_PLAIN);
    }
}

/** @brief How bright a colour is, 0 to 255. */
static int luma(tiku_rgb_t c)
{
    return (int)((((c >> 16) & 255u) * 77u + ((c >> 8) & 255u) * 150u +
                  (c & 255u) * 29u) >> 8);
}

/** @brief @p ink when it can be told from @p ground, else black or white,
 *         whichever is further from the ground. */
static tiku_rgb_t legible(tiku_rgb_t ink, tiku_rgb_t ground)
{
    int a = luma(ink), b = luma(ground);

    if ((a > b ? a - b : b - a) >= 48) return ink;
    return b >= 128 ? 0x000000u : 0xffffffu;
}

/** @brief One piece's bytes, terminated, for the text call. */
static void piece_text(const tiku_doc_t *d, const tiku_doc_piece_t *pc,
                       char out[TIKU_TEXT_LINE_MAX])
{
    int n = pc->len < TIKU_TEXT_LINE_MAX - 1 ? pc->len : TIKU_TEXT_LINE_MAX - 1;

    while (n > 1 && ((unsigned char)tiku_doc_text(d, pc->off)[n] & 0xc0) == 0x80) {
        n--;
    }
    memcpy(out, tiku_doc_text(d, pc->off), (size_t)n);
    out[n] = 0;
}

/** @brief Paint a resolved container or cell background and uniform solid border. */
static void box_art(tiku_surface_t *s, const tiku_doc_t *d,
                       const tiku_doc_block_t *b, tiku_rect_t box, int origin)
{
    if (b->box.has_background) tiku_fill(s,box,b->box.background);
    int n = b->border_px;
    if (n) {
        tiku_rgb_t color = b->box.border_color > 0xffffffu ?
            tiku_doc_ink(TIKU_DOC_INK_PLAIN) : b->box.border_color;
        tiku_fill(s,(tiku_rect_t){box.x,box.y,box.w,n},color);
        tiku_fill(s,(tiku_rect_t){box.x,box.y+box.h-n,box.w,n},color);
        tiku_fill(s,(tiku_rect_t){box.x,box.y,n,box.h},color);
        tiku_fill(s,(tiku_rect_t){box.x+box.w-n,box.y,n,box.h},color);
    } else if (b->kind == TIKU_DOC_BLOCK_CELL && b->col == 0 && !b->box.border_declared) {
        int x = box.x, width = box.w;
        if (b->parent >= 0 && (d->block[b->parent].flags & TIKU_DOC_BLOCK_TABLE)) {
            /* A table that arranges the page has no rules. */
            if (d->block[b->parent].flags & TIKU_DOC_BLOCK_LAYOUT) return;
            x = origin+d->block[b->parent].content_x; width = d->block[b->parent].content_w;
        }
        tiku_hline(s,x,box.y+box.h-1,width,tiku_ink(TIKU_INK_FAINT));
    }
}

/** @brief The ground, rule or frame a block stands on. */
static void block_art(tiku_surface_t *s, const tiku_doc_t *d, int i,
                      tiku_rect_t r, int scroll,
                      const tiku_doc_paint_t *how)
{
    const tiku_doc_block_t *b = tiku_doc_block(d, i);
    tiku_rect_t box = tiku_doc_block_rect(d, i);

    box.x += r.x;
    box.y += r.y - scroll;
    switch (b->kind) {
    case TIKU_DOC_BLOCK_BOX:
    case TIKU_DOC_BLOCK_CELL:
        box_art(s,d,b,box,r.x);
        break;
    case TIKU_DOC_BLOCK_PRE:
        if (b->flags & TIKU_DOC_BLOCK_BOX_CHILD) break;
        box.x -= 6;
        box.w += 12;
        tiku_ui_sunken(s, box, TIKU_C_DOC);
        break;
    case TIKU_DOC_BLOCK_QUOTE:
        tiku_vline(s, box.x - 6, box.y, box.h,
                   tiku_ink(TIKU_INK_FAINT));
        break;
    case TIKU_DOC_BLOCK_RULE:
        tiku_hline(s, r.x, box.y + box.h / 2, r.w,
                   tiku_ink(TIKU_INK_FAINT));
        break;
    case TIKU_DOC_BLOCK_NOTICE:
        tiku_hline(s, r.x, box.y, r.w, tiku_ink(TIKU_INK_FAINT));
        if (how && how->cut) {
            tiku_text_line_draw(s, (tiku_rect_t){r.x, box.y + 2, r.w, box.h},
                                TIKU_MEASURE_PLAIN, how->cut,
                                tiku_ink(TIKU_INK_FAINT));
        }
        break;
    case TIKU_DOC_BLOCK_IMAGE: {
        const tiku_doc_image_t *im = NULL;

        if (b->image == TIKU_DOC_NONE) break;
        im = &d->image[b->image];
        if (im->w > 0 && im->h > 0) {
            tiku_rect_t where = {box.x, box.y, im->w, im->h};
            if (b->box.has_background) tiku_fill(s,where,b->box.background);

            if (how && how->image && im->src != TIKU_DOC_NONE) {
                how->image(how->image_ctx, tiku_doc_text(d, im->src), where);
            } else {
                tiku_frame(s, where, tiku_ink(TIKU_INK_FAINT));
            }
        } else if (b->nrun) {
            /* No pixels: the alt text is laid out as words, and framed
             * here. */
            tiku_frame(s, (tiku_rect_t){box.x - 4, box.y - 2, box.w + 8,
                                        box.h + 4},
                       tiku_ink(TIKU_INK_FAINT));
        }
        break;
    }
    default:
        break;
    }
}

void tiku_doc_draw_marked(tiku_surface_t *s, const tiku_doc_t *d,
                         tiku_rect_t r, const tiku_doc_paint_t *how,
                         tiku_doc_mark_fn mark, void *ctx)
{
    int scroll = how ? how->scroll : 0;
    int focus = how ? how->focus_link : TIKU_DOC_NONE;

    if (!s || !d) return;
    tiku_fill(s, r, d->has_ground ? d->ground : TIKU_C_DOC);
    if (!tiku_doc_laid(d)) return;
    tiku_clip_set(s, r);
    /* What a block stands on is drawn while a row of the block is in
     * the frame, or one of the two rows past it that a frame around its
     * words takes; its lines may all be outside.  The grounds of boxes
     * and cells lie under what the other blocks stand on. */
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < d->nblock; i++) {
            const tiku_doc_block_t *b = &d->block[i];
            int boxed = b->kind == TIKU_DOC_BLOCK_BOX || b->kind == TIKU_DOC_BLOCK_CELL;
            int y = (int)b->y;

            if (boxed != (pass == 0)) continue;
            if (y+b->h+2 <= scroll || y-2 >= scroll+r.h) continue;
            block_art(s,d,i,r,scroll,how);
        }
    }
    for (int i = 0; i < tiku_doc_line_count(d); i++) {
        const tiku_doc_line_t *ln = tiku_doc_line(d, i);
        int y = r.y + (int)ln->y - scroll;

        if (y + ln->h <= r.y) continue;
        /* Not a break: a table lays its cells side by side, so a line
         * past the frame may be followed by one back at the top of the
         * row and still to be drawn. */
        if (y >= r.y + r.h) continue;
        tiku_clip_set(s,r);
        const tiku_doc_block_t *b = &d->block[ln->block];
        if (b->kind == TIKU_DOC_BLOCK_CELL) {
            int left = r.x+b->content_x, right = left+b->content_w;
            if (left < r.x) left = r.x;
            if (right > r.x+r.w) right = r.x+r.w;
            tiku_clip_set(s,(tiku_rect_t){left,r.y,right > left ? right-left : 0,r.h});
        }
        for (int k = ln->piece0; k < ln->piece0 + ln->npiece; k++) {
            const tiku_doc_piece_t *pc = tiku_doc_piece(d, k);
            const tiku_doc_run_t *run = tiku_doc_run(d, pc->run);
            int x = r.x + ln->x + pc->x;
            tiku_rgb_t ink;

            if (!run) continue;
            if (run->flags & TIKU_DOC_RUN_BACKGROUND)
                tiku_fill(s,(tiku_rect_t){x,y,pc->w,ln->h},run->background);
            if (mark) mark(ctx, s, k, (tiku_rect_t){x, y, pc->w, ln->h});
            ink = run->flags & TIKU_DOC_RUN_COLOR ? run->color :
                                                    tiku_doc_ink(run->ink);
            /* A colour of the page's on a ground of the theme's, or the
             * other way about, may be the same colour: the words are
             * drawn so that they can be read.  Words inside an element
             * with a ground carry it as their run's background. */
            if (run->flags & TIKU_DOC_RUN_BACKGROUND) ink = legible(ink, run->background);
            else if (run->flags & TIKU_DOC_RUN_COLOR) ink = legible(ink, TIKU_C_DOC);
            if (how && how->text) {
                how->text(how->text_ctx,s,d,k,(tiku_rect_t){x,y,pc->w,ln->h},y+ln->ascent,ink);
                continue;
            }
            char text[TIKU_TEXT_LINE_MAX];
            piece_text(d, pc, text);
            tiku_text(s, face_of(run->face), x, y + ln->ascent, text, ink);
            if ((run->link != TIKU_DOC_NONE && !(run->flags & TIKU_DOC_RUN_LINK_PLAIN)) ||
                (run->flags & TIKU_DOC_RUN_UNDERLINE)) {
                /* Underlined as well as tinted: under a theme with no
                 * hue the line is all that tells a link from a word. */
                tiku_hline(s, x, y + ln->ascent + 2, pc->w, ink);
            }
            if (run->link != TIKU_DOC_NONE && run->link == focus)
                tiku_frame(s, (tiku_rect_t){x - 2, y, pc->w + 4, ln->h}, TIKU_C_FOCUS);
            if (run->flags & TIKU_DOC_RUN_STRIKE)
                tiku_hline(s, x, y + ln->ascent / 2, pc->w, ink);
        }
    }
    tiku_clip_reset(s);
}

void tiku_doc_draw(tiku_surface_t *s, const tiku_doc_t *d, tiku_rect_t r,
                   const tiku_doc_paint_t *how)
{
    tiku_doc_draw_marked(s, d, r, how, NULL, NULL);
}
