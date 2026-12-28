/*
 *  HangulInput.cpp
 *  Nuvie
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
 */

#include "nuvieDefs.h"

#include "HangulInput.h"
#include "LangText.h"
#include "libhangul/hangul.h"

static std::string utf8(const ucschar *s)
{
 std::string r;
 for(; s && *s; s++)
   LangText::append(r, *s);
 return r;
}

HangulInput *HangulInput::create(const std::string &layout)
{
 const std::string id = layout.empty() ? "2" : layout;

 for(unsigned int i = 0; i < hangul_keyboard_list_get_count(); i++)
   {
    const char *known = hangul_keyboard_list_get_keyboard_id(i);
    if(known && id == known)
      {
       HangulInputContext *ic = hangul_ic_new(known);
       return ic ? new HangulInput(ic) : NULL;
      }
   }
 return NULL;
}

HangulInput::~HangulInput()
{
 hangul_ic_delete(ic);
}

bool HangulInput::key(const SDL_Keysym &key)
{
 if(modifier(key.sym))
   return false;
 if(key.sym == SDLK_BACKSPACE && !hangul_ic_is_empty(ic))
   {
    hangul_ic_backspace(ic); // (one letter of the syllable)
    composing.text = utf8(hangul_ic_get_preedit_string(ic));
    return true;
   }
 const char c = typed(key);
 if(c == 0 && !edits(key.sym))
   return false; // (nothing to the line either)
 if(c == 0 || c == ' ' || (key.sym >= SDLK_KP_DIVIDE && key.sym <= SDLK_KP_PERIOD)) // (the keypad has no letters)
   {
    flush();
    return false;
   }
 const bool taken = hangul_ic_process(ic, c);
 commit += utf8(hangul_ic_get_commit_string(ic));
 composing.text = utf8(hangul_ic_get_preedit_string(ic));
 if(!taken)
   flush();
 return taken;
}

void HangulInput::flush()
{
 commit += utf8(hangul_ic_flush(ic));
 composing.text.clear();
}

void HangulInput::reset()
{
 hangul_ic_reset(ic);
 commit.clear();
 composing.text.clear();
}
