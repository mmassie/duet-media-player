# Brand

| File | What |
|---|---|
| `duet-logo.svg` | Full logo (mark + wordmark), clean vector, three greys |
| `duet-mark.svg` | The book-and-rays mark on its own |
| `duet-logo.png` | 1440 px preview |
| `source/duet-logo.sketch` | Sketch source file |

The reader uses two bitmaps generated from `duet-logo.svg`: `duet_logo.h` (180 px wide,
splash screen) and `duet_logo_small.h` (90 px, sleep screen). Regenerate both if the
logo changes: 8 grey levels, stored as even values 0 (black) to 14 (white).
