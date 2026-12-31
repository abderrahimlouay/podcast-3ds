// stream_test FILE WORK KBPS [cut|restart|slow]: lets a file arrive in WORK while it is decoded, as the player does, and compares every
// sample with those of the complete file. For check_stream.py.
#include "../src/playback/audio.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Stream *s;
static const char *way = "";
static char part[400], done[400];
static uint8_t *bytes;
static long size;
static int kbps;

static void send(long from, long to)
{
    for (long at = from, n; at < to; at += n) {
        n = to - at < 7001 ? to - at : 7001;
        if (!stream_write(s, bytes + at, (size_t)n)) { puts("write failed"); exit(1); }
        usleep((useconds_t)(n * 1000 / kbps));
    }
}

static void *arrive(void *unused)
{
    (void)unused;
    long at = 0;
    if (!stream_begin(s, part, 0)) { puts("no file"); exit(1); }
    stream_expect(s, size);
    if (!strcmp(way, "cut")) { // the connection breaks twice
        for (int i = 1; i < 3; i++) {
            const long to = size * i / 3;
            send(at, to);
            at = to;
            if (!stream_pause(s)) exit(1);
            usleep(60000);
            if (!stream_begin(s, part, at)) exit(1);
            stream_expect(s, size);
        }
    }
    if (!strcmp(way, "restart")) {
        send(0, size / 3);
        if (!stream_restart(s)) exit(1);
        stream_expect(s, size);
    }
    send(at, size);
    if (!stream_finish(s, done)) { puts("finish failed"); exit(1); }
    return NULL;
}

int main(int argc, char **argv)
{
    static int16_t one[AUDIO_PIECE * 2], two[AUDIO_PIECE * 2];
    Audio *whole, *a = NULL;
    AudioResult r;
    pthread_t thread;
    kbps = atoi(argv[3]);
    if (argc > 4) way = argv[4];
    snprintf(part, sizeof part, "%s.part", argv[2]);
    snprintf(done, sizeof done, "%s", argv[2]);
    FILE *f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); size = ftell(f); rewind(f);
    bytes = malloc((size_t)size);
    if (fread(bytes, 1, (size_t)size, f) != (size_t)size) return 1;
    fclose(f);
    if (audio_open(argv[1], &whole) != AUDIO_OK) return 1;
    s = stream_new();
    pthread_create(&thread, NULL, arrive, NULL);
    int waits = 0, tries = 0, known = 0;
    long total = 0, wrong = 0, opened = -1;
    for (;;) {
        if (a && stream_restarts(s) != known) { audio_close(a); audio_close(whole); a = NULL; total = 0; if (audio_open(argv[1], &whole) != AUDIO_OK) return 1; }
        if (!a) {
            known = stream_restarts(s);
            tries++;
            if ((r = audio_open_stream(s, &a)) == AUDIO_WAIT) { usleep(5000); continue; }
            if (r != AUDIO_OK) { printf("{\"result\": %d}\n", r); return 0; }
            opened = (long)(stream_have(s) * 100 / size);
            if (audio_duration(a) - audio_duration(whole) > .06 || audio_duration(whole) - audio_duration(a) > .06) wrong++;
        }
        if (!audio_ready(a, 64 << 10)) { waits++; usleep(2000); continue; }
        const int n = audio_read(a, one), m = audio_read(whole, two);
        if (n != m || memcmp(one, two, (size_t)(n * audio_channels(whole)) * 2)) { if (!wrong++) printf("differs at %ld: %d and %d\n", total, n, m); }
        if (n <= 0) break;
        total += n;
    }
    pthread_join(thread, NULL);
    // Still readable under its new name, and from the beginning.
    audio_seek(a, 0); audio_seek(whole, 0);
    if (audio_read(a, one) != audio_read(whole, two)) wrong++;
    const bool same = stream_complete(s) && stream_have(s) == size && access(part, F_OK) && !access(done, F_OK);
    printf("{\"result\": 0, \"wrong\": %ld, \"opened\": %ld, \"waits\": %d, \"tries\": %d, \"samples\": %ld, \"same\": %s}\n", wrong, opened, waits, tries, total, same ? "true" : "false");
    audio_close(a); audio_close(whole);
    stream_release(s);
    free(bytes);
    return 0;
}
