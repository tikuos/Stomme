/*
 * TikuOS kits -- the foundation TikuDesktop and TikuTracker
 * both stand on.
 *
 * Authors: Ambuj Varshney <ambuj@tiku-os.org>
 *
 * test_sound.c - the sound kit against a backend that only counts.
 *
 * Counts, switches, volume, chunks and room, the opener and the idle
 * close, a write error, and clips replaced in flight.  With --play a clip
 * goes to the host backend, which needs a sound server.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tiku_sound.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CLIP_FRAMES (TIKU_SOUND_RATE / 2u)   /* half a second */
#define CHUNK       (TIKU_SOUND_RATE / 20u)  /* fifty milliseconds */

static int16_t clip[CLIP_FRAMES];
static int fails;

static void
check(int ok, const char *what)
{
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) {
        fails++;
    }
}

/* A backend that keeps what it was handed. */
static struct {
    int     opened, closed, room, writes, fail;
    size_t  frames;
    int16_t peak;
    size_t  largest;
} fake;

static int
fake_open(void *ctx, unsigned rate)
{
    (void)ctx;
    fake.opened += (rate == TIKU_SOUND_RATE);
    return 0;
}

static int
fake_room(void *ctx)
{
    (void)ctx;
    return fake.room;
}

static int
fake_write(void *ctx, const int16_t *pcm, size_t frames)
{
    size_t i;

    (void)ctx;
    fake.writes++;
    if (fake.fail) {
        return -1;
    }
    for (i = 0; i < frames; i++) {
        int16_t v = (int16_t)(pcm[i] < 0 ? -pcm[i] : pcm[i]);

        if (v > fake.peak) {
            fake.peak = v;
        }
    }
    fake.frames += frames;
    if (frames > fake.largest) {
        fake.largest = frames;
    }
    return (int)frames;
}

static void
fake_close(void *ctx)
{
    (void)ctx;
    fake.closed++;
}

/* The clock of the idle close, which the test moves. */
static int64_t now_ms = 1000;

int
__wrap_clock_gettime(clockid_t id, struct timespec *t)
{
    (void)id;
    t->tv_sec = (time_t)(now_ms / 1000);
    t->tv_nsec = (long)(now_ms % 1000) * 1000000;
    return 0;
}

/* An opener that only counts that it was asked. */
static int asked;

static int
ask(void *ctx)
{
    (void)ctx;
    asked++;
    return 1;
}

static const tiku_sound_backend_t FAKE = {
    "fake", fake_open, fake_room, fake_write, fake_close, NULL
};

static void
drain(void)
{
    int guard = 1000;

    while (tiku_sound_playing() && guard-- > 0) {
        tiku_sound_pump();
    }
}

int
main(int argc, char **argv)
{
    size_t i;

    for (i = 0; i < CLIP_FRAMES; i++) {
        clip[i] = (int16_t)(20000.0 * sin(2.0 * 3.14159265 * 440.0 * i /
                                          (double)TIKU_SOUND_RATE));
    }

    printf("the silent kit\n");
    tiku_sound_init(NULL);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_play(TIKU_SOUND_BEEP);
    tiku_sound_pump();
    check(tiku_sound_count(TIKU_SOUND_BEEP) == 1u,
          "an event is counted with no backend at all");
    check(!tiku_sound_playing(), "and nothing is in flight");
    check(strcmp(tiku_sound_name(TIKU_SOUND_WINDOW_OPEN), "window-open") == 0,
          "events have the names the preferences will show");

    printf("the table over a counting backend\n");
    memset(&fake, 0, sizeof fake);
    fake.room = -1;
    tiku_sound_init(&FAKE);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_play(TIKU_SOUND_STARTUP);
    tiku_sound_pump();
    check(tiku_sound_count(TIKU_SOUND_STARTUP) == 1u && fake.frames == 0u,
          "an event with no clip is counted and hands the backend nothing");
    tiku_sound_play(TIKU_SOUND_BEEP);
    check(tiku_sound_playing(), "a beep with a clip is in flight");
    drain();
    check(fake.opened == 1, "the backend was opened once, at the rate");
    check(fake.frames == CLIP_FRAMES, "and handed every frame of the clip");
    check(fake.largest == CHUNK && fake.writes == 10, "a chunk of fifty milliseconds per turn");
    /* The samples of a 440 Hz sine peak a hair under its amplitude. */
    check(fake.peak >= 19900 && fake.peak <= 20000,
          "at full volume the samples are the clip's");

    memset(&fake, 0, sizeof fake);
    fake.room = -1;
    tiku_sound_init(&FAKE);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_set_volume(50);
    tiku_sound_play(TIKU_SOUND_BEEP);
    drain();
    check(fake.peak >= 9950 && fake.peak <= 10000,
          "at half volume the samples are halved");
    tiku_sound_set_volume(0);
    fake.frames = 0;
    tiku_sound_play(TIKU_SOUND_BEEP);
    drain();
    check(fake.frames == 0u, "at volume 0 nothing is handed over");
    tiku_sound_set_volume(100);
    tiku_sound_set_enabled(TIKU_SOUND_BEEP, 0);
    tiku_sound_play(TIKU_SOUND_BEEP);
    drain();
    check(fake.frames == 0u && tiku_sound_count(TIKU_SOUND_BEEP) == 3u,
          "a disabled event is counted and silent");
    tiku_sound_set_enabled(TIKU_SOUND_BEEP, 1);
    tiku_sound_play(TIKU_SOUND_BEEP);
    tiku_sound_set_enabled(TIKU_SOUND_BEEP, 0);
    drain();
    check(fake.frames == CLIP_FRAMES,
          "a clip raised while its event was on plays whole after it is off");

    memset(&fake, 0, sizeof fake);
    fake.room = -1;
    tiku_sound_init(&FAKE);
    for (i = 0; i < TIKU_SOUND_EVENTS; i++) {
        tiku_sound_set_clip(i, clip, CLIP_FRAMES);
    }
    tiku_sound_set_clip(TIKU_SOUND_WINDOW_OPEN, clip, CHUNK);
    tiku_sound_set_clip(TIKU_SOUND_WINDOW_ACTIVATE, clip, 2u * CHUNK);
    for (i = 0; i < TIKU_SOUND_EVENTS; i++) {
        int window = i >= TIKU_SOUND_WINDOW_OPEN &&
                     i <= TIKU_SOUND_WINDOW_ACTIVATE;

        fake.frames = 0;
        tiku_sound_play(i);
        tiku_sound_play(TIKU_SOUND_WINDOW_OPEN);
        tiku_sound_play(TIKU_SOUND_WINDOW_ACTIVATE);
        drain();
        check(fake.frames == (window ? 2u * CHUNK : CLIP_FRAMES),
              "a window sound replaces only a window sound");
        fake.frames = 0;
        tiku_sound_play(i);
        tiku_sound_pump();
        tiku_sound_play(TIKU_SOUND_BEEP);
        drain();
        check(fake.frames == CHUNK + CLIP_FRAMES, "the beep replaces any sound");
    }

    memset(&fake, 0, sizeof fake);
    fake.room = 100;
    tiku_sound_init(&FAKE);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_play(TIKU_SOUND_BEEP);
    drain();
    check(fake.largest == 100u && fake.frames == CLIP_FRAMES,
          "a backend with room for 100 frames gets 100 at a time, all of them");
    fake.room = 0;
    tiku_sound_play(TIKU_SOUND_BEEP);
    tiku_sound_pump();
    check(tiku_sound_playing() && fake.frames == CLIP_FRAMES,
          "a backend with no room is handed nothing and the clip waits");
    fake.room = (int)(3u * CHUNK + 7u);
    fake.writes = 0;
    fake.largest = 0;
    tiku_sound_pump();
    check(fake.frames == CLIP_FRAMES + 3u * CHUNK + 7u && fake.writes == 4 &&
              fake.largest == CHUNK,
          "one turn fills the room a backend reports, in chunks");
    tiku_sound_free();
    check(fake.closed == 1, "free closes the backend once");

    printf("a backend that stops taking samples\n");
    memset(&fake, 0, sizeof fake);
    fake.room = -1;
    tiku_sound_init(&FAKE);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_play(TIKU_SOUND_BEEP);
    tiku_sound_pump();
    fake.fail = 1;
    tiku_sound_pump();
    check(!tiku_sound_playing() && fake.closed == 1,
          "a write error drops the clip and closes the backend");
    fake.fail = 0;
    fake.frames = 0;
    tiku_sound_play(TIKU_SOUND_BEEP);
    drain();
    check(fake.opened == 2 && fake.frames == CLIP_FRAMES,
          "the next clip opens it again and plays whole");

    printf("the idle close\n");
    now_ms += 1900;
    tiku_sound_pump();
    check(fake.closed == 1, "1.9 s after the last write it is still open");
    now_ms += 200;
    tiku_sound_pump();
    tiku_sound_pump();
    check(fake.closed == 2, "2.1 s after it, it is closed once");
    tiku_sound_free();

    printf("the opener\n");
    memset(&fake, 0, sizeof fake);
    fake.room = -1;
    tiku_sound_set_opener(ask, NULL);
    tiku_sound_init(&FAKE);
    tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
    tiku_sound_play(TIKU_SOUND_BEEP);
    tiku_sound_pump();
    tiku_sound_pump();
    check(asked == 1 && fake.frames == 0u && tiku_sound_playing(),
          "the clip waits while the opener works, and is asked for once");
    tiku_sound_opened(tiku_sound_open_now() == 0);
    drain();
    check(fake.opened == 1 && fake.frames == CLIP_FRAMES,
          "once it is open the clip plays whole");
    tiku_sound_free();
    tiku_sound_set_opener(NULL, NULL);

    printf("the baked score\n");
    tiku_sound_init(&FAKE);
    check(tiku_sound_load_score(TIKU_SOUND_SHUTDOWN) == 1 &&
              tiku_sound_frames(TIKU_SOUND_SHUTDOWN) > 2u * CHUNK,
          "an event has the clip of its score");
    {
        const int16_t *held = tiku_sound_clip(TIKU_SOUND_SHUTDOWN);

        memset(&fake, 0, sizeof fake);
        fake.room = -1;
        tiku_sound_play(TIKU_SOUND_SHUTDOWN);
        tiku_sound_pump();
        check(tiku_sound_load_score(TIKU_SOUND_SHUTDOWN) == 1 &&
                  tiku_sound_clip(TIKU_SOUND_SHUTDOWN) == held &&
                  tiku_sound_playing(),
              "loading it again keeps the clip, and it plays on");
        tiku_sound_set_clip(TIKU_SOUND_SHUTDOWN, clip, CLIP_FRAMES);
        check(tiku_sound_load_score(TIKU_SOUND_SHUTDOWN) == 1 &&
                  tiku_sound_clip(TIKU_SOUND_SHUTDOWN) != clip,
              "and takes the place of a clip set by hand");
    }
    tiku_sound_free();

    printf("a clip replaced while it plays\n");
    {   /* Half a second, then 10 ms in its place after two chunks. */
        char lng[64], shrt[64];
        FILE *f;
        size_t before;

        snprintf(lng, sizeof lng, "/tmp/test_sound_long_%ld.score",
                 (long)getpid());
        snprintf(shrt, sizeof shrt, "/tmp/test_sound_short_%ld.score",
                 (long)getpid());
        if ((f = fopen(lng, "w")) != NULL) {
            fputs("wave sine\nnote 440 500 0.5\n", f);
            fclose(f);
        }
        if ((f = fopen(shrt, "w")) != NULL) {
            fputs("wave sine\nnote 440 10 0.5\n", f);
            fclose(f);
        }
        memset(&fake, 0, sizeof fake);
        fake.room = -1;
        tiku_sound_init(&FAKE);
        check(tiku_sound_load_file(TIKU_SOUND_BEEP, lng) == 1,
              "a half-second score is the beep's clip");
        tiku_sound_play(TIKU_SOUND_BEEP);
        tiku_sound_pump();
        tiku_sound_pump();
        check(tiku_sound_playing() && fake.frames == 2u * CHUNK,
              "and two chunks of it are handed out");
        check(tiku_sound_load_file(TIKU_SOUND_BEEP, shrt) == 1,
              "a 10 ms score takes its place");
        before = fake.frames;
        tiku_sound_pump();
        check(!tiku_sound_playing() && fake.frames == before,
              "the clip in flight stops, and nothing past the new one is "
              "handed out");
        tiku_sound_free();
        (void)remove(lng);
        (void)remove(shrt);
    }

    if (argc > 1 && strcmp(argv[1], "--play") == 0) {
        const tiku_sound_backend_t *host = tiku_sound_host_backend();

        printf("the host backend\n");
        check(host != NULL, "libpulse-simple was found");
        if (host != NULL) {
            tiku_sound_init(host);
            tiku_sound_set_clip(TIKU_SOUND_BEEP, clip, CLIP_FRAMES);
            tiku_sound_play(TIKU_SOUND_BEEP);
            while (tiku_sound_playing()) {
                tiku_sound_pump();
                usleep(10000);
            }
            check(tiku_sound_count(TIKU_SOUND_BEEP) == 1u,
                  "a half-second A was handed to the server");
            tiku_sound_free();
        }
    }
    printf("%s\n", fails ? "FAILURES" : "the sound kit keeps its table");
    return fails ? 1 : 0;
}
