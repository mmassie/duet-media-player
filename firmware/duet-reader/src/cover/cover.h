// cover.h — fits a book's cover picture to the screen in the panel's 8 greys.
//
// Cover pictures are usually far bigger than the screen, and the Inkplate library
// only draws a picture at its own size. CoverFit sits between a decoder (JPEGDEC
// for JPEGs, pngle for PNGs) and the screen instead:
//
//   1. begin(w, h, screenW, screenH) works out where the picture goes (as large as
//      fits, centred, never cropped) and which of the JPEG decoder's built-in shrink
//      steps (1/2, 1/4, 1/8) to ask for: the biggest one that still leaves the
//      picture at least screen-sized, so nothing is lost. A decoder that can't
//      shrink (pngle), or that already has (a progressive JPEG's 1/8 preview), says
//      so with `shrink`.
//   2. The decoder hands over grey pixels; add() averages each into the screen pixel
//      it lands on (or spreads it, for a small picture).
//   3. finish() turns that into the 8 grey levels with error diffusion and calls
//      put(x, y, level) for every pixel of the picture's area (0 = black, 7 = white).
//
// Plain C++ with no Arduino code, so it is tested on a PC with the same decoders.
// Memory: 3 bytes per screen pixel of the picture's area (1.4 MB at most on the
// Inkplate 6), from `alloc` (ps_malloc on the device).
#pragma once
#include <stdint.h>
#include <stddef.h>

struct CoverFit {
  void* (*alloc)(size_t) = nullptr;   // nullptr = malloc
  void (*release)(void*) = nullptr;   // nullptr = free

  // Placement, valid after begin():
  int x = 0, y = 0, w = 0, h = 0;     // the picture's box on screen
  int shrink = 1;                     // the decoder's shrink: 1, 2, 4 or 8

  // shrink = 0: choose one (see above); else the decoder delivers 1/shrink size.
  // False if the picture is empty, absurdly large, or memory ran out.
  bool begin(int srcW, int srcH, int screenW, int screenH, int shrink = 0);
  // Decoded pixels in the decoder's (shrunk) coordinates, 0 = black .. 255 = white.
  void add(int sx, int sy, uint8_t grey);
  // Dither and hand over the result. Frees the buffers.
  void finish(void (*put)(int x, int y, uint8_t level, void* ctx), void* ctx);
  void end();                         // free without drawing (on an error)
  ~CoverFit() { end(); }

 private:
  int sw = 0, sh = 0;                 // picture size as the decoder delivers it
  uint16_t* sum = nullptr;            // per screen pixel: sum of greys landing on it
  uint8_t* cnt = nullptr;             // ...and how many
};
