#!/usr/bin/env python3
"""Turn photos and scans into sleep-screen pictures for Duet.

    python3 tools/prepare-wallpaper.py ~/Pictures/art/*.jpg --out /Volumes/BOOKS/wallpaper

Each picture is saved as a 600 x 800 greyscale baseline JPEG, the size and kind of
JPEG the Inkplate draws directly. By default the whole picture is kept and centred on
white (right for artwork); --fill crops it to fill the screen instead (right for photos).

  --fill         crop to fill the screen instead of fitting the whole picture
  --rotate       turn landscape pictures a quarter turn so they fill the portrait screen
  --no-contrast  keep the original contrast (by default scans are stretched a little,
                 so grey paper comes out white)

Needs Pillow:  pip install pillow
"""
import argparse
import pathlib
import sys

from PIL import Image, ImageOps

W, H = 600, 800          # the Inkplate 6 screen, held upright


def prepare(src: pathlib.Path, out_dir: pathlib.Path, fill: bool, rotate: bool, contrast: bool) -> pathlib.Path:
    im = ImageOps.exif_transpose(Image.open(src))         # phone photos: honour their orientation
    if im.mode in ("RGBA", "LA", "P"):
        im = im.convert("RGBA")
        bg = Image.new("RGBA", im.size, "white")
        im = Image.alpha_composite(bg, im)
    im = im.convert("L")
    if rotate and im.width > im.height:
        im = im.rotate(90, expand=True)
    if contrast:
        im = ImageOps.autocontrast(im, cutoff=1)
    if fill:
        im = ImageOps.fit(im, (W, H), Image.LANCZOS)
    else:
        im = ImageOps.contain(im, (W, H), Image.LANCZOS)
        page = Image.new("L", (W, H), 255)
        page.paste(im, ((W - im.width) // 2, (H - im.height) // 2))
        im = page
    out = out_dir / (src.stem + ".jpg")
    im.save(out, "JPEG", quality=92, progressive=False, optimize=True)   # the Inkplate can't draw progressive JPEGs
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("images", nargs="+", type=pathlib.Path)
    ap.add_argument("--out", type=pathlib.Path, default=pathlib.Path("wallpaper"), help="output folder (default: ./wallpaper)")
    ap.add_argument("--fill", action="store_true")
    ap.add_argument("--rotate", action="store_true")
    ap.add_argument("--no-contrast", action="store_true")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    failed = 0
    for src in a.images:
        try:
            out = prepare(src, a.out, a.fill, a.rotate, not a.no_contrast)
            print(f"{src.name} -> {out}")
        except Exception as e:                            # a non-picture in the folder, say
            print(f"skipped {src.name}: {e}", file=sys.stderr)
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
