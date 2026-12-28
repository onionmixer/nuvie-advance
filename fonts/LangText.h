#ifndef __LangText_h__
#define __LangText_h__

/*
 *  LangText.h
 *  Nuvie
 *
 *  Translated text (plan 133): UTF-8, one character = one 8 x 8 cell of the text window. The game's own text stays one byte = one cell.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <string>

namespace LangText
{
 const char MARK_ON = 0x0E;  // a keyword's first character follows (display_utf8: its colour)
 const char MARK_OFF = 0x0F; // its last one came before

 /* the bytes of the character at i (1 for a byte that begins none: shown as '?'), its code point in cp */
 inline size_t next(const std::string &s, size_t i, uint32 &cp)
 {
  const uint8 c = (uint8)s[i];
  cp = c;
  if(c < 0x80)
    return 1;
  const size_t n = c >= 0xC2 && c < 0xE0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
  uint32 v = n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
  bool ok = n != 0 && i + n <= s.length();
  for(size_t k = 1; ok && k < n; k++)
    {
     const uint8 b = (uint8)s[i + k];
     ok = (b & 0xC0) == 0x80;
     v = v << 6 | (b & 0x3F);
    }
  if(!ok || (n == 3 && (v < 0x800 || (v >= 0xD800 && v < 0xE000))) || (n == 4 && (v < 0x10000 || v > 0x10FFFF)))
    {
     cp = '?';
     return 1;
    }
  cp = v;
  return n;
 }

 /* the byte offset behind the first n characters (the length when there are fewer) */
 inline size_t offset(const std::string &s, size_t n)
 {
  size_t i = 0;
  uint32 cp;
  for(; n && i < s.length(); n--)
    i += next(s, i, cp);
  return i;
 }

 /* s with a '?' for every byte that belongs to no character: texts put together from such pieces keep their cells */
 inline std::string valid(const std::string &s)
 {
  std::string r;
  uint32 cp;
  for(size_t i = 0; i < s.length();)
    {
     const size_t n = next(s, i, cp);
     if(n == 1)
       r += (char)cp;
     else
       r.append(s, i, n);
     i += n;
    }
  return r;
 }

 /* the last character shown (0: none) */
 inline uint32 last(const std::string &s)
 {
  uint32 cp, r = 0;
  for(size_t i = 0; i < s.length();)
    {
     i += next(s, i, cp);
     if(cp != (uint32)MARK_ON && cp != (uint32)MARK_OFF)
       r = cp;
    }
  return r;
 }

 inline void append(std::string &s, uint32 cp)
 {
  if(cp < 0x80)
    s += (char)cp;
  else if(cp < 0x800)
   {
    s += (char)(0xC0 | cp >> 6);
    s += (char)(0x80 | (cp & 0x3F));
   }
  else if(cp < 0x10000)
   {
    s += (char)(0xE0 | cp >> 12);
    s += (char)(0x80 | (cp >> 6 & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
   }
  else
   {
    s += (char)(0xF0 | cp >> 18);
    s += (char)(0x80 | (cp >> 12 & 0x3F));
    s += (char)(0x80 | (cp >> 6 & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
   }
 }

 inline size_t cells(const std::string &s)
 {
  size_t n = 0;
  uint32 cp;
  for(size_t i = 0; i < s.length(); n++)
    i += next(s, i, cp);
  return n;
 }
}

#endif /* __LangText_h__ */
