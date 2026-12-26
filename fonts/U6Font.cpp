/*
 *  U6Font.cpp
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

#include "U6Font.h"
#include "Game.h"
#include "U6ObjListBridge.h"
#include "U6DrvBlock.h"

U6Font::U6Font()
{
 font_data = NULL;
 num_chars = 0;
 offset = 0;
 u6_base = 0;
}

U6Font::~U6Font()
{
 if(font_data != NULL)
   free(font_data);
}

bool U6Font::init(unsigned char *data, uint16 num_c, uint16 char_offset)
{
 offset = char_offset;
 num_chars = num_c;

 font_data = (unsigned char *)malloc(num_chars * 8);
 memcpy(font_data, data, num_chars * 8);

 return true;
}

uint16 U6Font::drawChar(Screen *screen, uint8 char_num, uint16 x, uint16 y,
                    uint8 color)
{
 unsigned char buf[64];
 unsigned char *pixels;
 uint16 i,j;
 unsigned char *font;
 uint16 pitch;

 // [U6 orig] plan 115a: the colours' pointer is moved - the driver draws the whole cell with what its own block holds
 if(U6DrvBlock::shown())
   {
    if(!U6DrvBlock::replay) U6DrvBlock::text(color);
    const U6DrvBlock::Glyph g = U6DrvBlock::glyph(U6DrvBlock::replay ? *U6DrvBlock::replay : U6DrvBlock::now(), color);
    for(i=0;i<8;i++)
      {
       const int row = g.fg == g.bg ? 0 : U6ObjListBridge::get()->ref_peek(g.font + 8 * (uint8)(u6_base + char_num) + i);
       if(row < 0) { U6ObjListBridge::get()->drv_stop("the moved font pointer leads to memory nuvie does not know"); break; }
       for(j=0;j<8;j++) buf[8*i+j] = (row & (0x80 >> j)) ? g.fg : g.bg;
      }
    if(i == 8)
      {
       screen->blit(x,y,buf,8,8,8,8,false,NULL);
       return 8;
      }
   }

 memset(buf,0xff,64);

 //pixels = (unsigned char *)screen->get_pixels();
 pixels = buf;
 pitch = 8;//screen->get_pitch();

 font = &font_data[char_num * 8];

 //pixels += y * pitch + x;

 for(i=0;i<8;i++)
   {
    for(j=8;j>0;j--)
      {
       if(font[i] & (1<<(j-1)))
         pixels[8-j] = color; // 0th palette entry should be black
      }

    pixels += pitch;
   }

 screen->blit(x,y,buf,8,8,8,8,true,NULL);
 return 8;
}
