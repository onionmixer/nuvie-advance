/*
 *  GUI_text.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Thr Aug 14 2003.
 *  Copyright (c) Nuvie Team 2003. All rights reserved.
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

#include "nuvieDefs.h"

#include "Game.h"
#include "GUI_text.h"
#include "GUI_font.h"
#include <stdlib.h>

GUI_Text:: GUI_Text(int x, int y, Uint8 r, Uint8 g, Uint8 b, GUI_Font *gui_font, uint16 line_length)
 : GUI_Widget(NULL, x, y, 0, 0)
{
 R = r;
 G = g;
 B = b;
 text = NULL;
 max_width = line_length;
 utf8 = false;

 font = gui_font;
}


GUI_Text:: GUI_Text(int x, int y, Uint8 r, Uint8 g, Uint8 b, const char *str, GUI_Font *gui_font, uint16 line_length, bool is_utf8)
 : GUI_Widget(NULL, x, y, 0, 0)
{
 int w,h;

 R = r;
 G = g;
 B = b;
 text = NULL;
 max_width = line_length;

 font = gui_font;

 utf8 = is_utf8;
 const std::string shown = utf8 || max_width ? std::string(str) : Game::get_game()->lang_menu(str);
 if(shown != str)
   utf8 = true;

 text = (char *)strdup(shown.c_str());

 if(text == NULL)
  {
   DEBUG(0,LEVEL_ERROR,"GUI_Text: failed to allocate memory for text\n");
   return;
  }

 font->TextExtent(text, &w, &h, max_width);
 if(utf8)
   w = font->Utf8Width(text);

 area.w = w;
 area.h = h;
}

GUI_Text::~GUI_Text()
{
 if(text)
  free(text);

 return;
}


/* Show the widget  */
void
GUI_Text:: Display(bool full_redraw)
{
 font->SetTransparency(1);
 font->SetColoring(R,G,B);
 if(utf8)
   font->Utf8Out(surface,area.x,area.y,text);
 else
   font->TextOut(surface,area.x,area.y,text,max_width);

 DisplayChildren();
}
