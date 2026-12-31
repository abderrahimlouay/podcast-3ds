# Phases

Each phase ends with something that works and is tested, and is pushed on its own.

- [x] **1. Feeds and library.** Read RSS, Atom and OPML; keep subscriptions, episodes, queue, positions and settings. *Tested on a PC.*
- [x] **2. Network.** HTTPS downloads that can stop and go on, "only if something is new" requests, refresh of all subscriptions, a command-line program for the PC. *Tested on a PC with a server that misbehaves on purpose; and measured on an Old 3DS, see below.*
- [x] **3. Screens.** Subscriptions, episodes, show notes, adding a feed with the keyboard, Arabic text. *Tried in the Azahar emulator and on an Old 3DS.*
- [ ] **4. Player.** MP3 first, then AAC (`.m4a`) and Opus; play, pause, skip, speed, going on where you stopped, playing with the lid closed. *All of it is written, and tried in the Azahar emulator. On an Old 3DS, MP3 played, also at 1.25x and after the HOME menu; playing with the lid closed, AAC and Opus are not tried there yet. Done when an episode plays from start to end on an Old 3DS.*
- [ ] **5. Downloads and queue.** Downloads in the background with a list, playing meanwhile, the queue, deleting what was played, free space. *Written; a queue plays by itself in the Azahar emulator, also while another episode downloads. Not tried on an Old 3DS yet.*
- [ ] **6. Discover and comfort.** Starting an episode before its download is complete, search for podcasts, cover pictures, chapters, sleep timer, statistics, menus in English, French and Arabic. *Written, and tried in the Azahar emulator. Not tried on an Old 3DS yet.*
- [ ] **7. Release.** CIA for the HOME menu, icon, website, install guide. *All of it is made; nothing is published yet. The CIA is tried in the emulator only.*

## Open risks, to try early

| Risk | Phase | If it fails |
|---|---|---|
| Wi-Fi and HTTPS while decoding at the same time. Alone they are fast enough, see below | 4, 5 | Download first instead of streaming |
| Decoding AAC and changing speed at 268 MHz | 4 | MP3 only, or fixed speeds |
| Sound and Wi-Fi with the lid closed | 4 | Play downloaded files only with the lid closed |

## Measured on an Old 3DS

Three runs of `podcast-probe` over Wi-Fi, 2026-12-31. The second was a bad moment: most connections lost their first packet.

| What | 1 | 2 | 3 |
|---|---|---|---|
| Opening a connection, without the secure part | 1.00 s | 0.43 s | 0.24 s |
| New HTTPS connection, to the first byte | 3.5 s | 3.9 s | 5.3 s |
| A connection that is kept | 0.17 s | 0.47 s | 0.32 s |
| Subscribing to a feed of 299 episodes | 22 s | 32 s | 8 s |
| Downloading audio | 65 KB/s | 15 and 36 KB/s | 42 and 134 KB/s |

A 128 kbit/s MP3 plays 16 KB/s. Expired, wrong-name and self-signed certificates were refused every time. The SD card writes 3 MB/s and is not what limits a download. The app used 2 to 4 MB of memory.

- **The one-second wait** of the first run was curl's: it waits up to a second at a time, and the console's `poll()` seems not to wake up when a connection opens. `net` waits 10 ms at a time instead.
- **Lost packets** cost 3, 9 or 21 s when it is the first one of a connection. The player must survive such pauses.
- **A receive buffer of 64 KB** (`SO_RCVBUF`) got no connection, twice. Leave the system's.
- **The secure part takes 2 to 5 s**, so keep connections open.

While the app is used, the player adds a line to `/3ds/podcast/player.txt` every 30 seconds, and when it is opened, paused and closed: how much of the processor decoding took, and how often the sound ran out. A line `STANDS STILL` tells what the app was doing when the screens did not move for 5 seconds.

**First log of the player**, an MP3 of 128 kbit/s: decoding took 27 to 29 % of the processor at 1.25x, and the sound never ran out in five minutes. By that, 2x should take less than half. The last line, 5 seconds after a pause, says that the app stood still while it waited for the system (HOME menu or sleep), and nothing follows it. The listener had pressed HOME: it froze there. Since then the app gives the sound chip back when it pauses and before the HOME menu opens, and holds `gsp::Lcd` only for a moment. Confirmed on the console: it comes back every time. Getting the chip again took 5 seconds once, so the player's thread does it and the screens do not wait. The emulator has no HOME menu.

**First log of streaming**, an MP3 of 192 kbit/s, which needs 24 KB/s: the Wi-Fi gave 19 KB/s, so in seven minutes the sound waited 6 times for the network. It also ran out 4 times, and at the beginning the app stood still for 10 seconds, waiting for the SD card. The likely reason, not proven: asking for the free space makes the console count the blocks of the card, 3.9 million here. Since then the app does not ask while something plays, writes down how long it took, and keeps 5 seconds of sound ready instead of 1.6.

Not planned: synchronisation with other apps, video podcasts.
