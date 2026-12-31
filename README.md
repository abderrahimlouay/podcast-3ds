# Podcast 3DS

A podcast app for the Nintendo 3DS, in the spirit of [AntennaPod](https://github.com/AntennaPod/AntennaPod): subscribe to any feed, download or stream episodes, keep a queue, and go on where you stopped. No account, no server in between.

**Status: early work.** There is no app to install yet. Phases 1 and 2 of 7 are done: reading feeds, keeping the library, and the network.

- [How the code is organised](docs/ARCHITECTURE.md)
- [The phases, and what each one brings](docs/ROADMAP.md)

## Building

```sh
./test.sh    # tests on the PC: CMake, GCC, Python 3 and libcurl4-openssl-dev
./build.sh   # for the 3DS: Docker
```

`test.sh` also builds the app without screens, to try on a PC:

```sh
build-pc/podcast my-library add https://example.org/feed.xml
build-pc/podcast my-library episodes
build-pc/podcast my-library download 1
```

`build.sh` makes `build-3ds/podcast-probe.3dsx`, which measures the Wi-Fi and HTTPS of a console. It uses the feeds in `/3ds/podcast/feeds.txt`, one address on each line, or its own three, and writes `/3ds/podcast/probe.txt`.

To compare the feed reader with Python's on feeds of your own:

```sh
python3 tests/check_feeds.py build-pc/feed_dump my-feed.xml
```

## Credits

Written from scratch in C; no code comes from AntennaPod, whose features and module names were the model. [SQLite](https://sqlite.org) is in `third_party` (public domain). Network: curl, Mbed TLS and zlib. `romfs/cacert.pem` is Mozilla's list of certificate authorities, [as published by curl](https://curl.se/docs/caextract.html) (MPL 2.0).

The app's own code is under the [MIT licence](LICENSE).

Not affiliated with AntennaPod or Nintendo.
