#include "stream.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

enum { PIECE = 64 << 10, BLOCK = 32 << 10 }; // the SD card is slow with small pieces, in both directions

struct Stream {
    pthread_mutex_t lock;
    int holders, restarts, slowest;
    char path[512];      // where it is now, "" for nowhere
    FILE *file;          // opened when it is needed
    bool writing, complete;
    uint8_t *piece;      // of the writer, not on the card yet
    size_t filled;
    int64_t written, whole, missed; // written: on the card
    uint8_t *block;      // of the reader, for small reads
    int64_t block_at;
    size_t block_size;
};

static Stream *make(void)
{
    Stream *s = calloc(1, sizeof *s);
    if (!s || !(s->block = malloc(BLOCK))) { free(s); return NULL; }
    pthread_mutex_init(&s->lock, NULL);
    s->holders = 1;
    return s;
}

static bool open_file(Stream *s, const char *how)
{
    if (s->file) return true;
    if (!*s->path || !(s->file = fopen(s->path, how))) return false;
    setvbuf(s->file, NULL, _IONBF, 0); // the buffers are here
    return true;
}
static bool close_file(Stream *s)
{
    const bool ok = !s->file || !fclose(s->file);
    s->file = NULL;
    return ok;
}

Stream *stream_new(void) { return make(); }

Stream *stream_file(const char *path)
{
    Stream *s = make();
    if (!s) return NULL;
    snprintf(s->path, sizeof s->path, "%s", path);
    if (!open_file(s, "rb") || fseek(s->file, 0, SEEK_END) || (s->whole = ftell(s->file)) < 0) { stream_release(s); return NULL; }
    s->written = s->whole;
    s->complete = true;
    return s;
}

Stream *stream_hold(Stream *s)
{
    pthread_mutex_lock(&s->lock);
    s->holders++;
    pthread_mutex_unlock(&s->lock);
    return s;
}
void stream_release(Stream *s)
{
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    const bool last = --s->holders == 0;
    pthread_mutex_unlock(&s->lock);
    if (!last) return;
    close_file(s);
    pthread_mutex_destroy(&s->lock);
    free(s->piece); free(s->block);
    free(s);
}

// ---- the writer ----

static int64_t now_ms(void) { struct timeval t; gettimeofday(&t, NULL); return (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000; }

static bool flush(Stream *s)
{
    if (!s->filled) return true;
    const int64_t before = now_ms();
    if (!s->file || fseek(s->file, (long)s->written, SEEK_SET) || fwrite(s->piece, 1, s->filled, s->file) != s->filled) return false;
    s->written += (int64_t)s->filled;
    s->filled = 0;
    const int took = (int)(now_ms() - before);
    if (took > s->slowest) s->slowest = took;
    return true;
}

static void forget(Stream *s)
{
    if (s->written || s->filled) s->restarts++;
    s->written = s->whole = 0;
    s->filled = s->block_size = 0;
}

bool stream_begin(Stream *s, const char *path, int64_t had)
{
    pthread_mutex_lock(&s->lock);
    if (had != s->written + (int64_t)s->filled && s->written) forget(s);
    close_file(s);
    s->filled = 0;
    s->complete = false;
    snprintf(s->path, sizeof s->path, "%s", path);
    if (!s->piece) s->piece = malloc(PIECE);
    s->writing = s->piece && open_file(s, had ? "r+b" : "w+b");
    s->written = s->writing ? had : 0;
    const bool ok = s->writing;
    pthread_mutex_unlock(&s->lock);
    return ok;
}

void stream_expect(Stream *s, int64_t whole)
{
    pthread_mutex_lock(&s->lock);
    if (whole > 0) s->whole = whole;
    pthread_mutex_unlock(&s->lock);
}

bool stream_write(Stream *s, const void *data, size_t size)
{
    const uint8_t *from = data;
    bool ok = true;
    while (ok && size) {
        pthread_mutex_lock(&s->lock); // for one piece at a time: the reader gets its turn
        const size_t n = size < PIECE - s->filled ? size : PIECE - s->filled;
        ok = s->writing;
        if (ok) { memcpy(s->piece + s->filled, from, n); s->filled += n; }
        if (ok && s->filled == PIECE) ok = flush(s);
        pthread_mutex_unlock(&s->lock);
        from += n; size -= n;
    }
    return ok;
}

bool stream_restart(Stream *s)
{
    pthread_mutex_lock(&s->lock);
    forget(s);
    const bool ok = s->file && !fflush(s->file) && !ftruncate(fileno(s->file), 0);
    pthread_mutex_unlock(&s->lock);
    return ok;
}

static bool settle(Stream *s) // with the lock
{
    const bool ok = flush(s);
    s->writing = false;
    s->filled = 0;
    free(s->piece);
    s->piece = NULL;
    return close_file(s) && ok;
}

bool stream_pause(Stream *s)
{
    pthread_mutex_lock(&s->lock);
    const bool ok = settle(s);
    pthread_mutex_unlock(&s->lock);
    return ok;
}

bool stream_finish(Stream *s, const char *path)
{
    pthread_mutex_lock(&s->lock);
    bool ok = settle(s);
    if (ok) {
        remove(path); // the 3DS does not rename onto a file
        ok = !rename(s->path, path);
    }
    if (ok) {
        snprintf(s->path, sizeof s->path, "%s", path);
        s->whole = s->written;
        s->complete = true;
    }
    pthread_mutex_unlock(&s->lock);
    return ok;
}

// ---- the reader ----

static size_t from_card(Stream *s, int64_t at, void *out, size_t size) // never past the end: the console calls that an error
{
    if (at + (int64_t)size > s->written) flush(s);
    if (at >= s->written || !open_file(s, "rb")) return 0;
    if ((int64_t)size > s->written - at) size = (size_t)(s->written - at);
    return fseek(s->file, (long)at, SEEK_SET) ? 0 : fread(out, 1, size, s->file);
}

size_t stream_read(Stream *s, int64_t at, void *out, size_t size)
{
    size_t done = 0;
    if (at < 0) return 0;
    pthread_mutex_lock(&s->lock);
    if (size >= BLOCK) done = from_card(s, at, out, size);
    else while (done < size) {
        const int64_t inside = at + (int64_t)done - s->block_at;
        if (inside >= 0 && inside < (int64_t)s->block_size) {
            const size_t left = s->block_size - (size_t)inside, n = left < size - done ? left : size - done;
            memcpy((uint8_t *)out + done, s->block + inside, n);
            done += n;
            continue;
        }
        const int64_t wanted = at + (int64_t)done;
        s->block_at = wanted & ~(int64_t)511; // whole sectors
        s->block_size = from_card(s, s->block_at, s->block, BLOCK);
        if (wanted - s->block_at >= (int64_t)s->block_size) break;
    }
    if (done < size && !s->complete && (!s->whole || at + (int64_t)done < s->whole)) s->missed = at + (int64_t)size;
    pthread_mutex_unlock(&s->lock);
    return done;
}

#define ASK(type, name, value) type name(Stream *s) { pthread_mutex_lock(&s->lock); const type v = value; pthread_mutex_unlock(&s->lock); return v; }
ASK(int64_t, stream_size, s->whole)
ASK(int64_t, stream_have, s->written + (int64_t)s->filled)
ASK(bool, stream_complete, s->complete)
ASK(int, stream_slowest, s->slowest)
ASK(int, stream_restarts, s->restarts)
int64_t stream_missed(Stream *s, bool forget_it)
{
    pthread_mutex_lock(&s->lock);
    const int64_t v = s->missed;
    if (forget_it) s->missed = 0;
    pthread_mutex_unlock(&s->lock);
    return v;
}
