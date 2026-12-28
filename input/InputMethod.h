#ifndef __InputMethod_h__
#define __InputMethod_h__

/*
 *  InputMethod.h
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

#include <string>
#include <vector>

#include "SDL.h"

class Configuration;
class KeyBinder;

/* Plan 135: how the text of a language is typed. data/lang/<language>/input.txt names the method and its settings; English has none. The
 * method sees a key before the line editor does and says whether it took it. What it has finished is taken with take_commit(), what is
 * still being composed is preedit(). A new method is a class of its own and a line in create(). */
class InputMethod
{
 public:

 struct Preedit
 {
  std::string text;       // UTF-8
  size_t from, to;        // the characters being converted now (from == to: none)
  Preedit() : from(0), to(0) {}
 };
 struct Candidates
 {
  std::vector<std::string> items; // the page shown now, numbered from 1
  size_t selected, page, pages;   // from 0; how many pages
  Candidates() : selected(0), page(0), pages(0) {}
 };

 static InputMethod *create(Configuration *config, KeyBinder *keybinder); // NULL: English, or the language has no method

 void set_toggle(Configuration *config, KeyBinder *keybinder);

 virtual ~InputMethod() {}

 virtual bool key(const SDL_Keysym &key) = 0;         // false: the line editor's (anything composed is finished first when it has to be)
 virtual const Preedit &preedit() const = 0;
 virtual const Candidates *candidates() const { return NULL; }
 virtual void flush() = 0;                            // what is being composed is finished as it is
 virtual void reset() = 0;                            // ... is given up

 std::string take_commit();
 bool is_toggle(const SDL_Keysym &key) const;
 bool is_toggle_key(SDL_Keycode sym) const { return sym == toggle_key.sym; }
 bool is_on() const { return on; }
 void toggle() { flush(); on = !on; }

 static char typed(const SDL_Keysym &key, bool caps = false); // the character a key gives, by its Shift and NumLock (a US keyboard), caps: by CapsLock too; 0: none

 protected:

 InputMethod() : on(true) { toggle_key.sym = SDLK_UNKNOWN; toggle_key.mod = KMOD_NONE; }

 static bool modifier(SDL_Keycode sym);

 public:

 static bool edits(SDL_Keycode sym) { return sym == SDLK_BACKSPACE || sym == SDLK_RETURN || sym == SDLK_KP_ENTER || sym == SDLK_ESCAPE; } // the line's keys that are no characters

 protected:

 std::string commit;

 private:

 bool on;
 SDL_Keysym toggle_key;
};

#endif /* __InputMethod_h__ */
