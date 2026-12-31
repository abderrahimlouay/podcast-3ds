// What the pages of the app share: drawing, touch, lists and questions. Only for the files of this folder.
#pragma once
#include <3ds.h>
#include <citro2d.h>
#include "../page/page.h"
#include "icons.h"
#include "ui.h"

enum { TOP_W = 400, LOW_W = 320, SCREEN_H = 240 };

// ---- words.c ----
typedef enum { SPEAK_ENGLISH, SPEAK_FRENCH, SPEAK_ARABIC } Language;
extern Language language;
extern bool mirror; // Arabic: everything that is drawn or touched has its left at the right. Off for what stays, such as the line of time
const char *W(const char *english) __attribute__((format_arg(1))); // in their language
void set_language(Language language);

// ---- text.c ----
enum { TEXT_LEFT, TEXT_CENTER, TEXT_RIGHT };
typedef struct { uint16_t glyph; uint8_t face, look, px; int16_t x; int y; int16_t advance; bool rtl; int at; uint32_t color; } Glyph; // color: 0xRRGGBB or NO_COLOR; at: the byte in its run
typedef struct { int kind, x, y, width, height; uint32_t color; } Mark; // lines
typedef struct { Glyph *glyphs; int glyph_count, glyph_cap; Mark *marks; int mark_count, mark_cap; int width, height, room; } Layout; // room: the width it was made for
bool text_start(void);
void text_stop(void);
void text_frame(void);   // before drawing each frame, when the GPU is idle
bool text_crowded(void); // some letters found no room: draw once more
Layout layout_make(const Page *page, int width, int px);
void layout_free(Layout *layout);
void layout_draw(const Layout *layout, int x, int y, int top, int bottom, uint32_t ink, bool dark);
// One line of interface text, cut with "..." when it is too long. Returns its width.
int label(const char *text, int x, int y, int px, uint32_t color, bool bold, int align, int max_width);
int label_width(const char *text, int px, bool bold);
bool text_rtl(const char *text);
static inline bool text_far(const char *text) { return text_rtl(text) != mirror; } // it begins at the end of its room
void label_middle(const char *text, int x, int y, int px, uint32_t color, bool bold); // around this point

// ---- icons.c ----
bool icons_start(void);
void icons_stop(void);
void icon(Icon icon, int x, int y, uint32_t color);
void icon_middle(Icon icon, int x, int y, uint32_t color); // around this point
int icon_size(Icon icon);
static inline int texel(int x, int y, int width) // where the console keeps this point: blocks of 8 x 8, in the order of a Z
{
    const int in = (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
    return (y / 8 * (width / 8) + x / 8) * 64 + in;
}

// ---- screen.c ----
extern int screen_w; // of the one that is drawn
static inline int flip(int x, int w) { return mirror ? screen_w - x - w : x; }
typedef struct { uint32_t paper, panel, line, ink, faint, accent, on; } Theme; // on: what is written on the accent
extern Theme t;
extern bool dark;
extern C3D_RenderTarget *top_target, *low_target;
extern u32 down, held;
extern bool touching, tapped, dragged, leaving; // leaving: the HOME menu or the power button asked us to stop
extern int tx, ty, start_x, start_y, last_y;
extern bool came_back; // from the HOME menu: the button that opened us again is not for the page
extern int awake; // how many more pictures to draw

void set_theme(bool night);
void draw_strip(int y); // what is playing, on a lower screen; STRIP high
bool strip_touched(int y, bool *toggle);
enum { STRIP = 40 };
bool tick(void);  // one turn of a screen's loop; false when the program must end
bool begin(void); // starts the upper screen. false when nothing changed: the last picture stays and the battery rests
void lower(void); // goes on with the lower one
void end(void);
void fresh(void); // a page opens or comes back: draw it, and forget the touch that led here
void box(int x, int y, int w, int h, uint32_t c);
void panel(int x, int y, int w, int h, uint32_t c); // with cut corners
bool inside(int x, int y, int w, int h, int px, int py);
bool hit(int x, int y, int w, int h);
bool button(int x, int y, int w, int h, const char *text, uint32_t color, uint32_t ink);
bool quiet_button(int x, int y, int w, int h, const char *text);
bool icon_button(int x, int y, int w, int h, Icon icon, const char *text, bool on); // the icon above the word; on: in the accent
bool round_button(int x, int y, Icon icon); // the large one of the player, around this point
bool header(const char *title, int room); // of a lower screen, with room for something at its right. true: back
void bar(int x, int y, int w, int h, int at, int whole); // how far
void title_label(const char *text, int x, int y, int w, int px, uint32_t color, bool bold); // Arabic at the right end
enum { HEADER = 44 };

typedef struct { int at, scroll; } List; // rows of one height that move with the buttons and the pen
int list_move(List *list, int count, int row, int y, int room); // the row that was tapped or chosen with A, or -1

// ---- keyboard.c ----
typedef enum { TYPE_WORDS, TYPE_ADDRESS } TypeKind;
bool type_text(const char *hint, char *text, size_t size, TypeKind kind); // false when they cancel

// ---- dialogs.c ----
int choose(const char *title, const char *const *options, int count, int at); // -1 when they go back
bool sure(const char *title, const char *no, const char *yes);
// Runs `action` in a second thread and shows how far it is; B cancels. Until it is over nothing else uses the library.
typedef struct {
    volatile bool cancelled, finished, progressed; // progressed: it uses work_progress, so it can be cancelled
    volatile int done, total;  // KB of this feed; total 0: unknown
    volatile int feed, feeds;  // of a refresh of all
    void *argument;
} Work;
bool work_progress(void *work, int64_t done, int64_t total); // a NetProgress
extern bool library_busy; // the second thread uses the library
void work_run(const char *title, void (*action)(Work *work), void *argument, Work *work);
const char *report_text(const AppReport *report); // what went wrong, for the listener

// ---- playing.c ----
void playing_restore(void);
void playing_step(void);
bool playing_start(int64_t episode); // or goes on
void playing_toggle(void);
void playing_seek(double seconds);
const ChapterList *playing_chapters(void);
int playing_chapter(void);   // the one it is in, or -1
enum { SLEEP_OFF = 0, SLEEP_END = -1 };
void playing_set_sleep(int minutes); // stops after so many, or with the episode
int playing_sleep(void);     // seconds left, or one of these
void playing_close(void); // before its file is deleted
bool playing_sounds(void);  // or will, as soon as enough has arrived
bool playing_loads(void);   // it waits for the network
int playing_arrived(void);  // seconds that have arrived; -1: all of it
int64_t playing_id(void), playing_feed(void); // 0: none
int playing_position(void);
int playing_length(void); // seconds, 0: unknown
int playing_speed(void); // percent
void playing_set_speed(int percent);
extern bool play_next, delete_played; // settings: the queue plays by itself; files go when their episode is over
const char *playing_title(void), *playing_podcast(void);
void clock_text(int seconds, char *out, size_t size); // 1:02:03

// ---- downloading.c: in the background ----
void downloads_step(void);         // from tick
void downloads_stop(void);         // at the end of the program
void downloads_hold(bool on);      // from the thread of a long action; waits until nothing runs
bool downloads_add(int64_t episode); // or tries it again
bool downloads_first(int64_t episode); // before all others: someone listens to it while it arrives
Stream *downloads_stream(int64_t episode); // what arrives of it. NULL: it did not begin yet
void downloads_remove(int64_t episode); // with its file
void downloads_pause(bool on);
bool downloads_paused(void);
int downloads_waiting(void);       // with the one that runs
int64_t downloads_running(void);   // 0: none
int downloads_part(void);          // percent of the one that runs
int downloads_changes(void);       // grows when the list changed or one is complete
int64_t downloads_finished(void);  // the last that was completed
void downloads_text(int64_t episode, int error, char *out, size_t size);

void downloads_want_picture(const char *url); // when nothing else runs; cover_arrived is called afterwards

// ---- covers.c ----
bool cover_draw(const char *url, const char *otherwise, int x, int y, int size); // the first of the two that is there; asks for what is missing
void cover_arrived(const char *url, bool ok);
void covers_stop(void);
void covers_forget(void); // the subscriptions may have changed
const char *feed_cover(int64_t feed); // the address, "" for none

// ---- the pages ----
void downloads_page(void);
void player_page(void);
typedef struct { App *app; Storage *storage; int text_size; } Ui;
extern Ui ui;
void feeds_page(void);
int64_t subscribe_to(const char *address); // the feed, or 0 after telling them why
int64_t find_page(void); // the feed they chose, or 0
void stats_page(void);
typedef struct { const char *title; int64_t feed; EpisodeFilter filter; const char *words; bool queue; } EpisodeSource; // words: a search
void episodes_page(const EpisodeSource *source);
void notes_page(int64_t episode, bool from_player); // from_player: going to the player is going back
int notes_px(void);
void refresh_all(void);
void day_text(int64_t time, char *out, size_t size);
void length_text(int seconds, char *out, size_t size);
