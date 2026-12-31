# Podcast 3DS

A podcast app for the Nintendo 3DS, in the spirit of [AntennaPod](https://github.com/AntennaPod/AntennaPod): subscribe to any feed, download or stream episodes, keep a queue, and go on where you stopped. No account, no server in between.

**Status: early work.** There is no app to install yet. Phase 1 of 7 is done: reading feeds and keeping the library, tested on a PC.

- [How the code is organised](docs/ARCHITECTURE.md)
- [The phases, and what each one brings](docs/ROADMAP.md)

## Building

```sh
./test.sh    # tests on the PC: CMake, GCC and Python 3
./build.sh   # for the 3DS: Docker
```

To compare the feed reader with Python's on feeds of your own:

```sh
python3 tests/check_feeds.py build-pc/feed_dump my-feed.xml
```

## Credits

Written from scratch in C; no code comes from AntennaPod, whose features and module names were the model. [SQLite](https://sqlite.org) is in `third_party` (public domain).

Not affiliated with AntennaPod or Nintendo.
