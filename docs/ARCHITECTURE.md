# Architecture

The app is a set of small modules, one folder each in `src`. Each does one job and is used through its header; the names follow AntennaPod's. **Dependencies only point downwards.**

```
              ui            screens and buttons (3DS)
               |
              app           what the listener can do: subscribe, refresh, download, play next
       +-------+-------+--------+
       |       |       |        |
      net   parser  storage  playback
       |       |       |        |
       +-------+-------+--------+
               |
             model          Feed, Episode

  platform                  the 3DS side: SD card, Wi-Fi, speakers. Joined to the rest in main.c
```

| Module | Its job | May use | Exists |
|---|---|---|---|
| `model` | `Feed` and `Episode`: plain data | nothing | yes |
| `parser` | Turns RSS, Atom and OPML text into the model; reads JSON, and chapters from audio files, JSON and show notes | `model` | yes |
| `storage` | Keeps subscriptions, episodes, queue and settings (SQLite) | `model` | yes |
| `net` | HTTP requests and downloads | `model`, `stream` | yes |
| `playback` | Reads an audio file as samples, with seeking: MP3, AAC in MP4, Opus. `stretch` plays them faster or slower at the same pitch | `model`, `stream` | yes |
| `picture` | Turns a cover (JPEG, PNG) of any size into two small squares | nothing | yes |
| `stream` | A file that the network writes while the player reads it, through one handle | nothing | yes |
| `app` | Joins the modules above into actions. Has the rules, no drawing | all above | yes |
| `page` | Turns show notes (HTML) into pieces of styled text | nothing | yes |
| `ui` | Shows what `app` says, tells it what was pressed | `app`, `net` for its results, `storage` to read lists and set marks, `page`, `platform`, `model` | yes |
| `platform` | What only the console has: the SD card under SQLite, the Wi-Fi, the lid, and the player with its thread and the sound chip | `model`, `playback`, `stream` | yes |

## Rules

1. **A module never includes one beside or above it.** `parser` knows nothing about SQLite, `storage` nothing about XML. `tests/check_layers.py` checks this on every test run.
2. **Only `ui`, `platform` and `main.c` may include `<3ds.h>`.** Everything else also runs on a PC, where it is tested with memory checks.
3. **The header is the documentation.** To use a module, reading its `.h` is enough.
4. **Data passes in pieces.** The app has 64 MB for everything and a feed can be over 10 MB, so feeds go to a file first, are read in pieces, and episodes are handed over one at a time.
5. **Strings are UTF-8 and owned by their struct.** `feed_clear` and `episode_clear` free them; `NULL` means unknown.
6. **A refresh never touches what the listener did.** Position, played, favourite and downloads are changed only by the `storage_set_...` functions.

## What happens in a refresh

`app` asks `net` for the feed, with the mark of the last answer → `net` puts it in a file, or says that nothing is new → `parser` gives its episodes, one by one → `storage` adds or updates each, in one transaction → `ui` is told that the list changed. If anything fails, the library stays as it was.

## What happens in a download

The audio arrives in `episodes/12.mp3.part`, with the server's mark of that file in `12.mp3.tag`. After a stop, only the rest is asked for, and only when the mark is still the same: many publishers change the advertisements, and two halves of different files must never be joined. When it is complete it is renamed to `12.mp3`.

## The threads

`net` waits until it is done, so `ui` runs long actions in a second thread, with `work_run` in `ui/dialogs.c`, and meanwhile shows how far it is. **The library is used by one thread at a time:** while the second thread runs, the first one only draws and listens for "Cancel".

Episodes are downloaded by a thread of their own, in `ui/downloading.c`, while the listener does other things. It has its own `Net` and never touches the library: `app_transfer_start` and `app_transfer_end` do that in the first thread, from `tick`, and only `app_transfer_run` is in the second. The covers that a page misses are fetched by the same thread, when no episode is downloading. A long action stops it first (`downloads_hold`), and it goes on afterwards where it was.

Another thread, in `platform/player.c`, decodes the episode 1.6 seconds ahead. It comes before the others, touches only the open audio file, and never the library. It has the sound chip only while something plays: the HOME menu and sleep need it. `ui/playing.c` asks it for the place: `tick` calls `playing_step` on every page, which saves the place every 30 seconds and when it pauses or ends. At the end `app_finished` says which episode of the queue is next.

## The screens

Each page is one function in `src/ui/..._page.c` with a loop of its own: `tick` reads the buttons, `begin`, `lower` and `end` draw. Opening a page is calling its function; going back is returning from it. A picture is only drawn when something changed, which saves the battery. `screen.h` has everything the pages share.

| File | What it shows |
|---|---|
| `feeds_page.c` | the subscriptions; adding, refreshing, settings |
| `episodes_page.c` | a list of episodes |
| `notes_page.c` | one episode: show notes, download, play, queue, marks |
| `downloads_page.c` | the downloads that run, wait or failed |
| `downloading.c` | no page: the downloads in the background |
| `covers.c` | no page: the covers in memory |
| `icons.c` | no page: the icons, drawn by `tools/icons.py` |
| `player_page.c` | the player |
| `playing.c` | no page: the episode that is played, for all of them |
| `dialogs.c` | questions, messages, waiting |
| `keyboard.c` | typing words (Latin, Arabic) and web addresses |
| `words.c` | the texts in French and Arabic. `W("...")` gives the one of their language; `tests/check_words.py` finds missing ones |
| `text.c` | text of any language: order, joined letters, line breaks |

## Where to change what

| To... | Look in |
|---|---|
| support another feed tag | `episode_field` or `feed_field` in `parser/feed_parser.c`, and a line in the test feed |
| keep a new fact about an episode | `model/model.h`, a new entry in `migrations` in `storage/storage.c`, and its columns |
| add a list, such as "longer than an hour" | `EpisodeFilter` in `storage/storage.h` and its condition in `storage.c` |
| add a page, or something to a page | `src/ui`, see "The screens" |
| understand another tag in show notes | `open_tag` in `page/html.c`, and a line in `tests/page_test.c` |
| play another kind of file | a file beside `playback/mp3.c`, a line in `decoder.h` and `audio.c`, and `tests/check_audio.py` |
| add a module | a folder in `src`, a `module(...)` line in `CMakeLists.txt`, its rule in `tests/check_layers.py`, a row above |

**The database:** never change a migration that was released. Add another one, and the file on the SD card is updated when the app starts.

**Arabic** turns the whole interface around: with `mirror` set, `box`, `label`, `icon`, `cover_draw`, `layout_draw` and `inside` put the left at the right, so the pages are written once, from left to right. It is off where direction has another meaning: the line of time and the keyboard.
