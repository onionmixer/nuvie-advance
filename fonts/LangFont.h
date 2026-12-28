#ifndef __LangFont_h__
#define __LangFont_h__

/*
 *  LangFont.h
 *  Nuvie
 *
 *  The one-cell (8 x 8) glyphs of the language chosen in the configuration, beyond the game's own font
 *  (plan 133; the file is made by tools/lang/build_font.py), and the 16 x 16 ones shown over them in a larger window (plan 138).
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
 std::vector<uint8> glyphs;       // 8 bytes each, 0x80 = left; 16 x 16: 32 bytes, two a row
 uint8 bytes;                     // a glyph's: 8 or 32

 public:

 LangFont(): bytes(8) { }
 bool load(const std::string &filename, uint8 cell = 8); // cell: 8 or 16, the size the file must have
 bool has(uint32 cp) const { return find(cp) >= 0; }
 const uint8 *glyph(uint32 cp) const { const int n = find(cp); return n < 0 ? NULL : &glyphs[n * bytes]; } // its rows, 0x80 = left (NULL: none)
 bool drawChar(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color, bool edged = false) const; // false: no such glyph; edged: after drawEdge
 void drawEdge(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color) const; // plan 136: the pixels around its strokes

 protected:

 int find(uint32 cp) const;
};

#endif /* __LangFont_h__ */
