#ifndef __TestInput_h__
#define __TestInput_h__

/*
 *  TestInput.h
 *  Nuvie
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include "InputMethod.h"

/* Plan 135 stage d (test only: Script.cpp's "lang-test-method"): what Korean does not have - a text of several letters being composed, a part
 * of it being converted, and candidates on more than one page. Letters are composed; space converts the first two of them. */
class TestInput : public InputMethod
{
 enum { ITEMS = 8, PAGE = 5 };

 std::string letters; // composed, not converted
 bool open;
 size_t at;           // the candidate chosen now
 Preedit shown;
 Candidates list;

 static const char *item(size_t i)
 {
  static const char *items[ITEMS] = { "\xEA\xB0\x80", "\xEB\x82\x98\xEB\x8B\xA4", "\xEB\x9D\xBC\xEB\xA7\x88\xEB\xB0\x94", "\xEC\x82\xAC", "\xEC\x95\x84\xEC\x9E\x90",
                                      "\xEC\xB0\xA8\xEC\xB9\xB4", "\xED\x83\x80", "\xED\x8C\x8C\xED\x95\x98" }; // 1, 2, 3, 1, 2 / 2, 1, 2 characters
  return items[i];
 }
 std::string rest() const { return letters.length() > 2 ? letters.substr(2) : ""; }
 void update()
 {
  shown = Preedit();
  list = Candidates();
  shown.text = open ? item(at) + rest() : letters;
  if(!open)
    return;
  shown.to = std::string(item(at)).length() / 3;
  list.page = at / PAGE;
  list.pages = (ITEMS + PAGE - 1) / PAGE;
  list.selected = at % PAGE;
  for(size_t i = list.page * PAGE; i < ITEMS && i < (list.page + 1) * PAGE; i++)
    list.items.push_back(item(i));
 }
 void choose(size_t i)
 {
  commit += item(i);
  letters = rest();
  open = false;
  at = 0;
 }

 public:

 TestInput() : open(false), at(0) {}

 bool key(const SDL_Keysym &key)
 {
  const char c = typed(key);
  bool taken = true;

  if(modifier(key.sym))
    return false;
  if(open && c >= '1' && c <= '0' + PAGE)
    {
     if(at / PAGE * PAGE + (c - '1') < ITEMS)
       choose(at / PAGE * PAGE + (c - '1'));
    }
  else if(open && (key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER))
    choose(at);
  else if(open && (key.sym == SDLK_ESCAPE || key.sym == SDLK_BACKSPACE))
    open = false, at = 0;
  else if(open && (key.sym == SDLK_RIGHT || c == ' '))
    at = (at + 1) % ITEMS;
  else if(open && key.sym == SDLK_LEFT)
    at = (at + ITEMS - 1) % ITEMS;
  else if(open && key.sym == SDLK_PAGEDOWN)
    at = at / PAGE * PAGE + PAGE < ITEMS ? at / PAGE * PAGE + PAGE : at;
  else if(open && key.sym == SDLK_PAGEUP)
    at = at >= PAGE ? at / PAGE * PAGE - PAGE : at;
  else if(c >= 'a' && c <= 'z')
    {
     if(open)
       choose(at);
     letters += c;
    }
  else if(!letters.empty() && c == ' ')
    open = true;
  else if(!letters.empty() && key.sym == SDLK_BACKSPACE)
    letters.erase(letters.length() - 1);
  else
    {
     if(c || edits(key.sym))
       flush();
     taken = false;
    }
  update();
  return taken;
 }
 const Preedit &preedit() const { return shown; }
 const Candidates *candidates() const { return open ? &list : NULL; }
 void flush() { commit += shown.text; reset_text(); }
 void reset() { commit.clear(); reset_text(); }

 private:

 void reset_text() { letters.clear(); open = false; at = 0; update(); }
};

#endif /* __TestInput_h__ */
