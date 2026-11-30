/*
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 * tiku_editdoc_owner.h - mutable document engine state for an application.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TIKU_EDITDOC_OWNER_H_
#define TIKU_EDITDOC_OWNER_H_
#include <stddef.h>
#include <stdint.h>

/* An allocator a test puts in place of the C library's. */
typedef struct {
    void *(*alloc_fn)(size_t n);             /**< malloc                  */
    void *(*realloc_fn)(void *p, size_t n);  /**< realloc                 */
    void (*free_fn)(void *p);                /**< free                    */
} tiku_ed_allocator_t;

typedef struct {
    tiku_ed_allocator_t allocator;
    unsigned long allocation_count;
    int commit_depth;
    uint64_t document_identity;
} tiku_ed_owner_t;

/** The host supplies the active application's initialized allocator and counters. */
tiku_ed_owner_t *tiku_ed_active_owner(void);
#endif
