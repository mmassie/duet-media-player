# Changelog

Each release is a Git tag (`v0.5`, `v0.6`, …). Add changes under *Unreleased* as you
make them; when you tag a release, rename that heading to the version and date.

## Unreleased

Will be v0.7: Today, together with everything in v0.6 below.

### Reader
- **Today: a daily paper that reads offline.** A new first card on Home. Hold R and the
  Inkplate joins your Wi-Fi, reads the RSS and Atom feeds in `/today/feeds.opml`, saves
  the new stories to the book card and turns Wi-Fi off. No server, app or computer
  needed, and the music board stays out of it. Optionally it also shows one encrypted
  page about your own day, made with `tools/publish-today.py`. See
  [docs/today.md](docs/today.md). Needs *Soldered Inkplate Boards* 2.0 or later.

## v0.6 — 2026-12-14

### Audio
- **Link diagnostics.** The Feather's red LED blinks three times at power-on, then
  flickers whenever the Inkplate talks to it (one blip every 2 s if nothing is). The
  serial monitor (115200 baud) shows a startup summary (battery voltage at BAT, I2C
  address and pins, music card, output) and a status line every 5 s, including how many
  messages came from the Inkplate.

### Reader
- **Book covers.** A book opened for the first time starts on its cover, in 8 greys;
  R goes to page 1, and L on page 1 goes back to the cover. Nothing to prepare on a
  computer. The EPUB code finds the cover the way readers do (EPUB 3 `cover-image`,
  EPUB 2 `<meta name="cover">`, the guide's cover page, an image named "cover", a
  picture-only first page) and copies it to `.cache/NAME.cover` when the book is
  prepared (books prepared earlier get theirs on their next open). `src/cover/` shrinks
  it to fit and dithers it. JPEGs of any size and kind are decoded straight from the
  card by **JPEGDEC** (new library: the Inkplate library's decoder can't shrink and
  refuses greyscale and progressive JPEGs; a progressive one is drawn from its 1/8-size
  preview); PNGs of any size by pngle (inside the Inkplate library). GIF, SVG and CMYK
  covers aren't drawn: those books open at page 1.
- **Fix: wallpapers from `prepare-wallpaper.py` were never shown.** It saved greyscale
  (1-channel) JPEGs, which the Inkplate's JPEG decoder refuses, so the sleep screen fell
  back to the logo. It now saves the grey picture with three channels.
- **Sleep screen shows your own pictures.** Put 600 x 800 JPG, PNG or BMP files in
  `/wallpaper`; each sleep shows the next one in name order. A thin strip along the
  bottom has "Press WAKE on the bottom edge" and the battery, and nothing about what
  you were reading. No pictures: the Duet logo (`duet_logo_small.h`).
  `tools/prepare-wallpaper.py` converts any picture or scan to the right size;
  `--drawing` cleans up a phone photo of a drawing (white paper, cropped, colours
  kept apart as greys).
- **Notes.** Text files in `/notes` (`.txt`, `.md`) have their own list and a Notes card
  on Home (now Books, Notes, Music, Settings). Line breaks are kept, `#` lines are bold
  headings, and a note opens at the top. The last book or note is still reopened after
  sleep; `.duet` gains a 4th line for which kind it was (older files still work).

### Case
- **Keys and switches reworked** (the v0.5 parts didn't fit):
  - Side page keys: the switch pocket used to sit in the key's path, so a key
    couldn't be put in, and its flange had no room between the wall and the switch.
    The pocket now starts beyond the key's length, there's 0.3 mm of play
    (`key_slack`), and the switch drops in with its legs either side of the back stop
    instead of having to fit through a slot.
  - Chin keys: a seat behind each of the three keys (the centre one had none; the two
    pillars only held a perfboard strip). No perfboard needed now.
  - More room for the chin keys' flanges between the bezel rails (`key_side_fit`).
  - New switch settings (`tact_*`) to match your switches, and a key fit-test part
    (`duet-key_test.stl`).
- **Feather and music microSD board swapped.** Top to bottom along the wall it's now
  Feather, DAC, microSD. Mounted face-down, the Feather's long header row (the DAC and
  microSD pins) faces both boards instead of the chin, so those wires are short. The
  USB and card slots in the side wall moved with them.
- **Inkplate mounting posts no longer snap off.** The screw-head recess in the back
  was deeper than the back wall, so each post hung on a 0.4 mm ring round it. The posts
  now flare into a 45° foot (`post_flare`), leaving 2.7 mm of plastic round the recess.
- Screen window in the bezel moved 5 mm toward the top of the case so it frames the
  display (`window_dy`). Bezel and fit-test STLs re-exported.

### Repository
- Reorganised into `firmware/`, `hardware/`, `brand/`, `docs/` and `tools/`.
- Build guide split into a build guide, a user guide and a test-status page.
- `firmware/shared/duet_link.h` is now the master copy of the protocol, with
  `tools/sync-link.sh` and a GitHub check to keep both sketches in step.
- `tools/export-case.sh` re-exports the STLs.
- Added the wiring diagram, UI screens and the introductory blog post to `docs/`.

## v0.5 — 2026-11-14

First version in this repository.

### Reader
- Library rebuilt to match the music browser: same row-based list, 10 rows per page.
- Music browser split into Albums, then tracks (one album or the whole card).
- Taps made during a screen refresh are kept and acted on next.
- Sleep screen shows the Duet logo in 8-level grey, with no frame.
- All UI text in sans-serif.

### Audio
- Albums from folders (up to 3 deep), sorted folder by folder; track numbers left
  off titles; shuffle that plays each track once.
- I2C replies prepared on receive (classic ESP32 slave quirk), with a checksum.
- Bluetooth: pairs with nearby headphones first, widens after 45 s, restarts the
  search if a connection hangs for 25 s.

### Protocol (`duet_link.h`, flash both boards)
- Added `CMD_GET_FOLDER` and `CMD_GET_STATUS`, a "music starting" flag, and a
  checksum byte on every reply.

### Case
- Tongue-and-groove joint along the top so the bezel can't peel up; the two chin
  screws lock it.
- Recessed icons on the keys, square key flanges, fit-test part.

## Before v0.5

Earlier versions (the Folio prototype and Duet v1–v3) were developed before this
repository existed and aren't included.
