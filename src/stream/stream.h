// A file that one thread may still be writing, from the network, while another reads it. Both go through one handle,
// because the 3DS does not open a file twice when one of them writes. Any thread may call these.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Stream Stream;
Stream *stream_file(const char *path); // one that is there already. NULL: it is not, or no memory
Stream *stream_new(void);              // one that will arrive. NULL: no memory
Stream *stream_hold(Stream *stream);   // one more user
void stream_release(Stream *stream);   // the last one closes it

// ---- the writer ----
bool stream_begin(Stream *s, const char *path, int64_t had); // had: goes on behind these bytes; 0: from the beginning
void stream_expect(Stream *s, int64_t whole);
bool stream_write(Stream *s, const void *data, size_t size);
bool stream_restart(Stream *s);     // the file on the server is another one: forget what arrived
bool stream_pause(Stream *s);       // everything is on the SD card, and the file is closed for the writer
bool stream_finish(Stream *s, const char *path); // it is complete and gets its real name

// ---- the reader ----
size_t stream_read(Stream *s, int64_t at, void *out, size_t size); // fewer than asked: the end, or not arrived yet
int64_t stream_size(Stream *s);     // of the whole file. 0: not known yet
int64_t stream_have(Stream *s);     // so much is there
bool stream_complete(Stream *s);
int stream_restarts(Stream *s);     // grows with stream_restart: what was read before is worth nothing
int stream_slowest(Stream *s);      // ms that one piece took to be written, at most
int64_t stream_missed(Stream *s, bool forget); // up to where a read wanted to go that came too early. 0: none did
