/*
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_fs_empty_trash.c - deletion on a bounded desktop thread stack.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_fs.h"
#include "tiku_volume.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(t) do { if (!(t)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #t); exit(1); \
} } while (0)

static void
create_file(const char *path)
{
    FILE *file = fopen(path, "wx");

    CHECK(file != NULL && fclose(file) == 0);
}

static void
drain(tiku_fs_t *fs)
{
    while (tiku_fs_busy(fs)) {
        CHECK(tiku_fs_step(fs, 1) > 0);
    }
    CHECK(!tiku_fs_progress(fs)->error_ask);
}

/** @brief Exercise the queue with the stack left above Tracker's frame. */
static void *
empty_trash(void *arg)
{
    tiku_fs_t *fs = arg;
    const char *home = getenv("HOME");
    char path[TIKU_PATH_MAX], child[TIKU_PATH_MAX], other[TIKU_PATH_MAX];
    const char *selection[] = {other};

    CHECK(tiku_fs_empty_trash(fs) == 0);
    snprintf(path, sizeof path, "%s/.Trash/folder", home);
    snprintf(child, sizeof child, "%s/.Trash/folder/child", home);
    snprintf(other, sizeof other, "%s/other", home);
    CHECK(mkdir(path, 0700) == 0);
    create_file(child);
    create_file(other);
    CHECK(tiku_fs_delete(fs, selection, 1) == 0);
    CHECK(tiku_fs_empty_trash(fs) == 0);
    drain(fs);
    CHECK(access(other, F_OK) != 0 && access(child, F_OK) == 0);

    CHECK(tiku_fs_empty_trash(fs) == 1);
    tiku_fs_cancel(fs);
    CHECK(!tiku_fs_busy(fs) && access(child, F_OK) == 0);
    CHECK(tiku_fs_empty_trash(fs) == 1);
    drain(fs);
    CHECK(access(path, F_OK) != 0);

    /* The volume table identifies this directory as a mount point. */
    snprintf(path, sizeof path, "%s/.Trash/mounted", home);
    CHECK(mkdir(path, 0700) == 0);
    snprintf(child, sizeof child, "%s/.Trash/ordinary", home);
    create_file(child);
    CHECK(tiku_fs_empty_trash(fs) == 1);
    CHECK(tiku_fs_progress(fs)->skipped == 1);
    drain(fs);
    CHECK(access(child, F_OK) != 0 && rmdir(path) == 0);

    /* The next request picks up the item beyond the 512-entry queue. */
    for (int i = 0; i < 513; i++) {
        snprintf(path, sizeof path, "%s/.Trash/item-%d", home, i);
        create_file(path);
    }
    CHECK(tiku_fs_empty_trash(fs) == 512);
    drain(fs);
    CHECK(tiku_fs_empty_trash(fs) == 1);
    drain(fs);
    CHECK(tiku_fs_empty_trash(fs) == 0);
    return NULL;
}

int
main(void)
{
    char home[] = "/tmp/stomme-empty-trash-XXXXXX", trash[TIKU_PATH_MAX];
    tiku_volumes_t volumes = {0};
    tiku_backend_t *backend;
    tiku_fs_t *fs;
    pthread_attr_t attr;
    pthread_t worker;
    struct stat st;

    CHECK(mkdtemp(home) != NULL && setenv("HOME", home, 1) == 0);
    snprintf(trash, sizeof trash, "%s/.Trash", home);
    CHECK(mkdir(trash, 0700) == 0 && stat(home, &st) == 0);
    volumes.n = 2;
    volumes.v[0].dev = st.st_dev;
    snprintf(volumes.v[0].mount, TIKU_PATH_MAX, "%s", home);
    volumes.v[1].read_only = 1;
    snprintf(volumes.v[1].mount, TIKU_PATH_MAX, "%s/.Trash/mounted", home);
    tiku_volumes_cache_set(&volumes, volumes.n);
    backend = tiku_backend_posix_open();
    CHECK(backend != NULL);
    fs = tiku_fs_new(backend);
    CHECK(fs != NULL);
    CHECK(pthread_attr_init(&attr) == 0);
    CHECK(pthread_attr_setstacksize(&attr, 128u * 1024u) == 0);
    CHECK(pthread_create(&worker, &attr, empty_trash, fs) == 0);
    CHECK(pthread_attr_destroy(&attr) == 0);
    CHECK(pthread_join(worker, NULL) == 0);
    tiku_fs_free(fs);
    tiku_backend_close(backend);
    CHECK(rmdir(trash) == 0 && rmdir(home) == 0);
    puts("PASS Empty Trash on a 128 KiB stack, busy queue, cancellation and capacity");
    return 0;
}
