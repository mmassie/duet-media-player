#!/usr/bin/env python3
"""Turn photos and scans into sleep-screen pictures for Duet.

    python3 tools/prepare-wallpaper.py ~/Pictures/art/*.jpg --out /Volumes/BOOKS/wallpaper

Each picture is saved as a 600 x 800 grey baseline JPEG (3 channels), the size and kind of
JPEG the Inkplate draws directly. By default the whole picture is kept and centred on
white (right for artwork); --fill crops it to fill the screen instead (right for photos).

  --drawing      for a phone photo of a drawing on paper: evens out the lighting so
                 the paper comes out white, crops to the drawing, and turns colours
                 into greys that stay apart (blue and purple don't sink to black)
  --fill         crop to fill the screen instead of fitting the whole picture
  --rotate       turn landscape pictures a quarter turn so they fill the portrait screen
  --no-contrast  keep the original contrast (by default scans are stretched a little,
                 so grey paper comes out white)

Needs Pillow (and numpy for --drawing):  pip install pillow numpy
"""
import argparse
import pathlib
import sys

from PIL import Image, ImageOps

W, H = 600, 800          # the Inkplate 6 screen, held upright


def clean_drawing(im: Image.Image) -> Image.Image:
    """A photo of a drawing on paper -> greyscale on white, cropped to the drawing."""
    import numpy as np
    from PIL import ImageFilter
    im = im.convert("RGB")
    a = np.asarray(im).astype(np.float32)
    # The paper's light, as a smooth surface: the brightest colour around each point,
    # over an area bigger than any coloured-in shape, then blurred. Dividing by it turns
    # uneven paper white without bleaching the colours.
    small = im.resize((max(1, im.width // 16), max(1, im.height // 16)))
    paper = small.filter(ImageFilter.MaxFilter(21)).filter(ImageFilter.GaussianBlur(8)).resize(im.size, Image.BILINEAR)
    flat = np.clip(a / (np.asarray(paper).astype(np.float32) + 1) * 255 * 1.06, 0, 255)
    # Grey from a mix of brightness and the strongest colour channel: a plain conversion
    # makes saturated blues and purples nearly as dark as the outlines.
    lum = flat @ np.array([0.299, 0.587, 0.114], np.float32)
    g = 0.58 * lum + 0.42 * flat.max(axis=2)
    g = np.clip((g - 25) / (0.84 * 255 - 25), 0, 1) * 255     # faint ruled lines and shadows -> white
    out = Image.fromarray(g.astype(np.uint8))
    ys, xs = np.where(np.asarray(out) < 200)                  # crop to the drawing, with a margin
    if len(xs) > 100:
        y0, y1 = np.percentile(ys, [0.2, 99.8]).astype(int)
        x0, x1 = np.percentile(xs, [0.2, 99.8]).astype(int)
        m = int(0.06 * max(x1 - x0, y1 - y0))
        out = out.crop((max(0, x0 - m), max(0, y0 - m), min(out.width, x1 + m), min(out.height, y1 + m)))
    return out


def prepare(src: pathlib.Path, out_dir: pathlib.Path, fill: bool, rotate: bool, contrast: bool, drawing: bool = False) -> pathlib.Path:
    im = ImageOps.exif_transpose(Image.open(src))         # phone photos: honour their orientation
    if im.mode in ("RGBA", "LA", "P"):
        im = im.convert("RGBA")
        bg = Image.new("RGBA", im.size, "white")
        im = Image.alpha_composite(bg, im)
    if drawing:
        im = clean_drawing(im)
        contrast = False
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
    # The Inkplate's JPEG decoder refuses progressive JPEGs and 1-channel (greyscale)
    # ones, so the grey picture is saved with three channels.
    im.convert("RGB").save(out, "JPEG", quality=92, progressive=False, optimize=True)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("images", nargs="+", type=pathlib.Path)
    ap.add_argument("--out", type=pathlib.Path, default=pathlib.Path("wallpaper"), help="output folder (default: ./wallpaper)")
    ap.add_argument("--drawing", action="store_true")
    ap.add_argument("--fill", action="store_true")
    ap.add_argument("--rotate", action="store_true")
    ap.add_argument("--no-contrast", action="store_true")
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    failed = 0
    for src in a.images:
        try:
            out = prepare(src, a.out, a.fill, a.rotate, not a.no_contrast, a.drawing)
            print(f"{src.name} -> {out}")
        except Exception as e:                            # a non-picture in the folder, say
            print(f"skipped {src.name}: {e}", file=sys.stderr)
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
