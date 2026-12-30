/* tiku_pdfview_jobs.inl -- part of tiku_pdfview.c: the worker jobs that
 * open a document, draw its pages and thumbnails, and search it.  Jobs on
 * an open document share its key and run one at a time; only their done
 * and free callbacks, which run on the loop, touch the viewer.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * SPDX-License-Identifier: Apache-2.0 */

/** @brief Page @p p's size as drawn at scale 1: rotation applied. */
static void pv_page_size(tiku_pdf_t *pdf, int p, float *w, float *h)
{
    double pw = 612, ph = 792;
    int rot = 0;

    (void)tiku_pdf_page_size(pdf, p, &pw, &ph, &rot);
    if (rot == 90 || rot == 270) {
        double t = pw;
        pw = ph;
        ph = t;
    }
    *w = (float)pw;
    *h = (float)ph;
}

/* ------------------------------------------------------------ opening  */

/** @brief Opening a file: the document and all a view needs up front. */
typedef struct {
    tiku_pdfview_t *owner;
    int generation, npage, noutline, may_copy, tried, nsig;
    tiku_pdf_err_t err;
    char path[TIKU_PATH_MAX], *title, password[TIKU_FIELD_MAX];
    char keyfile[TIKU_PATH_MAX];    /* a sealed document's key, or ""    */
    tiku_pdf_t *pdf;
    float *pw, *ph;
    tiku_pdf_outline_t *outline;
    tiku_pdf_signature_t *sig;      /* its signatures, checked here      */
} pv_load_t;

/** @brief On a worker: open (with the key file, for a sealed document),
 *         measure every page, read the outline, check the signatures. */
static void pv_load_run(void *ctx)
{
    pv_load_t *j = ctx;

    j->err = j->keyfile[0]
             ? tiku_pdf_open_key(j->path, j->keyfile, j->password, &j->pdf)
             : tiku_pdf_open_password(j->path, j->password, &j->pdf);
    memset(j->password, 0, sizeof j->password);   /* used; not kept */
    if (j->err != TIKU_PDF_OK) return;
    j->may_copy = tiku_pdf_may_copy(j->pdf);
    j->npage = tiku_pdf_pages(j->pdf);
    if (j->npage <= 0) {
        j->err = TIKU_PDF_BAD;
        return;
    }
    j->pw = malloc((size_t)j->npage * sizeof *j->pw);
    j->ph = malloc((size_t)j->npage * sizeof *j->ph);
    if (!j->pw || !j->ph) {
        j->err = TIKU_PDF_MEMORY;
        return;
    }
    for (int p = 0; p < j->npage; p++)
        pv_page_size(j->pdf, p, &j->pw[p], &j->ph[p]);
    if (tiku_pdf_lacking(j->pdf)) {
        j->err = TIKU_PDF_MEMORY;
        return;
    }
    j->noutline = tiku_pdf_outline(j->pdf, &j->outline);
    if (j->noutline < 0) j->noutline = 0;
    j->title = tiku_pdf_title(j->pdf);
    j->nsig = tiku_pdf_signatures(j->pdf, &j->sig);
}

/** @brief Why a file did not open, as a sentence for the status line. */
static const char *pv_load_error(tiku_pdf_err_t err)
{
    if (err == TIKU_PDF_NOT_PDF) return "That file is not a PDF.";
    if (err == TIKU_PDF_MEMORY)
        return "Not enough memory to open that PDF.";
    if (err == TIKU_PDF_UNSUPPORTED)
        return TIKU_PRODUCT_PDF_ENCRYPTION_MESSAGE;
    return TIKU_PRODUCT_PDF_DAMAGE_MESSAGE;
}

/** @brief A document that would not open for want of a password or a
 *         key: the password panel asks for it, and a sealed one's key
 *         file is asked for first.  @return 0 when @p j is not one. */
static int pv_load_locked(tiku_pdfview_t *c, pv_load_t *j)
{
    int sealed = j->err == TIKU_PDF_CERTIFICATE ||
                 j->err == TIKU_PDF_KEY_FILE || j->keyfile[0];

    if (j->err != TIKU_PDF_PASSWORD && j->err != TIKU_PDF_CERTIFICATE &&
        j->err != TIKU_PDF_KEY_FILE) return 0;
    c->locked = 1;
    c->sealed = sealed;
    snprintf(c->locked_path, sizeof c->locked_path, "%s", j->path);
    pv_forget_password(c);
    c->password_focus = 1;
    if (!sealed) {
        pv_say(c, j->tried ? "That password does not open it. Try again, "
                             "or press Escape." :
                             "This PDF is locked. Enter its password in the "
                             "password panel.");
    } else if (j->err == TIKU_PDF_PASSWORD) {
        pv_say(c, "That password does not open the key file. Try again, "
                  "or press Escape.");
    } else {
        c->keyfile[0] = 0;
        pv_say(
            c,
            j->err == TIKU_PDF_KEY_FILE
                ? TIKU_PRODUCT_PDF_THAT_IS_NOT_A_KEY_TIKUPDF_READS_AN_RSA_KEY_IN_A_P12_PFX
                "or .pem file. Choose another with File > Open Key..."
            : j->keyfile[0]
                ? "That key is not one this PDF was sealed to. "
                  "Choose another with File > Open Key..."
                : "This PDF is sealed to a certificate. Choose your key file "
                  "(.p12, .pfx or .pem), then type its password.");
        if (!j->keyfile[0] && c->choose) c->choose(c->ctx, 1);
    }
    pv_menus(c);
    return 1;
}

/** @brief What the document's signatures say, in a sentence. */
static void pv_sig_said(const tiku_pdfview_t *c, char *out, size_t cap)
{
    int bad = 0, i;
    const tiku_pdf_signature_t *last = &c->sig[c->nsig - 1];

    for (i = 0; i < c->nsig; i++)
        bad += c->sig[i].status != TIKU_PDF_SIG_GOOD;
    if (bad && c->nsig == 1)
        snprintf(out, cap, " Its signature does not hold: see Signatures.");
    else if (bad)
        snprintf(out, cap, " %d of its %d signatures do%s not hold: see "
                 "Signatures.", bad, c->nsig, bad == 1 ? "es" : "");
    else if (c->nsig == 1)
        snprintf(out, cap, " Signed by %.60s%s.", last->signer ?
                 last->signer : "an unnamed party", last->whole ? "" :
                 ", and added to since");
    else
        snprintf(out, cap, " %d signatures, each holding%s.", c->nsig,
                 last->whole ? "" : "; added to since the last");
}

/** @brief On the loop: the old document's place is noted and it goes;
 *         the new one is shown where it was last left, or from its first
 *         page fitted to the width, with Signatures open when signed. */
static void pv_load_done(void *ctx)
{
    pv_load_t *j = ctx;
    tiku_pdfview_t *c = j->owner;
    pv_doc_t *d;
    const char *name = strrchr(j->path, '/');

    if (j->generation != c->generation || !c->workspace) return;
    if (pv_load_locked(c, j)) return;
    if (j->err != TIKU_PDF_OK) {
        pv_say(c, pv_load_error(j->err));
        return;
    }
    d = calloc(1, sizeof *d);
    if (!d) {
        pv_say(c, "Not enough memory to open that PDF.");
        return;
    }
    /* Every allocation that can fail is made before the current document
     * is released. */
    pv_page_t *pages = calloc((size_t)j->npage, sizeof *pages);
    long *top = calloc((size_t)j->npage, sizeof *top);
    unsigned char *folded = calloc((size_t)j->noutline + 1, 1);
    int *rows = calloc((size_t)j->noutline + 1, sizeof *rows);
    if (!pages || !top || !folded || !rows) {
        free(pages); free(top); free(folded); free(rows); free(d);
        pv_say(c, "Not enough memory to show that PDF; "
               "the current document is unchanged.");
        return;
    }
    pv_recent_note(c);              /* where the one shown was left */
    pv_forget(c);
    c->locked = c->sealed = 0;
    c->keyfile[0] = 0;
    d->pdf = j->pdf;
    j->pdf = NULL;
    d->refs = 1;
    snprintf(d->key, sizeof d->key, "pdf:%p", (void *)d);
    atomic_init(&d->search, c->search_gen);
    c->doc = d;
    c->resource_document++;
    c->npage = j->npage;
    c->pw = j->pw;
    c->ph = j->ph;
    c->outline = j->outline;
    c->noutline = j->noutline;
    j->pw = j->ph = NULL;
    j->outline = NULL;
    c->pages = pages;
    c->top = top;
    c->folded = folded;
    c->rows = rows;
    pv_find_widest(c);
    pv_outline_start(c);
    snprintf(c->path, sizeof c->path, "%s", j->path);
    snprintf(c->title, sizeof c->title, "%s",
             j->title && j->title[0] ? j->title : name ? name + 1 : j->path);
    if (c->window)
        snprintf(c->window->title, sizeof c->window->title,
                 TIKU_PRODUCT_PDF_TITLE_FORMAT, name ? name + 1 : j->path);
    c->fit = PV_BY_WIDTH;
    c->may_copy = j->may_copy;
    c->sig = j->sig;
    c->nsig = j->nsig;
    j->sig = NULL;
    j->nsig = 0;
    if (c->nsig) {                  /* who signed it, shown at once */
        c->side = c->sigs = 1;
        c->thumbs = 0;
    }
    pv_recent_restore(c);
    pv_recent_note(c);
    char said[320], sigs[160] = "";
    if (c->nsig) pv_sig_said(c, sigs, sizeof sigs);
    snprintf(said, sizeof said, "%d page%s%s.%s", c->npage,
             c->npage == 1 ? "" : "s", c->noutline ? ", with an outline" : "",
             c->nsig ? sigs : c->touch
             ? " Drag to move the page; hold, then drag, to select text."
             : " Drag across text to select it; Ctrl+F finds.");
    pv_say(c, said);
    tiku_dialog_focus(&c->dialog, PV_CANVAS);
}

/** @brief After done, or instead of it: give back what was not taken. */
static void pv_load_free(void *ctx)
{
    pv_load_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    tiku_pdf_close(j->pdf);
    free(j->pw);
    free(j->ph);
    tiku_pdf_outline_free(j->outline, j->noutline);
    tiku_pdf_signatures_free(j->sig, j->nsig);
    free(j->title);
    c->loading = 0;
    if (c->workspace) {
        pv_menus(c);
        pv_changed(c);
    }
    pv_unref(c);
    free(j);
}

/** @brief Ask a worker to open @p path, with @p password when it is
 *         locked ("" for none); for a document sealed to certificates,
 *         @p keyfile and the key file's password.  One opening at a time. */
static int pv_load_as(tiku_pdfview_t *c, const char *path,
                      const char *keyfile, const char *password)
{
    pv_load_t *j;
    tiku_work_job_t work;

    if (!path || !*path || strlen(path) >= TIKU_PATH_MAX) return 0;
    if (c->loading) {
        pv_say(c, "A PDF is still opening. Try again in a moment.");
        return 0;
    }
    j = calloc(1, sizeof *j);
    if (!j) return 0;
    j->owner = c;
    j->generation = c->generation;
    snprintf(j->path, sizeof j->path, "%s", path);
    snprintf(j->keyfile, sizeof j->keyfile, "%s", keyfile);
    snprintf(j->password, sizeof j->password, "%s", password);
    j->tried = password[0] != '\0' || keyfile[0] != '\0';
    memset(&work, 0, sizeof work);
    work.run = pv_load_run;
    work.done = pv_load_done;
    work.free = pv_load_free;
    work.ctx = j;
    c->refs++;
    c->loading = 1;
    if (tiku_work_post(&work) != 0) {
        pv_load_free(j);
        pv_say(c, "The workers are busy. Try again in a moment.");
        return 0;
    }
    pv_say(c, "Opening...");
    pv_menus(c);
    return 1;
}

/** @brief Ask a worker to open @p path, with @p password when it is
 *         locked ("" for none).  One opening at a time. */
static int pv_load(tiku_pdfview_t *c, const char *path, const char *password)
{
    return pv_load_as(c, path, "", password);
}

/* ------------------------------------------------------------ drawing  */

/** @brief Drawing a band of a page, or reading the page's links and text. */
typedef struct {
    tiku_pdfview_t *owner;
    pv_doc_t *doc;
    int slot, page, nlink, failed;
    int lacking;                    /* drawn without a part of what it shows */
    int turn;                       /* the view's turn it is drawn at   */
    int y;                          /* the band's first row             */
    unsigned room;                  /* the view's count when asked for  */
    pv_cut_t cut;                   /* how the page is drawn            */
    long nch;
    tiku_rowpack_t *px;
    tiku_pdf_link_t *link;
    tiku_pdf_char_t *ch;
} pv_render_t;

/** @brief The rows of the band from row @p y of a page cut as @p cut. */
static int pv_band_rows(const pv_cut_t *cut, int y)
{
    return cut->h - y < cut->rows ? cut->h - y : cut->rows;
}

/** @brief On a worker: the band's pixels, packed. */
static void pv_render_run(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdf_pixmap_t pm = {0};
    int h = pv_band_rows(&j->cut, j->y);

    if (tiku_pdf_render_rect(j->doc->pdf, j->page, j->cut.scale, j->turn, 0,
                             j->y, j->cut.w, h, &pm) == 0) {
        j->lacking = tiku_pdf_lacking(j->doc->pdf);
        j->px = tiku_rowpack_new(pm.px, pm.w, pm.h);
        tiku_pdf_pixmap_free(&pm);
    }
    j->failed = j->px == NULL;
}

/** @brief On a worker: what the page says. */
static void pv_read_run(void *ctx)
{
    pv_render_t *j = ctx;

    j->nlink = tiku_pdf_links(j->doc->pdf, j->page, &j->link);
    if (j->nlink < 0) j->nlink = 0;
    j->nch = tiku_pdf_page_chars(j->doc->pdf, j->page, &j->ch);
    if (j->nch < 0) j->nch = 0;
}

/** @brief Keep the text of the pages used last, @c PV_TEXT_KEEP of them,
 *         never a page the selection or the view is on. */
static void pv_trim_text(tiku_pdfview_t *c)
{
    while (c->ntext > PV_TEXT_KEEP) {
        int old = -1;

        for (int p = 0; p < c->npage; p++) {
            pv_page_t *pg = &c->pages[p];
            if (!pg->text || pg->used == c->frame ||
                (c->selected && p >= c->anchor.page && p <= c->focus.page) ||
                (c->selected && p <= c->anchor.page && p >= c->focus.page))
                continue;
            if (old < 0 || pg->used < c->pages[old].used) old = p;
        }
        if (old < 0) return;
        tiku_pdf_links_free(c->pages[old].link, c->pages[old].nlink);
        free(c->pages[old].ch);
        c->pages[old].link = NULL;
        c->pages[old].ch = NULL;
        c->pages[old].nlink = 0;
        c->pages[old].nch = 0;
        c->pages[old].text = 0;
        c->ntext--;
    }
}

/**
 * @brief Tile @p t turned @p by degrees clockwise in its own place.
 * @return 0, or -1 with its pixels let go: there is no memory for the
 *         turned copy, or @p t is a band, which turned would be a column.
 */
static int pv_turn_tile(pv_tile_t *t, int by)
{
    int q = (by % 360 + 360) % 360 / 90, wide = t->w, high = t->h;
    uint32_t *out, *row;

    if (!q || !t->px) return 0;
    out = t->h == t->ph ? malloc((size_t)wide * (high + 1) * sizeof *out)
                        : NULL;
    row = out ? out + (size_t)wide * high : NULL;
    for (int y = 0; out && y < high; y++) {
        tiku_rowpack_row(t->px, y, 0, wide, row);
        for (int x = 0; x < wide; x++) {
            size_t at = q == 1 ? (size_t)x * high + (high - 1 - y) :
                        q == 2 ? (size_t)(high - 1 - y) * wide + (wide - 1 - x)
                               : (size_t)(wide - 1 - x) * high + y;
            out[at] = row[x];
        }
    }
    free(t->px);
    if (q % 2) {
        t->w = high;
        t->h = t->ph = wide;
    }
    t->px = out ? tiku_rowpack_new(out, t->w, t->h) : NULL;
    free(out);
    return t->px ? 0 : -1;
}

/** @brief Every band and thumbnail not wanted now given back, and the
 *         copies the workspace keeps of windows, for a page there was no
 *         memory for.  @return whether there was one. */
static int pv_shed(tiku_pdfview_t *c)
{
    int shed = tiku_workspace_cache_release(c->workspace) > 0;

    for (int i = 0; i < PV_TILES + PV_THUMB_KEEP; i++) {
        pv_tile_t *t = i < PV_TILES ? &c->tile[i] : &c->thumb[i - PV_TILES];
        if (!t->px || t->used == c->frame) continue;
        free(t->px);
        memset(t, 0, sizeof *t);
        t->page = -1;
        shed = 1;
    }
    return shed;
}

/** @brief Page @p pg, at scale @p scale, had too little memory for the band
 *         of @p j: what can be given back is, once, and then bands are cut
 *         smaller when there was no memory for the band itself.
 *  @return whether it is worth drawing again. */
static int pv_make_room(tiku_pdfview_t *c, pv_page_t *pg, double scale,
                        const pv_render_t *j)
{
    int more = 0;

    if (j->room != c->room) return 1;   /* there is more since it began */
    if (pg->again != scale) {
        pg->again = scale;
        more = pv_shed(c);
    }
    if (!more && j->failed && c->band > PV_BAND_FLOOR) {
        c->band /= 2;
        more = 1;
    }
    c->room += (unsigned)more;
    return more;
}

/** @brief Every page that failed or misses something drawn afresh when it
 *         is next in view. */
static void pv_retry(tiku_pdfview_t *c)
{
    for (int i = 0; i < PV_TILES + PV_THUMB_KEEP; i++) {
        pv_tile_t *t = i < PV_TILES ? &c->tile[i] : &c->thumb[i - PV_TILES];
        if (!t->px || t->page < 0 || !c->pages[t->page].poor) continue;
        free(t->px);
        memset(t, 0, sizeof *t);
        t->page = -1;
    }
    for (int p = 0; p < c->npage; p++) {
        c->pages[p].failed = c->pages[p].poor = 0;
        c->pages[p].again = 0;
    }
    c->band = PV_BAND_PIXELS;
}

/** @brief On the loop: the pixels go to their slot, turned to the view
 *         when it turned while they were drawn. */
static void pv_render_done(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;
    pv_tile_t *t = &c->tile[j->slot];

    if (!c->workspace || j->doc != c->doc) return;
    if (t->pending && t->page == j->page && t->y == j->y) {
        pv_page_t *pg = &c->pages[j->page];

        t->pending = 0;
        if ((j->lacking || j->failed) &&
            pv_make_room(c, pg, t->scale, j)) {
            t->page = -1;           /* asked for again, with more room */
            pv_changed(c);
            return;
        }
        t->px = j->px;
        j->px = NULL;
        if (j->lacking && !j->failed) {
            char said[160];
            pg->poor = 1;
            snprintf(said, sizeof said, "Page %d is shown without a picture "
                     "or font there is too little memory for. View > Retry "
                     "Failed Pages tries again.", j->page + 1);
            pv_say(c, said);
        }
        if (j->failed) {
            t->page = -1;
            pg->failed = 1;
            pv_say(c, "A page could not be drawn: there is too little "
                      "memory for it. View > Retry Failed Pages tries "
                      "again.");
        } else {
            t->w = t->px->w;
            t->h = t->px->h;
            if (pv_turn_tile(t, c->turn - j->turn) != 0)
                t->page = -1;       /* asked for again */
        }
    }
    pv_changed(c);
}

/** @brief After done or a cancel: the slot is let go if it still waits. */
static void pv_render_free(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    if (j->doc == c->doc) {
        pv_tile_t *t = &c->tile[j->slot];
        c->inflight--;
        if (t->pending && t->page == j->page && t->y == j->y) {
            t->pending = 0;
            t->page = -1;
        }
        if (c->workspace) pv_changed(c);
    }
    free(j->px);
    pv_doc_unref(j->doc);
    pv_unref(c);
    free(j);
}

/** @brief On the loop: the page's links and text are kept with it. */
static void pv_read_done(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;
    pv_page_t *pg;

    if (!c->workspace || j->doc != c->doc) return;
    pg = &c->pages[j->page];
    pg->link = j->link;
    pg->nlink = j->nlink;
    pg->ch = j->ch;
    pg->nch = j->nch;
    pg->text = 1;
    pg->used = c->frame;
    j->link = NULL;
    j->ch = NULL;
    c->ntext++;
    pv_trim_text(c);
    pv_changed(c);
}

/** @brief After done or a cancel: another page may be read. */
static void pv_read_free(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    if (j->doc == c->doc) c->reading--;
    tiku_pdf_links_free(j->link, j->nlink);
    free(j->ch);
    pv_doc_unref(j->doc);
    pv_unref(c);
    free(j);
}

/** @brief Give @p j to a worker behind the document's other jobs, with a
 *         hold on the viewer and on the document until @p let_go.
 *  @return 1, or 0 with @p j freed when the workers are busy. */
static int pv_post(tiku_pdfview_t *c, pv_render_t *j, void (*run)(void *),
                   void (*done)(void *), void (*let_go)(void *))
{
    tiku_work_job_t work;

    j->owner = c;
    j->doc = c->doc;
    j->turn = c->turn;
    memset(&work, 0, sizeof work);
    work.run = run;
    work.done = done;
    work.free = let_go;
    work.ctx = j;
    snprintf(work.key, sizeof work.key, "%s", c->doc->key);
    c->refs++;
    c->doc->refs++;
    if (tiku_work_post(&work) == 0) return 1;
    c->refs--;
    c->doc->refs--;
    free(j);
    return 0;
}

/** @brief The scale page @p p is drawn at: the view's, unless that would
 *         take more than @c PV_PAGE_PIXELS, when it is shown enlarged. */
static double pv_draw_scale(tiku_pdfview_t *c, int p)
{
    double area = (double)c->pw[p] * c->ph[p] * c->scale * c->scale;

    if (area <= (double)PV_PAGE_PIXELS) return c->scale;
    return sqrt((double)PV_PAGE_PIXELS / ((double)c->pw[p] * c->ph[p]));
}

/** @brief How page @p p is drawn at the view's scale and turn. */
static pv_cut_t pv_cut(tiku_pdfview_t *c, int p)
{
    pv_cut_t cut = { pv_draw_scale(c, p), 1, 1, 1 };
    int least;

    cut.w = (int)(pv_pw(c, p) * cut.scale + 0.5);
    cut.h = (int)(pv_ph(c, p) * cut.scale + 0.5);
    if (cut.w < 1) cut.w = 1;
    if (cut.h < 1) cut.h = 1;
    cut.rows = cut.h;
    if ((long)cut.w * cut.h > c->band) {
        cut.rows = (int)(c->band / cut.w);
        /* Few enough for PV_TILES of them to fill the view. */
        least = (c->laid_h / (PV_TILES - 4) / PV_BAND_LEAST + 1) *
                PV_BAND_LEAST;
        if (cut.rows < least) cut.rows = least;
        if (cut.rows > cut.h) cut.rows = cut.h;
    }
    return cut;
}

/** @brief A slot for a band of @p pixels more, giving back the bands
 *         wanted least recently, never one wanted now.  @return it, or -1. */
static int pv_slot(tiku_pdfview_t *c, long pixels)
{
    for (;;) {
        size_t held = 0, more = (size_t)pixels * 3;
        int free_slot = -1, old = -1;

        for (int i = 0; i < PV_TILES; i++) {
            pv_tile_t *t = &c->tile[i];
            if (t->px) held += t->px->bytes;
            if (t->pending) held += more;
            if (t->page < 0 && !t->pending) {
                if (free_slot < 0) free_slot = i;
            } else if (!t->pending && t->used != c->frame &&
                       (old < 0 || t->used < c->tile[old].used)) {
                old = i;
            }
        }
        if (free_slot >= 0 && held + more <= (size_t)PV_BYTES)
            return free_slot;
        if (old < 0) return -1;
        free(c->tile[old].px);
        memset(&c->tile[old], 0, sizeof c->tile[old]);
        c->tile[old].page = -1;
    }
}

/** @brief Ask a worker to draw the band of page @p p from row @p y, cut as
 *         @p cut says.  @return 1, or 0 when it has to be asked again. */
static int pv_request(tiku_pdfview_t *c, int p, const pv_cut_t *cut, int y)
{
    pv_render_t *j;
    pv_tile_t *t;
    int slot;

    if (!c->doc || c->inflight >= PV_INFLIGHT || c->pages[p].failed)
        return 0;
    slot = pv_slot(c, (long)cut->w * cut->rows);
    if (slot < 0) return 0;
    j = calloc(1, sizeof *j);
    if (!j) return 0;
    j->slot = slot;
    j->page = p;
    j->cut = *cut;
    j->y = y;
    j->room = c->room;
    t = &c->tile[slot];
    t->page = p;
    t->y = y;
    t->h = pv_band_rows(cut, y);
    t->ph = cut->h;
    t->scale = c->scale;
    t->pending = 1;
    t->used = c->frame;
    c->inflight++;
    if (pv_post(c, j, pv_render_run, pv_render_done, pv_render_free))
        return 1;
    t->page = -1;
    t->pending = 0;
    c->inflight--;
    return 0;
}

/** @brief Ask a worker for page @p p's links and text, once the bands in
 *         view wait for nothing. */
static void pv_read(tiku_pdfview_t *c, int p)
{
    pv_render_t *j;

    if (!c->doc || c->inflight || c->reading || c->pages[p].text) return;
    j = calloc(1, sizeof *j);
    if (!j) return;
    j->page = p;
    c->reading++;
    if (!pv_post(c, j, pv_read_run, pv_read_done, pv_read_free))
        c->reading--;
}

/* --------------------------------------------------------- thumbnails  */

/** @brief The scale page @p p fits the thumbnail box at, turned. */
static double pv_thumb_scale(tiku_pdfview_t *c, int p)
{
    double sx = PV_THUMB_W / fmax(pv_pw(c, p), 1);
    double sy = PV_THUMB_H / fmax(pv_ph(c, p), 1);

    return sx < sy ? sx : sy;
}

/** @brief Page @p p's thumbnail, drawn or on its way; NULL for neither. */
static pv_tile_t *pv_thumb(tiku_pdfview_t *c, int p)
{
    for (int i = 0; i < PV_THUMB_KEEP; i++)
        if (c->thumb[i].page == p) return &c->thumb[i];
    return NULL;
}

/** @brief On the loop: the small page goes to its slot, unless the view
 *         turned while it was drawn: then it is asked for again. */
static void pv_thumb_done(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;
    pv_tile_t *t = &c->thumb[j->slot];

    if (!c->workspace || j->doc != c->doc) return;
    if (j->turn != c->turn && t->pending && t->page == j->page) {
        t->pending = 0;
        t->page = -1;
    }
    if (t->pending && t->page == j->page) {
        t->pending = 0;
        if (j->failed) {
            t->page = -1;
            c->pages[j->page].failed = 1;
        } else {
            t->px = j->px;
            t->w = t->px->w;
            t->h = t->px->h;
            j->px = NULL;
        }
    }
    pv_changed(c);
}

/** @brief After done or a cancel: the slot is let go if it still waits. */
static void pv_thumb_free(void *ctx)
{
    pv_render_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    if (j->doc == c->doc) {
        pv_tile_t *t = &c->thumb[j->slot];
        c->thumb_busy--;
        if (t->pending && t->page == j->page) {
            t->pending = 0;
            t->page = -1;
        }
        if (c->workspace) pv_changed(c);
    }
    free(j->px);
    pv_doc_unref(j->doc);
    pv_unref(c);
    free(j);
}

/**
 * @brief Ask a worker to draw page @p p small, when the pages in view
 *        wait for nothing: thumbnails come one at a time, behind them.
 *        The slot is the free one, or the one shown least lately.
 */
static int pv_thumb_request(tiku_pdfview_t *c, int p)
{
    pv_render_t *j;
    int slot = -1;

    if (!c->doc || c->inflight || c->thumb_busy || c->pages[p].failed)
        return 0;
    for (int i = 0; i < PV_THUMB_KEEP; i++) {
        pv_tile_t *t = &c->thumb[i];
        if (t->pending) continue;
        if (t->page < 0) { slot = i; break; }
        if (t->used != c->frame &&
            (slot < 0 || t->used < c->thumb[slot].used)) slot = i;
    }
    if (slot < 0 || !(j = calloc(1, sizeof *j))) return 0;
    free(c->thumb[slot].px);
    memset(&c->thumb[slot], 0, sizeof c->thumb[slot]);
    j->slot = slot;
    j->page = p;
    j->cut.scale = pv_thumb_scale(c, p);
    j->cut.w = (int)(pv_pw(c, p) * j->cut.scale + 0.5);
    j->cut.h = (int)(pv_ph(c, p) * j->cut.scale + 0.5);
    if (j->cut.w < 1) j->cut.w = 1;
    if (j->cut.h < 1) j->cut.h = 1;
    j->cut.rows = j->cut.h;         /* the whole page */
    c->thumb[slot].page = p;
    c->thumb[slot].pending = 1;
    c->thumb[slot].used = c->frame;
    c->thumb_busy++;
    if (pv_post(c, j, pv_render_run, pv_thumb_done, pv_thumb_free)) return 1;
    c->thumb[slot].page = -1;
    c->thumb[slot].pending = 0;
    c->thumb_busy--;
    return 0;
}

/* ---------------------------------------------------------- searching  */

/** @brief One stretch of pages searched for the folded query. */
typedef struct {
    tiku_pdfview_t *owner;
    pv_doc_t *doc;
    int gen, from, to, nq, nmatch, cap;
    int scanned, failed, limited;
    int keep_case, whole;           /* Match Case, Whole Words          */
    uint32_t q[TIKU_FIELD_MAX];
    pv_match_t *match;
} pv_search_t;

/** @brief A character as a search compares it: the kinds of space,
 *         hyphen and quote a typeset page uses folded together, and case
 *         too unless @p keep_case. */
static uint32_t pv_fold(uint32_t cp, int keep_case)
{
    if (cp == '\n' || cp == '\t' || cp == '\r' || cp == 0xa0) return ' ';
    if (keep_case && cp < 0x80) return cp;
    if (cp < 0x80) return (uint32_t)tolower((int)cp);
    if (!keep_case && cp >= 0xc0 && cp <= 0xde && cp != 0xd7) return cp + 0x20;
    if (cp == 0x2010 || cp == 0x2011 || cp == 0x2013 || cp == 0x2212)
        return '-';
    if (cp == 0x2018 || cp == 0x2019) return '\'';
    if (cp == 0x201c || cp == 0x201d) return '"';
    return cp;
}

/** @brief The boxes of characters @p a to @p b (inclusive): one a line. */
static void pv_match_boxes(pv_match_t *m, const tiku_pdf_char_t *ch, long a,
                           long b)
{
    m->nr = 0;
    for (long i = a; i <= b; i++) {
        const tiku_pdf_char_t *k = &ch[i];
        float *r;

        if (k->x1 <= k->x0) continue;
        r = m->nr ? m->r[m->nr - 1] : NULL;
        if (r && k->y0 < r[3] - 1 && k->y1 > r[1] + 1) {
            if (k->x0 < r[0]) r[0] = k->x0;
            if (k->y0 < r[1]) r[1] = k->y0;
            if (k->x1 > r[2]) r[2] = k->x1;
            if (k->y1 > r[3]) r[3] = k->y1;
        } else if (m->nr < 4) {
            r = m->r[m->nr++];
            r[0] = k->x0; r[1] = k->y0; r[2] = k->x1; r[3] = k->y1;
        } else {
            r = m->r[3];
            if (k->x0 < r[0]) r[0] = k->x0;
            if (k->x1 > r[2]) r[2] = k->x1;
            if (k->y1 > r[3]) r[3] = k->y1;
        }
    }
}

/** @brief Whether @p cp belongs to a word: an ASCII letter, digit or '_',
 *         or a character from U+00C0 on other than the multiplication and
 *         division signs. */
static int pv_wordy(uint32_t cp)
{
    return cp < 0x80 ? isalnum((int)cp) || cp == '_'
                     : cp >= 0xc0 && cp != 0xd7 && cp != 0xf7;
}

/** @brief Every place on page @p p where the query stands, spaces folded
 *         to one so a phrase broken over two lines is still found; with
 *         Whole Words, only where no letter touches either end. */
static void pv_search_page(pv_search_t *j, int p, const tiku_pdf_char_t *ch,
                           long n)
{
    uint32_t *f = malloc((size_t)n * sizeof *f);
    long *at = malloc((size_t)n * sizeof *at), m = 0;

    if (!f || !at) j->failed = 1;

    for (long i = 0; f && at && i < n; i++) {
        uint32_t cp = pv_fold(ch[i].cp, j->keep_case);
        if (cp == ' ' && (m == 0 || f[m - 1] == ' ')) continue;
        f[m] = cp;
        at[m++] = i;
    }
    for (long i = 0; f && at && i + j->nq <= m; i++) {
        int k = 0;
        while (k < j->nq && f[i + k] == j->q[k]) k++;
        if (k < j->nq) continue;
        if (j->whole && ((i > 0 && pv_wordy(f[i - 1])) ||
                         (i + j->nq < m && pv_wordy(f[i + j->nq]))))
            continue;
        if (j->nmatch == j->cap) {
            int cap = j->cap ? j->cap * 2 : 32;
            pv_match_t *grown = realloc(j->match, (size_t)cap * sizeof *grown);
            if (!grown) { j->failed = 1; break; }
            j->match = grown;
            j->cap = cap;
        }
        j->match[j->nmatch].page = p;
        pv_match_boxes(&j->match[j->nmatch], ch, at[i], at[i + j->nq - 1]);
        j->nmatch++;
        i += j->nq - 1;
        if (j->nmatch >= PV_MATCHES) { j->limited = 1; break; }
    }
    free(f);
    free(at);
}

/** @brief On a worker: read each page's text and look for the query;
 *         a newer search, or a closed document, stops it between pages. */
static void pv_search_run(void *ctx)
{
    pv_search_t *j = ctx;

    for (int p = j->from; p < j->to && j->nmatch < PV_MATCHES; p++) {
        tiku_pdf_char_t *ch = NULL;
        long n;

        if (atomic_load(&j->doc->search) != j->gen) return;
        n = tiku_pdf_page_chars(j->doc->pdf, p, &ch);
        if (n < 0) j->failed = 1;
        if (n > 0) pv_search_page(j, p, ch, n);
        free(ch);
        if (j->failed || j->limited) break;
        j->scanned++;
    }
}

static int pv_search_post(tiku_pdfview_t *c, int from);
static void pv_find_step(tiku_pdfview_t *c, int dir);

/** @brief Put how the search stands in the status line; a search that
 *         failed or reached the match limit is called incomplete. */
static void pv_search_status(tiku_pdfview_t *c)
{
    char said[320];
    if (c->search_failed)
        snprintf(said, sizeof said, "Search incomplete: could not read or "
                 "search all pages. %d matches retained. "
                 "Press Enter to retry.", c->nmatch);
    else if (c->search_limited)
        snprintf(said, sizeof said, "Showing the first %d matches; "
                 "result limit reached. Narrow your search.", c->nmatch);
    else if (c->cur >= 0 && c->cur < c->nmatch)
        snprintf(said, sizeof said, "Match %d of %d%s.", c->cur + 1,
                 c->nmatch, c->searching ? " so far" : "");
    else if (c->searching)
        snprintf(said, sizeof said, "Searching... %d of %d pages read.",
                 c->searched, c->npage);
    else if (c->nmatch)
        snprintf(said, sizeof said, "%d matches.", c->nmatch);
    else
        snprintf(said, sizeof said, "Not found in this document.");
    pv_say(c, said);
}

/** @brief On the loop: the stretch's matches join the rest, and the next
 *         stretch is asked for behind any pages waiting to be drawn. */
static void pv_search_done(void *ctx)
{
    pv_search_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    if (!c->workspace || j->doc != c->doc || j->gen != c->search_gen) return;
    if (j->nmatch > 0) {
        int room = PV_MATCHES - c->nmatch;
        int take = j->nmatch < room ? j->nmatch : room;
        pv_match_t *all = realloc(c->match, (size_t)(c->nmatch + take) *
                                            sizeof *all);
        if (all) {
            memcpy(all + c->nmatch, j->match, (size_t)take * sizeof *all);
            c->match = all;
            c->nmatch += take;
        } else c->search_failed = 1;
        if (take < j->nmatch) c->search_limited = 1;
    }
    c->search_failed |= j->failed;
    c->search_limited |= j->limited || c->nmatch >= PV_MATCHES;
    c->searched = j->from + j->scanned;
    c->searching = 0;
    if (!c->search_failed && !c->search_limited && c->searched < c->npage) {
        c->searching = pv_search_post(c, c->searched);
        if (!c->searching) c->search_failed = 1;
    }
    if (c->want_next) pv_find_step(c, c->want_next);
    pv_search_status(c);
    pv_changed(c);
}

/** @brief After done, or instead of it: free the job. */
static void pv_search_free(void *ctx)
{
    pv_search_t *j = ctx;
    tiku_pdfview_t *c = j->owner;

    free(j->match);
    pv_doc_unref(j->doc);
    pv_unref(c);
    free(j);
}

/** @brief Ask a worker to search the next stretch from page @p from. */
static int pv_search_post(tiku_pdfview_t *c, int from)
{
    pv_search_t *j = calloc(1, sizeof *j);
    tiku_work_job_t work;

    if (!j) return 0;
    j->owner = c;
    j->doc = c->doc;
    j->gen = c->search_gen;
    j->from = from;
    j->to = from + PV_SEARCH_STEP < c->npage ? from + PV_SEARCH_STEP
                                             : c->npage;
    j->keep_case = c->match_case;
    j->whole = c->whole_words;
    j->nq = pv_query(c->query, j->q, TIKU_FIELD_MAX, j->keep_case);
    memset(&work, 0, sizeof work);
    work.run = pv_search_run;
    work.done = pv_search_done;
    work.free = pv_search_free;
    work.ctx = j;
    snprintf(work.key, sizeof work.key, "%s", c->doc->key);
    c->refs++;
    c->doc->refs++;
    if (tiku_work_post(&work) != 0) {
        c->refs--;
        c->doc->refs--;
        free(j);
        return 0;
    }
    return 1;
}
