// The file layer under SQLite on the 3DS: plain files on the SD card, one program at a time.
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "sqlite3.h"

typedef struct { sqlite3_file base; int fd; } File;
#define FD(f) (((File *)(f))->fd)

static int sd_close(sqlite3_file *f) { return close(FD(f)) ? SQLITE_IOERR_CLOSE : SQLITE_OK; }
static int sd_read(sqlite3_file *f, void *out, int n, sqlite3_int64 at)
{
    int done = 0;
    struct stat s;
    if (fstat(FD(f), &s)) return SQLITE_IOERR_READ;
    if (at < s.st_size) { // the console gives an error for reading past the end, and SQLite does that with a new file
        if (lseek(FD(f), at, SEEK_SET) != at) return SQLITE_IOERR_READ;
        for (int got; done < n && at + done < s.st_size; done += got) {
            got = read(FD(f), (char *)out + done, n - done);
            if (got < 0) return SQLITE_IOERR_READ;
            if (!got) break;
        }
    }
    if (done == n) return SQLITE_OK;
    memset((char *)out + done, 0, n - done);
    return SQLITE_IOERR_SHORT_READ;
}
static int sd_write(sqlite3_file *f, const void *data, int n, sqlite3_int64 at)
{
    struct stat s;
    if (fstat(FD(f), &s)) return SQLITE_IOERR_WRITE;
    if (at > s.st_size && ftruncate(FD(f), at)) return SQLITE_FULL;
    if (lseek(FD(f), at, SEEK_SET) != at) return SQLITE_IOERR_WRITE;
    for (int done = 0; done < n; ) {
        int put = write(FD(f), (const char *)data + done, n - done);
        if (put <= 0) return errno == ENOSPC || !put ? SQLITE_FULL : SQLITE_IOERR_WRITE;
        done += put;
    }
    return SQLITE_OK;
}
static int sd_truncate(sqlite3_file *f, sqlite3_int64 size) { return ftruncate(FD(f), size) ? SQLITE_IOERR_TRUNCATE : SQLITE_OK; }
static int sd_sync(sqlite3_file *f, int flags) { (void)flags; return fsync(FD(f)) ? SQLITE_IOERR_FSYNC : SQLITE_OK; }
static int sd_size(sqlite3_file *f, sqlite3_int64 *size)
{
    struct stat s;
    if (fstat(FD(f), &s)) return SQLITE_IOERR_FSTAT;
    *size = s.st_size;
    return SQLITE_OK;
}
static int sd_lock(sqlite3_file *f, int kind) { (void)f; (void)kind; return SQLITE_OK; }
static int sd_locked(sqlite3_file *f, int *out) { (void)f; *out = 0; return SQLITE_OK; }
static int sd_control(sqlite3_file *f, int op, void *arg) { (void)f; (void)op; (void)arg; return SQLITE_NOTFOUND; }
static int sd_sector(sqlite3_file *f) { (void)f; return 512; }
static int sd_traits(sqlite3_file *f) { (void)f; return 0; }
static const sqlite3_io_methods METHODS = {1, sd_close, sd_read, sd_write, sd_truncate, sd_sync, sd_size, sd_lock, sd_lock, sd_locked,
    sd_control, sd_sector, sd_traits, 0, 0, 0, 0, 0, 0};

static int sd_open(sqlite3_vfs *v, const char *name, sqlite3_file *f, int flags, int *out)
{
    (void)v;
    f->pMethods = NULL;
    if (!name) return SQLITE_CANTOPEN; // temporary tables are kept in memory
    int fd = open(name, (flags & SQLITE_OPEN_READWRITE ? O_RDWR : O_RDONLY) | (flags & SQLITE_OPEN_CREATE ? O_CREAT : 0), 0666);
    if (fd < 0) return SQLITE_CANTOPEN;
    FD(f) = fd;
    f->pMethods = &METHODS;
    if (out) *out = flags;
    return SQLITE_OK;
}
static int sd_delete(sqlite3_vfs *v, const char *name, int sync) { (void)v; (void)sync; return unlink(name) && errno != ENOENT ? SQLITE_IOERR_DELETE : SQLITE_OK; }
static int sd_access(sqlite3_vfs *v, const char *name, int flags, int *out)
{
    struct stat s;
    (void)v;
    *out = !stat(name, &s) && !(flags == SQLITE_ACCESS_EXISTS && s.st_size == 0);
    return SQLITE_OK;
}
static int sd_path(sqlite3_vfs *v, const char *name, int n, char *out) { (void)v; sqlite3_snprintf(n, out, "%s", name); return SQLITE_OK; }
static int sd_random(sqlite3_vfs *v, int n, char *out)
{
    (void)v;
    static unsigned long long x;
    struct timeval t;
    gettimeofday(&t, NULL);
    x ^= (unsigned long long)t.tv_sec * 1000000 + t.tv_usec + 0x9E3779B97F4A7C15u;
    for (int i = 0; i < n; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; out[i] = (char)(x >> 32); }
    return n;
}
static int sd_sleep(sqlite3_vfs *v, int us) { (void)v; usleep(us); return us; }
static int sd_time(sqlite3_vfs *v, double *out) { (void)v; *out = time(NULL) / 86400.0 + 2440587.5; return SQLITE_OK; }
static int sd_error(sqlite3_vfs *v, int n, char *out) { (void)v; (void)n; (void)out; return errno; }

int sqlite3_os_init(void)
{
    static sqlite3_vfs vfs = {.iVersion = 1, .szOsFile = sizeof(File), .mxPathname = 512, .zName = "sd", .xOpen = sd_open, .xDelete = sd_delete,
        .xAccess = sd_access, .xFullPathname = sd_path, .xRandomness = sd_random, .xSleep = sd_sleep, .xCurrentTime = sd_time, .xGetLastError = sd_error};
    return sqlite3_vfs_register(&vfs, 1);
}
int sqlite3_os_end(void) { return SQLITE_OK; }
