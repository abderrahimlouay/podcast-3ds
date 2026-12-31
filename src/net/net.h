// HTTP and HTTPS. Every call waits until it is done: the app runs them in a second thread.
#pragma once
#include "../stream/stream.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NET_OK,
    NET_NOT_MODIFIED,  // the server has nothing newer than `etag` or `modified`
    NET_NO_CONNECTION, // no network, no such server, or it stopped answering
    NET_NOT_SECURE,    // the certificate is wrong. Often the clock of the console is
    NET_REFUSED,       // the server answered with an error; see `status`
    NET_TOO_LARGE,
    NET_NO_SPACE,      // the file could not be written
    NET_CANCELLED,
} NetResult;

typedef struct Net Net;
Net *net_new(const char *certificates); // file with the authorities to trust; NULL: the system's. One Net for each thread
void net_free(Net *net);

// Called while it runs. total is 0 when unknown. false stops it.
typedef bool NetProgress(void *user, int64_t done, int64_t total);

typedef struct {
    const char *url;
    const char *etag, *modified; // from the last answer, or NULL
    int64_t max_size;            // 0: no limit
    NetProgress *progress;       // or NULL
    void *user;
    Stream *stream;              // for net_download: someone reads the file while it arrives. Or NULL
} NetRequest;

typedef struct {
    int status;           // of HTTP, 0 when there was no answer
    char *etag, *modified, *type;
    char *moved_to;       // the server says this is the address from now on
    char message[128];    // for the log, in English
    int found_ms, connected_ms, secured_ms, answered_ms; // from the start: name found, connected, secure, first byte
} NetAnswer;
void net_answer_clear(NetAnswer *answer);

// Small things, such as feeds, into `path`. A failure leaves no file.
NetResult net_get(Net *net, const NetRequest *request, const char *path, NetAnswer *answer);

// Long things, such as episodes. What arrived stays in `path`.part and the next call goes on from there,
// but only when the server confirms that the file is still the same one.
NetResult net_download(Net *net, const NetRequest *request, const char *path, NetAnswer *answer);
void net_forget(const char *path); // removes a download that was not finished
