// cover.cpp — see cover.h.
#include "cover.h"
#include <stdlib.h>
#include <string.h>

bool CoverFit::begin(int srcW, int srcH, int screenW, int screenH, int fixedShrink) {
  end();
  if (srcW <= 0 || srcH <= 0 || screenW <= 0 || screenH <= 0) return false;
  // As large as fits, keeping its shape
  if ((int64_t)srcW * screenH > (int64_t)srcH * screenW) { w = screenW; h = (int)((int64_t)srcH * screenW / srcW); }
  else { h = screenH; w = (int)((int64_t)srcW * screenH / srcH); }
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  x = (screenW - w) / 2;
  y = (screenH - h) / 2;
  if (fixedShrink > 0) shrink = fixedShrink;
  else {                                             // biggest that keeps >= 1 picture pixel per screen pixel
    shrink = 1;
    while (shrink < 8 && srcW / (shrink * 2) >= w && srcH / (shrink * 2) >= h) shrink *= 2;
  }
  sw = (srcW + shrink - 1) / shrink;                 // a decoder may round either way; a missing
  sh = (srcH + shrink - 1) / shrink;                 // last row/column is filled in by finish()
  // Up to 15 x 15 picture pixels per screen pixel keeps the counts in 8 bits and the
  // sums in 16: a PNG up to ~9,000 pixels across. Nothing a book carries is bigger.
  if (sw > 15 * w || sh > 15 * h) return false;
  size_t n = (size_t)w * h;
  sum = (uint16_t*)(alloc ? alloc(n * 2) : malloc(n * 2));
  cnt = (uint8_t*)(alloc ? alloc(n) : malloc(n));
  if (!sum || !cnt) { end(); return false; }
  memset(sum, 0, n * 2);
  memset(cnt, 0, n);
  return true;
}

void CoverFit::add(int sx, int sy, uint8_t grey) {
  if (!sum || sx < 0 || sy < 0 || sx >= sw || sy >= sh) return;
  int dx0 = (int)((int64_t)sx * w / sw), dx1 = (int)((int64_t)(sx + 1) * w / sw);
  int dy0 = (int)((int64_t)sy * h / sh), dy1 = (int)((int64_t)(sy + 1) * h / sh);
  if (dx1 <= dx0) dx1 = dx0 + 1;                     // shrinking: one screen pixel
  if (dy1 <= dy0) dy1 = dy0 + 1;
  for (int dy = dy0; dy < dy1 && dy < h; dy++)       // growing a small picture: spread it
    for (int dx = dx0; dx < dx1 && dx < w; dx++) {
      size_t k = (size_t)dy * w + dx;
      sum[k] += grey;
      cnt[k]++;
    }
}

void CoverFit::finish(void (*put)(int, int, uint8_t, void*), void* ctx) {
  if (!sum) return;
  // Floyd-Steinberg to 8 levels, left to right then right to left, so the error
  // doesn't drift one way. Two rows of error, in 1/16ths of a grey step.
  int16_t* err = (int16_t*)malloc((size_t)(w + 2) * 2 * sizeof(int16_t));
  if (!err) { end(); return; }
  memset(err, 0, (size_t)(w + 2) * 2 * sizeof(int16_t));
  int16_t* cur = err + 1;                            // index -1 .. w
  int16_t* nxt = err + (w + 2) + 1;
  for (int row = 0; row < h; row++) {
    bool ltr = (row & 1) == 0;
    for (int i = 0; i < w; i++) {
      int col = ltr ? i : w - 1 - i;
      size_t k = (size_t)row * w + col;
      // A pixel nothing landed on (a decoder's last row or column came up one short)
      // takes its neighbour's grey
      if (!cnt[k]) {
        size_t n = col > 0 && cnt[k - 1] ? k - 1 : row > 0 && cnt[k - w] ? k - w : k;
        if (cnt[n]) { sum[k] = sum[n] / cnt[n]; cnt[k] = 1; }
      }
      int v = cnt[k] ? sum[k] / cnt[k] : 255;
      v += cur[col] / 16;
      if (v < 0) v = 0;
      if (v > 255) v = 255;
      int level = (v * 7 + 127) / 255;
      int e = (v - level * 255 / 7) * 16;
      int f = ltr ? 1 : -1;
      cur[col + f] += e * 7 / 16;
      nxt[col - f] += e * 3 / 16;
      nxt[col] += e * 5 / 16;
      nxt[col + f] += e * 1 / 16;
      put(x + col, y + row, (uint8_t)level, ctx);
    }
    int16_t* t = cur; cur = nxt; nxt = t;
    memset(nxt - 1, 0, (size_t)(w + 2) * sizeof(int16_t));
  }
  free(err);
  end();
}

void CoverFit::end() {
  if (sum) { if (release) release(sum); else free(sum); }
  if (cnt) { if (release) release(cnt); else free(cnt); }
  sum = nullptr;
  cnt = nullptr;
}
