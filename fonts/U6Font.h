#ifndef __U6Font_h__
#define __U6Font_h__

/*
 *  U6Font.h
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Jan 28 2003.
 *  Copyright (c) 2003. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 *
 */

#define FONT_COLOR_U6_NORMAL    0x48
#define FONT_COLOR_U6_HIGHLIGHT 0x0c

#include "Font.h"

class Configuration;
class Screen;

class U6Font : public Font
{
private:
  unsigned char *font_data;
  uint8 u6_base; // plan 115a: the first character's number in the original's font (0, runes 128)

 public:

   U6Font();
   ~U6Font();

   bool init(unsigned char *data, uint16 num_chars, uint16 char_offset);

   void u6_set_base(uint8 b) { u6_base = b; }
   uint16 getCharWidth(uint8 c) { return 8; }
   void u6_poke(int at, uint8 v) { if(at < num_chars * 8) font_data[at] = v; } // plan 112s: a byte of the font in the original's memory
   uint16 getCharHeight() { return 8; }
   uint16 drawChar(Screen *screen, uint8 char_num, uint16 x, uint16 y,
                 uint8 color);
  protected:

};

#endif /* __U6Font_h__ */
