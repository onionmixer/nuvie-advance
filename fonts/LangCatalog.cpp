/*
 *  LangCatalog.cpp
 *  Nuvie
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <fstream>

#include "nuvieDefs.h"

#include "Configuration.h"
#include "NuvieIOFile.h"
#include "U6misc.h"

#include "LangCatalog.h"
#include "LangEngine.h"
#include "LangText.h"

static uint32 crc32(const std::string &s)
{
 uint32 crc = 0xFFFFFFFF;
 for(size_t i = 0; i < s.length(); i++)
   {
    crc ^= (uint8)s[i];
    for(int k = 0; k < 8; k++)
      crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
   }
 return ~crc;
}

static bool ascii_only(const std::string &s)
{
 for(size_t i = 0; i < s.length(); i++)
   if((uint8)s[i] >= 0x80)
     return false;
 return true;
}

/* config/<game>/language names the directory (default "en": the game's own texts) */
bool LangCatalog::directory(Configuration *config, std::string &dir)
{
 std::string language, path;

 config->value(config_get_game_key(config) + "/language", language, "en");
 if(language.empty() || language == "en")
   return false;
 if(language.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos)
   {
    DEBUG(0,LEVEL_ERROR,"language \"%s\" is not a name\n", language.c_str());
    return false;
   }

 config->value("config/datadir", path, "");
 build_path(path, "lang", dir);
 path = dir;
 build_path(path, language, dir);
 return true;
}

LangCatalog::~LangCatalog()
{
 delete texts_of_engine;
}

LangCatalog *LangCatalog::create(Configuration *config)
{
 std::string dir, path;

 if(!directory(config, dir))
   return NULL;
 build_path(dir, "converse.txt", path);

 LangCatalog *catalog = new LangCatalog();
 if(catalog->load(path))
   {
    // plan 136
    const char *other = getenv("U6_LANG_ENGINE"); // (test only: another file)
    build_path(dir, "engine.txt", path);
    if(other)
      path = other;
    if(std::ifstream(path.c_str()).good()) // (none: not translated yet, the engine's texts stay English)
      {
       catalog->texts_of_engine = new LangEngine(*catalog);
       catalog->load(path);
      }
    catalog->load_other(dir, "book.txt", "U6_LANG_BOOK"); // plan 137
    if(catalog->texts_of_engine)
      catalog->load_other(dir, "spell.txt", "U6_LANG_SPELL");
    return catalog;
   }
 DEBUG(0,LEVEL_ERROR,"no texts for the language: %s\n", path.c_str());
 delete catalog;
 return NULL;
}

/* plan 137: the opening runs before the game is loaded, and needs none of its texts */
LangCatalog *LangCatalog::create_scenes(Configuration *config)
{
 std::string dir;

 if(!directory(config, dir))
   return NULL;
 LangCatalog *catalog = new LangCatalog();
 catalog->load_other(dir, "scene.txt", "U6_LANG_SCENE");
 if(!catalog->scenes.empty())
   return catalog;
 delete catalog;
 return NULL;
}

bool LangCatalog::scene(const std::string &english, const std::string *put, std::string &out) const
{
 const std::map<std::string, std::string>::const_iterator s = scenes.find("I " + english);
 if(s == scenes.end())
   return false;
 std::string text = s->second;
 for(size_t i = 0; put && i + 2 < text.length(); i++)
   if(text[i] == '{' && (text[i + 1] == 's' || text[i + 1] == 'n') && text[i + 2] == '}')
     {
      std::string as_is; // (no marks in it)
      for(size_t k = 0; k < put->length(); k++)
        as_is += (*put)[k] == '\\' ? std::string("\\\\") : std::string(1, (*put)[k]);
      text.replace(i, 3, as_is);
      i += as_is.length() - 1;
     }
 out = plain(text);
 return true;
}

bool LangCatalog::picture(const std::string &place, std::string &out) const
{
 const std::map<std::string, std::string>::const_iterator s = scenes.find("G " + place);
 if(s == scenes.end())
   return false;
 out = plain(s->second);
 return true;
}

void LangCatalog::load_other(const std::string &dir, const char *file, const char *variable)
{
 std::string path;
 const char *other = getenv(variable); // (test only: another file)

 build_path(dir, file, path);
 if(other)
   path = other;
 if(std::ifstream(path.c_str()).good())
   load(path);
}

bool LangCatalog::load(const std::string &filename)
{
 NuvieIOFileRead file;

 if(file.open(filename) == false)
   return false;
 const uint32 size = file.get_size();
 unsigned char *data = file.readAll();
 if(data == NULL)
   return false;
 const std::string all((const char *)data, size);
 free(data);

 int number = 0;
 for(size_t i = 0; i < all.length();)
   {
    size_t e = all.find('\n', i);
    if(e == std::string::npos)
      e = all.length();
    std::string line = all.substr(i, e - i);
    i = e + 1;
    number++;
    if(!line.empty() && line[line.length() - 1] == '\r')
      line.erase(line.length() - 1);
    if(line.empty() || line[0] == '#')
      continue;
    const size_t tab = line.find('\t');
    if(tab == std::string::npos || !add(line.substr(0, tab), line.substr(tab + 1)))
      DEBUG(0,LEVEL_ERROR,"%s: line %d is no text\n", filename.c_str(), number);
   }
 return true;
}

bool LangCatalog::add(const std::string &key, const std::string &text)
{
 unsigned int script, at, crc;
 char more;

 if(texts_of_engine && key.length() > 2 && key[1] == ' ' && strchr("EPDOWNXMC", key[0]))
   return texts_of_engine->add(key, text);
 if(key.compare(0, 2, "V ") == 0)
   {
    values[key.substr(2)] = text;
    return true;
   }
 if(key.compare(0, 2, "K ") == 0) // K <script, or * for every one> <word>
   {
    const size_t word = key.find(' ', 2);
    if(word == std::string::npos || word + 1 == key.length() || text.empty() || !ascii_only(text))
      return false;
    const std::string number = key.substr(2, word - 2);
    if(number != "*" && (number.empty() || number.length() > 4 || number.find_first_not_of("0123456789") != std::string::npos))
      return false;
    words[number == "*" ? (uint32)EVERY : (uint32)atoi(number.c_str())][key.substr(word + 1)] = text;
    return true;
   }
 if(sscanf(key.c_str(), "T %u %x %x%c", &script, &at, &crc, &more) == 3)
   {
    Text &t = texts[std::make_pair((uint32)script, (uint32)at)];
    t.crc = crc;
    t.text = text;
    return true;
   }
 if(sscanf(key.c_str(), "B %u %x%c", &at, &crc, &more) == 2)
   {
    Text &t = books[at];
    t.crc = crc;
    t.text = text;
    return true;
   }
 if(key.compare(0, 2, "I ") == 0 || key.compare(0, 2, "G ") == 0)
   {
    if(text.empty())
      return false;
    scenes[key.substr(0, 2) + plain(key.substr(2))] = text;
    return true;
   }
 if(sscanf(key.c_str(), "S %u%c", &script, &more) == 1 && script < 10)
   {
    for(const char *p = text.c_str(); *p;)
      {
       char *end;
       const uint32 from = strtoul(p, &end, 16);
       uint32 to = from;
       if(end == p)
         return false;
       if(*end == '-')
         {
          p = end + 1;
          to = strtoul(p, &end, 16);
          if(end == p)
            return false;
         }
       sets[script].push_back(std::make_pair(from, to));
       if(*end && *end != ',')
         return false;
       p = *end ? end + 1 : end;
      }
    return true;
   }
 return false;
}

const std::string *LangCatalog::converse(uint32 script, uint32 at, const std::string &english) const
{
 std::map<std::pair<uint32, uint32>, Text>::const_iterator t = texts.find(std::make_pair(script, at));
 return t != texts.end() && t->second.crc == crc32(english) ? &t->second.text : NULL;
}

bool LangCatalog::book(uint32 n, const std::string &english, std::string &out) const
{
 std::map<uint32, Text>::const_iterator t = books.find(n);
 if(t == books.end() || t->second.crc != crc32(english))
   return false;
 std::string text = plain(t->second.text);
 size_t from = 0; // (behind the last piece of runes taken from the English)
 for(size_t i = text.find("<>"); i != std::string::npos; i = text.find("<>", i))
   {
    const size_t start = english.find('<', from), end = start == std::string::npos ? start : english.find('>', start);
    if(end == std::string::npos)
      return false; // (more of them than the English has)
    from = end + 1;
    text.replace(i, 2, english, start, from - start);
    i += from - start;
   }
 out = text;
 return true;
}

std::string LangCatalog::plain(const std::string &text) const
{
 std::string out;
 for(size_t i = 0; i < text.length(); i++)
   {
    const char n = i + 1 < text.length() ? text[i + 1] : '\0';
    if(text[i] != '\\' || !n)
      out += text[i];
    else if(!choice(text, i, LangText::last(out), out))
      {
       out += n == 'n' ? '\n' : n == 'q' ? '\x7f' : n == 'h' ? LangText::MARK_ON : n == 'e' ? LangText::MARK_OFF : n;
       i++;
      }
   }
 return out;
}

const std::string &LangCatalog::value(const std::string &english) const
{
 std::map<std::string, std::string>::const_iterator v = values.find(english);
 return v != values.end() ? v->second : english;
}

bool LangCatalog::in_set(int set, uint32 cp) const
{
 for(size_t i = 0; i < sets[set].size(); i++)
   if(cp >= sets[set][i].first && cp <= sets[set][i].second)
     return true;
 return false;
}

bool LangCatalog::choice(const std::string &text, size_t &at, uint32 before, std::string &out) const
{
 if(at + 2 >= text.length() || text[at] != '\\' || !(text[at + 1] >= '0' && text[at + 1] <= '9') || text[at + 2] != '{')
   return false;
 const size_t bar = text.find('|', at), end = text.find('}', at);
 if(bar == std::string::npos || end == std::string::npos || bar > end)
   return false;
 out += in_set(text[at + 1] - '0', before) ? text.substr(at + 3, bar - at - 3) : text.substr(bar + 1, end - bar - 1);
 at = end;
 return true;
}

/* Plan 135: the script's keywords begin a word of the typed line (0x209DA), so here the longest listed word that begins at a word of the
 * line stands for its English (the script's own before the common one of the same length); English words stay, other ones are left out.
 * Nothing left: "~", which begins with no keyword. 49 letters at most: 50 leave ds:E732 without its NUL. tools/lang/keywords.py does the same. */
std::string LangCatalog::typed_line(uint32 script, const std::string &line) const
{
 const size_t limit = 49;
 std::vector<std::string> kept;
 std::string out;

 if(ascii_only(line))
   return line;
 for(size_t i = 0; i < line.length();)
   {
    if(line[i] == ' ')
      {
       i++;
       continue;
      }
    const std::string *found = NULL;
    size_t length = 0;
    for(int common = 0; common < 2; common++)
      {
       std::map<uint32, std::map<std::string, std::string> >::const_iterator t = words.find(common ? (uint32)EVERY : script);
       if(t == words.end())
         continue;
       for(std::map<std::string, std::string>::const_iterator w = t->second.begin(); w != t->second.end(); ++w)
         if(w->first.length() > length && line.compare(i, w->first.length(), w->first) == 0)
           {
            found = &w->second;
            length = w->first.length();
           }
      }
    size_t end = line.find(' ', i + length);
    if(end == std::string::npos)
      end = line.length();
    std::string english = found ? *found : line.substr(i, end - i);
    i = end;
    if(!found && !ascii_only(english))
      continue;
    for(size_t p = 0; p <= english.length();) // (a word that means two topics gives two)
      {
       size_t e = english.find(' ', p);
       if(e == std::string::npos)
         e = english.length();
       const std::string word = english.substr(p, e - p);
       p = e + 1;
       if(std::find(kept.begin(), kept.end(), word) != kept.end() || out.length() + (out.empty() ? 0 : 1) + word.length() > limit)
         continue;
       kept.push_back(word);
       out += (out.empty() ? "" : " ") + word;
      }
   }
 return out.empty() ? "~" : out;
}
