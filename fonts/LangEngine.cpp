/*
 *  LangEngine.cpp
 *  Nuvie
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "nuvieDefs.h"

#include "LangCatalog.h"
#include "LangEngine.h"
#include "LangText.h"

extern const char *syllable[26]; // Magic.cpp: "An " ..

static const std::string *find(const std::map<std::string, std::string> &m, const std::string &key)
{
 std::map<std::string, std::string>::const_iterator i = m.find(key);
 return i == m.end() ? NULL : &i->second;
}

static bool starts(const std::string &s, size_t at, const std::string &with)
{
 return s.compare(at, with.length(), with) == 0;
}

/* -?[0-9]+(.-?[0-9]+)? - the original's weights may be "0.-1" */
static bool number(const std::string &s)
{
 size_t i = 0;
 for(int k = 0; k < 2; k++)
   {
    if(i < s.length() && s[i] == '-')
      i++;
    const size_t from = i;
    while(i < s.length() && s[i] >= '0' && s[i] <= '9')
      i++;
    if(i == from)
      return false;
    if(i == s.length())
      return true;
    if(k || s[i++] != '.')
      return false;
   }
 return false;
}

/* one or more of the 26 words a spell is made of, a blank between them */
static bool words_of_power(const std::string &s)
{
 for(size_t i = 0; i <= s.length();)
   {
    const size_t e = std::min(s.find(' ', i), s.length());
    const std::string word = s.substr(i, e - i) + " ";
    int k = 0;
    while(k < 26 && word != syllable[k])
      k++;
    if(k == 26)
      return false;
    i = e + 1;
   }
 return true;
}

bool LangEngine::add(const std::string &key, const std::string &text)
{
 if(key.length() < 3 || text.empty())
   return false;
 std::string english;
 for(size_t i = 2; i < key.length(); i++)
   if(key[i] == '\\' && i + 1 < key.length() && key[i + 1] == 'n')
     {
      english += '\n';
      i++;
     }
   else
     english += key[i];

 switch(key[0])
   {
    case 'D' : directions[english] = text;
               return true;
    case 'O' : things[english] = text;
               return true;
    case 'W' : words[english] = text;
               return true;
    case 'M' : menus[english] = text;
               return true;
    case 'C' : spells[english] = text;
               return true;
    case 'X' : if(english == "count")
                 count_text = text;
               else if(english == "unit")
                 unit = text;
               else if(english == "list")
                 list = text;
               else
                 return false;
               return true;
    case 'N' :
      {
       if(english.length() > 4 || english.find_first_not_of("0123456789") != std::string::npos)
         return false;
       const size_t bar = text.find('|');
       Name &n = tiles[atoi(english.c_str())];
       n.text = text.substr(0, bar);
       n.unit = bar == std::string::npos ? "" : text.substr(bar + 1);
       return true;
      }
    case 'E' :
    case 'P' : break;
    default  : return false;
   }

 if(english[0] == ' ' || english[0] == '\n') // (blanks between the rows are copied)
   return false;
 Row row;
 row.whole = key[0] == 'E';
 row.text = text;
 row.letters = 0;
 row.slots = false;
 for(size_t i = 0; i < english.length();)
   {
    Part part;
    part.slot = 0;
    if(english[i] == '{' && i + 2 < english.length() && english[i + 2] == '}' && strchr("oandspi", english[i + 1]))
      {
       if(!row.parts.empty() && row.parts.back().slot) // (where one ends and the next begins is not to be known)
         return false;
       part.slot = english[i + 1];
       i += 3;
       row.slots = true;
      }
    else
      {
       size_t e = i;
       do
         e = english.find('{', e + 1);
       while(e != std::string::npos && !(e + 2 < english.length() && english[e + 2] == '}'));
       part.fixed = english.substr(i, e == std::string::npos ? e : e - i);
       i += part.fixed.length();
       row.letters += part.fixed.length();
      }
    row.parts.push_back(part);
   }
 rows.push_back(row);
 return true;
}

/* '/' begins what only the one has, '\' what only the many have, up to the next character that is no letter (Look::get_description) */
void LangEngine::add_name(unsigned int tile, const char *raw)
{
 std::map<unsigned int, Name>::const_iterator t = tiles.find(tile);
 if(t == tiles.end() || raw == NULL)
   return;
 for(int many = 0; many < 2; many++)
   {
    std::string name;
    char part = 0;
    for(const char *c = raw; *c; c++)
      {
       if(*c == '/' || *c == '\\')
         {
          part = *c;
          continue;
         }
       if(!isalpha((unsigned char)*c))
         part = 0;
       if(part == 0 || part == (many ? '\\' : '/'))
         name += *c;
      }
    if(!name.empty())
      names[name] = t->second;
   }
}

std::string LangEngine::word(const std::string &english) const
{
 const std::string *w = find(words, english);
 return w ? *w : english;
}

std::string LangEngine::menu(const std::string &english) const
{
 const std::string *m = find(menus, english);
 return m ? *m : english;
}

std::string LangEngine::spell(const std::string &english) const
{
 const std::string *s = find(spells, english);
 return s ? *s : english;
}

std::string LangEngine::name(const std::string &english) const
{
 std::string text;
 return thing(english, text) ? text : english;
}

const std::string *LangEngine::direction(std::string name) const
{
 if(!name.empty()) // (Lua's own words are small, with a '`' before them)
   name[0] = toupper((unsigned char)name[0]);
 return find(directions, name);
}

bool LangEngine::thing(const std::string &s, std::string &out) const
{
 static const char *articles[4] = { "", "a ", "an ", "the " };

 if(!player.empty() && s == player)
   {
    out = s;
    return true;
   }
 for(int k = 0; k < 4; k++)
   {
    if(!starts(s, 0, articles[k]))
      continue;
    const std::string name = s.substr(strlen(articles[k]));
    std::map<std::string, Name>::const_iterator n = names.find(name);
    const std::string *t = find(things, name);
    if(n != names.end())
      out = n->second.text;
    else if(t)
      out = *t;
    else if(lang.has_value(name) && !direction(name)) // (a direction is no thing: "Direction-", "east")
      out = lang.value(name);
    else
      continue;
    return true;
   }

 const size_t space = s.find(' ');
 if(space == std::string::npos || !number(s.substr(0, space)) || s.find('.') < space)
   return false;
 std::map<std::string, Name>::const_iterator n = names.find(s.substr(space + 1));
 if(n == names.end())
   return false;
 Values values;
 values['o'] = n->second.text;
 values['n'] = s.substr(0, space);
 values['u'] = n->second.unit.empty() ? unit : n->second.unit;
 out.clear();
 expand(count_text, values, 0, out);
 return true;
}

bool LangEngine::value(char slot, const std::string &s, std::string &out) const
{
 if(slot == 'n')
   {
    out = s;
    return number(s);
   }
 if(slot == 'd')
   {
    const std::string *d = direction(s);
    if(d)
      out = *d;
    return d != NULL;
   }
 if(slot == 'p')
   {
    out = spell(s);
    return spells.count(s) != 0;
   }
 if(slot == 'i')
   {
    out = s;
    return words_of_power(s);
   }
 if(slot == 's')
   {
    out = words.count(s) ? word(s) : spell(s); // (a charge of ..)
    return s.find('\n') == std::string::npos;
   }

 if(thing(s, out))
   return true;
 static const char *joints[3] = { ", and ", " and ", ", " };
 std::string all, one;
 size_t parts = 0;
 for(size_t i = 0; i <= s.length(); parts++)
   {
    size_t e = i, joint = 0;
    for(; e < s.length() && !joint; e++)
      for(int k = 0; k < 3 && !joint; k++)
        if(starts(s, e, joints[k]))
          joint = strlen(joints[k]);
    if(joint)
      e--;
    if(!thing(s.substr(i, e - i), one))
      return false;
    all += (parts ? list : "") + one;
    if(!joint)
      break;
    i = e + joint;
   }
 out = all;
 return parts > 0;
}

/* every place the row can end at that starts at `at', with the values of its slots there */
void LangEngine::ends(const Row &row, size_t part, const std::string &text, size_t at, Values &values, std::map<size_t, Values> &found) const
{
 if(part == row.parts.size())
   {
    found.insert(std::make_pair(at, values)); // (the first way to get there stays)
    return;
   }
 const Part &p = row.parts[part];
 if(!p.slot)
   {
    if(starts(text, at, p.fixed))
      ends(row, part + 1, text, at + p.fixed.length(), values, found);
    return;
   }
 for(size_t e = at + 1; e <= text.length(); e++)
   {
    // (a fixed part follows most slots: no need to look the others up)
    if(part + 1 < row.parts.size() && !row.parts[part + 1].slot && !starts(text, e, row.parts[part + 1].fixed))
      continue;
    std::string v;
    if(!value(p.slot, text.substr(at, e - at), v))
      continue;
    Values more = values;
    more[p.slot] = v;
    ends(row, part + 1, text, e, more, found);
   }
}

void LangEngine::expand(const std::string &text, const Values &values, unsigned int before, std::string &out) const
{
 for(size_t i = 0; i < text.length(); i++)
   {
    const char c = text[i], n = i + 1 < text.length() ? text[i + 1] : '\0';
    if(c == '{' && i + 2 < text.length() && text[i + 2] == '}' && values.count(n))
      {
       out += values.find(n)->second;
       i += 2;
      }
    else if(c == '\\' && n)
      {
       if(!lang.choice(text, i, out.empty() ? before : LangText::last(out), out))
         {
          out += n == 'n' ? '\n' : n == 'h' ? LangText::MARK_ON : n == 'e' ? LangText::MARK_OFF : n;
          i++;
         }
      }
    else
      out += c;
   }
}

/* Rows one behind the other, the shortest tail left over; then the fewest rows, then the fewest pieces that end inside a row without slots
 * (a name printed alone is not the fixed text of the same letters), then the most fixed letters */
std::string LangEngine::translate(const std::string &english, const std::vector<size_t> &cuts, unsigned int before, size_t &tail) const
{
 const size_t length = english.length();
 std::vector<bool> cut(length + 1, false);
 for(size_t k = 0; k < cuts.size(); k++)
   if(cuts[k] <= length)
     cut[cuts[k]] = true;
 cut[0] = cut[length] = true;

 std::vector<Step> best(length + 1);
 std::vector<bool> reached(length + 1, false);
 const size_t blank = rows.size();
 reached[0] = true;
 best[0].from = best[0].row = best[0].pieces = best[0].cuts = 0;
 best[0].letters = 0;

 for(size_t at = 0; at < length; at++)
   {
    if(!reached[at])
      continue;
    const bool space = english[at] == ' ' || english[at] == '\n';
    for(size_t r = space ? blank : 0; r < (space ? blank + 1 : blank); r++)
      {
       std::map<size_t, Values> found;
       Values values;
       if(space)
         found[at + 1] = values;
       else
         {
          const Row &row = rows[r];
          if(!row.parts[0].slot && !starts(english, at, row.parts[0].fixed))
            continue;
          ends(row, 0, english, at, values, found);
         }
       for(std::map<size_t, Values>::const_iterator f = found.begin(); f != found.end(); ++f)
         {
          const size_t e = f->first;
          Step s;
          s.from = at;
          s.row = r;
          s.pieces = best[at].pieces;
          s.cuts = best[at].cuts;
          s.letters = best[at].letters;
          s.values = f->second;
          if(!space)
            {
             size_t end = e; // (a sentence may have blanks behind it: "Ingredients: \n")
             while(end < length && english[end] == ' ')
               end++;
             if(e < length && (end == length || english[end] != '\n') && (rows[r].whole || (english[e] != ' ' && !cut[e])))
               continue;
             s.pieces++;
             s.letters += rows[r].letters;
             if(!rows[r].slots)
               for(size_t k = at + 1; k < e; k++)
                 s.cuts += cut[k];
            }
          const Step &b = best[e];
          if(!reached[e] || s.pieces < b.pieces || (s.pieces == b.pieces && (s.cuts < b.cuts || (s.cuts == b.cuts && s.letters > b.letters))))
            {
             best[e] = s;
             reached[e] = true;
            }
         }
      }
   }

 for(tail = length; !(reached[tail] && cut[tail]); tail--) ;
 std::vector<size_t> path;
 for(size_t e = tail; e; e = best[e].from)
   path.push_back(e);
 std::string out;
 while(!path.empty())
   {
    const Step &s = best[path.back()];
    if(s.row == blank)
      out += english[s.from];
    else
      expand(rows[s.row].text, s.values, before, out);
    path.pop_back();
   }
 return out + english.substr(tail);
}
