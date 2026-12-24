# Firmware

Two Arduino sketches, one per board. They talk over I2C (Qwiic cable, address 0x42)
using the protocol in `duet_link.h`.

| Folder | Board | Does |
|---|---|---|
| `duet-reader/` | Soldered Inkplate 6 | Screen, books, page keys, music browser |
| `duet-audio/` | Adafruit HUZZAH32 Feather | MP3 decoding, headphone jack, Bluetooth |
| `shared/` | — | Master copy of `duet_link.h` |

## The protocol header

Arduino only compiles files inside a sketch's own folder, so each sketch keeps its own
copy of `duet_link.h`. **Edit `shared/duet_link.h` only**, then run:

```
tools/sync-link.sh
```

A GitHub check fails if the copies ever differ. Flash **both** boards whenever the
protocol changes.

## Reader (Inkplate 6): `duet-reader/`

- Board package: *Inkplate Boards* → **Soldered Inkplate6**
- Libraries: **InkplateLibrary** and **JPEGDEC** (by Larry Bank, for book covers;
  tested with 1.8.5). The Library Manager also offers JPEGDEC's example dependency
  `bb_spi_lcd`; it isn't needed.
- `ROTATION` is 1 to match the board's orientation in the Duet case (confirmed on
  hardware). Use 3 if you ever mount it the other way up.
- **Splash:** on power-on the reader shows the Duet logo in 8-level grey
  (`duet_logo.h`, one full refresh), then switches to fast black-and-white. Waking from
  sleep skips it. To change the logo, regenerate `duet_logo.h` from
  `brand/duet-logo.svg` at 180 px wide.
- **Today** (`today.ino`, `today.h`, `src/today/`) is the daily paper. It uses only what
  comes with the board package (Wi-Fi, HTTPS, mbedTLS), so there is nothing extra to
  install for it. It needs *Soldered Inkplate Boards* 2.0 or later. `src/today/` has no Arduino
  code in it and is tested by `tools/test-today.sh`.
- `src/epub/` reads EPUB files (text, title, cover picture); `src/inflate/` is the
  miniz inflate code it uses (MIT).
- `src/cover/` fits a cover picture to the screen in 8 greys. JPEGs are decoded by
  JPEGDEC, straight from the card (the Inkplate library's decoder can't shrink, and
  refuses greyscale and progressive JPEGs); PNGs by pngle, which is inside the
  Inkplate library (10.x and 11.x both work).
- `src/epub/` and `src/cover/` are plain C++ with no Arduino code, so they can be
  compiled and tested on a PC.
- `Fonts/` are GNU FreeFont headers from the Inkplate library examples, plus Fraunces
  (SIL Open Font License) for the headlines in Today.

## Audio (HUZZAH32): `duet-audio/`

- Board: **Adafruit ESP32 Feather** (Espressif esp32 core)
- Partition scheme: **Huge APP (3MB No OTA)**. Bluetooth + MP3 need the space.
- Libraries: [arduino-audio-tools](https://github.com/pschatzmann/arduino-audio-tools),
  [arduino-libhelix](https://github.com/pschatzmann/arduino-libhelix),
  [ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP)
- Flash it through the side USB slot with the audio switch **off** (so its charger and
  the Inkplate's aren't both on the battery).

## Versioning

`DUET_VERSION` in `duet-reader.ino` is the firmware version shown in Settings. Bump it
when you tag a release and add an entry to [CHANGELOG.md](../CHANGELOG.md).
