# Using Duet

## Cards

Format both cards FAT32.

```
Book card (Inkplate, top edge)     Music card (#4682, right side)
/books/                            /music/Album name/01 Song.mp3   ← each folder is an album
  Moby-Dick.epub                   /music/Artist/Album/01 Song.mp3 ← up to 3 folders deep
  Pride and Prejudice.txt          /music/Loose song.mp3
  .duet    (auto: bookmark)        /bt.txt   ← optional, one line: the start of your headphones'
  .wall    (auto: last picture)              Bluetooth name. Only if Duet pairs with the wrong device.
  .cache/  (auto: converted EPUBs, covers
            + page indexes — safe to delete)
/today/
  setup.txt                        ← Wi-Fi for the daily paper (Duet makes this file)
  feeds.opml                       ← your feed list
/notes/
  gym-routine.txt
  groceries.md
/wallpaper/
  drawing-01.jpg                   ← 600 x 800 pictures for the sleep screen
  drawing-02.jpg
```

## Today

The first card on Home is a daily paper made from your own RSS feeds. It downloads once
over Wi-Fi and then reads offline. Setting it up takes five minutes:
[today.md](today.md).

## Books

The reader opens **EPUB** (DRM-free: Standard Ebooks, Project Gutenberg, most indie
stores) and plain-text `.txt`. The first time you open a book it is prepared once: an
EPUB is unpacked into reading text, then every book gets a page index. Expect a few
seconds to about half a minute for a long novel, with a progress screen; after that it
opens instantly and paging back is as fast as paging forward. Chapters start on a new
page and headings are bold and centred.

The built-in fonts are plain ASCII, so accented letters show without their accents
(é → e) and images are skipped. Books bought from Kindle, Apple or Kobo are
DRM-protected and will show "This book is DRM-protected".

![Library screen](images/ui-library.png)

### Covers

A book you open for the first time starts on its **cover**, in 8 greys, shrunk to fit
the screen. Press R for page 1; on page 1, L goes back to the cover. Books you have
already started open where you left off, as before.

Nothing to prepare: the reader finds the cover the way other e-readers do (the book's
own cover setting, else its cover page, else a picture called "cover", else a first
page that is just a picture) and copies it out of the EPUB the first time it prepares
the book. JPEG and PNG covers of any size are drawn. A progressive JPEG is drawn from
the small preview stored inside it, so it looks softer than the rest. A book whose
cover is a GIF, an SVG or a print-style (CMYK) JPEG opens at page 1.

## Notes

Text files in `/notes` (`.txt` or `.md`) get their own list on Home, in name order.
Unlike books, every line break is kept, so lists and routines look the way you typed
them, and a line starting with `#` is a bold heading. A note opens at the top each time
you pick it from the list; if the reader goes to sleep while a note is open, it wakes
on the same page. Dashes and underscores in file names show as spaces
(`gym-routine.txt` → "gym routine").

## Sleep screen

When it goes to sleep, Duet shows a picture from `/wallpaper`, a different one each
time, in name order. A thin strip along the bottom says how to wake it and shows the
battery; nothing about what you were reading. With no pictures on the card it shows
the Duet logo.

Pictures should be **600 × 800** (portrait) JPG, PNG or BMP. Smaller ones are centred
on white; bigger ones are cut off at the right and bottom; progressive and greyscale
(1-channel) JPEGs are skipped. The easiest way to get them right is the helper script, which needs Pillow
(`pip install pillow`):

```
python3 tools/prepare-wallpaper.py ~/Scans/*.jpg --out /Volumes/BOOKS/wallpaper
```

It turns each picture greyscale, fits the whole thing on a 600 × 800 white page (or
`--fill` to crop it to fill the screen, `--rotate` to turn landscape pictures a quarter
turn), brightens grey scanner paper to white, and saves a JPEG the Inkplate can draw.

For a **phone photo of a drawing** add `--drawing` (it also needs numpy). It evens out
the lighting so the paper comes out white, crops to the drawing so it fills the screen,
and turns colours into greys that stay apart, so a blue shirt doesn't go as black as
the outlines:

```
python3 tools/prepare-wallpaper.py --drawing ~/Photos/art/*.jpeg --out /Volumes/BOOKS/wallpaper
```

## Music

Up to 600 MP3s in up to 200 folders. Tracks play in name order, album after album; a
track number at the front of a file name (`07 - Song.mp3`) sets the order and is left
off the title on screen. Shuffle plays every track once in a random order, so ◀◀
really goes back. Bluetooth needs **44.1 kHz stereo** MP3s; mono or 48 kHz files play
at the wrong speed there (they are fine on the headphone jack).

## Bluetooth

Switch the output to Bluetooth in Settings (or hold ▶‖ for 2 s). The first time, put
your headphones in pairing mode and hold them next to Duet: it pairs with the first
pair within about arm's length, and only after 45 s with anything further away, so it
doesn't grab a TV or speaker across the room. From then on it reconnects by itself
whenever the headphones are on. Connecting takes 15–25 s (most of it is a fixed wait
inside the Bluetooth library), and the music starts by itself. The play, pause and
skip buttons on the headphones work.

## Controls

| Where | Tap L / R | Hold L | Hold R |
|---|---|---|---|
| Reading | Page back / forward | Library | Now playing |
| Home, Library, Albums, Tracks, Settings | Move up / down | Back one level | Open / play / change |
| Today | Turn the page / move | Back one level | Open (front page: download again) |
| Now playing | Previous / next track | Albums and tracks | — |
| Bluetooth connecting screen | — | Use the headphone jack | Pair new headphones |

Hold **both** side keys anywhere for Home. A tap made while the page is still
redrawing is kept and acted on next (set `CATCH_TAPS_DURING_REFRESH` to `false` in the
reader sketch if pages ever turn by themselves).

| Key | Short press | Hold |
|---|---|---|
| ◀◀ ▶‖ ▶▶ (chin) | Previous (restarts the track if more than 3 s in) / play-pause / next | ◀◀ ▶▶ = volume, ▶‖ 2 s = jack ↔ Bluetooth |
| WAKE (bottom edge) | Wake from sleep | — |
| Pin hole (top edge) | Inkplate power button | — |

![Sleep screen](images/ui-sleep.png)
