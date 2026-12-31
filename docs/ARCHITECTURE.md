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
| `parser` | Turns RSS, Atom and OPML text into the model | `model` | yes |
| `storage` | Keeps subscriptions, episodes, queue and settings (SQLite) | `model` | yes |
| `net` | HTTP requests and downloads | `model` | phase 2 |
| `playback` | Decodes audio, speed, seeking | `model` | phase 4 |
| `app` | Joins the four above into actions. Has the rules, no drawing | all above | phase 2 |
| `ui` | Shows what `app` says, tells it what was pressed | `app`, `model` | phase 3 |
| `platform` | What only the console has | `model` | phase 3 |

## Rules

1. **A module never includes one beside or above it.** `parser` knows nothing about SQLite, `storage` nothing about XML. `tests/check_layers.py` checks this on every test run.
2. **Only `ui` and `platform` may include `<3ds.h>`.** Everything else also runs on a PC, where it is tested with memory checks.
3. **The header is the documentation.** To use a module, reading its `.h` is enough.
4. **Data passes in pieces.** The app has 64 MB for everything and a feed can be over 10 MB, so feeds are read while they download and episodes are handed over one at a time.
5. **Strings are UTF-8 and owned by their struct.** `feed_clear` and `episode_clear` free them; `NULL` means unknown.
6. **A refresh never touches what the listener did.** Position, played, favourite and downloads are changed only by the `storage_set_...` functions.

## What happens in a refresh

`app` asks `net` for the feed → `net` gives pieces of text → `parser` gives episodes, one by one → `storage` adds or updates each, in one transaction → `ui` is told that the list changed.

## Where to change what

| To... | Look in |
|---|---|
| support another feed tag | `episode_field` or `feed_field` in `parser/feed_parser.c`, and a line in the test feed |
| keep a new fact about an episode | `model/model.h`, a new entry in `migrations` in `storage/storage.c`, and its columns |
| add a list, such as "longer than an hour" | `EpisodeFilter` in `storage/storage.h` and its condition in `storage.c` |
| add a module | a folder in `src`, a `module(...)` line in `CMakeLists.txt`, its rule in `tests/check_layers.py`, a row above |

**The database:** never change a migration that was released. Add another one, and the file on the SD card is updated when the app starts.
