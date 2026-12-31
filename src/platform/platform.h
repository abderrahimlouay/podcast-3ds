// What only the console has. sd.c, the file layer under SQLite, needs no header: SQLite calls it.
#pragma once
#include <stdbool.h>

// ---- network.c ----
bool platform_network_start(void); // before anything of net. false: no connections, the rest of the app works
void platform_network_stop(void);

// ---- power.c ----
void platform_power_start(void);
void platform_power_stop(void);
void platform_awake(bool on); // while on, closing the lid does not stop the program. Counted: as many false as true
void platform_watch_start(const char *log); // writes to this file when platform_beat was not called for 5 seconds
void platform_watch_stop(void);
void platform_beat(void);
void platform_note(const char *what, int ms); // into the log
void platform_doing(const char *what); // a constant text
bool platform_lid_closed(void); // call it often: it also turns the light of the screens off and on

#include <stdint.h>
#include "../stream/stream.h"
int64_t platform_free_space(bool look); // bytes on the SD card; -1: unknown

// ---- player.c: one audio file, played by a thread of its own ----
typedef enum { PLAYER_OK, PLAYER_NO_FILE, PLAYER_UNKNOWN, PLAYER_NO_MEMORY, PLAYER_NO_SOUND, PLAYER_WAIT } PlayerResult; // WAIT: not enough has arrived; NO_SOUND: dspfirm.cdc is missing
PlayerResult player_open(const char *path, double seconds); // paused at this place; closes the one before
PlayerResult player_open_stream(Stream *stream, double seconds); // also while it is arriving
void player_close(void);
bool player_waiting(void);    // for more of the file to arrive
double player_arrived(void);  // it can go up to here, about
void player_step(void); // often: goes on after the HOME menu
bool player_is_open(void);
void player_pause(bool paused);
bool player_paused(void);
void player_seek(double seconds);
void player_set_speed(double speed); // 0.5 to 3; also for the files opened later
double player_position(void); // of what is heard now
double player_duration(void);
bool player_ended(void);
typedef struct { int load, gaps, slowest, waits; } PlayerHealth; // percent of the processor for decoding; times the sound ran out; ms to get the sound chip; times it waited for the network
PlayerHealth player_health(void);
const char *player_doing(void); // for the watch
