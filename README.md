# Podcast 3DS

A podcast app for the Nintendo 3DS, in the spirit of [AntennaPod](https://github.com/AntennaPod/AntennaPod): subscribe to any feed, download or stream episodes, keep a queue, and go on where you stopped. No account, no server in between; only the search by name asks Apple's podcast directory.

![The podcasts, the player, and the Arabic interface](docs/img/readme.png)

- **Find podcasts by name**, add them by address, or import them from another app (OPML)
- **Play at once** while the episode loads, or download it; downloads survive a lost connection and go on in the background
- **Player** with chapters, 0.75x to 2.5x at the same pitch, a sleep timer, and a queue that plays by itself
- MP3, AAC (`.m4a`) and Opus; covers and show notes; statistics of your listening
- Menus in **English, French and Arabic**, from right to left where that is right; light and dark

**Status:** version 0.9. On an Old 3DS, downloading, playing MP3 and the HOME menu are tested; streaming, the closed lid, AAC, Opus and the version for the HOME menu are tested in an emulator only.

## Installing

`./build.sh && ./build-cia.sh` makes both versions:

- `build-3ds/podcast-3ds.cia`: install it with FBI; the app appears in the HOME menu.
- `build-3ds/podcast-3ds.3dsx`: copy it to `/3ds` on the SD card and start it from the Homebrew Launcher.

Sound needs the file `/3ds/dspfirm.cdc`, which the program DSP1 makes once from your own console. Everything the app keeps is in `/3ds/podcast` on the SD card.

- [How the code is organised](docs/ARCHITECTURE.md)
- [The phases, and what each one brings](docs/ROADMAP.md)

## Building

```sh
./test.sh    # tests on the PC: CMake, GCC, Python 3, ffmpeg, libcurl4-openssl-dev, libopusfile-dev, libpng-dev, libjpeg-dev and libjpeg-progs
./build.sh   # for the 3DS: Docker
./build-cia.sh   # packs it for the HOME menu; gets makerom and bannertool once
```

`test.sh` also builds the app without screens, to try on a PC:

```sh
build-pc/podcast my-library add https://example.org/feed.xml
build-pc/podcast my-library episodes
build-pc/podcast my-library download 1
```

`build.sh` also makes `build-3ds/podcast-probe.3dsx`, which measures the Wi-Fi and HTTPS of a console. It uses the feeds in `/3ds/podcast/feeds.txt`, one address on each line, or one of its own, takes about two minutes, and writes `/3ds/podcast/probe.txt`.

To compare the feed reader with Python's on feeds of your own:

```sh
python3 tests/check_feeds.py build-pc/feed_dump my-feed.xml
```

## Credits

Written from scratch in C; no code comes from AntennaPod, whose features and module names were the model. [SQLite](https://sqlite.org) is in `third_party` (public domain). Network: curl, Mbed TLS and zlib. MP3: [dr_mp3](https://github.com/mackron/dr_libs) in `third_party` (public domain). Covers: [libjpeg-turbo](https://libjpeg-turbo.org) (this software is based in part on the work of the Independent JPEG Group) and libpng. Opus: libopus, opusfile and libogg. AAC: the decoder of the Fraunhofer FDK AAC Codec Library for Android in `third_party`, under [a licence of its own](licenses/fdk-aac/NOTICE), which gives no patent licence. Text: [HarfBuzz](https://harfbuzz.github.io) in `third_party`, FreeType, FriBidi, and the Noto and DejaVu fonts; their licences are in `licenses`. The text drawing and the keyboard come from my other app, [Kioku](https://github.com/abderrahimlouay/kioku-3ds). `romfs/cacert.pem` is Mozilla's list of certificate authorities, [as published by curl](https://curl.se/docs/caextract.html) (MPL 2.0).

The app's own code is under the [MIT licence](LICENSE).

The picture of the console on the website is a template by NintenToadArt. Not affiliated with AntennaPod, Apple or Nintendo.

## Font

With the two files `thmanyahsans-Regular.otf` and `thmanyahsans-Bold.otf` in `/3ds/podcast/fonts` on the SD card, the app writes Arabic and Latin letters with [Thmanyah Sans](https://font.thmanyah.com). It is free, but its licence does not allow passing it on, so it is not part of this repository: please get it from its own site. Without it the app uses Noto.
