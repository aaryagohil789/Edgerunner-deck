# sonix-player: Edgerunner Deck v2.0

A custom **Cyberpunk / Edgerunner HUD** fork of **Sonix OS** for the **HiBy R1** (Ingenic X1600, MIPS32r2, 480×800 LVGL 9.6).

> **Upstream Credit:** Built on top of **[Tartarus6/sonix-player](https://github.com/Tartarus6/sonix-player)** (with thanks to Jepl4r/M4ttia for starting the project). For the full list of upstream features, see **[FEATURES.md](FEATURES.md)**.

---

## Screenshots

| Now Playing HUD | Home Screen (`[R1] IDLE // OUT:NONE // OK`) |
| :---: | :---: |
| ![Now Playing HUD](screenshots/screenshot-20261224-014244.png) | ![Home Screen](screenshots/screenshot-20261224-014114.png) |

| Synced Lyrics View | System Interrupt / Power Menu |
| :---: | :---: |
| ![Synced Lyrics View](screenshots/screenshot-20261224-014255.png) | ![System Interrupt / Power Menu](screenshots/screenshot-20261223-085209.png) |

| Quick Control Panel | Street Cred & Badges |
| :---: | :---: |
| ![Quick Control Panel](screenshots/screenshot-20261224-014117.png) | ![Street Cred & Badges](screenshots/screenshot-20261224-014211.png) |

| All Tracks Library View | More Menu |
| :---: | :---: |
| ![All Tracks Library View](screenshots/screenshot-20261224-014226.png) | ![More Menu](screenshots/screenshot-20261224-014130.png) |

| Streaming Menu | Wireless Menu |
| :---: | :---: |
| ![Streaming Menu](screenshots/screenshot-20261224-014137.png) | ![Wireless Menu](screenshots/screenshot-20261224-014203.png) |

| Settings Menu |
| :---: |
| ![Settings Menu](screenshots/screenshot-20261224-014206.png) |

---

## Visual Overhaul (`edgerunner-hud`)

- **Palette:** AMOLED dark (`#0A0E14` / black) with **Neon Cyan** (`#00F0FF`), **Acid Yellow** (`#FCEE0A`), and **Edgerunner Red** (`#FF003C`) accents — Adwaita/default blue replaced globally.
- **Typography:** `JetBrains Mono` / `Share Tech Mono` UI typography while retaining CJK/RTL fallback and Bookerly support for reading.
- **HUD Polish:** Horizontal marquee auto-scrolling for long headers and track titles, custom framed icons, full-screen dark Remap Buttons schematic (on-demand load/free, 0 B persistent heap), and redesigned Edgerunner Power Menu.
- **Performance:** Removed live software backdrop blur from Quick Control Panel, flattened card alpha blending, tightened slide animations (`145 ms`), and deferred polling until animations finish.

---

## Added Features & QoL Tweaks

- **Street Cred & Badges:** 25 unlockable achievements across listening time ranks (`Gonk` → `Night City Legend`), audio habits, hardware modes, and Easter eggs — persisted in `/mnt/sd_0/stats/profile.bin` with automatic `v1 → v2` migration, a dedicated read-only **Street Cred** page in Settings, and screen-on-gated, swipe-to-dismiss unlock toasts.
- **E-AC-3 & Fragmented MP4 Support:** Dolby Digital Plus (E-AC-3) playback inside `.m4a` containers with gain normalization (`3×` with `int16_t` saturation clamping), fragmented M4A (`moof`/`traf`/`tfhd`/`trun`) seeking, and embedded `covr` artwork extraction (`THUMB_NONE_EPOCH` bumped to re-read cached misses).
- **High-Volume Warning & Max-Volume Beep:** Rising-edge `>85%` volume alert (`CYBERPSYCHOSIS WARNING`, independent of the 30-min Tinnitus badge) and synthesized `1100 Hz` max-volume beep.
- **Safe-Mode Volume Cap (35%):** Automatically caps volume on 3.5 mm wired plug-in, USB-C IEM/DAC plug-in, and Bluetooth disconnect/toggle-off to protect hearing.
- **Cyberware Loadouts (Now Playing Row 2):** 4 one-tap presets (`FLAT`, `BASS`, `AIR`, `HIGH`) bundling 10-band PEQ, Low/High Gain, and per-loadout safe volume cap.
- **Smart Hold-Switch Lock Profiles (`OFF` / `STEALTH` / `NETRUNNER`):**
  - `STEALTH`: volume stays active screen-off; case Play/Pause requires double-press (`350 ms`).
  - `NETRUNNER`: holding case Vol+/Vol- (`1000 ms`) skips Next/Prev without adjusting volume; short tap changes volume normally.
- **Accelerated Scrubbing (`1× → 5× → 15×`):** Holding Next/Prev ramps scrub speed at `2 s` and `5 s`, committing a single clean seek on release.
- **Triple-Press Panic Shuffle:** Triple-pressing the **case** Play/Pause button (`≤ 650 ms`) loads the configured panic folder, enables Shuffle, and starts playback immediately.
- **Blind-Nav Beeps:** Lockless, zero-heap synthesized triangle-wave beeps (`16-bit` and `32-bit` PCM) with `2 ms` fade envelope and track ducking (`~40%`) for screen-off navigation.
- **Inline Headset Controls:** Double-clicking inline headset `+` / `-` (`380 ms`) skips Next / Prev track without interfering with hold-to-repeat volume.
- **Smart Resume (`.pos` sidecar):** Automatically saves/restores playback position for tracks longer than 15 minutes (`<sd_root>/stats/pos/`).
- **Stop & Unload:** 3-second hold on the Now Playing Play/Pause button (or 5-minute continuous pause auto-unload) stops playback and frees decoder buffers, file handles, and cover art bitmaps.
- **Config-Driven Menus & Track Management:** Custom menu tile ordering/visibility, Playlist Search (matches playlist names directly), combined Repeat/Shuffle button + Acid Yellow Favorites star, and **Delete track** with confirmation dialog across menus.

---

## Fixes & Removals

- **Unofficial Apple Music port:** Excluded from public repo packaging via `.gitignore` *(note: upstream files currently referenced by `audio.c`, `decode.c`, and `device_state.c` remain untouched in source — see repo hygiene notes before publishing)*.
- **Bluetooth ON/OFF wired audio cutoff:** Restores wired headphone route/volume and reopens `pcm_handle` immediately when disabling Bluetooth during playback.
- **Safe-Mode / boot volume handling:** Clamps restored wired volume on BT teardown so it cannot overwrite the Safe-Mode cap.
- **Hardware button hold guards:** Filters kernel autorepeat (`EV_KEY` value `2`) and keeps `NETRUNNER` hold state latched until release so holds never double-fire volume steps.
- **UI & contrast cleanup:** Fixed Bluetooth `Paired devices` / `Other devices` Acid Yellow headings, AirPlay status text Edgerunner Red color, Firmware Update / 3-dots popover opacity and safe-frame bounds, and stacked Settings **Lock Profile** layout so `NETRUNNER` never clips or shrinks.

---

## Build & Pack Instructions

Verified targets in `sonix-player/Makefile` (run inside WSL / Linux with the MIPS32r2 toolchain configured):

### 1. Host Simulator Build
```bash
cd sonix-player
make -j$(nproc) host
./sonix_player_host
```

### 2. HiBy R1 Target Build (MIPS32r2)
```bash
cd sonix-player
make -j$(nproc) target
file sonix_player
# Expected: ELF 32-bit LSB executable, MIPS, MIPS32 rel2 ... stripped
```
The target build automatically runs `check-abi` (confirming no symbol beyond `glibc 2.22`) and strips symbols to `sonix_player`.

### 3. Pack Firmware (`r1.upt`)
```bash
cd ../sonix-packer
cp ../sonix-player/sonix_player ./sonix_player
./sonix_firmware_packer.sh
```
Copy the generated `r1.upt` to the root of a microSD card and flash via **Settings → System → Update firmware → From SD card** (keep battery above 30%).

---

## Disclaimer

Flashing custom firmware carries inherent risk. Always keep your battery charged above 30% and keep a copy of the official HiBy R1 stock firmware handy in case you want to revert. This project is provided **as-is**, without warranty of any kind.

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPLv3)** — see [LICENSE](LICENSE) for the full text.
All upstream work and copyright belong to their respective authors at [Tartarus6/sonix-player](https://github.com/Tartarus6/sonix-player).
