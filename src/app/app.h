// What the listener can do. Joins net, parser and storage, and has the rules; it draws nothing.
#pragma once
#include "../model/model.h"
#include "../net/net.h"
#include "../storage/storage.h"

typedef struct App App;
App *app_open(const char *folder, const char *certificates); // the library and the downloads live there. NULL: cannot be used
void app_close(App *app);
Storage *app_storage(App *app); // to read lists and to change what needs no network

typedef enum { APP_OK, APP_NOTHING_NEW, APP_NOT_A_FEED, APP_NETWORK, APP_STORAGE, APP_UNKNOWN } AppResult;
typedef struct {
    AppResult result;
    NetResult net;      // the reason when result is APP_NETWORK
    int64_t feed;
    int added;          // new episodes
    char message[160];  // for the log, in English
} AppReport;

typedef struct { NetProgress *progress; void *user; } AppProgress; // progress can be NULL

AppReport app_subscribe(App *app, const char *address, AppProgress progress); // when it is there already: a refresh
AppReport app_refresh(App *app, int64_t feed, AppProgress progress);
// All subscriptions. `each` is called after every one, and can stop it with false.
typedef bool AppEach(void *user, const AppReport *report, int done, int total);
int app_refresh_all(App *app, AppProgress progress, AppEach *each, void *user); // new episodes

AppReport app_download(App *app, int64_t episode, AppProgress progress); // goes on where the last call stopped
// The same in three steps, so that the library is free while it runs. Only the middle one may be in another thread.
typedef struct { int64_t episode, feed, size; char *url, *image; char path[512], image_path[512], chapters_path[512]; char *chapters; Stream *stream; bool at_once; } AppTransfer; // stream: someone listens meanwhile; at_once: the cover can wait // size: what the feed says, or 0
AppReport app_transfer_start(App *app, int64_t episode, AppTransfer *transfer); // APP_NOTHING_NEW: it is downloaded already
AppReport app_transfer_run(Net *net, const AppTransfer *transfer, AppProgress progress); // with a Net of its own
AppReport app_transfer_end(App *app, AppTransfer *transfer, AppReport report); // always after a start; frees it
// Covers: a small copy of each is kept on the SD card, see picture/picture.h.
void app_picture_path(const App *app, const char *url, char *path, size_t size);
bool app_picture_fetch(Net *net, const char *url, const char *path, AppProgress progress); // in any thread
Net *app_new_net(const App *app); // for another thread. NULL: no memory
// Chapters: from their own file, inside the audio, or times in the show notes. stream: the audio while it arrives, or NULL.
void app_chapters(App *app, int64_t episode, Stream *stream, ChapterList *list);
// Podcasts by name, from Apple's directory: the only thing that is asked of anybody but the podcast's own server.
typedef struct { char *title, *author, *kind, *url, *image; int episodes; } Found;
typedef struct { Found *items; int count; } FoundList;
extern const char *app_directory; // its address, for the tests
AppReport app_search(App *app, const char *words, AppProgress progress, FoundList *list);
void found_list_free(FoundList *list);
// How far they listened, and for how many seconds since the last call. The last half minute, usually thanks and music, counts as the end: the episode is then played.
bool app_listened(App *app, int64_t episode, int seconds, int duration, int heard, int64_t now);
// An episode is over: it leaves the queue, is played, and if wanted its file goes, unless it is a favourite.
// Gives the one to play now: the next of the queue that is downloaded, else the first. 0: none.
int64_t app_finished(App *app, int64_t episode, bool delete_file);
bool app_delete_download(App *app, int64_t episode);
bool app_unsubscribe(App *app, int64_t feed); // with its downloads

int app_import_opml(App *app, const char *path); // adds the subscriptions, without refreshing them. How many are new; -1: not OPML
bool app_export_opml(App *app, const char *path);
