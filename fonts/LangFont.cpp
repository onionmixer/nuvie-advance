/*
 *  LangFont.cpp
 *  Nuvie
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "nuvieDefs.h"

#include "Configuration.h"
#include "U6misc.h"
#include "NuvieIOFile.h"
#include "Screen.h"

#include "LangCatalog.h"
#include "LangFont.h"

static uint32 le32(const unsigned char *p)
{
 return p[0] | p[1] << 8 | p[2] << 16 | (uint32)p[3] << 24;
}

static bool file_name(const std::string &s)
{
 return s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") == std::string::npos
        && s.find_first_not_of('.') != std::string::npos;
}

LangFont *LangFont::create(Configuration *config, Screen *screen)
{
 std::string dir, name, path;

 if(!LangCatalog::directory(config, dir))
   return NULL;
 config->value(config_get_game_key(config) + "/language_font", name, "font16.dat");

 LangFont *font = new LangFont();
 if(!file_name(name))
   DEBUG(0,LEVEL_ERROR,"language_font \"%s\" is not the name of a file\n", name.c_str());
 else
   {
    build_path(dir, name, path);
    if(!file_exists(path.c_str()))
      DEBUG(0,LEVEL_ERROR,"no language_font %s\n", path.c_str());
    else if(font->load(path) && font->size() == 8)
      return font;
   }

 build_path(dir, "font8.dat", path);
 LangFont *small = new LangFont();
 if(!small->load(path) || small->size() != 8)
   {
    DEBUG(0,LEVEL_ERROR,"no font for the language: %s\n", path.c_str());
    delete font;
    delete small;
    return NULL;
   }

 if(font->size() == 16)
   {
    if(!font->covers(*small))
      DEBUG(0,LEVEL_ERROR,"language_font %s lacks characters of font8.dat, which is used\n", name.c_str());
    else if(screen->use_large_letters(font))
      return small; // (the screen has the other)
    else
      DEBUG(0,LEVEL_ERROR,"language_font %s needs a window twice the game's size and the Point scaler; font8.dat is used\n", name.c_str());
   }
 delete font;
 return small;
}

bool LangFont::covers(const LangFont &other) const
{
 return std::includes(code_points.begin(), code_points.end(), other.code_points.begin(), other.code_points.end());
}

bool LangFont::load(const std::string &filename)
{
 NuvieIOFileRead file;

 if(file.open(filename) == false)
   return false;

 const uint32 size = file.get_size();
 unsigned char *data = file.readAll();
 if(data == NULL)
   return false;

 // "NVLF", version 1 (8 x 8) or 2 (16 x 16), the count, the code points in order, the glyphs
 bool ok = size >= 12 && memcmp(data, "NVLF", 4) == 0 && (le32(data + 4) == 1 || le32(data + 4) == 2);
 bytes = ok && le32(data + 4) == 2 ? 32 : 8;
 const uint32 count = ok ? le32(data + 8) : 0;
 ok = ok && count <= 0x110000 && size == 12 + count * (4 + bytes);
 if(ok)
   {
    code_points.resize(count);
    for(uint32 i = 0; i < count && ok; i++)
      {
       code_points[i] = le32(data + 12 + i * 4);
       ok = i == 0 || code_points[i] > code_points[i - 1];
      }
    glyphs.assign(data + 12 + count * 4, data + size);
   }
 free(data);

 if(!ok)
   {
    code_points.clear();
    glyphs.clear();
    bytes = 8;
    DEBUG(0,LEVEL_ERROR,"not a language font: %s\n", filename.c_str());
   }
 return ok;
}

int LangFont::find(uint32 cp) const
{
 std::vector<uint32>::const_iterator i = std::lower_bound(code_points.begin(), code_points.end(), cp);
 return i != code_points.end() && *i == cp ? (int)(i - code_points.begin()) : -1;
}

void LangFont::drawEdge(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color) const
{
 const uint8 *g = glyph(cp);
 if(g == NULL)
   return;

 unsigned char buf[110]; // (a row more than the 10 x 10 used: Screen::blit steps past the last one)
 memset(buf, 0xff, sizeof(buf));
 for(int i = 0; i < 64; i++)
   if(g[i / 8] & (0x80 >> (i % 8)))
     for(int d = 0; d < 9; d++)
       buf[(i / 8 + d / 3) * 10 + i % 8 + d % 3] = color;

 const int cx = x == 0, cy = y == 0; // (nothing left of or above the screen)
 screen->blit(x - 1 + cx, y - 1 + cy, buf + cy * 10 + cx, 8, 10 - cx, 10 - cy, 10, true, NULL);
}

bool LangFont::drawChar(Screen *screen, uint32 cp, uint16 x, uint16 y, uint8 color, bool edged) const
{
 const int n = find(cp);
 if(n < 0)
   return false;

 unsigned char buf[64];
 for(int i = 0; i < 64; i++)
   buf[i] = glyphs[n * 8 + i / 8] & (0x80 >> (i % 8)) ? color : 0xff; // (0xff: transparent, as U6Font)

 screen->lang_letter_before(x, y);
 screen->blit(x, y, buf, 8, 8, 8, 8, true, NULL);
 screen->lang_letter_after(cp, &glyphs[n * 8], x, y, edged);
 return true;
}
