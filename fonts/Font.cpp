/*
 *  Font.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Wed Jan 28 2004.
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

#include <stdio.h>

#include <string.h>
#include <cctype>

#include "nuvieDefs.h"

#include "Configuration.h"

#include "Screen.h"
#include "U6Lzw.h"
#include "U6Shape.h"

#include "Font.h"
#include "FontManager.h"
#include "LangFont.h"
#include "LangText.h"
#include "Game.h"

Font::Font()
{
 num_chars = 0;
 offset = 0;

 default_color = FONT_COLOR_U6_NORMAL;
 default_highlight_color = FONT_COLOR_U6_HIGHLIGHT;
}

Font::~Font()
{

}

uint16 Font::drawString(Screen *screen, const char *str, uint16 x, uint16 y)
{
	return drawString(screen, str, strlen(str), x, y, default_color, default_highlight_color);
}

uint16 Font::drawString(Screen *screen, const char *str, uint16 x, uint16 y, uint8 color, uint8 highlight_color)
{
 return drawString(screen, str, strlen(str), x, y, color, highlight_color);
}

uint16 Font::drawString(Screen *screen, const char *str, uint16 string_len, uint16 x, uint16 y, uint8 color, uint8 highlight_color)
{
 uint16 i;
 bool highlight = false;
 uint16 font_len = 0;

 for(i=0;i<string_len;i++)
   {
    if(str[i] == '@')
       highlight = true;
    else
      {
       if(!isalpha((unsigned char)str[i]))
          highlight = false;
       font_len += drawChar(screen, get_char_num(str[i]), x + font_len, y,
                highlight ? highlight_color : color);
      }
   }
 highlight = false;
 return font_len;
}

/* Plan 133: ASCII in this font, anything else from the language's font ('?' when it has no such glyph). */
uint16 Font::drawUtf8(Screen *screen, const std::string &str, uint16 x, uint16 y, uint8 color)
{
 const LangFont *lang_font = Game::get_game()->get_font_manager()->get_lang_font();
 uint16 len = 0;
 uint32 cp;
 uint8 edge;
 const bool edged = lang_font && get_edge(&color, &edge);

 if(edged) // (all the edges first: a letter's edge does not cover its neighbour's strokes)
    for(size_t i = 0; i < str.length();)
      {
       i += LangText::next(str, i, cp);
       if(cp >= 0x80 && lang_font->has(cp))
          lang_font->drawEdge(screen, cp, x + len, y, edge);
       len += cp >= 0x80 && lang_font->has(cp) ? 8 : getCharWidth(cp < 0x80 ? cp : '?');
      }
 len = 0;

 for(size_t i = 0; i < str.length();)
   {
    i += LangText::next(str, i, cp);
    if(cp >= 0x80 && lang_font && lang_font->drawChar(screen, cp, x + len, y, color, edged))
       len += 8;
    else
       len += drawChar(screen, get_char_num(cp < 0x80 ? cp : '?'), x + len, y, color);
   }
 return len;
}

uint16 Font::getUtf8Width(const std::string &str)
{
 const LangFont *lang_font = Game::get_game()->get_font_manager()->get_lang_font();
 uint16 w = 0;
 uint32 cp;

 for(size_t i = 0; i < str.length();)
   {
    i += LangText::next(str, i, cp);
    w += cp >= 0x80 && lang_font && lang_font->has(cp) ? 8 : getCharWidth(cp < 0x80 ? cp : '?');
   }
 return w;
}

uint8 Font::get_char_num(uint8 c)
{
 if(c >= offset && c < offset + num_chars)
    c -= offset;
 else
    c = 0;

 return c;
}

uint16 Font::getStringWidth(const char *str)
{
  return getStringWidth(str, strlen(str));
}

uint16 Font::getStringWidth(const char *str, uint16 string_len)
{
	uint16 i;
	uint16 w=0;

	for(i=0;i<string_len;i++)
	{
		w += getCharWidth(str[i]);
	}

	return w;
}

uint16 Font::drawChar(Screen *screen, uint8 char_num, uint16 x, uint16 y)
{
	return drawChar(screen, char_num, x, y, default_color);
}

