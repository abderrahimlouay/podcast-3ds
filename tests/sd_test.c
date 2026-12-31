// The console's file layer, on a PC, with files as strict as those of a real 3DS: reading past the end is an error there.
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static int past_end;
static ssize_t strict_read(int fd, void *out, size_t n)
{
    struct stat s;
    off_t at = lseek(fd, 0, SEEK_CUR);
    if (n && !fstat(fd, &s) && at > s.st_size) { past_end++; errno = EIO; return -1; }
    return read(fd, out, n);
}
#define read strict_read
#include "../src/platform/sd.c"
#undef read
#include "../src/storage/storage.h"

static int checks, wrong;
#define CHECK(x) do { checks++; if (!(x)) { wrong++; printf("sd_test.c:%d: %s\n", __LINE__, #x); } } while (0)

static void on_log(void *user, int code, const char *message) { (void)user; printf("  sqlite %d: %s\n", code, message); }

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "sd_test.db";
    sqlite3_config(SQLITE_CONFIG_LOG, on_log, NULL);
    unlink(path);
    Storage *s = storage_open(path); // a new file
    CHECK(s);
    if (s) {
        CHECK(storage_add_feed(s, "https://example.org/a", "A") > 0);
        CHECK(storage_begin(s) && storage_add_feed(s, "https://example.org/b", "B") && storage_commit(s));
        CHECK(storage_begin(s) && storage_add_feed(s, "https://example.org/c", "C"));
        storage_rollback(s);
        storage_close(s);
    }
    s = storage_open(path); // and one that is there
    CHECK(s);
    FeedList list = { 0 };
    if (s) {
        CHECK(storage_feeds(s, &list) && list.count == 2);
        feed_list_free(&list);
        storage_close(s);
    }
    fclose(fopen(path, "wb")); // left empty by a version that failed
    s = storage_open(path);
    CHECK(s);
    storage_close(s);
    CHECK(past_end == 0);
    printf("sd: %d checks, %d wrong\n", checks, wrong);
    return wrong > 0;
}
