/*
 *  LangLetters.cpp
 *  Nuvie
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <algorithm>
#include <cstring>

#include "LangLetters.h"

uint32_t LangLetters::load(const unsigned char *p, int bytes)
{
 if(bytes == 1)
   return *p;
 if(bytes == 2)
   {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
   }
 uint32_t v;
 memcpy(&v, p, 4);
 return v;
}

uint32_t LangLetters::argb(uint32_t v, int bytes)
{
 if(bytes != 2)
   return v | 0xff000000;
 const uint32_t r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31;
 return 0xff000000 | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
}

bool LangLetters::read(const Pixels &screen, int x, int y, uint32_t *out)
{
 if(!inside(screen, x, y))
   return false;
 for(int i = 0; i < 64; i++)
   out[i] = load(screen.data + (y + i / 8) * screen.pitch + (x + i % 8) * screen.bytes, screen.bytes);
 return true;
}

void LangLetters::before(const Pixels &screen, int x, int y, const uint32_t *known)
{
 old_x = old_y = -1;
 if(!read(screen, x, y, old))
   return;
 old_x = x;
 old_y = y;
 if(known)
   memcpy(old, known, sizeof(old));
}

void LangLetters::after(const Pixels &screen, uint32_t cp, const uint8_t *small, const uint8_t *large, int x, int y, bool edged, bool strict)
{
 if(!inside(screen, x, y) || x != old_x || y != old_y)
   return;

 Cell cell;
 int stroke = -1;
 cell.cp = cp;
 memcpy(cell.small, small, 8);
 memcpy(cell.large, large, 32);
 memcpy(cell.under, old, sizeof(old));
 read(screen, x, y, cell.drawn);
 cell.even = true;
 for(int i = 0; i < 64; i++)
   if(small[i / 8] & (0x80 >> (i % 8)))
     {
      if(strict && cell.drawn[i] == old[i])
        return; // covered by something
      if(stroke >= 0 && cell.drawn[i] != cell.drawn[stroke])
        cell.even = false;
      stroke = i;
     }
 if(stroke < 0)
   return; // nothing to be seen of it
 cell.ink = cell.drawn[stroke];
 cell.edge = cell.under[stroke];
 cell.edged = edged;

 const uint32_t place = (uint32_t)y << 16 | (uint32_t)x;
 Cells::iterator here = cells.find(place);
 bool again = false;
 if(here != cells.end() && !strict) // (strict: the ground is given)
   for(size_t i = 0; i < here->second.size() && !again; i++)
     if(memcmp(here->second[i].small, small, 8) == 0 && memcmp(here->second[i].drawn, old, sizeof(old)) == 0)
       { // the same letter (or one with the same 8 x 8 picture) over itself, perhaps in another colour: the ground is the one it had
        memcpy(cell.under, here->second[i].under, sizeof(cell.under));
        again = true;
       }
 if(!again && memcmp(old, cell.drawn, sizeof(old)) == 0)
   return; // in the colour of the ground

 cell.made = cell.seen = ++clock;
 std::vector<Cell> &at = cells[place];
 for(size_t i = 0; i < at.size(); i++)
   if(at[i].cp == cp && memcmp(at[i].drawn, cell.drawn, sizeof(cell.drawn)) == 0)
     {
      at[i] = cell;
      return;
     }
 at.push_back(cell);
 if(++count > MOST)
   drop_oldest();
}

const LangLetters::Cell *LangLetters::match(const std::vector<Cell> &at, const uint32_t *now) const
{
 const Cell *cell = NULL; // (letters may have the same 8 x 8 picture: the one drawn last)
 for(size_t i = 0; i < at.size(); i++)
   if((cell == NULL || at[i].made > cell->made) && memcmp(at[i].drawn, now, sizeof(at[i].drawn)) == 0)
     cell = &at[i];
 return cell;
}

/* the 8 x 8 stroke nearest to a pixel: the colour there, where a letter is half transparent over something of many colours */
int LangLetters::nearest(const Cell &cell, int low)
{
 int best = low, distance = 1000;
 for(int i = 0; i < 64; i++)
   if(cell.small[i / 8] & (0x80 >> (i % 8)))
     {
      const int dx = i % 8 - low % 8, dy = i / 8 - low / 8, d = dx * dx + dy * dy;
      if(d < distance)
        {
         distance = d;
         best = i;
        }
     }
 return best;
}

void LangLetters::find(const Pixels &screen, std::vector<Found> &out)
{
 clock++;
 for(Cells::iterator c = cells.begin(); c != cells.end(); ++c)
   {
    const int x = c->first & 0xffff, y = c->first >> 16;
    uint32_t now[64];
    if(!read(screen, x, y, now))
      continue;
    Cell *cell = const_cast<Cell *>(match(c->second, now));
    if(cell == NULL)
      continue;
    cell->seen = clock;
    const Found f = { x, y, cell->cp, cell->small, cell->under };
    out.push_back(f);
   }
}

void LangLetters::drop_oldest()
{
 std::vector<uint64_t> seen; // (made: no two are the same)
 for(Cells::const_iterator c = cells.begin(); c != cells.end(); ++c)
   for(size_t i = 0; i < c->second.size(); i++)
     seen.push_back((uint64_t)c->second[i].seen << 32 | c->second[i].made);
 std::nth_element(seen.begin(), seen.begin() + seen.size() / 2, seen.end());
 const uint64_t limit = seen[seen.size() / 2];

 count = 0;
 for(Cells::iterator c = cells.begin(); c != cells.end();)
   {
    std::vector<Cell> &at = c->second;
    for(size_t i = at.size(); i-- > 0;)
      if(((uint64_t)at[i].seen << 32 | at[i].made) < limit)
        at.erase(at.begin() + i);
    count += at.size();
    if(at.empty())
      cells.erase(c++);
    else
      ++c;
   }
}

bool LangLetters::compose(const Pixels &screen, const Pointer *pointer, uint32_t *out)
{
 if(cells.empty())
   return false;

 const int w2 = screen.w * 2;
 bool any = false;
 clock++;
 for(Cells::iterator c = cells.begin(); c != cells.end(); ++c)
   {
    const int x = c->first & 0xffff, y = c->first >> 16;
    uint32_t now[64];
    bool covered[64];

    if(!inside(screen, x, y))
      continue;
    for(int i = 0; i < 64; i++)
      {
       const int px = x + i % 8, py = y + i / 8;
       covered[i] = false;
       if(pointer && px >= pointer->x && py >= pointer->y && px < pointer->x + pointer->w && py < pointer->y + pointer->h)
         {
          const int at = (py - pointer->y) * pointer->w + px - pointer->x;
          covered[i] = pointer->shape[at] != 0xff;
          if(covered[i])
            now[i] = load(pointer->under + at * screen.bytes, screen.bytes);
         }
       if(!covered[i])
         now[i] = load(screen.data + py * screen.pitch + px * screen.bytes, screen.bytes);
      }

    Cell *cell = const_cast<Cell *>(match(c->second, now));
    if(cell == NULL)
      continue;

    cell->seen = clock;
    if(!any)
      memset(out, 0, (size_t)w2 * screen.h * 2 * sizeof(*out));
    any = true;
    for(int j = 0; j < 16; j++)
      for(int i = 0; i < 16; i++)
        {
         const int low = (j / 2) * 8 + i / 2;
         if(covered[low])
           out[(size_t)(y * 2 + j) * w2 + x * 2 + i] = 0;
         else
           {
            const bool ink = cell->large[j * 2 + i / 8] & (0x80 >> (i % 8));
            bool edge = false; // (beside a stroke)
            for(int k = 0; cell->edged && !ink && !edge && k < 9; k++)
              {
               const int a = i + k % 3 - 1, b = j + k / 3 - 1;
               edge = a >= 0 && b >= 0 && a < 16 && b < 16 && (cell->large[b * 2 + a / 8] & (0x80 >> (a % 8)));
              }
            const bool stroke = cell->small[j / 2] & (0x80 >> (i / 2));
            out[(size_t)(y * 2 + j) * w2 + x * 2 + i] = argb(ink ? (cell->even ? cell->ink : cell->drawn[nearest(*cell, low)]) : edge ? cell->edge : stroke ? cell->under[low] : cell->drawn[low], screen.bytes);
           }
        }
   }
 return any;
}
