// audio_test FILE: for check_audio.py. The pitch of the test files rises with time, so that hearing a moment tells when it was.
#include "../src/playback/audio.h"
#include "../src/playback/stretch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Seconds, from the pitch: it is 200 Hz at the start and 10 Hz more every second.
static double hear(Audio *a, double *claimed)
{
    static int16_t piece[AUDIO_PIECE * 2];
    int channels = audio_channels(a), crossings = 0, total = 0, n;
    int16_t before = 0;
    double first = -1, last = 0;
    for (int i = 0; i < 2; i++) audio_read(a, piece); // the decoder settles
    *claimed = audio_position(a);
    while (total < audio_rate(a) / 5 && (n = audio_read(a, piece)) > 0) {
        for (int i = 0; i < n; i++) {
            int16_t v = piece[i * channels];
            if (before < 0 && v >= 0) { crossings++; last = total + i; if (first < 0) first = last; }
            before = v;
        }
        total += n;
    }
    *claimed += (first + last) / 2 / audio_rate(a);
    return crossings > 1 ? ((crossings - 1) * audio_rate(a) / (last - first) - 200) / 10 : -1;
}

// Plays all of it at a speed, and listens for a tenth of a second at a time, once in ten seconds.
static int fast(const char *path, double speed)
{
    enum { MOST = 48000 / 10 };
    static int16_t piece[MOST * 2];
    Audio *a;
    if (audio_open(path, &a) != AUDIO_OK) return 1;
    Stretch *s = stretch_new(a);
    const int channels = audio_channels(a), n = audio_rate(a) / 10;
    stretch_set_speed(s, speed);
    stretch_seek(s, 0);
    long total = 0;
    int jump = 0, before = 0;
    printf("{\"heard\": [");
    for (int i = 0, got; ; i++) {
        double at = stretch_position(s), first = -1, last = 0;
        int crossings = 0;
        if (!(got = stretch_read(s, piece, n))) break;
        for (int k = 0; k < got; k++) {
            int v = piece[k * channels];
            if ((total || k) && abs(v - before) > jump) jump = abs(v - before);
            if (before < 0 && v >= 0) { crossings++; last = k; if (first < 0) first = k; }
            before = v;
        }
        total += got;
        if (i % 100 == 50 && got == n) printf("%s[%.3f, %.3f]", i > 50 ? ", " : "", at + .05 * speed, ((crossings - 1) * audio_rate(a) / (last - first) - 200) / 10);
    }
    printf("], \"samples\": %ld, \"end\": %.3f, \"jump\": %d}\n", total, stretch_position(s), jump);
    stretch_free(s);
    audio_close(a);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[2], "--speed")) return fast(argv[1], atof(argv[3]));
    static int16_t piece[AUDIO_PIECE * 2];
    Audio *a;
    AudioResult result = audio_open(argv[1], &a);
    printf("{\"result\": %d", result);
    if (result == AUDIO_OK) {
        printf(", \"rate\": %d, \"channels\": %d, \"duration\": %.3f, \"heard\": [", audio_rate(a), audio_channels(a), audio_duration(a));
        for (int i = 2; i < argc; i++) { // the places to go to, one after the other
            double claimed;
            audio_seek(a, atof(argv[i]));
            double heard = hear(a, &claimed);
            printf("%s[%s, %.3f, %.3f]", i > 2 ? ", " : "", argv[i], claimed, heard);
        }
        audio_seek(a, 0);
        long total = 0;
        clock_t start = clock();
        for (int n; (n = audio_read(a, piece)) > 0; total += n) {}
        printf("], \"samples\": %ld, \"end\": %.3f, \"cpu\": %.4f", total, audio_position(a), (double)(clock() - start) / CLOCKS_PER_SEC);
        audio_close(a);
    }
    puts("}");
    return 0;
}
