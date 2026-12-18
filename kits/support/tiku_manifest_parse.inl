/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * tiku_manifest_parse.inl - version-1 fields for file and memory input.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
    /* Read into a copy, so a refused file leaves @p out as it was. */
    tiku_manifest_t m = {0};
    struct field { const char *key; char *dst; size_t cap; } fields[] = {
        {"id", m.id, sizeof m.id}, {"name", m.name, sizeof m.name},
        {"module", m.module, sizeof m.module},
        {"category", m.category, sizeof m.category},
        {"icon", m.icon, sizeof m.icon}, {"types", m.types, sizeof m.types},
        {"startup", m.startup, sizeof m.startup},
        {"help", m.help, sizeof m.help}
    };
#ifndef TIKU_MANIFEST_BYTES
    FILE *f = fopen(path, "r");
#endif
    char line[512];
    unsigned seen = 0;
#ifdef TIKU_MANIFEST_BYTES
    uint32_t heap = 0;
    int version = 0, ok = bytes != NULL && out != NULL;
#else
    int version = 0, ok = f != NULL;
#endif
    if (error && max) snprintf(error, max, "Invalid application manifest");
#ifdef TIKU_MANIFEST_BYTES
    while (ok && length) {
        const char *end = memchr(bytes, '\n', length);
        size_t count = end ? (size_t)(end - bytes) + 1 : length;
        if (count >= sizeof line || memchr(bytes, 0, count)) { ok = 0; break; }
        memcpy(line, bytes, count);
        line[count] = 0;
        bytes += count;
        length -= count;
#else
    while (ok && fgets(line, sizeof line, f)) {
#endif
        size_t n = strlen(line), i;
        if (!n || (n == sizeof line - 1 && line[n - 1] != '\n')) {
            ok = 0; break;
        }
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (!n || line[0] == '#') continue;
        char *value = strchr(line, '=');
        if (!value) { ok = 0; break; }
        *value++ = 0;
        for (const unsigned char *p = (void *)value; *p; p++)
            if (*p < 32 || *p == 127) ok = 0;
        if (!strcmp(line, "version")) {
            if (version || strcmp(value, "1")) ok = 0;
            version = 1; continue;
        }
#ifdef TIKU_MANIFEST_BYTES
        if (!strcmp(line, "heap_bytes")) {
            uint32_t capacity = 0;
            if (heap || !*value) ok = 0;
            for (const char *p = value; ok && *p; ++p) {
                if (*p < '0' || *p > '9' || capacity > (UINT32_MAX-(unsigned)(*p-'0'))/10u)
                    ok = 0;
                else capacity = capacity*10u + (unsigned)(*p-'0');
            }
            if (capacity < 4096) ok = 0;
            heap = capacity;
            continue;
        }
#endif
        for (i = 0; i < sizeof fields / sizeof fields[0]; i++) {
            if (strcmp(line, fields[i].key)) continue;
            if ((seen & (1u << i)) || strlen(value) >= fields[i].cap) ok = 0;
            else strcpy(fields[i].dst, value);
            seen |= 1u << i; break;
        }
        if (i == sizeof fields / sizeof fields[0]) ok = 0;
    }
#ifndef TIKU_MANIFEST_BYTES
    if (f) { if (ferror(f)) ok = 0; fclose(f); }
#endif
    size_t n = strlen(m.module);
    if (!version || !identifier(m.id) || !m.name[0] ||
        !identifier(m.module) || n < 4 || strcmp(m.module + n - 3, ".so") ||
        (strcmp(m.category, "applications") && strcmp(m.category, "programming") &&
         strcmp(m.category, "documents") && strcmp(m.category, "graphics") &&
         strcmp(m.category, "audio") && strcmp(m.category, "widgets") &&
         strcmp(m.category, "utilities") && strcmp(m.category, "development") &&
         strcmp(m.category, "device-tools") && strcmp(m.category, "demos")) ||
        (m.icon[0] && !identifier(m.icon))) ok = 0;
    if (!ok) return -1;
    if (!m.icon[0]) strcpy(m.icon, "application");
    if (error && max) *error = 0;
#ifdef TIKU_MANIFEST_BYTES
    if (heap_bytes) *heap_bytes = heap;
#endif
    *out = m;
    return 0;
