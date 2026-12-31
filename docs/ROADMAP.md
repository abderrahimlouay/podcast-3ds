# Phases

Each phase ends with something that works and is tested, and is pushed on its own.

- [x] **1. Feeds and library.** Read RSS, Atom and OPML; keep subscriptions, episodes, queue, positions and settings. *Tested on a PC.*
- [x] **2. Network.** HTTPS downloads that can stop and go on, "only if something is new" requests, refresh of all subscriptions, a command-line program for the PC. *Tested on a PC with a server that misbehaves on purpose; HTTPS also in the Azahar emulator. Not measured on a real console yet.*
- [ ] **3. Screens.** Subscriptions, episodes, show notes, adding a feed with the keyboard, Arabic text. *Done when a feed can be added, refreshed and browsed on the 3DS.*
- [ ] **4. Player.** MP3 first, then AAC (`.m4a`) and Opus; play, pause, skip, speed, going on where you stopped, playing with the lid closed. *Done when an episode plays from start to end on an Old 3DS.*
- [ ] **5. Downloads and queue.** Download list with progress, playing while it downloads, the queue, deleting what was played, free space. *Done when a queue plays by itself.*
- [ ] **6. Discover and comfort.** Search for podcasts, cover pictures, chapters, sleep timer, statistics, menus in English, French and Arabic.
- [ ] **7. Release.** CIA for the HOME menu, icon, website, install guide.

## Open risks, to try early

| Risk | Phase | If it fails |
|---|---|---|
| HTTPS speed on the Old 3DS. Certificates work; in the emulator a new connection takes 2 to 5 seconds and a kept one 0.7 | 2, 3 | Download first instead of streaming |
| Decoding AAC and changing speed at 268 MHz | 4 | MP3 only, or fixed speeds |
| Sound and Wi-Fi with the lid closed | 4 | Play downloaded files only with the lid closed |

Not planned: synchronisation with other apps, video podcasts.
