#ifndef __LangLetters_h__
#define __LangLetters_h__

/*
 *  LangLetters.h
 *  Nuvie
 *
 *  Plan 138: the letters of a language are drawn as 8 x 8 cells on the game's screen, as all the rest. Where the window is at least
 *  twice as large, 16 x 16 ones are laid over them when the picture is shown. The screen itself keeps the 8 x 8 letters.
 *  A cell is remembered with the pixels before and after it was drawn: it is replaced only while the screen still holds the
 *  latter, so whatever covers a letter covers the large one too.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

class LangLetters
{
 public:

 struct Pixels { const unsigned char *data; int pitch, bytes, w, h; };       // bytes: 4 (xRGB8888) or 2 (RGB565) a pixel
 struct Pointer { int x, y, w, h; const unsigned char *shape, *under; };     // the mouse pointer: 0xff = transparent; the pixels it covers

 enum { MOST = 2048 };

 LangLetters(): clock(0), count(0) { }

 void before(const Pixels &screen, int x, int y);                            // about to draw a letter there
 void after(const Pixels &screen, uint32_t cp, const uint8_t *small, const uint8_t *large, int x, int y, bool edged = false); // drawn: its 8 and its 32 bytes; edged: its edge was drawn first, the ground of its strokes
 bool compose(const Pixels &screen, const Pointer *pointer, uint32_t *out);  // 2w x 2h ARGB, 0 = nothing there; false: no letter
 size_t size() const { return count; }

 private:

 struct Cell
 {
  uint32_t cp;
  uint8_t small[8], large[32];
  uint32_t under[64], drawn[64];
  uint32_t ink, edge;
  bool edged;
  uint32_t made, seen; // when it was drawn, when it was drawn or shown last
 };
 typedef std::map<uint32_t, std::vector<Cell> > Cells; // by place

 Cells cells;
 uint32_t clock;
 size_t count;
 uint32_t old[64]; // the pixels before()
 int old_x, old_y;

 static bool inside(const Pixels &s, int x, int y) { return x >= 0 && y >= 0 && x + 8 <= s.w && y + 8 <= s.h; }
 static uint32_t load(const unsigned char *p, int bytes);
 static uint32_t argb(uint32_t v, int bytes);
 void drop_oldest();
};

#endif /* __LangLetters_h__ */
