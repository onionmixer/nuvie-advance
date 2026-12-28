#ifndef __LangFont_h__
#define __LangFont_h__

/*
 *  LangFont.h
 *  Nuvie
 *
 *  The one-cell (8 x 8) glyphs of the language chosen in the configuration, beyond the game's own font
 *  (plan 133; the file is made by tools/lang/build_font.py).
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <string>
#include <vector>

class Screen;

class LangFont
{
 std::vector<uint32> code_points; // ascending
 std::vector<uint8> glyphs;       // 8 bytes each, 0x80 = left

 public:

 bool load(const std::string &filename);
 bool has(uint32 cp) const { return find(cp) >= 0; }
 const uint8 *glyph(uint32 cp) const { const int n = find(cp); return n < 0 ? NULL : &glyphs[n * 8]; } // its 8 rows, 0x80 = left (NULL: none)
 bool drawChar(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color) const; // false: no such glyph
 void drawEdge(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color) const; // plan 136: the pixels around its strokes

 protected:

 int find(uint32 cp) const;
};

#endif /* __LangFont_h__ */
