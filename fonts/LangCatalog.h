#ifndef __LangCatalog_h__
#define __LangCatalog_h__

/*
 *  LangCatalog.h
 *  Nuvie
 *
 *  The translated texts of the language chosen in the configuration (plan 134): data/lang/<language>/converse.txt, UTF-8, a line each:
 *    S <n> TAB <ranges>                      a set of characters, hexadecimal code points A-B,C,.. (n: 0 .. 9)
 *    V <English> TAB <text>                  a value of the game's strings (a name, a title, the time of day)
 *    T <script> <offset> <CRC32> TAB <text>  the run of text of a converse script that starts at the offset (hexadecimal, as the CRC of its bytes)
 *  In a T text $P $N $G $T $Y $Z $0..$9 #0..#9 and '*' are the game's own; \n is a line break, \\ a backslash, \h .. \e a keyword's marks,
 *  \1{A|B} is A behind a character of the set 1, else B (neither form may hold '|' or '}'). The text of a look (0xF1) is a whole sentence.
 *
 *  book.txt (plan 137): B <n> <CRC32> TAB <text>  the text n (from 1) of book.dat, for one with these bytes; its <..> are the runes, '*' the page stops;
 *    an empty <> stands for the runes of the English text, the first for its first <..> and so on (the original's own text is kept out of the file)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 */

#include <map>
#include <string>
#include <utility>
#include <vector>

class Configuration;
class LangEngine;

class LangCatalog
{
 struct Text { uint32 crc; std::string text; };

 std::map<std::pair<uint32, uint32>, Text> texts; // (script, offset)
 std::map<std::string, std::string> values;
 std::map<uint32, std::map<std::string, std::string> > words; // [script]: a word as it is typed -> the game's; EVERY: for all scripts
 enum { EVERY = 0xFFFF }; // (no script has this number)
 std::vector<std::pair<uint32, uint32> > sets[10];
 std::map<uint32, Text> books; // plan 137, by the number
 std::map<std::string, std::string> scenes; // plan 137: "I <English>", "G <file> <picture> <row>"
 LangEngine *texts_of_engine; // plan 136: the engine's own texts (NULL: the language has none)

 public:

 LangCatalog() : texts_of_engine(NULL) { }
 ~LangCatalog();

 static bool directory(Configuration *config, std::string &dir); // data/lang/<language>; false: English
 static LangCatalog *create(Configuration *config);              // NULL: English, or the language has no texts

 const std::string *converse(uint32 script, uint32 at, const std::string &english) const; // NULL: none, or for other bytes
 const std::string &value(const std::string &english) const;     // as it is when there is none
 bool has_value(const std::string &english) const { return values.count(english) != 0; }
 bool in_set(int set, uint32 cp) const;
 bool choice(const std::string &text, size_t &at, uint32 before, std::string &out) const; // "\1{A|B}" at `at': A or B behind out, at: its '}'; false: none there
 bool book(uint32 n, const std::string &english, std::string &out) const; // plan 137 (false: none, or for other bytes)
 static LangCatalog *create_scenes(Configuration *config);       // plan 137: the opening's and the ending's texts alone (NULL: none)
 bool scene(const std::string &english, const std::string *put, std::string &out) const; // put: for its {s} or {n}; false: none
 bool picture(const std::string &place, std::string &out) const;                // "<file> <picture> <row>"
 LangEngine *engine() const { return texts_of_engine; }
 std::string typed_line(uint32 script, const std::string &line) const; // plan 135: a line typed in the language -> the English one the script reads

 protected:

 LangCatalog(const LangCatalog &);
 LangCatalog &operator=(const LangCatalog &);

 void load_other(const std::string &dir, const char *file, const char *variable); // (a file that need not be there)
 std::string plain(const std::string &text) const;                              // the marks read
 bool load(const std::string &filename);
 bool add(const std::string &key, const std::string &text);
};

#endif /* __LangCatalog_h__ */
