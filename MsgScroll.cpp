/*
 *  MsgScroll.cpp
 *  Nuvie
 *
 *  Created by Eric Fry on Thu Mar 13 2003.
 *  Copyright (c) 2003. All rights reserved.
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
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 *
 */
#include <algorithm>
#include <stdarg.h>
#include <string>
#include <ctype.h>
#include <iostream>

#include "nuvieDefs.h"
#include "Configuration.h"
#include "U6misc.h"
#include "FontManager.h"
#include "LangText.h"
#include "LangCatalog.h"
#include "LangEngine.h"
#include "InputMethod.h"
#include "Font.h"
#include "GamePalette.h"
#include "GUI.h"
#include "MsgScroll.h"
#include "MapWindow.h"
#include "ViewManager.h"
#include "Event.h"
#include "Converse.h"
#include "Game.h"
#include "ActorManager.h"
#include "Effect.h"
#include "Keys.h"
#include "U6UseCode.h"
#include "U6objects.h"
#include "U6ObjListBridge.h"

// MsgText Class
MsgText::MsgText()
{
 font = NULL;
 color = 0;
 zero_width_at = false;
}

MsgText::MsgText(std::string new_string, Font *f, bool zero_width_at)
 : zero_width_at(zero_width_at)
{
 s.assign(new_string);
 font = f;
 color = 0;
 if(font)
 {
   color = font->getDefaultColor();
 }
}

MsgText::~MsgText()
{
}

void MsgText::append(std::string new_string)
{
 s.append(new_string);
}

void MsgText::copy(MsgText *msg_text)
{
 s.assign(msg_text->s);
 font = msg_text->font;
 color = msg_text->color;
 zero_width_at = msg_text->zero_width_at;
 literal = msg_text->literal;
 utf8 = msg_text->utf8;
 drv = msg_text->drv;
}

uint32 MsgText::length()
{
	if(utf8)
		return LangText::cells(s);
	// [U6 orig] 0x17A84 stores the marker in ds:057D without taking a column.
	// 0x17901 advances ds:057A for each glyph; 0x175C1 tests the wrap.
	return s.length() - (zero_width_at ? std::count(s.begin(), s.end(), '@') : 0);
}

uint16 MsgText::getDisplayWidth()
{
	if(utf8)
		return font->getUtf8Width(s);
	if(!zero_width_at)
		return font->getStringWidth(s.c_str());

	uint16 width = 0;
	for(std::string::const_iterator i = s.begin(); i != s.end(); ++i)
		if(*i != '@')
			width += font->getCharWidth(*i);
	return width;
}

MsgLine::~MsgLine()
{
 std::list<MsgText *>::iterator iter;

 for(iter=text.begin(); iter != text.end(); iter++)
  {
   delete *iter;
  }
}

void MsgLine::append(MsgText *new_text)
{
 MsgText *msg_text = NULL;

 if(U6DrvBlock::on()) // [U6 orig] plan 115a: 0x148C6 for its characters
   {
    U6DrvBlock::text(new_text->color);
    new_text->drv.reset(new U6DrvBlock::State(U6DrvBlock::now()));
   }

 if(text.size() > 0)
    msg_text = text.back();

 if(msg_text && msg_text->font == new_text->font && msg_text->color == new_text->color
    && msg_text->zero_width_at == new_text->zero_width_at && msg_text->utf8 == new_text->utf8
    && (msg_text->drv == new_text->drv || (msg_text->drv && new_text->drv && *msg_text->drv == *new_text->drv)) // plan 115a
    && (new_text->utf8 ? new_text->length() : new_text->s.length()) == 1 && new_text->s[0] != ' ')
   msg_text->s.append(new_text->s);
 else
  {
   msg_text = new MsgText();
   msg_text->copy(new_text);
   text.push_back(msg_text);
  }

 total_length += new_text->length();

 return;
}

// remove the last char in the line.
void MsgLine::remove_char()
{
 MsgText *msg_text;

 if(text.empty())
   return;

 msg_text = text.back();
 if(msg_text->s.empty())
   return;

 if(msg_text->utf8 || !msg_text->zero_width_at || msg_text->s[msg_text->s.length() - 1] != '@')
   total_length--;
 msg_text->s.erase(msg_text->utf8 ? LangText::offset(msg_text->s, msg_text->length() - 1) : msg_text->s.length() - 1);

 if(msg_text->s.length() == 0)
   {
    text.pop_back();
    delete msg_text;
   }

 return;
}

void MsgLine::take_end(uint32 cols, std::list<MsgText *> &out)
{
 while(cols && !text.empty())
   {
    MsgText *t = text.back();
    const uint32 len = t->length();
    if(len <= cols)
      {
       text.pop_back();
       out.push_front(t);
       total_length -= len;
       cols -= len;
       continue;
      }
    size_t i = t->utf8 ? LangText::offset(t->s, len - cols) : t->s.length();
    for(uint32 k = 0; !t->utf8 && i > 0 && (k < cols || (t->zero_width_at && t->s[i - 1] == '@')); i--)
      if(!t->zero_width_at || t->s[i - 1] != '@')
        k++;
    MsgText *end = new MsgText();
    end->copy(t);
    end->s.erase(0, i);
    t->s.erase(i);
    out.push_front(end);
    total_length -= cols;
    cols = 0;
   }
}

uint32 MsgLine::length()
{
 return total_length;
}

// gets the MsgText object that contains the text at line position pos
MsgText *MsgLine::get_text_at_pos(uint16 pos, bool half_open)
{
 uint32 i;
 std::list<MsgText *>::iterator iter;

 if(pos > total_length)
   return NULL;

 for(i=0,iter=text.begin(); iter != text.end(); iter++)
  {
   i += (*iter)->length();
   if(half_open ? pos < i : pos <= i)
     return (*iter);
  }

 return NULL;
}

uint16 MsgLine::get_display_width()
{
  uint16 total_length = 0;
  std::list<MsgText *>::iterator iter;
  for(iter=text.begin();iter != text.end() ; iter++)
  {
    MsgText *token = *iter;

    total_length += token->getDisplayWidth();
  }
  return total_length;
}

// MsgScroll Class

void MsgScroll::init(Configuration *cfg, Font *f)
{
	font = f;

	config = cfg;
	config->value("config/GameType",game_type);

	input_char = 0;
	input_mode = false; // (plan 113a: never set before - a stale byte took the first keys)
	permit_input = NULL;
	permit_inputescape = false;
	just_displayed_prompt = false;
	screen_x = screen_y = 0;
	yes_no_only = false;
	aye_nay_only = false;
	numbers_only = false;
	input_escaped = false;
	input_keyboard_only = false;
	input_max_length = 0;
	scroll_updated = false;
	discard_whitespace = true;
	page_break = false;
	show_cursor = true;
	talking = false;
	autobreak = false;
	just_finished_page_break = false;
	u6_line_filled = 0;
	u6_word = 0;
	u6_wait_due = false;
	u6_held_line = NULL;
	u6_wait_defer = false;
	u6_input_filled = 0;
	using_target_cursor = false;
	keyword_highlight = true; // [U6 orig] ds:04A1 starts 1 (plan 113a)

	callback_target = NULL;
	callback_user_data = NULL;

	scrollback_height = MSGSCROLL_SCROLLBACK_HEIGHT;
  capitalise_next_letter = false;

  font_color = FONT_COLOR_U6_NORMAL;
  font_highlight_color = FONT_COLOR_U6_HIGHLIGHT;
  if(game_type!=NUVIE_GAME_U6)
  {
     font_color = FONT_COLOR_WOU_NORMAL;
     font_highlight_color = FONT_COLOR_WOU_HIGHLIGHT;
  }
}

bool MsgScroll::u6_plural = true; // [U6 orig] ds:049D starts 0001h (plan 109i-39)

MsgScroll::MsgScroll(Configuration *cfg, Font *f) : GUI_Widget(NULL, 0, 0, 0, 0)
{
 uint16 x, y;

 init(cfg, f);

 switch(game_type)
   {
    case NUVIE_GAME_MD : scroll_width = MSGSCROLL_MD_WIDTH;
                         scroll_height = MSGSCROLL_MD_HEIGHT;
                         x = 184;
                         y = 128;
                         break;

    case NUVIE_GAME_SE : scroll_width = MSGSCROLL_SE_WIDTH;
                         scroll_height = MSGSCROLL_SE_HEIGHT;
                         x = 184;
                         y = 128;
                         break;
    case NUVIE_GAME_U6 :
	default :
						 scroll_width = MSGSCROLL_U6_WIDTH;
                         scroll_height = MSGSCROLL_U6_HEIGHT;
                         x = 176;
                         y = 112;
                         break;
   }

 if(Game::get_game()->is_original_plus())
   x += Game::get_game()->get_game_width() - 320;

 uint16 x_off = Game::get_game()->get_game_x_offset();
 uint16 y_off = Game::get_game()->get_game_y_offset();

 GUI_Widget::Init(NULL, x+x_off, y+y_off, scroll_width * 8, scroll_height * 8);

 cursor_char = 0;
 cursor_x = 0;
 cursor_y = scroll_height-1;
 line_count = 0;

 cursor_wait = 0;

 display_pos = 0;
 
 bg_color = Game::get_game()->get_palette()->get_bg_color();

 capitalise_next_letter = false;

 left_margin = 0;

 add_new_line();
}

MsgScroll::~MsgScroll()
{
 lang_read_abort();
 lang_text_end();
 delete lang_method;
 std::list<MsgLine *>::iterator msg_line;
 std::list<MsgText *>::iterator msg_text;

 // delete the scroll buffer
 for(msg_line = msg_buf.begin(); msg_line != msg_buf.end(); msg_line++)
   delete *msg_line;

 // delete the holding buffer
 for(msg_text = holding_buffer.begin(); msg_text != holding_buffer.end(); msg_text++)
   delete *msg_text;

}

bool MsgScroll::init(char *player_name)
{
 std::string prompt_string;

 prompt_string.append(player_name);
 if(game_type==NUVIE_GAME_U6)
 {
   prompt_string.append(":\n");
 }

 prompt_string.append(">");

 if(set_prompt((char *)prompt_string.c_str(),font) == false)
   return false;

 set_input_mode(false);

 return true;
}

void MsgScroll::set_scroll_dimensions(uint16 w, uint16 h)
{
  scroll_width = w;
  scroll_height = h;

  cursor_char = 0;
  cursor_x = 0;
  cursor_y = scroll_height-1;
  line_count = 0;

  cursor_wait = 0;

  display_pos = 0;
}

int MsgScroll::printf(std::string format, ...)
{

  va_list ap;
  int printed=0;
  static size_t bufsize=128; // will be resized if needed
  static char * buffer=(char *) malloc(bufsize); // static so we don't have to reallocate all the time.
  
  while(1) {
    if (buffer==NULL) {
      DEBUG(0,LEVEL_ALERT,"MsgScroll::printf: Couldn't allocate %d bytes for buffer\n",bufsize);
      /* try to shrink the buffer to at least have a change next time,
       * but if we're low on memory probably have worse issues...
       */
      bufsize>>=1;
      buffer=(char *) malloc(bufsize); // no need to check now.
      /*
       * We don't retry, or if we need e.g. 4 bytes for the format and
       * there's only 3 available, we'd grow and shrink forever.
       */
      return printed;
    }

    /* try formatting */
    va_start(ap,format);
    printed=vsnprintf(buffer,bufsize,format.c_str(),ap);
    va_end(ap);

    if (printed<0) {
      DEBUG(0,LEVEL_ERROR,"MsgScroll::printf: vsnprintf returned < 0: either output error or glibc < 2.1\n");
      free(buffer);
      bufsize*=2; // In case of an output error, we'll just keep doubling until the malloc fails.
      buffer=(char *) malloc(bufsize); // if this fails, will be caught later on
      /* try again */
      continue;
    } else if ((size_t)printed>=bufsize) {
      DEBUG(0,LEVEL_DEBUGGING,"MsgScroll::printf: needed buffer of %d bytes, only had %d bytes.\n",printed+1,bufsize);
      bufsize=printed+1; //this should be enough
      free(buffer);
      buffer=(char *) malloc(bufsize); // if this fails, will be caught later on
      /* try again */
      continue;
    }
    /* if we're here, formatting probably worked. We can stop looping */
    break;
  }
  /* use the string */
  display_string(buffer);

  return printed;
}

void MsgScroll::display_fmt_string(const char *format, ...)
{
	char buf[1024];
	memset(buf, 0, 1024);
	va_list args;
	va_start(args, format);
	vsnprintf(buf, 1024, format, args);
	va_end(args);

	display_string(buf);
}

void MsgScroll::display_string(std::string s, uint16 length, uint8 lang_num)
{

}

void MsgScroll::display_string(std::string s, bool include_on_map_window)
{
 display_string(s,font, include_on_map_window);
}

void MsgScroll::display_string(std::string s, uint8 color, bool include_on_map_window)
{
  display_string(s,font, color, include_on_map_window);
}

void MsgScroll::display_string(std::string s, Font *f, bool include_on_map_window)
{
  display_string(s,f,font_color,include_on_map_window);
}

void MsgScroll::display_u6_converse_text(std::string s)
{
	display_string(s, font, font_color, MSGSCROLL_NO_MAP_DISPLAY, true);
}

void MsgScroll::display_string(std::string s, Font *f, uint8 color, bool include_on_map_window, bool zero_width_at)
{
  MsgText *msg_text;

 if(s.empty())
   return;
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && s.find_first_not_of('\n') != std::string::npos)
   U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::GLYPH); // plan 113s S3c-1: 0x15592's 0x148C6
 // [U6 orig] plan 109 §513 C3-1b: while a refused raw page turn leaves 0xB6BE the current window, 0x1753A puts the text
 // there - on the panel, not in the message window
 if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style() && Game::get_game()->get_view_manager()
    && Game::get_game()->get_view_manager()->u6_window == 0xB6BE)
   {
    if(getenv("U6_SCROLL_TRACE")) // (test only: one line, '\\' and LF escaped)
      {
       std::string e;
       for(size_t k = 0; k < s.size(); k++) { if(s[k] == '\\') e += "\\\\"; else if(s[k] == '\n') e += "\\n"; else e += s[k]; }
       fprintf(stderr, "U6PANELTEXT %s\n", e.c_str());
      }
    Game::get_game()->get_view_manager()->u6_ptext_feed(s, prompt_text);
    return;
   }
 // [U6 orig] plan 113a: 0x17C42 - the colour is chosen as a word is printed, only while ds:04A1 (Ctrl-H, "Help on!") is set
 if(!keyword_highlight && Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->is_new_style())
   {
    s.erase(std::remove(s.begin(), s.end(), '@'), s.end());
    if(s.empty())
      return;
   }
 if(getenv("U6_SCROLL_TRACE"))   // plan 109 §428 (test only): the scroll's text in the native log
   fprintf(stderr, "U6SCROLL %s\n", s.c_str());

 if(f == NULL)
   f = font;
 if(prompt_text)
   lang_prompt_name(s);
 if(lang_engine_text(s, f, color, zero_width_at)) // plan 136
   return;

 msg_text = new MsgText(s, f, zero_width_at);
 msg_text->color = color;
 msg_text->literal = prompt_text;
 fprintf(stdout,"%s",msg_text->s.c_str());
 fflush(stdout);

 holding_buffer.push_back(msg_text);

 process_holding_buffer();

}

/* Not while the panel takes the text (0xB6BE), nor while an altered instruction of the original's text output waits for the letters
 * it would print (plan 113s S3c-4b): those need the English text. */
bool MsgScroll::utf8_ready()
{
 if(game_type != NUVIE_GAME_U6)
   return true;
 ViewManager *vm = Game::get_game()->get_view_manager();
 return !(!Game::get_game()->is_new_style() && vm && vm->u6_window == 0xB6BE) && !U6ObjListBridge::get()->code_waits(U6ObjListBridge::CodeFate::TEXT);
}

/* Plan 133: translated text. A keyword (MARK_ON .. MARK_OFF) is a text of its own in the highlight colour, so a line break leaves its colour
 * alone; the marks themselves are not kept. */
bool MsgScroll::display_utf8(const std::string &text, const char *english)
{
 const std::string s = LangText::valid(text);
 if(!utf8_ready())
   return false;
 if(game_type == NUVIE_GAME_U6 && s.find_first_not_of('\n') != std::string::npos)
   U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::GLYPH); // (as display_string)
 if(getenv("U6_SCROLL_TRACE")) // (test only)
   {
    if(english)
      fprintf(stderr, "U6SCROLL %s\n", english);
    fprintf(stderr, "U6SCROLL-UTF8 %s\n", s.c_str());
   }
 lang_text_end();
 utf8_draw(s);
 return true;
}

void MsgScroll::display_english(const std::string &s)
{
 lang_plain = true;
 display_string(s, font, font_color, true, true); // ([U6 orig] 0x17A84: '@' takes no column)
 lang_plain = false;
}

void MsgScroll::utf8_draw(const std::string &s)
{
 bool on = false;
 for(size_t i = 0; i < s.length();)
   {
    if(s[i] == LangText::MARK_ON || s[i] == LangText::MARK_OFF)
      {
       on = s[i++] == LangText::MARK_ON;
       continue;
      }
    const char marks[] = { LangText::MARK_ON, LangText::MARK_OFF, '\0' };
    size_t e = s.find_first_of(marks, i);
    if(e == std::string::npos)
      e = s.length();
    MsgText *msg_text = new MsgText(s.substr(i, e - i), font);
    msg_text->color = on && keyword_highlight ? font_highlight_color : font_color;
    msg_text->utf8 = true;
    holding_buffer.push_back(msg_text);
    i = e;
   }

 process_holding_buffer();
}

MsgScroll::LangState MsgScroll::lang_window_state()
{
 LangState s;
 s.line = msg_buf.empty() ? NULL : msg_buf.back();
 s.length = s.line ? s.line->length() : 0;
 s.word = u6_word;
 s.lines = u6_lines;
 s.line_count = line_count;
 s.display_pos = display_pos;
 s.filled = u6_line_filled;
 s.wait_due = u6_wait_due;
 s.capitalise = capitalise_next_letter;
 s.page_break = page_break;
 s.just_finished = just_finished_page_break;
 return s;
}

std::string MsgScroll::lang_count(bool from_here)
{
 static LangState f;
 const LangState s = lang_window_state();
 if(from_here)
   f = s;
 char b[120];
 snprintf(b, sizeof(b), "word %u lines %u count %d filled %d due %d capital %d break %d length %u top %d finished %d", s.word, s.lines - f.lines, s.line_count - f.line_count, s.filled, s.wait_due, s.capitalise, s.page_break, s.length, (int)msg_buf.size() - s.display_pos, s.just_finished);
 return b;
}

void MsgScroll::lang_text_end()
{
 lang_text.open = false;
 for(; !lang_text.text.empty(); lang_text.text.pop_front())
   delete lang_text.text.front();
 for(; !lang_text.full_text.empty(); lang_text.full_text.pop_front())
   delete lang_text.full_text.front();
 lang_text.full = NULL;
}

/* a line as it was */
static void lang_put_back(MsgLine *line, const std::list<MsgText *> &text)
{
 for(; !line->text.empty(); line->text.pop_front())
   delete line->text.front();
 line->total_length = 0;
 for(std::list<MsgText *>::const_iterator t = text.begin(); t != text.end(); ++t)
   {
    line->text.push_back(new MsgText(**t));
    line->total_length += (*t)->length();
   }
}

/* The sentence off the window again: the lines behind the one it began on, and that line as it was - a word that began in front of the sentence
 * may have moved to the next line with it, so taking characters away is not enough. False: not there any more (nothing done). */
bool MsgScroll::lang_take_back()
{
 if(lang_text.queued)
   {
    for(; holding_buffer.size() > lang_text.held; holding_buffer.pop_back())
      delete holding_buffer.back();
    return true;
   }
 MsgLine *line = lang_text.from.line;
 if(std::find(msg_buf.begin(), msg_buf.end(), line) == msg_buf.end()
    || (lang_text.full && std::find(msg_buf.begin(), msg_buf.end(), lang_text.full) == msg_buf.end()))
   return false;
 for(; msg_buf.back() != line; msg_buf.pop_back())
   {
    if(msg_buf.back() == u6_held_line)
      u6_held_line = NULL;
    if(msg_buf.back() == u6_input_line)
      u6_input_line = NULL;
    delete msg_buf.back();
   }
 lang_put_back(line, lang_text.text);
 if(lang_text.full)
   lang_put_back(lang_text.full, lang_text.full_text);
 u6_word = lang_text.from.word;
 u6_lines = lang_text.from.lines;
 line_count = lang_text.from.line_count;
 display_pos = lang_text.from.display_pos;
 if(display_pos > 0 && msg_buf.size() < (uint32)display_pos + scroll_height) // (the oldest line left meanwhile)
   display_pos = msg_buf.size() > scroll_height ? msg_buf.size() - scroll_height : 0;
 u6_line_filled = lang_text.from.filled;
 u6_wait_due = lang_text.from.wait_due;
 capitalise_next_letter = lang_text.from.capitalise;
 just_finished_page_break = lang_text.from.just_finished;
 scroll_updated = true;
 return true;
}

/* The name in front of the prompt, printed in the translation's language and taken off the prompt */
void MsgScroll::lang_prompt_name(std::string &s)
{
 const size_t end = s.find(":\n>");
 if(game_type != NUVIE_GAME_U6 || end == std::string::npos || Game::get_game()->is_new_style() || U6DrvBlock::on() || !utf8_ready())
   return;
 const std::string english = s.substr(0, end), name = Game::get_game()->get_view_manager()->lang_panel_text(english, true);
 if(name == english || name.find_first_of("\t<>*@`") != std::string::npos)
   return;
 utf8_draw(name);
 s.erase(0, end);
}

/* Plan 136: a piece of the engine's own texts, translated. False: shown as ever (English, or a text of another kind). */
bool MsgScroll::lang_engine_text(const std::string &s, Font *f, uint8 color, bool zero_width_at)
{
 Game *game = Game::get_game();
 LangEngine *engine = game->lang_engine();

 if(engine == NULL)
   return false;
 if(lang_plain || game->is_new_style() || game->get_scroll() != this || f != font || is_garg_font() || color != font_color || zero_width_at || prompt_text
    || U6DrvBlock::on() || !utf8_ready() || s.find_first_of("\t<>*@") != std::string::npos)
   {
    lang_text_end();
    return false;
   }

 LangSentence &l = lang_text;
 const bool goes_on = l.open && (l.queued ? holding_buffer.size() > l.held : holding_buffer.empty()) && lang_window_state() == l.to;
 if(!goes_on)
   {
    lang_text_end();
    l.english.clear();
    l.raw.clear();
    l.shown.clear();
    l.cuts.clear();
    l.from = lang_window_state();
    l.held = holding_buffer.size();
    l.queued = page_break;
    l.before = 0;
    if(l.held)
      l.before = LangText::last(holding_buffer.back()->s);
    else if(l.from.line && l.from.filled && l.from.length == 0 && msg_buf.size() > 1)
      {
       l.full = *++msg_buf.rbegin();
       for(std::list<MsgText *>::const_iterator t = l.full->text.begin(); t != l.full->text.end(); ++t)
         {
          l.full_text.push_back(new MsgText(**t));
          l.before = LangText::last((*t)->s);
         }
      }
    else if(l.from.line)
      for(std::list<MsgText *>::const_iterator t = l.from.line->text.begin(); t != l.from.line->text.end(); ++t)
        {
         l.text.push_back(new MsgText(**t));
         l.before = LangText::last((*t)->s);
        }
   }
 for(size_t i = 0; i < s.length(); i++)
   if(s[i] != '`') // (its capital letter is the English text's)
     l.english += s[i];
 l.raw += s;
 l.cuts.push_back(l.english.length());

 size_t tail;
 std::string text = LangText::valid(engine->translate(l.english, l.cuts, l.before, tail));
 const bool ended = s[s.length() - 1] == '\n';
 if(l.english.find_first_not_of(" \n", tail) != std::string::npos && (ended || tail == 0))
   text = l.raw; // (a line in two languages is worse than an English one)
 if(getenv("U6_SCROLL_TRACE")) // (test only)
   fprintf(stderr, "U6SCROLL-LANG%s %s\n", text == l.raw ? "=" : "", text.c_str());
 fprintf(stdout, "%s", s.c_str());
 fflush(stdout);

 bool kept = true;
 if(goes_on && text.compare(0, l.shown.length(), l.shown) == 0 && l.shown.find(LangText::MARK_ON) == std::string::npos)
   utf8_draw(text.substr(l.shown.length()));
 else if(!goes_on || (kept = lang_take_back()))
   utf8_draw(text);
 else // (the line it began on is gone)
   utf8_draw(s);
 l.shown = text;
 l.to = lang_window_state();
 l.open = kept && !ended && l.from.line && (l.queued ? holding_buffer.size() > l.held : !page_break && holding_buffer.empty());
 if(!l.open)
   lang_text_end();
 return true;
}

// process text tokens till we either run out or hit a page break.

 void MsgScroll::process_holding_buffer()
 {
  MsgText *token;

  if(!page_break)
    {
     token = holding_buffer_get_token();

     for( ; token != NULL && !page_break; )
       {
        parse_token(token);
        delete token;
        scroll_updated = true;

        if(!page_break)
          token = holding_buffer_get_token();
       }
    }
 }

 MsgText *MsgScroll::holding_buffer_get_token()
 {
  MsgText *input, *token;
  int i;

  if(holding_buffer.empty())
    return NULL;

  input = holding_buffer.front();

  const bool u6_orig = game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style();
  if(input->font == NULL)
    {
     // [U6 orig] plan 125: a read (0x163BF) sets the count back; the advance of a line full before it is still to come (made here already)
     if(!u6_orig)
       u6_line_filled = 0;
     line_count = u6_line_filled ? 1 : 0;
     u6_wait_due = false;
     holding_buffer.pop_front();
     delete input;
     return NULL;
    }

  // [U6 orig] plan 125: 0x175D6-0x17653 - a full line's advance is counted, and the page's wait made, as the next character comes: not for a
  // '*' (its read sets the count back), nor for a font / case mark
  if(u6_wait_due)
    {
     const char c = input->s[0];
     if(!autobreak)
       u6_wait_due = false;
     else if(input->literal || !(c == '*' || c == '\t' || c == '`' || c == '<' || (c == '>' && !U6ObjListBridge::get()->code_gt_letter())))
       {
        u6_wait_due = false;
        u6_talk_latch_take(); // (as in add_new_line)
        set_page_break();
        if(msg_buf.size() > 1)
          u6_held_line = *++msg_buf.rbegin(); // (the full line: the empty one after it is there already)
        scroll_updated = true;
        return NULL;
       }
    }

  // plan 113s S3c-4: 0x17A62's altered table - '>' is a letter
  i = input->s.find_first_of(U6ObjListBridge::get()->code_gt_letter() ? " \t\n*<`" : " \t\n*<>`",0);
  if(i == 0) i++;

  if(i == -1)
    i = input->s.length();
  // [U6 orig] plan 125: 0x176F7 - a line may break after a '-' too (a rune is 0xAD, 0x175B5)
  if(u6_orig && !input->literal && !is_garg_font())
    {
     const size_t j = input->s.find('-');
     if(j != std::string::npos && (int)j < i)
       i = (int)j + 1;
    }

  if(i > 0)
   {
    token = new MsgText(input->s.substr(0,i), font, input->zero_width_at);
    token->color = input->color;
    token->literal = input->literal;
    token->utf8 = input->utf8;
	input->s.erase(0,i);
	if(input->s.length() == 0)
	  {
	   holding_buffer.pop_front();
	   delete input;
	  }
	return token;
   }

  return NULL;
 }

bool MsgScroll::can_fit_token_on_msgline(MsgLine *msg_line, MsgText *token)
{
  if(msg_line->total_length + token->length() > scroll_width)
  {
    return false; //token doesn't fit on the current line.
  }

  return true;
}

bool MsgScroll::parse_token(MsgText *token)
{
 MsgLine *msg_line = NULL;
 const bool u6_orig = game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style();
 uint8 filled = 0;

 // plan 113s S3c-4: 0x17A13's table without '>'; '<' whose altered handler leaves the font (0x17AB6)
 const bool plain = u6_orig && token->literal;
 const bool gt_letter = u6_orig && token->s[0] == '>' && U6ObjListBridge::get()->code_gt_letter();
 const bool lt_kept = u6_orig && U6ObjListBridge::get()->code_lt_kept();
 if(u6_orig && !plain && !token->utf8 && U6ObjListBridge::get()->code_waits(U6ObjListBridge::CodeFate::TEXT))   // S3c-4b
   for(size_t k = 0; k < token->s.length(); k++) if(token->s[k] != '\t') U6ObjListBridge::get()->code_text((uint8)token->s[k]);
 // [U6 orig] 0x17AC1 prints nothing without a '<' before it either
 // [U6 orig] 0x17AB6 / 0x17AC1..: a font / case mark prints nothing - the full line and the wait before it stay as they were
 if(u6_orig && !plain && (token->s[0] == '\t' || token->s[0] == '`' || token->s[0] == '<' || (token->s[0] == '>' && !gt_letter)))
 {
   if(token->s[0] == '\t')
     set_autobreak(false);
   else if(token->s[0] == '`')
     capitalise_next_letter = true;
   else if(token->s[0] == '<' && lt_kept)
     U6ObjListBridge::get()->code_rune();
   else
     set_font(token->s[0] == '<' ? NUVIE_FONT_GARG : NUVIE_FONT_NORMAL);
   return true;
 }

 if (!msg_buf.empty())
   msg_line = msg_buf.back(); // retrieve the last line from the scroll buffer.

 switch(plain && token->s[0] != '\n' ? 'a' : token->s[0])
   {
    // [U6 orig] 0x1753A: a newline after a line just filled (a '*' between or not) is that line's one advance - already made here
    case '\n' :  if(!(u6_orig && u6_line_filled && msg_line && msg_line->total_length == 0))
                   add_new_line();
                 u6_word = 0;
                 break;

    case '\t' :  set_autobreak(false);
                 break;

    case '`'  :  capitalise_next_letter = true;
                 break;

    case '<'  :  set_font(NUVIE_FONT_GARG); // runic / gargoyle font
                 break;

    case '>'  :  if(is_garg_font() && !gt_letter)
                    {
                     set_font(NUVIE_FONT_NORMAL); // english font
                     break;
                    }
                  // Note fall through. ;-) We fall through if we haven't already seen a '<' char

    default   :
    // [U6 orig] plan 125: 0x17698-0x17818 - the line is broken as a character comes with the line full: at the last space or behind the last
    // '-' of what is not flushed yet, so a word printed in pieces moves whole; one that fills the row from its start is cut at the width
    if(u6_orig && !plain && token->s[0] != ' ' && token->s[0] != '*' && msg_line)
    {
      if(capitalise_next_letter)
      {
        if(!token->utf8 || (uint8)token->s[0] < 0x80)
          token->s[0] = toupper(token->s[0]);
        capitalise_next_letter = false;
      }
      std::list<MsgText *> word;
      MsgLine *from = msg_line;
      if(u6_line_filled && msg_line->total_length == 0 && msg_buf.size() > 1)
      {
        std::list<MsgLine *>::iterator prev = msg_buf.end();
        --prev; --prev;
        from = *prev;
      }
      const bool full = from != msg_line;
      if(full || !can_fit_token_on_msgline(msg_line, token))
      {
        const bool inside = u6_word < from->total_length;
        if(inside)
          from->take_end(u6_word, word);
        else if(full)
          u6_word = 0; // (cut at the width)
        if(!full && inside)
          msg_line = add_new_line();
        for(; !word.empty(); word.pop_front())
        {
          msg_line->total_length += word.front()->length();
          msg_line->text.push_back(word.front());
        }
        while(!can_fit_token_on_msgline(msg_line, token))
        {
          size_t k = 0;
          if(token->utf8)
            k = LangText::offset(token->s, scroll_width - msg_line->total_length);
          else for(uint32 room = scroll_width - msg_line->total_length; k < token->s.length(); k++)
            if(!(token->zero_width_at && token->s[k] == '@') && room-- == 0)
              break;
          if(k)
          {
            MsgText part;
            part.copy(token);
            part.s.erase(k);
            token->s.erase(0, k);
            msg_line->append(&part);
          }
          msg_line = add_new_line();
          u6_word = 0;
        }
      }
    }
    if(msg_line)
    {
      if(can_fit_token_on_msgline(msg_line, token) == false) // the token is to big for the current line
      {
        msg_line = add_new_line();
        if(u6_orig && token->s[0] == '*')
          u6_line_filled = 1; // (outside a talk the full line's advance is made here)
      }
      // This adds extra newlines. (SB-X)
      //                 if(msg_line->total_length + token->length() == scroll_width) //we add a new line but write to the old line.
      //                    add_new_line();

      if(msg_line->total_length == 0 && token->s[0] == ' ' && discard_whitespace && !(plain && u6_line_input())) // (plan 123: 0x15592 shows a typed one)
      // discard whitespace at the start of a line.
      {
        u6_line_filled = 0; // ([U6 orig] the space took the full line's advance)
        u6_word = 0;
        return true;
      }
    }
    if(token->s[0] == '*' && !plain)
    {
      // [U6 orig] plan 109 §513 W6-1b-6b-4a: a talk's '*' (text: 0x17A13 case 0x2A; the opcode 0xCB: 0x201EB case 203 at
      // 0x2058D) is 0x1753A(-1), 04D4 = 1, one 0x17099 read whatever it returns - a latch left by 0xA9 returns 0x8E there:
      // the wait ends at once (the latch used)
      filled = u6_line_filled ? 1 : 0; // (-1 leaves the line full)
      u6_word = 0;
      if(u6_talk_latch_take())
        ;
      // [U6 orig] plan 109 C55: 0x17A8D reads a key whatever came before, an automatic wait (0x1753A) too - but that one is not
      // made for a line only just full (0x17608: -1): u6_wait_due, dropped here
      else if(just_finished_page_break == false || u6_orig) //we don't want to add another break if we've only just completed an autobreak
      {
        set_page_break();
        u6_break_explicit = true;
        u6_wait_due = false;
        if(u6_orig)
          line_count = u6_line_filled ? 1 : 0; // (0x163BF: the read sets B729 = 10, the automatic wait leaves 9)
      }
    }
    else
    {
      if(capitalise_next_letter)
      {
        if(!token->utf8 || (uint8)token->s[0] < 0x80)
          token->s[0] = toupper(token->s[0]);
        capitalise_next_letter = false;
      }

      if(msg_line == NULL)
      {
        msg_line = add_new_line();
      }

      add_token(token);
      if(msg_line->total_length == scroll_width // add another line for cursor.
          && (talking || Game::get_game()->get_event()->get_mode() == INPUT_MODE
              || Game::get_game()->get_event()->get_mode() == KEYINPUT_MODE))
      {
        u6_wait_defer = u6_orig;
        msg_line = add_new_line();
        u6_wait_defer = false;
        filled = 1;
      }
      if(u6_orig && !plain && token->s[0] != ' ' && !(token->s[token->s.length() - 1] == '-' && !is_garg_font()))
        u6_word = u6_word + token->length();
      else
        u6_word = 0;
    }
    break;
   }

if(msg_buf.size() > scroll_height)
   display_pos = msg_buf.size() - scroll_height;
 just_finished_page_break = false;
 u6_line_filled = filled;
 just_displayed_prompt = false;
 return true;
}

void MsgScroll::add_token(MsgText *token)
{
	msg_buf.back()->append(token);
}

bool MsgScroll::remove_char()
{
 MsgLine *msg_line;

 u6_line_filled = 0;
 u6_word = 0;
 msg_line = msg_buf.back(); // retrieve the last line from the scroll buffer.
 msg_line->remove_char();

 if(msg_line->text.empty()) // remove empty line from scroll buffer
   {
    if(msg_line == u6_held_line)
      u6_held_line = NULL;
    msg_buf.pop_back();
    delete msg_line;
   }

 return true;
}

void MsgScroll::set_font(uint8 font_type)
{
	font = Game::get_game()->get_font_manager()->get_font(font_type); // 0 = normal english; 1 = runic / gargoyle font
}

bool MsgScroll::is_garg_font()
{
	return (font == Game::get_game()->get_font_manager()->get_font(NUVIE_FONT_GARG));
}

void MsgScroll::clear_scroll()
{
	std::list<MsgLine *>::iterator iter;

	for(iter=msg_buf.begin();iter !=msg_buf.end();iter++)
	{
		MsgLine *line = *iter;
		delete line;
	}

	msg_buf.clear();
	u6_input_line = NULL;
	line_count = 0;
	u6_line_filled = 0;
	u6_word = 0;
	u6_wait_due = false;
	u6_held_line = NULL;
  display_pos=0;
  scroll_updated = true;
	add_new_line();
}

void MsgScroll::delete_front_line()
{
	MsgLine* msg_line_front = msg_buf.front();
	msg_buf.pop_front();
	if(msg_line_front == u6_input_line)
		u6_input_line = NULL;
	if(msg_line_front == u6_held_line)
		u6_held_line = NULL;
	delete msg_line_front;
}

std::string MsgScroll::u6_test_line(int back)
{
 std::string r;
 std::list<MsgLine *>::reverse_iterator l = msg_buf.rbegin();
 for(; back > 0 && l != msg_buf.rend(); back--) l++;
 if(l == msg_buf.rend()) return r;
 for(std::list<MsgText *>::iterator t = (*l)->text.begin(); t != (*l)->text.end(); t++)
   for(size_t k = 0; k < (*t)->s.length(); k++)
     {
      char b[8];
      const uint8 c = (uint8)(*t)->s[k];
      snprintf(b, sizeof(b), "%02X ", (*t)->font == Game::get_game()->get_font_manager()->get_font(NUVIE_FONT_GARG) && c > 0x20 ? c | 0x80 : c);
      r += b;
     }
 return r;
}

bool MsgScroll::u6_window_style()
{
 return game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style();
}

/* [U6 orig] plan 126: 0x175ED-0x17653 - an automatic page's wait comes before the full line is drawn: until the key the window shows the lines
 * before it and an empty row, the cursor (0x154AE) in the row's first cell */
uint32 MsgScroll::u6_shown_lines(uint32 &from)
{
 from = display_pos;
 if(!page_break || u6_break_explicit || u6_held_line == NULL || !u6_window_style())
   return msg_buf.size();
 uint32 k = 0;
 for(std::list<MsgLine *>::iterator l = msg_buf.begin(); l != msg_buf.end() && *l != u6_held_line; l++) k++;
 const uint32 top = k + 1 > scroll_height ? k + 1 - scroll_height : 0;
 if(from > top)
   from = top;
 return k;
}

int MsgScroll::u6_cell_char(uint16 col, uint16 row)
{
 uint32 from;
 if(u6_shown_lines(from) <= from + row) return 0;
 std::list<MsgLine *>::iterator l = msg_buf.begin();
 for(uint32 i = 0; i < from + row && l != msg_buf.end(); i++) l++;
 if(l == msg_buf.end()) return 0;
 uint32 at = 0;
 for(std::list<MsgText *>::iterator t = (*l)->text.begin(); t != (*l)->text.end(); t++)
   {
    if((*t)->utf8)
      {
       uint32 cp;
       for(size_t k = 0; k < (*t)->s.length();)
         {
          k += LangText::next((*t)->s, k, cp);
          if(at++ == col) return cp < 0x80 ? cp : 0; // (none of the original's characters)
         }
       continue;
      }
    for(size_t k = 0; k < (*t)->s.length(); k++)
      if(!((*t)->zero_width_at && (*t)->s[k] == '@') && at++ == col) return (uint8)(*t)->s[k];
   }
 return 0;
}

MsgLine *MsgScroll::add_new_line()
{
 u6_lines++;
 MsgLine *msg_line = new MsgLine();
 MsgLine *last_line = msg_buf.empty() ? NULL : msg_buf.back();
 msg_buf.push_back(msg_line);
 line_count++;

 if(msg_buf.size() > scrollback_height)
 {
   delete_front_line();
 }

 if(autobreak && line_count > scroll_height - 1 && u6_wait_defer)
   u6_wait_due = true;
 else if(autobreak && line_count > scroll_height - 1)
 {
     // [U6 orig] plan 109 §513 W6-1b-6b-4a: the automatic break's read (0x1753A, 1753A.c 46-49) takes only space / CR /
     // ESC / 0x8F - a latch's 0x8E is read and refused there: the latch used, the break stays
     u6_talk_latch_take();
     set_page_break();
     u6_held_line = last_line; // [U6 orig] plan 126: 0x175ED..0x17653 - the wait comes before this line is drawn
 }

 return msg_line;
}

bool MsgScroll::set_prompt(const char *new_prompt, Font *f)
{

 prompt.s.assign(new_prompt);
 prompt.font = f;

 return true;
}

void MsgScroll::display_prompt()
{
 if(!talking && !just_displayed_prompt)
  { 
 //line_count = 0;
	   prompt_text = true;
	   display_string(prompt.s, prompt.font, MSGSCROLL_NO_MAP_DISPLAY);
	   prompt_text = false;
 //line_count = 0;

   clear_page_break();
   just_displayed_prompt = true;
   u6_prompt_due = false;
  }
}

void MsgScroll::command_prompt()
{
 if(u6_window_style())
   {
    u6_prompt_due = true;
    ActorManager *am = Game::get_game()->get_actor_manager();
    if(am) am->startActors(); // 0x145FD: 0x2AB7A after every command (Event::u6_turn_wait: once it is over)
    return;
   }
 display_string("\n");
 display_prompt();
}

bool MsgScroll::u6_prompt_show()
{
 if(!u6_prompt_due || talking || input_mode || page_break)
   return false;
 u6_prompt_due = false;
 display_string("\n");
 display_prompt();
 return true;
}

void MsgScroll::display_converse_prompt()
{
  display_string("\nyou say:", MSGSCROLL_NO_MAP_DISPLAY);
}

void MsgScroll::set_keyword_highlight(bool state)
{
 keyword_highlight = state;
}

void MsgScroll::set_permitted_input(const char *allowed)
{
	permit_input = allowed;
	if(permit_input) {
		if(strcmp(permit_input, "yn") == 0)
			yes_no_only = true;
		else if(strncmp(permit_input, "0123456789", strlen(permit_input)) == 0)
			numbers_only = true;
		else if(game_type == NUVIE_GAME_U6 && strcmp(permit_input, "ayn") == 0) // Heftimus npc 47
			aye_nay_only = true;
	}
}

void MsgScroll::clear_permitted_input()
{
	permit_input = NULL;
	yes_no_only = false;
	numbers_only = false;
	aye_nay_only = false;
}

void MsgScroll::set_input_mode(bool state, const char *allowed, bool can_escape, bool use_target_cursor, bool set_numbers_only_to_true)
{
 bool do_callback = false;

 if(lang_reading)
   lang_read_end(!state && !input_escaped); // (plan 135: the English line into input_buf; SDL's text input as before - ahead of the callback below)
 input_keyboard_only = false; // first: a callback below may open new input and set it again
 input_max_length = 0;
 // (a key's own line, once it is echoed, is counted: 0x163BF was before it)
 const bool u6_key_read = !state && input_mode && !u6_line_reader && game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style();
 const uint16 u6_key_lines = line_count;
 input_mode = state;
 // [U6 orig] plan 125: a line full before a read stays so through it (0x1753A(-1)): the next LF is that line's one advance. A typed line
 // ends where 0x15592 left the cursor
 const bool u6_orig = game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style();
 if(!u6_orig || (!state && u6_line_reader && !input_escaped && input_buf.length()))
   u6_line_filled = 0;
 u6_word = 0;
 u6_line_reader = state && allowed == NULL; // [U6 orig] plan 109 §513 W6-1b-0
 u6_key_wait = false;
 clear_permitted_input();
 permit_inputescape = can_escape;
 using_target_cursor = use_target_cursor;
 if(set_numbers_only_to_true)
   numbers_only = true;

 line_count = 0;

 clear_page_break();
 if(u6_key_read && !page_break)
   line_count = u6_key_lines;

 if(input_mode == true)
 {
   input_escaped = false;
   u6_line_mark();
   u6_input_panel = false;
   memset(u6_ed_set, 0, sizeof(u6_ed_set)); // plan 109 §513 2b C3c: a new read's edit image (kept after the input closes)
   if(Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_ptext_diverting() && !Game::get_game()->is_new_style())
     {
      if(getenv("U6_SCROLL_TRACE")) fprintf(stderr, "U6PANELFLUSH\n"); // (test only)
      Game::get_game()->get_view_manager()->u6_ptext.put(-1); // [U6 orig] plan 109 §513 C3-1b: 0x1737A's flush before the echo
      u6_input_panel = true;
      Game::get_game()->get_view_manager()->u6_ptext_input = true;  // (stage 3d: the input waits - 0x154AE)
      Game::get_game()->get_view_manager()->u6_ptext_poll();
     }
   if(allowed && strlen(allowed))
      set_permitted_input(allowed);
   //FIXME SDL2 SDL_EnableUNICODE(1); // allow character translation
   input_buf.erase(0,input_buf.length());
 }
 else
 {
   if(Game::get_game()->get_view_manager())
     {
      ViewManager *vm = Game::get_game()->get_view_manager();
      // (plan 109 §513 C3-1b stage 3d: the closing key's 0x154AE space - Enter / an accepted choice; ESC wrote its own)
      if(vm->u6_ptext_input && vm->u6_ptext_diverting() && !Game::get_game()->is_new_style() && !input_escaped)
        vm->u6_ptext_key();
      vm->u6_ptext_input = false; // (no input waits)
     }
   //FIXME SDL2 SDL_EnableUNICODE(0); // reduce translation overhead when not needed
   if(callback_target)
     do_callback = true; // **DELAY until end-of-method so callback can set_input_mode() again**
 }
 Game::get_game()->get_gui()->lock_input((input_mode && !using_target_cursor) ? this : NULL);

 // send whatever input was collected to target that requested it
 if(do_callback)
 {
   CallBack *requestor = callback_target; // copy to temp
   char *user_data = callback_user_data;
   cancel_input_request(); // clear originals (callback may request again)

   std::string input_str = input_buf;
   requestor->set_user_data(user_data); // use temp requestor/user_data
   requestor->callback(MSGSCROLL_CB_TEXT_READY, this, &input_str);
 }
}

void MsgScroll::move_scroll_down()
{
 if(msg_buf.size() > scroll_height && display_pos < msg_buf.size() - scroll_height)
 {
   display_pos++;
   scroll_updated = true;
 }
}

void MsgScroll::move_scroll_up()
{
 if(display_pos > 0)
 {
   display_pos--;
   scroll_updated = true;
 }
}

void MsgScroll::page_up()
{
 uint8 i=0;
 for(; display_pos > 0 && i < scroll_height; i++)
   display_pos--;
 if(i > 0)
   scroll_updated = true;
}

void MsgScroll::page_down()
{
 uint8 i=0;
 for(; msg_buf.size() > scroll_height && i < scroll_height
     && display_pos < msg_buf.size() - scroll_height ; i++)
   display_pos++;
 if(i > 0)
   scroll_updated = true;
}

/* [U6 orig] plan 109 §513 W6-1b-6b-4a: inside a talk, the next 0x17099 read takes the latch 0xA9 left (ds:0578 -> 0x8E,
 * 17099.c 65-67): used here by that read's owner - false when no latch is pending or no talk runs */
bool MsgScroll::u6_talk_latch_take()
{
    Game *g = Game::get_game();
    Event *ev = g ? g->get_event() : NULL;
    if(!ev || !ev->u6_latch_pending || !g->get_converse() || !g->get_converse()->running())
        return false;
    ev->u6_latch_pending = false;
    return true;
}

void MsgScroll::process_page_break()
{
    page_break = false;
    u6_held_line = NULL;
    scroll_updated = true; // (plan 126: the held line)
    just_finished_page_break = true;
    if(!input_mode)
        Game::get_game()->get_gui()->unlock_input();
    process_holding_buffer(); // Process any text in the holding buffer.
    just_displayed_prompt = true;
}

bool MsgScroll::u6_fountain_question() const
{
    Game *game = Game::get_game();
    return game_type == NUVIE_GAME_U6 && game->is_orig_style()
        && input_mode && !page_break && callback_target == static_cast<U6UseCode *>(game->get_usecode())
        && callback_user_data && reinterpret_cast<const Obj *>(callback_user_data)->obj_n == OBJ_U6_FOUNTAIN
        && permit_input && !strcmp(permit_input, "yn");
}

// [U6 orig] 0x34550 calls 0x17099 without echo. 0x16482 folds lowercase and 0x34558 accepts only 0x59.
bool MsgScroll::u6_fountain_answer(uint16 code)
{
    if(!u6_fountain_question())
        return false;

    if(code == 'y' || code == 'Y')
        input_buf.assign(1, 'Y');
    else
        input_buf.clear();
    set_input_mode(false);
    return true;
}

/* Take input from the main event handler and do something with it
 * if necessary.
 */
GUI_status MsgScroll::KeyDown(SDL_Keysym key)
{
    char ascii = get_ascii_char_from_keysym(key);

    Game *game = Game::get_game();
    if((u6_fountain_question() || (game_type == NUVIE_GAME_U6 && game->is_orig_style() && u6_key_wait_on()))
       && game->get_event()->u6_scroll_read_key(key, ascii))
        return GUI_YUM;

    if(page_break == false && input_mode == false)
        return(GUI_PASS);

    if(input_mode && !page_break && lang_key(key)) // plan 135: the input method first
        return GUI_YUM;

    bool is_printable = isprint(ascii);
    // The limited ASCII editor (0x1737A) ignores extended keys; arrows do not select a pending character.
    if(input_mode && input_max_length && !page_break && !is_printable && key.sym != SDLK_BACKSPACE
       && key.sym != SDLK_RETURN && key.sym != SDLK_KP_ENTER && key.sym != SDLK_ESCAPE)
        return GUI_YUM;
    KeyBinder *keybinder = Game::get_game()->get_keybinder();
    ActionType a = keybinder->get_ActionType(key);
    ActionKeyType action_key_type = keybinder->GetActionKeyType(a);

    if(game_type == NUVIE_GAME_U6 && !game->is_new_style())
    {
        // [U6 orig] plan 113a: a Y / N loop (0x17099 until Y / N) - Ctrl-Y / Alt-Y are other codes
        if(input_mode && yes_no_only && (key.mod & (KMOD_CTRL | KMOD_ALT | KMOD_GUI)))
            is_printable = false;
        // [U6 orig] plan 113a: a full window waits for space / Enter / ESC (0x1763A-0x17653); a '*' for any key (0x17A9B)
        if(page_break && !input_mode)
        {
            if(action_key_type != QUIT_KEY && keybinder->handle_always_available_keys(a))
                return GUI_YUM;
            if(action_key_type == MSGSCROLL_UP_KEY) { page_up(); return GUI_YUM; }     // (nuvie's reading back: the wait goes on)
            if(action_key_type == MSGSCROLL_DOWN_KEY) { page_down(); return GUI_YUM; }
#ifdef HAVE_JOYSTICK_SUPPORT
            if(key.sym >= FIRST_JOY && key.sym < SDLK_CAPSLOCK && (action_key_type == DO_ACTION_KEY || action_key_type == CANCEL_ACTION_KEY))
                key.sym = SDLK_RETURN;
#endif
            if(Event::u6_modifier_only(key.sym) || (!u6_break_explicit && key.sym != SDLK_SPACE && key.sym != SDLK_RETURN
                                             && key.sym != SDLK_KP_ENTER && key.sym != SDLK_ESCAPE))
                return GUI_YUM;
            process_page_break();
            return GUI_YUM;
        }
    }

    if(using_target_cursor && !is_printable && action_key_type <= DO_ACTION_KEY) // directional keys, toggle_cursor, and do_action
        return GUI_PASS;

    if(!input_mode || !is_printable)
    {
        switch(action_key_type)
        {
            case WEST_KEY: key.sym = SDLK_LEFT; break;
            case EAST_KEY: key.sym = SDLK_RIGHT; break;
            case SOUTH_KEY: key.sym = SDLK_DOWN; break;
            case NORTH_KEY: key.sym = SDLK_UP; break;
            case CANCEL_ACTION_KEY: key.sym = SDLK_ESCAPE; break;
            case DO_ACTION_KEY: key.sym = SDLK_RETURN; break;
            case MSGSCROLL_UP_KEY: key.sym = SDLK_PAGEUP; break;
            case MSGSCROLL_DOWN_KEY: key.sym = SDLK_PAGEDOWN; break;
            default: if(keybinder->handle_always_available_keys(a)) return GUI_YUM; break;
        }
    }
    switch(key.sym)
     {
      case SDLK_UP : if(input_mode) break; //will select printable ascii
                     move_scroll_up();
                     return (GUI_YUM);

      case SDLK_DOWN: if(input_mode) break; //will select printable ascii
                      move_scroll_down();
                      return (GUI_YUM);
      case SDLK_PAGEUP: if(Game::get_game()->is_new_style())
                            move_scroll_up();
                        else page_up();
                        return (GUI_YUM);
      case SDLK_PAGEDOWN: if(Game::get_game()->is_new_style())
                              move_scroll_down();
                          else page_down();
                          return (GUI_YUM);
      default : break;
     }

    if(page_break)
      {
       process_page_break();
       return(GUI_YUM);
      }

    switch(key.sym)
    {
        case SDLK_ESCAPE: if(permit_inputescape)
                          {
                            // [U6 orig] plan 109 §513 C3-1b: 0x1737A's ESC - 0x15592(8) once per typed char
                            if(Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_ptext_diverting()
                               && !Game::get_game()->is_new_style())
                              {
                               Game::get_game()->get_view_manager()->u6_ptext_key(); // (stage 3d: 0x154AE's space for the ESC key)
                               for(size_t k = 0; k < input_buf.length(); k++) Game::get_game()->get_view_manager()->u6_ptext_echo(8);
                              }
                            else if(u6_line_reader)
                              u6_line_erase(); // [U6 orig] plan 123: 0x173DB - the same on the scroll
                            // reset input buffer
                            input_escaped = true;
                            permit_input = NULL;
                            if(input_mode)
                              set_input_mode(false);
                          }
                          return(GUI_YUM);
        case SDLK_KP_ENTER:
        case SDLK_RETURN: if(permit_inputescape || input_char != 0) // input_char should only be permit_input
                          {
                            if(input_char != 0)
                              input_buf_add_char(get_char_from_input_char());
                            if(input_mode)
                              set_input_mode(false);
                          }
                          return(GUI_YUM);
        case SDLK_RIGHT:
                        if(input_char != 0 && permit_input == NULL)
                          input_buf_add_char(get_char_from_input_char());
                        break;
        case SDLK_DOWN:
                       increase_input_char();
                       break;
        case SDLK_UP:
                     decrease_input_char();
                     break;
        case SDLK_LEFT :
        case SDLK_BACKSPACE :
                            if(input_mode) {
                              if(input_char != 0)
                                  input_char = 0;
                              else
                                  input_buf_remove_char();
                            }
                            break;
        case SDLK_LSHIFT :
            return(GUI_YUM);
        case SDLK_RSHIFT :
            return(GUI_YUM);
        default: // alphanumeric characters
                 if(input_mode && is_printable)
                  {
                   if(permit_input == NULL)
                   {
                     if(!numbers_only || isdigit(ascii))
                     {
                       if(input_char != 0)
                         input_buf_add_char(get_char_from_input_char());
                       input_buf_add_char(ascii);
                     }
                   }
                   else if(strchr(permit_input, ascii) || strchr(permit_input, tolower(ascii)))
                   {
                    input_buf_add_char(toupper(ascii));
                    set_input_mode(false);
                   }
                  }
            break;
    }

 return(GUI_YUM);
}


GUI_status MsgScroll::MouseWheel(sint32 x, sint32 y)
{
    if(page_break) // any click == scroll-to-end
    {
        process_page_break();
        return(GUI_YUM);
    }

    Game *game = Game::get_game();

    if(game->is_new_style())
    {
        if(!input_mode)
            return GUI_PASS;
        if (y > 0)
            move_scroll_up();
        if (y < 0)
            move_scroll_down();
    }
    else
    {
        if (y > 0)
            page_up();
        if (y < 0)
            page_down();
    }
    return GUI_YUM;
}

GUI_status MsgScroll::MouseUp(int x, int y, int button)
{
 uint16 i;
 std::string token_str;

    if(page_break) // any click == scroll-to-end
    {
        process_page_break();
        return(GUI_YUM);
    }

    // plan 109 §513 PB-4b-5c-5b-16: Wizard Eye's spell script is running - cancelAction below would delete it (a press from before the eye)
    if(Game::get_game()->get_map_window()->u6_wizard_eye_active())
        return(GUI_YUM);

    // [U6 orig] the U6 "How many? " input 0x1737A reads keys only (0x154AE -> BIOS int 16h at 0x39C2C); the mouse
    // poll 0x3AFCF in that loop only sets the pointer shape (callback 0x1483B), so a click neither ends the input
    // (a right click here answered "all") nor types a word (plan 42)
    if(input_mode && input_keyboard_only)
        return(GUI_YUM);

    if(button == SDL_BUTTON_LEFT && u6_fountain_question())
        return GUI_YUM;

    if(button == 1) // left click == select word
    {
     if(input_mode)
       {
        token_str = get_token_string_at_pos(x,y);
        if(permit_input != NULL) {
            if(token_str.empty())
                return(GUI_YUM);
            if(strchr(permit_input, token_str[0])
               || strchr(permit_input, tolower(token_str[0])))
            {
                input_buf_add_char(token_str[0]);
                set_input_mode(false);
            }
            return(GUI_YUM);
        }

        if(lang_reading) // plan 135: a word of the translation, without the signs around it
        {
            std::string word;
            for(i=0;i < token_str.length(); i++)
                if((uint8)token_str[i] >= 0x80 || isalnum(token_str[i]))
                    word += token_str[i];
            if(lang_method)
                lang_method->flush();
            lang_sync();
            lang_add(word);
        }
        else for(i=0;i < token_str.length(); i++)
        {
        	if(isalnum(token_str[i]))
        		input_buf_add_char(token_str[i]);
        }

       }
     else if(!Game::get_game()->is_new_style())
        Game::get_game()->get_event()->cancelAction();
    }
    else if(button == 3) // right click == send input
    {
      if(input_mode)
      {
        if(permit_inputescape)
        {
            set_input_mode(false);
            return(GUI_YUM);
        }
      }
      else if(!Game::get_game()->is_new_style())
            Game::get_game()->get_event()->cancelAction();
    }
    return(GUI_PASS);
}

std::string MsgScroll::get_token_string_at_pos(uint16 x, uint16 y)
{
 uint16 i;
 sint32 buf_x, buf_y;
 MsgText *token = NULL;
 std::list<MsgLine *>::iterator iter;

 Game *game = Game::get_game();
 Converse *converse = game->get_converse();
 const bool classic = this == game->get_scroll() && converse && converse->running()
                      && converse->uses_u6_original_scroll();
 buf_x = x - area.x;
 buf_y = y - area.y;
 if(classic)
   {
    buf_x -= left_margin;
    if(buf_x < 0 || buf_y < 0)
      return "";
   }
 buf_x /= 8;
 buf_y /= 8;

 if(buf_x < 0 || buf_x >= scroll_width || // click not in MsgScroll area.
    buf_y < 0 || buf_y >= scroll_height)
     return "";

 if(msg_buf.size() <= scroll_height)
   {
    if((sint32)msg_buf.size() < buf_y + 1)
      return "";
   }
 else
   {
    buf_y = display_pos + buf_y;
   }

 for(i=0,iter=msg_buf.begin(); i < buf_y && iter != msg_buf.end();)
  {
   iter++;
   i++;
  }

 if(iter != msg_buf.end())
   {
    token = (*iter)->get_text_at_pos(buf_x, classic);
    if(token)
    {
       DEBUG(0,LEVEL_DEBUGGING,"Token at (%d,%d) = %s\n",buf_x, buf_y, token->s.c_str());
       return token->s;
    }
   }

 return "";
}

void MsgScroll::Display(bool full_redraw)
{
 uint16 i;
 std::list<MsgLine *>::iterator iter;
 MsgLine *msg_line = NULL;



 if(scroll_updated || full_redraw || Game::get_game()->is_original_plus_full_map())
  {
   screen->fill(bg_color,area.x, area.y, area.w, area.h); //clear whole scroll

   uint32 from;
   const uint32 lines = u6_shown_lines(from);
   const bool held = lines < msg_buf.size();
   iter=msg_buf.begin();
   for(i=0;i < from; i++)
	  iter++;

   for(i=0;i< scroll_height && iter != msg_buf.end() && from + i < lines;i++,iter++)
     {
	  msg_line = *iter;
	  drawLine(screen, msg_line, i);
     }
   scroll_updated = false;

   screen->update(area.x,area.y, area.w, area.h);

   cursor_y = i-1;
   if(held)
    {
     cursor_y = i < scroll_height ? i : scroll_height - 1;
     cursor_x = 0;
    }
   else if(msg_line)
    {
     cursor_x = msg_line->total_length;
     if(cursor_x == scroll_width) // don't draw the cursor outside the scroll (SB-X)
       {
        if(cursor_y+1 < scroll_height)
         cursor_y++;
        cursor_x = 0;
       }
    }
   else
     cursor_x = area.x;
   lang_draw();
  }
 else
  {
   clearCursor(area.x + 8 * cursor_x, area.y + cursor_y * 8);
  }

 // (more: a letter taken back over a row's start; the window does not scroll back)
 if(show_cursor && (msg_buf.size() <= scroll_height || display_pos >= msg_buf.size() - scroll_height))
 {
   if(Game::get_game()->get_game_type() == NUVIE_GAME_U6 && !Game::get_game()->user_paused())
     { U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::GLYPH); U6ObjListBridge::get()->code_use(U6ObjListBridge::CodeFate::WAIT); } // plan 113s S3c-1: the key wait 0x154AE's 0x148C6, 0x3B832
   drawCursor(area.x + left_margin + 8 * cursor_x, area.y + cursor_y * 8);
 }

}

inline void MsgScroll::drawLine(Screen *screen, MsgLine *msg_line, uint16 line_y)
{
 MsgText *token;
 std::list<MsgText *>::iterator iter;
 uint16 total_length = 0;

 for(iter=msg_line->text.begin();iter != msg_line->text.end() ; iter++)
   {
    token = *iter;
	U6DrvBlock::Replay as_printed(token->drv ? token->drv.get() : &U6DrvBlock::as_set()); // plan 115a
	if(token->utf8)
	  token->font->drawUtf8(screen, token->s, area.x + left_margin + total_length * 8, area.y+line_y*8, token->color);
	else
	token->font->drawString(screen, token->s.c_str(), area.x + left_margin + total_length * 8, area.y+line_y*8, token->color, font_highlight_color); //FIX for hardcoded font height
	total_length += token->length();
   }
}

void MsgScroll::clearCursor(uint16 x, uint16 y)
{
 screen->fill(bg_color, x, y, 8,8);
}

void MsgScroll::drawCursor(uint16 x, uint16 y)
{
 U6DrvBlock::Replay live(NULL); // plan 115a: drawn now, also from a panel's Display
 uint8 cursor_color = input_mode ? get_input_font_color() : font_color;

 if(Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_ptext_diverting() && !Game::get_game()->is_new_style())
   {
    // [U6 orig] plan 109 §513 C3-1b stage 3d: the input waits in 0xB6BE - the message window shows no cursor; the phase
    // goes on for 0x154AE's glyph there
    return; // (its glyph's phase is the overlay's own: ViewManager::u6_ptext_draw)
   }
 if(input_char != 0) { // show letter selected by arrow keys
    font->drawChar(screen, get_char_from_input_char(), x, y, cursor_color);
    screen->update(x, y, 8, 8);
    return;
 }
 if(u6_window_style())
    {
     // [U6 orig] plan 126: 0x1552A-0x1553D - each pass without a key (0x12C6C, a tick) the next of four: 1 .. 4 at a page's or a '*' wait
     // (04D4 = 1: an arrow, blank, the arrow twice), else 5 .. 8
     font->drawChar(screen, (u6_cursor_phase++ & 3) + (page_break ? 1 : 5), x, y, cursor_color);
     screen->update(x, y, 8, 8);
     return;
    }
 if(page_break)
    {
     if(cursor_wait <= 2) // flash arrow
	   font->drawChar(screen, 1, x, y, cursor_color); // down arrow
	}
 else
    font->drawChar(screen, cursor_char + 5, x, y, cursor_color); //spinning ankh

  screen->update(x, y, 8, 8);
  if(cursor_wait == MSGSCROLL_CURSOR_DELAY)
    {
     cursor_char = (cursor_char + 1) % 4;
     cursor_wait = 0;
    }
  else
     cursor_wait++;
}


void MsgScroll::set_page_break()
{
 line_count = 1;
 page_break = true;
 u6_held_line = NULL;
 u6_break_explicit = false; // (a '*' wait sets it after)

 if(!input_mode)
   {
    Game::get_game()->get_gui()->lock_input(this);
   }

 return;
}

bool MsgScroll::input_buf_add_char(char c)
{
 input_char = 0;
 if(lang_reading)
   return lang_add(std::string(1, c));
 if(input_max_length && (input_buf.size() >= input_max_length || (unsigned char)c < 0x20 || (unsigned char)c > 0x7E))
   return false; // 0x1737A: ignore before changing the buffer or its displayed text
 MsgText token;
 const bool u6_div = Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_ptext_diverting() && !Game::get_game()->is_new_style();
 if(permit_input != NULL)
   {
	if(u6_div) { if(input_buf.length()) input_buf.erase(input_buf.length() - 1, 1); } // (stage 3d: no echo of the replacement)
	else input_buf_remove_char();
   }
 if(input_max_length && permit_input == NULL && input_buf.length() < sizeof(u6_ed_img))
   {   // [U6 orig] plan 109 §513 2b C3c: 0x1740B-0x17413 buf[si] = key, si++ - in place; Backspace (0x173EF) only moves si back,
       // so an erased key's byte stays (the cap 0x32 is set only for the talk's 0x1737A reads)
    u6_ed_img[input_buf.length()] = (uint8)c;
    u6_ed_set[input_buf.length()] = true;
   }
 input_buf.append(&c, 1);
 scroll_updated = true;
 if(u6_div)
   {
    ViewManager *vm = Game::get_game()->get_view_manager();
    vm->u6_ptext_key();                // [U6 orig] plan 109 §513 C3-1b stage 3d: 0x154AE's space after the key
    if(permit_input != NULL)
      vm->u6_ptext.put((uint8)c);      // a permitted choice: 0x17099 then 0x17C83 "%c" (buffered; 20AD3.c 203)
    else
      vm->u6_ptext_echo((uint8)c);     // [U6 orig] plan 109 §513 C3-1b: 0x15592 into 0xB6BE
    vm->u6_ptext_poll();               // (the next read's 0x154AE)
    return true;
   }

 // Add char to scroll buffer

 echo_char(std::string(1, c), false, input_buf.length() == 1);

 return true;
}

void MsgScroll::echo_char(const std::string &c, bool utf8, bool first)
{
 MsgText token;

 if(u6_input_line == NULL && first)
   u6_line_mark(); // (the question may have waited for a page break when the input was opened)
 token.s = c;
 token.font = font;
 token.color = get_input_font_color();
 token.literal = true;
 token.utf8 = utf8;

 parse_token(&token);
 scroll_updated = true;
}

#define LANG_LINE_MAX 49 // (50 letters leave ds:E732 without its NUL: a named stop of the talk)

/* Plan 135: the open line of a talk (ASK) takes what the player types in the translation's language. The line is kept here, apart from
 * input_buf and the image of ds:E732: they get the English line at the end, as if it had been typed without a correction. */
void MsgScroll::lang_read_begin(uint32 script)
{
 Game *game = Game::get_game();

 if(game->get_lang_catalog() == NULL || !u6_line_input() || !utf8_ready())
   return;
 if(!lang_method_made)
   {
    lang_method = InputMethod::create(game->get_config(), game->get_keybinder());
    lang_method_made = true;
   }
 lang_reading = true;
 lang_script = script;
 lang_line.clear();
 lang_shown.clear();
 lang_sdl_text = false;
 lang_toggle_held = false;
 if(lang_method)
   {
    lang_method->reset();
    lang_sdl_text = SDL_IsTextInputActive() == SDL_TRUE; // (the system's input method keeps away)
    if(lang_sdl_text)
      SDL_StopTextInput();
   }
}

/* submit: the line is read; else it is given up (ESC, a talk that ends in it) */
void MsgScroll::lang_read_end(bool submit)
{
 if(submit)
   {
    if(lang_method)
      lang_method->flush();
    lang_sync();
    lang_typed = lang_line;
    lang_english = Game::get_game()->get_lang_catalog()->typed_line(lang_script, lang_line);
    input_buf = lang_english;
    for(size_t i = 0; i < input_buf.length() && i < sizeof(u6_ed_img); i++) // (as input_buf_add_char)
      {
       u6_ed_img[i] = (uint8)input_buf[i];
       u6_ed_set[i] = true;
      }
   }
 lang_reading = false;
 if(lang_window)
   scroll_updated = true;
 lang_window = false;
 lang_line.clear();
 lang_shown.clear();
 if(lang_method)
   lang_method->reset();
 if(lang_sdl_text && SDL_WasInit(SDL_INIT_VIDEO))
   SDL_StartTextInput();
 lang_sdl_text = false;
}

/* a key goes to the input method first; false: it is the line editor's */
bool MsgScroll::lang_key(const SDL_Keysym &key)
{
 if(!lang_reading || lang_method == NULL)
   return false;
 if(lang_method->is_toggle(key) || (lang_toggle_held && lang_method->is_toggle_key(key.sym))) // (its Shift may be let go first)
   {
    if(!lang_toggle_held)
      {
       lang_method->toggle();
       lang_sync();
      }
    lang_toggle_held = true;
    return true;
   }
 if(lang_method->is_on())
   {
    const bool taken = lang_method->key(key);
    lang_sync();
    if(taken)
      return true;
   }
 const char c = InputMethod::typed(key, true);
 if(c)
   lang_add(std::string(1, c)); // (SDL's text input is off: its Shift is done here)
 return c != 0 || !InputMethod::edits(key.sym); // (none of the line's keys, as in KeyDown: nothing)
}

GUI_status MsgScroll::KeyUp(SDL_Keysym key)
{
 if(lang_method && lang_method->is_toggle_key(key.sym))
   lang_toggle_held = false;
 return GUI_PASS; // (as GUI_Widget)
}

/* what the input method has finished goes into the line, what it is composing is shown behind it */
void MsgScroll::lang_sync()
{
 if(lang_method == NULL)
   return;
 const std::string done = lang_method->take_commit();
 if(lang_window || lang_method->candidates() || lang_method->preedit().to)
   {
    lang_window = lang_method->candidates() || lang_method->preedit().to;
    scroll_updated = true;
   }
 if(done.empty() && lang_method->preedit().text == lang_shown)
   return;
 lang_hide();
 if(!done.empty())
   lang_add(done);
 if(LangText::cells(lang_line) + LangText::cells(lang_method->preedit().text) > LANG_LINE_MAX)
   {
    lang_method->reset();
    lang_window = false;
   }
 lang_show();
}

/* the page of candidates in the cells of a window as wide as this one: "1xx 2yy 3zz", and the page of the pages at the end */
uint16 MsgScroll::lang_candidate_cells(std::vector<LangCell> &cells) const
{
 const InputMethod::Candidates *c = lang_reading && lang_method ? lang_method->candidates() : NULL;
 uint16 x = 0, y = 0;

 if(c == NULL || (c->items.empty() && c->pages < 2))
   return 0;
 for(size_t i = 0; i < c->items.size() + (c->pages > 1 ? 1 : 0); i++)
   {
    char number[32];
    LangCell cell;
    if(i < c->items.size())
      snprintf(number, sizeof(number), "%u", (unsigned)(i + 1));
    else
      snprintf(number, sizeof(number), "%u/%u", (unsigned)(c->page + 1), (unsigned)c->pages);
    cell.text = i < c->items.size() ? number + LangText::valid(c->items[i]) : number;
    cell.plain = i < c->items.size() && i == c->selected;
    if(LangText::cells(cell.text) > scroll_width)
      cell.text.erase(LangText::offset(cell.text, scroll_width));
    const uint16 w = LangText::cells(cell.text);
    if(x + w > scroll_width)
      {
       if(y + 1 >= scroll_height)
         break; // (no room: a method's page should be shorter)
       x = 0;
       y++;
      }
    if(i == c->items.size())
      x = scroll_width - w;
    cell.x = x;
    cell.y = y;
    cells.push_back(cell);
    x += w + 1;
   }
 return y + 1;
}

/* where the window of candidates goes: over the rows before the line's first, else under the cursor, else at the top */
uint16 MsgScroll::lang_window_row(uint16 rows)
{
 uint32 from, n = 0;
 uint16 first = cursor_y;

 const uint32 lines = u6_shown_lines(from);
 for(std::list<MsgLine *>::iterator l = msg_buf.begin(); l != msg_buf.end() && n < lines; l++, n++)
   if(*l == u6_input_line)
     {
      first = n > from ? n - from : 0;
      break;
     }
 if(first >= scroll_height)
   first = scroll_height - 1; // (scrolled back)
 if(first >= rows)
   return first - rows;
 return cursor_y + 1 + rows <= scroll_height ? cursor_y + 1 : 0;
}

/* over the text just drawn: the part of the composed text that is being converted, and the candidates, in the colours the other way round */
void MsgScroll::lang_draw()
{
 std::vector<LangCell> cells;
 const uint16 left = area.x + left_margin;

 uint32 from;
 if(!lang_reading || lang_method == NULL || u6_shown_lines(from) < msg_buf.size() || msg_buf.empty())
   return;
 U6DrvBlock::Replay live(NULL);

 const InputMethod::Preedit &p = lang_method->preedit();
 const size_t length = LangText::cells(lang_shown);
 std::list<MsgLine *>::reverse_iterator line = msg_buf.rbegin();
 int x = (*line)->length(), y = (int)(msg_buf.size() - 1) - (int)from;
 for(size_t i = length; i > p.from && p.from < p.to && line != msg_buf.rend(); i--)
   {
    while(x == 0)
      {
       if(++line == msg_buf.rend())
         return;
       x = (*line)->length();
       y--;
      }
    x--;
    if(i > p.to || y < 0 || y >= scroll_height)
      continue;
    const size_t at = LangText::offset(lang_shown, i - 1);
    screen->fill(font_color, left + 8 * x, area.y + 8 * y, 8, 8);
    font->drawUtf8(screen, lang_shown.substr(at, LangText::offset(lang_shown, i) - at), left + 8 * x, area.y + 8 * y, bg_color);
   }

 const uint16 rows = lang_candidate_cells(cells);
 if(rows == 0)
   return;
 const uint16 top = area.y + 8 * lang_window_row(rows);
 screen->fill(font_color, left, top, 8 * scroll_width, 8 * rows);
 for(size_t i = 0; i < cells.size(); i++)
   {
    const LangCell &c = cells[i];
    if(c.plain)
      screen->fill(bg_color, left + 8 * c.x, top + 8 * c.y, 8 * LangText::cells(c.text), 8);
    font->drawUtf8(screen, c.text, left + 8 * c.x, top + 8 * c.y, c.plain ? font_color : bg_color);
   }
}

std::string MsgScroll::lang_window_text()
{
 std::vector<LangCell> cells;
 std::string s;
 const uint16 rows = lang_candidate_cells(cells);
 char at[32];

 if(rows == 0)
   return s;
 snprintf(at, sizeof(at), "%u+%u", (unsigned)lang_window_row(rows), (unsigned)rows);
 s = at;
 for(size_t i = 0; i < cells.size(); i++)
   {
    snprintf(at, sizeof(at), " %u,%u%s", (unsigned)cells[i].x, (unsigned)cells[i].y, cells[i].plain ? "*" : ":");
    s += at + cells[i].text;
   }
 return s;
}

void MsgScroll::lang_set_method(InputMethod *method)
{
 lang_read_abort();
 delete lang_method;
 lang_method = method;
 lang_method_made = true;
}

bool MsgScroll::lang_add(const std::string &text)
{
 const std::string s = LangText::valid(text);
 bool all = true;
 uint32 cp;

 input_char = 0;
 for(size_t i = 0; i < s.length();)
   {
    const size_t n = LangText::next(s, i, cp);
    if(cp < 0x20 || cp == 0x7F || LangText::cells(lang_line) >= LANG_LINE_MAX)
      all = false;
    else
      {
       lang_line.append(s, i, n);
       echo_char(s.substr(i, n), true, lang_line.length() == n);
      }
    i += n;
   }
 return all;
}

bool MsgScroll::lang_remove()
{
 if(lang_line.empty())
   return false;
 lang_line.erase(LangText::offset(lang_line, LangText::cells(lang_line) - 1));
 unecho_char();
 scroll_updated = true;
 return true;
}

/* what is being composed: a cell filled by it begins a new line each time it is shown again - the page counts one */
void MsgScroll::lang_show()
{
 uint32 cp;

 lang_shown = lang_method->preedit().text;
 lang_before.line_count = line_count;
 lang_before.lines = u6_lines;
 lang_before.wait_due = u6_wait_due;
 lang_before.filled = u6_line_filled;
 lang_before.word = u6_word;
 for(size_t i = 0; i < lang_shown.length();)
   {
    const size_t n = LangText::next(lang_shown, i, cp);
    echo_char(lang_shown.substr(i, n), true, lang_line.empty() && i == 0);
    i += n;
   }
}

void MsgScroll::lang_hide()
{
 if(lang_shown.empty())
   return;
 for(size_t n = LangText::cells(lang_shown); n; n--)
   unecho_char();
 lang_shown.clear();
 line_count = lang_before.line_count;
 u6_lines = lang_before.lines;
 u6_wait_due = lang_before.wait_due;
 u6_line_filled = lang_before.filled;
 u6_word = lang_before.word;
 scroll_updated = true;
}

std::string MsgScroll::lang_state() const
{
 return std::string(lang_reading ? "R" : "-") + (lang_method == NULL ? "0" : lang_method->is_on() ? "1" : "2")
        + (SDL_IsTextInputActive() ? "T" : "-") + "|" + lang_line + "|" + lang_shown + "|" + input_buf;
}

void MsgScroll::u6_line_mark()
{
 const U6Mark mark = u6_mark();
 u6_input_line = mark.line;
 u6_input_col = mark.col;
 u6_input_filled = mark.filled;
}

MsgScroll::U6Mark MsgScroll::u6_mark()
{
 lang_text_end(); // plan 136: what is in front of a mark stays as it is
 U6Mark mark;
 mark.line = msg_buf.empty() || !holding_buffer.empty() ? NULL : msg_buf.back();
 mark.col = mark.line ? mark.line->length() : 0;
 mark.filled = mark.line ? u6_line_filled : 0;
 u6_word = 0; // (a read flushes, 0x163AC / 0x17391)
 return mark;
}

/* [U6 orig] plan 123: the typed text off the scroll, back to the cell where the line input began. By that cell, not by the number of
 * keys: a full line adds an empty one for the cursor, and a space at a line's start is not drawn */
void MsgScroll::u6_line_erase()
{
 U6Mark mark; mark.line = u6_input_line; mark.col = u6_input_col; mark.filled = u6_input_filled;
 u6_erase_to(mark);
}

/* false: not there any more (nothing done) */
bool MsgScroll::u6_erase_to(const U6Mark &mark)
{
 if(game_type != NUVIE_GAME_U6 || !Game::get_game()->is_orig_style() || mark.line == NULL
    || std::find(msg_buf.begin(), msg_buf.end(), mark.line) == msg_buf.end())
   return false;
 while(msg_buf.back() != mark.line)
   {
    if(msg_buf.back() == u6_held_line)
      u6_held_line = NULL;
    delete msg_buf.back();
    msg_buf.pop_back();
   }
 while(mark.line->length() > mark.col && !mark.line->text.empty())
   mark.line->remove_char();
 if(display_pos > 0 && msg_buf.size() < (uint32)display_pos + scroll_height)
   display_pos = msg_buf.size() > scroll_height ? msg_buf.size() - scroll_height : 0;
 u6_word = 0;
 u6_line_filled = mark.filled; // (still the empty line after a full one)
 scroll_updated = true;
 return true;
}

/* [U6 orig] plan 123: 0x174CF to the row and column the question ended at (the crystal ball's 0x350B6, the quantity's 0x30B3D): what is
 * printed next covers the typed text (at most 4 characters, "0   "). Nothing to do after ESC: 0x173DB went back there */
void MsgScroll::u6_line_rewind()
{
 if(input_escaped)
   return;
 ViewManager *vm = Game::get_game()->get_view_manager();
 if(u6_input_panel && vm && vm->u6_ptext_diverting())
   for(size_t k = 0; k < input_buf.length(); k++) vm->u6_ptext_echo(8);
 else
   u6_line_erase();
}

bool MsgScroll::input_buf_remove_char()
{
 if(lang_reading)
   return lang_remove();
 if(input_buf.length())
   {
    input_buf.erase(input_buf.length() - 1, 1);
    scroll_updated = true;
    if(Game::get_game()->get_view_manager() && Game::get_game()->get_view_manager()->u6_ptext_diverting() && !Game::get_game()->is_new_style())
      {
       Game::get_game()->get_view_manager()->u6_ptext_key();   // (stage 3d: 0x154AE's space)
       Game::get_game()->get_view_manager()->u6_ptext_echo(8); // (C3-1b: 0x15592(8))
       Game::get_game()->get_view_manager()->u6_ptext_poll();
       return true;
      }
    unecho_char();
    return true;
   }

 return false;
}

/* the last typed cell off the window */
void MsgScroll::unecho_char()
{
    if(game_type == NUVIE_GAME_U6 && Game::get_game()->is_orig_style() && u6_line_reader && u6_input_line)
      {
       // [U6 orig] plan 123: 0x15592(8) - one cell back, over a row's start to the last cell of the row before (the empty line a full one adds)
       if(msg_buf.back() != u6_input_line && msg_buf.back()->length() == 0)
         {
          if(msg_buf.back() == u6_held_line)
            u6_held_line = NULL;
          delete msg_buf.back();
          msg_buf.pop_back();
         }
       msg_buf.back()->remove_char();
       u6_line_filled = 0;
       return;
      }
    remove_char();
}

bool MsgScroll::has_input()
{
 if(input_mode == false) //we only have input ready after the user presses enter.
   return true;

 return false;
}

std::string MsgScroll::get_input()
{
 // MsgScroll sets input_mode to false when it receives SDLK_ENTER
 std::string s;

 if(input_mode == false)
   {
    s.assign(input_buf);
   }
 fprintf(stdout,"%s",s.c_str());
 fflush(stdout);
 return s;
}

void MsgScroll::clear_page_break()
{
  MsgText *msg_text = new MsgText("", NULL);
  holding_buffer.push_back(msg_text);

  process_holding_buffer();
}

/* Set callback & callback_user_data so that a message will be sent to the
 * caller when input has been gathered. */
void MsgScroll::request_input(CallBack *caller, void *user_data)
{
    callback_target = caller;
    callback_user_data = (char *)user_data;
}

// 0 is no char, 1 - 26 is alpha, 27 is space, 28 - 37 is numbers
void MsgScroll::increase_input_char()
{
	if(permit_input != NULL && strcmp(permit_input, "\n") == 0) // blame hacky PauseEffect
		return;
	if(yes_no_only)
		input_char = input_char == 25 ? 14 : 25; 
	else if(aye_nay_only)
		input_char = input_char == 1 ? 14 : 1;
	else if(numbers_only)
		input_char = (input_char == 0 || input_char == 37) ? 28 : input_char + 1;
	else
		input_char = (input_char + 1) % 38;
	if(permit_input != NULL && !strchr(permit_input, get_char_from_input_char())) // might only be needed for the teleport cheat menu
		increase_input_char();
}

void MsgScroll::decrease_input_char()
{
	if(permit_input != NULL && strcmp(permit_input, "\n") == 0) // blame hacky PauseEffect
		return;
	if(yes_no_only)
		input_char = input_char == 25 ? 14 : 25;
	else if(numbers_only)
		input_char = (input_char == 0 || input_char == 28) ? 37 : input_char - 1;
	else if(aye_nay_only)
		input_char = input_char == 1 ? 14 : 1;
	else
		input_char = input_char == 0 ? 37 : input_char - 1;
	if(permit_input != NULL && !strchr(permit_input, get_char_from_input_char())) // might only be needed for the teleport cheat menu
		decrease_input_char();
}

uint8 MsgScroll::get_char_from_input_char()
{

	if(input_char > 27)
		return (input_char - 28 + SDLK_0);
	else if(input_char == 27)
		return SDLK_SPACE;
	else
		return (input_char + SDLK_a - 1);
}
