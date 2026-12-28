#ifndef __LangEngine_h__
#define __LangEngine_h__

/*
 *  LangEngine.h
 *  Nuvie
 *
 *  The engine's own texts in the language chosen in the configuration (plan 136): data/lang/<language>/engine.txt, UTF-8, a line each:
 *    E <English> TAB <text>   a whole line        P <English> TAB <text>   a piece another may follow (or that ends the line)
 *    D <English> TAB <text>   a direction         O <English> TAB <text>   a thing that has no tile
 *    W <English> TAB <text>   another word        N <tile> TAB <text>[|<unit>]   the look.lzd name of a tile, and what it is counted by
 *    M <English> TAB <text>   a text of nuvie's own menus and notices, the whole of it
 *    X count TAB <text>       a number of things: {o} {n} and {u}, the unit; X unit: the unit of a name without one; X list: between things
 *    C <English> TAB <text>   a spell's name (plan 137, in spell.txt)
 *  English may hold the slots {o} (a thing, with its article or number, or a list of them) {a} (a person or creature) {n} (a number)
 *  {d} (a direction) {s} (another text) {p} (a spell) {i} (words of power, as they are), and \n; a text has the same slots in any order, and \n \h \e \1{A|B} as in converse.txt.
 *  The blanks and line breaks around a text are not part of it: they stay. tools/lang/engine_texts.py makes the file and matches the same way.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <map>
#include <string>
#include <vector>

class LangCatalog;

class LangEngine
{
 struct Part { char slot; std::string fixed; };           // slot: 0 = fixed text
 struct Row { bool whole; std::vector<Part> parts; std::string text; size_t letters; bool slots; };
 struct Name { std::string text, unit; };
 typedef std::map<char, std::string> Values;
 struct Step { size_t from, row, pieces, cuts; long letters; Values values; };

 const LangCatalog &lang;
 std::vector<Row> rows;
 std::map<std::string, std::string> directions, things, words, menus, spells;
 std::map<unsigned int, Name> tiles;                      // as read
 std::map<std::string, Name> names;                       // by the English name, both forms
 std::string count_text, unit, list;
 std::string player;

 public:

 LangEngine(const LangCatalog &l) : lang(l), count_text("{n} {o}"), list(", ") { }

 bool add(const std::string &key, const std::string &text); // a line of the file
 bool needs_names() const { return !tiles.empty() && names.empty(); }
 void add_name(unsigned int tile, const char *raw);         // the English name of a tile, with its '/' and '\' parts
 void set_player(const std::string &name) { player = name; }

 /* The text for the English one, whose pieces end at the cuts; before: the character shown in front of it. The English that is not
  * covered stays behind it, from the byte `tail' of the English on (its length: all is covered) */
 std::string translate(const std::string &english, const std::vector<size_t> &cuts, unsigned int before, size_t &tail) const;
 std::string word(const std::string &english) const;        // a word of a panel (as it is when there is none)
 std::string menu(const std::string &english) const;        // of nuvie's menus (as it is when there is none)
 std::string spell(const std::string &english) const;       // a spell's name (as it is when there is none)
 std::string name(const std::string &english) const;        // of a person or creature (as it is when there is none)

 private:

 void ends(const Row &row, size_t part, const std::string &text, size_t at, Values &values, std::map<size_t, Values> &found) const;
 bool value(char slot, const std::string &s, std::string &out) const;
 const std::string *direction(std::string name) const; // (NULL: none)
 bool thing(const std::string &s, std::string &out) const;
 void expand(const std::string &text, const Values &values, unsigned int before, std::string &out) const;
};

#endif /* __LangEngine_h__ */
