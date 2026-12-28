/*
 *  InputMethod.cpp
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

#include <cstdlib>
#include <cstring>
#include <map>

#include "nuvieDefs.h"

#include "Configuration.h"
#include "NuvieIOFile.h"
#include "U6misc.h"
#include "Keys.h"
#include "LangCatalog.h"

#include "InputMethod.h"
#include "HangulInput.h"

#define DEFAULT_TOGGLE "Shift-SPACE"

/* data/lang/<language>/input.txt: a setting and its value on a line, "#" before a comment */
static bool read_settings(const std::string &path, std::map<std::string, std::string> &settings)
{
 NuvieIOFileRead file;

 if(file.open(path) == false)
   return false;
 const uint32 size = file.get_size();
 unsigned char *data = file.readAll();
 if(data == NULL)
   return false;
 const std::string all((const char *)data, size);
 free(data);

 for(size_t i = 0; i < all.length();)
   {
    size_t e = all.find_first_of("\r\n", i);
    if(e == std::string::npos)
      e = all.length();
    const std::string line = all.substr(i, e - i);
    i = e + 1;
    const size_t space = line.find(' ');
    if(!line.empty() && line[0] != '#' && space != std::string::npos)
      settings[line.substr(0, space)] = line.substr(space + 1);
   }
 return true;
}

InputMethod *InputMethod::create(Configuration *config, KeyBinder *keybinder)
{
 std::string dir, path;
 std::map<std::string, std::string> settings;

 if(!LangCatalog::directory(config, dir))
   return NULL;
 build_path(dir, "input.txt", path);
 if(!read_settings(path, settings))
   return NULL;

 InputMethod *method = NULL;
 const std::string &kind = settings["method"];
 if(kind == "hangul")
   method = HangulInput::create(settings["layout"]);
 if(method == NULL)
   {
    DEBUG(0,LEVEL_ERROR,"%s: no input method \"%s\"\n", path.c_str(), kind.c_str());
    return NULL;
   }
 method->set_toggle(config, keybinder);
 return method;
}

void InputMethod::set_toggle(Configuration *config, KeyBinder *keybinder)
{
 std::string name;
 const SDL_Keysym &k = toggle_key;

 config->value("config/input/input_method_toggle", name, DEFAULT_TOGGLE);
 if(!keybinder->parse_key(name, toggle_key)
    || ((k.mod & KMOD_ALT) && ((k.sym >= SDLK_0 && k.sym <= SDLK_9) || (k.sym >= SDLK_KP_1 && k.sym <= SDLK_KP_0)))) // (Alt and digits make a character, 0x39C2C)
   {
    DEBUG(0,LEVEL_ERROR,"input_method_toggle: \"%s\" is no key for it, %s instead\n", name.c_str(), DEFAULT_TOGGLE);
    keybinder->parse_key(DEFAULT_TOGGLE, toggle_key);
   }
}

std::string InputMethod::take_commit()
{
 std::string s;
 s.swap(commit);
 return s;
}

bool InputMethod::modifier(SDL_Keycode sym)
{
 return (sym >= SDLK_LCTRL && sym <= SDLK_RGUI) || sym == SDLK_CAPSLOCK || sym == SDLK_NUMLOCKCLEAR || sym == SDLK_SCROLLLOCK || sym == SDLK_MODE;
}

/* the left and the right key of a pair are the same; a modifier as the key itself (RALT) needs no other */
bool InputMethod::is_toggle(const SDL_Keysym &key) const
{
 static const int pairs[] = { KMOD_SHIFT, KMOD_CTRL, KMOD_ALT, KMOD_GUI };

 if(key.sym != toggle_key.sym)
   return false;
 if(modifier(key.sym))
   return true;
 for(size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
   if(((key.mod & pairs[i]) != 0) != ((toggle_key.mod & pairs[i]) != 0))
     return false;
 return true;
}

char InputMethod::typed(const SDL_Keysym &key, bool caps)
{
 static const char plain[] = "`1234567890-=[]\\;',./", shifted[] = "~!@#$%^&*()_+{}|:\"<>?";

 if(key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI))
   return 0;
 if(key.sym >= SDLK_KP_DIVIDE && key.sym <= SDLK_KP_PERIOD && key.sym != SDLK_KP_ENTER)
   {
    static const char pad[] = "/*-+\r1234567890.";
    const char c = pad[key.sym - SDLK_KP_DIVIDE];
    return (c >= '0' && c <= '9') || c == '.' ? (key.mod & KMOD_NUM ? c : 0) : c;
   }
 if(key.sym < 0x20 || key.sym >= 0x7F)
   return 0;
 const char c = (char)key.sym;
 const bool shift = (key.mod & KMOD_SHIFT) != 0;
 if(c >= 'a' && c <= 'z')
   return shift != (caps && (key.mod & KMOD_CAPS)) ? c - 'a' + 'A' : c;
 if(!shift)
   return c;
 const char *p = strchr(plain, c);
 return p ? shifted[p - plain] : c;
}
