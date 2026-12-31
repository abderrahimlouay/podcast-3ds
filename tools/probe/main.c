// Runs on the 3DS: subscribes to real feeds and downloads for a while, to measure what the console and its Wi-Fi can do.
// Shows the result and writes it to /3ds/podcast/probe.txt. Not part of the app.
#include "../../src/app/app.h"
#include <3ds.h>
#include <errno.h>
#include <malloc.h>
#include <sqlite3.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define FOLDER "sdmc:/3ds/podcast/probe"
u32 __stacksize__ = 256 * 1024; // the usual 32 KB is little for SQLite and TLS
static FILE *log_file;
static u64 started, first_byte, last_byte;
static int64_t bytes, limit;

static void say(const char *format, ...)
{
    va_list a, b;
    va_start(a, format);
    va_copy(b, a);
    vprintf(format, a);
    if (log_file) { vfprintf(log_file, format, b); fflush(log_file); }
    va_end(a);
    va_end(b);
    gfxFlushBuffers();
}

static void on_sqlite(void *user, int code, const char *message) { (void)user; say(" sqlite %d, errno %d: %s\n", code, errno, message); }

static bool progress(void *user, int64_t done, int64_t total)
{
    (void)user; (void)total;
    if (done > 0) {
        if (!first_byte) first_byte = osGetTime();
        if (done != bytes) last_byte = osGetTime();
    }
    bytes = done;
    hidScanInput();
    return !(hidKeysHeld() & KEY_B) && !(limit && done >= limit);
}

static void watch(void) { started = osGetTime(); first_byte = last_byte = 0; bytes = 0; }
static int kbs(int64_t n, u64 ms) { return ms ? (int)(n * 1000 / 1024 / (int64_t)ms) : 0; }

static void connection(Net *net, const char *address)
{
    NetAnswer a;
    NetResult result = net_get(net, &(NetRequest){ .url = address }, FOLDER "/test.tmp", &a);
    say(" %d (%d) name %d, connected %d, secure %d, answer %d ms\n", result, a.status, a.found_ms, a.connected_ms, a.secured_ms, a.answered_ms);
    if (*a.message) say("  %s\n", a.message);
    net_answer_clear(&a);
    remove(FOLDER "/test.tmp");
}

// How fast the SD card is, a feed without the library, and the audio with receive buffers of different sizes.
static void speeds(const char *feed_address, const char *audio)
{
    static char block[64 << 10];
    u64 at = osGetTime();
    FILE *f = fopen(FOLDER "/test.tmp", "wb");
    if (f) setvbuf(f, NULL, _IOFBF, sizeof block);
    for (int i = 0; f && i < 32; i++) fwrite(block, 1, sizeof block, f);
    if (f) fclose(f);
    say("SD card: writes %d KB/s\n", kbs(2 << 20, osGetTime() - at));
    static const int sizes[] = { 0, 64 << 10 };
    for (int i = 0; i < 2; i++) {
        Net *net = net_new("romfs:/cacert.pem");
        if (!net) { say("no memory\n"); return; }
        net_set_receive_buffer(net, sizes[i]);
        NetAnswer a;
        limit = 1 << 20;
        watch();
        NetResult r = net_download(net, &(NetRequest){ .url = audio, .progress = progress }, FOLDER "/test", &a);
        say("buffer %d KB: %d, %d KB, %d KB/s\n", sizes[i] >> 10, r, (int)(bytes / 1024), kbs(bytes, last_byte - first_byte));
        net_answer_clear(&a);
        net_forget(FOLDER "/test");
        limit = 0;
        if (i == 0) {
            struct stat info = { 0 };
            watch();
            r = net_get(net, &(NetRequest){ .url = feed_address, .progress = progress }, FOLDER "/test.tmp", &a);
            at = osGetTime();
            stat(FOLDER "/test.tmp", &info);
            say(" feed: %d, first byte %d ms, rest %d ms,\n %d KB, unpacked %d KB\n", r, a.answered_ms, (int)(at - started) - a.answered_ms, (int)(bytes / 1024), (int)(info.st_size / 1024));
            net_answer_clear(&a);
        }
        net_free(net);
    }
    remove(FOLDER "/test.tmp");
}

static void feed(App *app, const char *address)
{
    say("%s\n", address);
    watch();
    AppReport r = app_subscribe(app, address, (AppProgress){ progress, NULL });
    u64 end = osGetTime();
    say(" result %d/%d %s\n", r.result, r.net, r.message);
    if (first_byte) say(" %d episodes, %d KB. first byte %d ms,\n receive %d ms (%d KB/s), library %d ms\n", r.added, (int)(bytes / 1024),
        (int)(first_byte - started), (int)(last_byte - first_byte), kbs(bytes, last_byte - first_byte), (int)(end - last_byte));
    struct mallinfo m = mallinfo();
    say(" memory in use %d KB\n", (int)(m.uordblks / 1024));
}

int main(void)
{
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/podcast", 0777);
    log_file = fopen("sdmc:/3ds/podcast/probe.txt", "w");
    u32 *memory = memalign(0x1000, 0x100000);
    Result network = memory ? socInit(memory, 0x100000) : -1;
    romfsInit();
    say("Podcast 3DS, network test. Hold B to skip.\nnetwork %08lX, New 3DS: ", network);
    bool new_3ds = false;
    APT_CheckNew3DS(&new_3ds);
    say("%s\n", new_3ds ? "yes" : "no");

    sqlite3_config(SQLITE_CONFIG_LOG, on_sqlite, NULL);
    App *app = app_open(FOLDER, "romfs:/cacert.pem");
    if (!app) say("the library or the certificates cannot be opened\n");
    else {
        FeedList old;
        if (storage_feeds(app_storage(app), &old)) {
            for (int i = 0; i < old.count; i++) app_unsubscribe(app, old.items[i].id);
            feed_list_free(&old);
        }
        u64 before = osGetTime();
        Net *net = net_new("romfs:/cacert.pem");
        say("Connections (start %d ms): new, kept, three that must fail (3)\n", (int)(osGetTime() - before));
        connection(net, "https://example.com/");
        connection(net, "https://example.com/");
        connection(net, "https://expired.badssl.com/");
        connection(net, "https://wrong.host.badssl.com/");
        connection(net, "https://self-signed.badssl.com/");
        net_free(net);
        static char line[1024]; // one address on each line; the first episode of the first feed is downloaded
        FILE *list = fopen("sdmc:/3ds/podcast/feeds.txt", "r");
        if (!list) list = fopen("romfs:/feeds.txt", "r");
        while (list && aptMainLoop() && fgets(line, sizeof line, list)) {
            line[strcspn(line, "\r\n")] = 0;
            if (*line) feed(app, line);
        }
        if (list) fclose(list);
        EpisodeList episodes;
        if (storage_episodes(app_storage(app), 0, EPISODES_ALL, 1, 0, &episodes) && episodes.count) {
            say("Download: %s\n", episodes.items[0].audio_type ? episodes.items[0].audio_type : "?");
            limit = 1 << 19;
            watch();
            AppReport r = app_download(app, episodes.items[0].id, (AppProgress){ progress, NULL });
            say(" result %d/%d %s\n %d KB, first byte %d ms, %d KB/s\n", r.result, r.net, r.message, (int)(bytes / 1024),
                first_byte ? (int)(first_byte - started) : -1, kbs(bytes, last_byte - first_byte));
            app_delete_download(app, episodes.items[0].id);
            limit = 0;
            Feed f;
            if (storage_feed(app_storage(app), episodes.items[0].feed_id, &f)) speeds(f.url, episodes.items[0].audio_url);
            feed_clear(&f);
        }
        episode_list_free(&episodes);
        app_close(app);
    }
    say("Finished. START leaves.\n");
    if (log_file) fclose(log_file);
    while (aptMainLoop()) {
        gspWaitForVBlank();
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
    }
    romfsExit();
    socExit();
    gfxExit();
    return 0;
}
