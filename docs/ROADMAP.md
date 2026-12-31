# Phases

Each phase ends with something that works and is tested, and is pushed on its own.

- [x] **1. Feeds and library.** Read RSS, Atom and OPML; keep subscriptions, episodes, queue, positions and settings. *Tested on a PC.*
- [x] **2. Network.** HTTPS downloads that can stop and go on, "only if something is new" requests, refresh of all subscriptions, a command-line program for the PC. *Tested on a PC with a server that misbehaves on purpose; and measured on an Old 3DS, see below.*
- [ ] **3. Screens.** Subscriptions, episodes, show notes, adding a feed with the keyboard, Arabic text. *Written, and tried in the Azahar emulator. Done when a feed can be added, refreshed and browsed on a real 3DS.*
- [ ] **4. Player.** MP3 first, then AAC (`.m4a`) and Opus; play, pause, skip, speed, going on where you stopped, playing with the lid closed. *Done when an episode plays from start to end on an Old 3DS.*
- [ ] **5. Downloads and queue.** Download list with progress, playing while it downloads, the queue, deleting what was played, free space. *Done when a queue plays by itself.*
- [ ] **6. Discover and comfort.** Search for podcasts, cover pictures, chapters, sleep timer, statistics, menus in English, French and Arabic.
- [ ] **7. Release.** CIA for the HOME menu, icon, website, install guide.

## Open risks, to try early

| Risk | Phase | If it fails |
|---|---|---|
| Wi-Fi and HTTPS while decoding at the same time. Alone they are fast enough, see below | 4, 5 | Download first instead of streaming |
| Decoding AAC and changing speed at 268 MHz | 4 | MP3 only, or fixed speeds |
| Sound and Wi-Fi with the lid closed | 4 | Play downloaded files only with the lid closed |

## Measured on an Old 3DS

One run of `podcast-probe` over Wi-Fi, 2026-12-31.

| What | Result |
|---|---|
| New HTTPS connection, to the first byte | 3.5 s; a kept one 0.17 s |
| Expired, wrong-name and self-signed certificates | all refused |
| Subscribing to a feed of 155 to 364 episodes | 19 to 36 s, of which 3 to 10 s for the library |
| Downloading an episode | 65 KB/s; a 128 kbit/s MP3 plays 16 KB/s |
| Memory in use after three feeds | 3.5 MB |

Connecting took 1.00 s after the name was found, and once 10.01 s: curl waits up to a second at a time, and the console's `poll()` seems not to wake up when a connection opens. `net` now waits 10 ms at a time instead; to be measured again.

Not planned: synchronisation with other apps, video podcasts.
