/*
 * TikuOS Interface Kit.
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * test_doc_stack.c - the stack a page takes to read and to lay out.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tiku_doc.h"
#include "tiku_font.h"

#define STACK_BYTES (1024u * 1024u)
#define PAINT 0xa5u

static tiku_doc_t doc;
static int failures;
static const char *source;
static int width;

/** @brief Record an assertion while retaining subsequent checks. */
static void check(int condition, const char *message)
{
    printf("[%s] stack %s\n", condition ? "PASS" : "FAIL", message);
    failures += !condition;
}

static void *read_only(void *unused)
{
    (void)unused;
    tiku_doc_read(&doc, source);
    return NULL;
}

static void *layout_only(void *unused)
{
    (void)unused;
    tiku_doc_layout(&doc, width);
    return NULL;
}

/** @brief Run @p work on a thread whose stack is painted first.
 *  @return the bytes of that stack written to, or 0 when no thread ran */
static size_t stack_used(void *(*work)(void *))
{
    unsigned char *stack = NULL;
    pthread_attr_t attr;
    pthread_t thread;
    size_t clean = 0;

    if (posix_memalign((void **)&stack, 65536u, STACK_BYTES) != 0) return 0;
    memset(stack, PAINT, STACK_BYTES);
    pthread_attr_init(&attr);
    if (pthread_attr_setstack(&attr, stack, STACK_BYTES) != 0 ||
        pthread_create(&thread, &attr, work, NULL) != 0) {
        pthread_attr_destroy(&attr);
        free(stack);
        return 0;
    }
    pthread_join(thread, NULL);
    pthread_attr_destroy(&attr);
    /* The stack grows down: what was not reached is at its low end. */
    while (clean < STACK_BYTES && stack[clean] == PAINT) clean++;
    free(stack);
    return STACK_BYTES - clean;
}

int main(void)
{
    static char page[65536];
    size_t n, idle, used;

    tiku_font_set_size(12);
    tiku_font_set_family(0);
    tiku_doc_init(&doc);

    /* A styled page with rules of each kind the reader matches. */
    n = (size_t)sprintf(page, "<style>");
    for (int i = 0; i < 120; i++)
        n += (size_t)sprintf(page + n, "div.c%d p > a:link, #i%d td span{color:#%06x;"
                             "margin:%dpx;font-size:%dpt}", i, i, i * 2000, i % 9, 8 + i % 6);
    n += (size_t)sprintf(page + n, "</style><body bgcolor='#ffffff'><center>");
    for (int i = 0; i < 40; i++)
        n += (size_t)sprintf(page + n, "<div class='c%d' id='i%d'><table border='0'><tr>"
                             "<td><p><a href='#%d'>Link %d</a> <span style='color:red'>word"
                             "</span></p></td></tr></table></div>", i, i, i, i);
    sprintf(page + n, "</center></body>");
    source = "";
    idle = stack_used(read_only);
    source = page;
    used = stack_used(read_only);
    printf("reading: %zu bytes of stack, %zu for an empty page\n", used, idle);
    check(idle > 0 && used > 0 && doc.nblock > 100, "the styled page is read on its own thread");
    check(used < 16384u, "reading a styled page takes under 16 KiB of stack");
    check(sizeof doc.work >= 16384u, "the reader's working state is the page's, and larger than that");

    /* Blocks and tables as deep as the reader keeps them. */
    n = 0;
    for (int i = 0; i < 9; i++)
        n += (size_t)sprintf(page + n, "<table border='0'><tr><td><div>L%d ", i);
    for (int i = 0; i < TIKU_DOC_DEPTH_MAX; i++) n += (size_t)sprintf(page + n, "<div>");
    n += (size_t)sprintf(page + n, "<p>core <b>words</b> of the deepest block</p>");
    source = page;
    width = 600;
    tiku_doc_read(&doc, page);
    used = stack_used(layout_only);
    printf("layout: %zu bytes of stack at the kept depth\n", used);
    check(used > 0 && doc.nline > 0 && tiku_doc_check(&doc), "the deepest page is laid out");
    check(used < 49152u, "laying out the deepest page takes under 48 KiB of stack");
    printf("Stack: %d failure(s)\n", failures);
    return failures != 0;
}
