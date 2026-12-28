#ifndef __HangulInput_h__
#define __HangulInput_h__

/*
 *  HangulInput.h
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

#include "InputMethod.h"

typedef struct _HangulInputContext HangulInputContext;

/* Plan 135: Hangul composed by libhangul (input/libhangul). layout: its keyboard ("2": the usual one, "39", "3f" ...) */
class HangulInput : public InputMethod
{
 public:

 static HangulInput *create(const std::string &layout); // NULL: no such keyboard
 ~HangulInput();

 bool key(const SDL_Keysym &key);
 const Preedit &preedit() const { return composing; }
 void flush();
 void reset();

 private:

 HangulInput(HangulInputContext *context) : ic(context) {}
 HangulInput(const HangulInput &);
 HangulInput &operator=(const HangulInput &);

 HangulInputContext *ic;
 Preedit composing;
};

#endif /* __HangulInput_h__ */
