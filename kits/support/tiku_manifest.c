/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_manifest.c - reading an application bundle's manifest.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_manifest.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

/** @brief Whether @p s can name a file in the bundle without leaving it:
 *         letters, digits, '.', '_' and '-', and neither "." nor "..". */
static int identifier(const char *s)
{
    if (!*s || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
    for (; *s; s++)
        if (!isalnum((unsigned char)*s) && !strchr("._-", *s)) return 0;
    return 1;
}

int tiku_manifest_read(const char *path, tiku_manifest_t *out,
                       char *error, size_t max)
{
#include "tiku_manifest_parse.inl"
}

int tiku_manifest_parse_package(const char *bytes, size_t length, tiku_manifest_t *out,
                                uint32_t *heap_bytes)
{
    char *const error = NULL;
    const size_t max = 0;
#define TIKU_MANIFEST_BYTES
#include "tiku_manifest_parse.inl"
#undef TIKU_MANIFEST_BYTES
}

int tiku_manifest_parse(const char *bytes, size_t length, tiku_manifest_t *out)
{
    return tiku_manifest_parse_package(bytes, length, out, NULL);
}
