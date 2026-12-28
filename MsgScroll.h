#ifndef __MsgScroll_h__
#define __MsgScroll_h__

/*
 *  MsgScroll.h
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
#include "CallBack.h"
#include "GUI_widget.h"
#include <stdarg.h>

#define MSGSCROLL_U6_WIDTH 17
#define MSGSCROLL_U6_HEIGHT 10

#define MSGSCROLL_MD_WIDTH 16
#define MSGSCROLL_MD_HEIGHT 8

#define MSGSCROLL_SE_WIDTH 16
#define MSGSCROLL_SE_HEIGHT 8

#define MSGSCROLL_CURSOR_DELAY 6 // used to slow down the animated cursor

#define MSGSCROLL_SCROLLBACK_HEIGHT 100

#define MSGSCROLL_NO_MAP_DISPLAY false

#include <list>
#include <memory>
#include <vector>
#include "U6DrvBlock.h"
using std::list;


class InputMethod;
class Configuration;
class Font;
class Actor;

class MsgText
{
 public:

 Font *font;
 std::string s;
 uint8 color;
 bool zero_width_at;
 std::shared_ptr<U6DrvBlock::State> drv; // plan 115a: the driver's block when it was printed (none: as the program sets it)
 bool utf8 = false;      // plan 133: translated text (LangText.h): a character, not a byte, is a cell; no '@' marks
 bool literal = false;   // plan 113s S3c-4b: the prompt's "%>" (0x17E07) and typed characters: 0x1753A itself, not 0x17A13 - no marks

 MsgText();
 MsgText(std::string new_string, Font *f, bool zero_width_at = false);
 ~MsgText();

 void append(std::string new_string);
 void copy(MsgText *msg_text);
 uint32 length();

 uint16 getDisplayWidth();
 bool operator<( const MsgText &rhs ) const { return (s<rhs.s); }
};

class MsgLine
{
 public:

 std::list<MsgText *> text;
 uint32 total_length;

 MsgLine() { total_length = 0; };
 ~MsgLine();

 void append(MsgText *new_text);
 void remove_char();
 void take_end(uint32 cols, std::list<MsgText *> &out); // plan 125: the last columns off the line, with their marks and colours
 uint32 length();
 MsgText *get_text_at_pos(uint16 pos, bool half_open = false);
 uint16 get_display_width();
};

class MsgScroll: public GUI_Widget, public CallBack
{
protected:
 Configuration *config;
 int game_type;
 Font *font;
 uint8 font_color;
 uint8 font_highlight_color;
 uint16 scroll_height;
 uint16 scroll_width;
 uint8 left_margin; // margin width in pixels

 // set by request_input()
 CallBack *callback_target;
 char *callback_user_data;
 uint8 input_char;
 bool input_mode;
 const char *permit_input; // character list, or 0 = any string
 bool yes_no_only, aye_nay_only, numbers_only; // limited input selection

 bool page_break;
 bool just_finished_page_break;
 uint8 u6_line_filled; // the last token filled its line exactly: the new line is already added ([U6 orig] it comes with the next character)
 uint32 u6_word;       // plan 125: columns of the unbroken word at the end of the text, not flushed yet (0x1753A's buffer from the last break on)
 bool u6_wait_due;     // plan 125: the full line's advance is a page's last - the wait comes with the next character
 bool u6_wait_defer;
 MsgLine *u6_held_line; // plan 126: at an automatic page's wait: the line it was made for - not on the window before the key (0x1753A)
 uint8 u6_cursor_phase; // plan 126: ds:B64E
 bool just_displayed_prompt;
 virtual void process_page_break();
 std::list<MsgLine *> msg_buf;

 std::string input_buf;
 bool permit_inputescape; // can RETURN or ESCAPE be used to escape input entry
 bool input_escaped; // the last text input was ended with ESCAPE (U6 inventory Move: 0x1737A sets ds:04AD)
 MsgLine *u6_input_line; // plan 123: where the open (or last) line input began: the line, its length (only compared, never read)
 uint32 u6_input_col;
 int u6_input_filled;
 bool u6_input_panel;
 void u6_line_mark();
 void u6_line_erase();
 bool input_keyboard_only; // this text input ignores mouse buttons (set_input_keyboard_only, reset by set_input_mode)
 uint16 input_max_length; // opt-in ASCII editor limit; 0 preserves unrestricted input
 // [U6 orig] plan 109 §513 W6-1b-0: the original reader of this input - the line editor 0x1737A (free text: quantity,
 // mantra, wish, latitude / longitude, Gate Travel, 0xD6, talk ASK / INPUTSTR / INPUT) or a 0x17099 key read (a list of
 // allowed keys: Y / N, ASKC, INPUTNUM, Rest; any-key waits) - set_input_mode: allowed == NULL; u6_set_key_wait() for the
 // free-text waits that are key reads (the Codex's 0x35738)
 bool u6_line_reader = false;
 uint8 u6_ed_img[50] = {}; bool u6_ed_set[50] = {}; // plan 109 §513 2b C3c: 0x1737A's in-place edit of E732 - the key stored at each position
 bool u6_key_wait = false;
 bool u6_break_explicit = false; // plan 109 §513 W6-1b-6b-4a: the page break is a '*' wait (not an automatic one)

 // plan 135: a talk's line typed in the translation's language: its own text here, the English one into input_buf when it is read
 InputMethod *lang_method = NULL;     // (made at the first such line; NULL: the language has none)
 bool lang_method_made = false;
 bool lang_reading = false;
 uint32 lang_script = 0;
 std::string lang_line;               // typed so far, UTF-8
 std::string lang_shown;              // what the input method is still composing, shown behind it
 struct { uint16 line_count; unsigned lines; bool wait_due; uint8 filled; uint32 word; } lang_before; // (the counts without lang_shown)
 std::string lang_typed, lang_english; // the last line read: as typed, and its English
 bool lang_toggle_held = false;       // the toggle key is still down: its repeats do nothing
 bool lang_sdl_text = false;          // SDL's text input was on
 bool lang_key(const SDL_Keysym &key);
 bool lang_add(const std::string &text);
 bool lang_remove();
 void lang_show();
 void lang_hide();
 void lang_sync();
 void lang_read_end(bool submit);
 bool lang_window = false;            // the candidates, or a part being converted, are on the screen
 struct LangCell { std::string text; uint16 x, y; bool plain; }; // plain: the one chosen now
 uint16 lang_candidate_cells(std::vector<LangCell> &cells) const; // -> the rows of the window
 uint16 lang_window_row(uint16 rows);
 void lang_draw();
 void echo_char(const std::string &c, bool utf8, bool first);

 // plan 136: the engine's own texts in the translation's language. The pieces of a sentence come one by one: each is shown at once, and when the
 // next one goes on, the window is taken back to where the sentence began and the whole is shown again.
 struct LangState // what a text changes in the window
 {
  MsgLine *line; uint32 length; uint32 word; unsigned lines; uint16 line_count; uint16 display_pos; uint8 filled; bool wait_due, capitalise, page_break, just_finished;
  bool operator==(const LangState &s) const { return line == s.line && length == s.length && word == s.word && lines == s.lines && line_count == s.line_count
    && filled == s.filled && wait_due == s.wait_due && capitalise == s.capitalise && page_break == s.page_break; }
 };
 struct LangSentence
 {
  bool open = false;                 // the next piece may go on with it
  bool queued = false;               // a page waits: all of it is still in the holding buffer
  size_t held = 0;                   // the texts in the holding buffer behind it
  std::string english, raw, shown;   // without and with the '`' marks; as shown
  std::vector<size_t> cuts;          // the ends of its pieces in english
  uint32 before = 0;                 // the character in front of it
  LangState from, to;                // before it, and after its last drawing
  std::list<MsgText *> text;         // the line it began on, as it was
  MsgLine *full = NULL;              // the full line in front of an empty one: its last word may still move
  std::list<MsgText *> full_text;
 } lang_text;
 LangState lang_window_state();
 bool lang_engine_text(const std::string &s, Font *f, uint8 color, bool zero_width_at);
 bool lang_plain = false;              // plan 137: display_english
 bool lang_take_back();
 void lang_text_end();
 void utf8_draw(const std::string &s);
 void lang_prompt_name(std::string &s);
 void unecho_char();

 uint16 cursor_wait;
 uint32 u6_shown_lines(uint32 &from); // plan 126: the first line of msg_buf on the window -> the number of lines that may be shown

 uint16 scrollback_height;
 bool discard_whitespace;
 bool using_target_cursor;

 uint8 bg_color;
 bool talking;

private:
 uint16 screen_x; //x offset to top left corner of MsgScroll
 uint16 screen_y; //y offset to top left corner of MsgScroll



 bool keyword_highlight;




 MsgText prompt;
 std::list<MsgText *> holding_buffer;


 bool show_cursor;
 bool autobreak; // if true, a page break will be added when the scroll is full






 bool scroll_updated;
 uint8 cursor_char;
 uint16 cursor_x, cursor_y;




 uint16 line_count; // count the number of lines since last page break.

 uint16 display_pos;


 bool capitalise_next_letter;




 public:
 bool u6_window_style(); // plan 126: the original's text window (U6, original style)
 struct U6Mark { MsgLine *line; uint32 col; int filled; }; // plan 125: a cell of the scroll (the line only compared)
 U6Mark u6_mark();
 bool u6_erase_to(const U6Mark &mark);
 // [U6 orig] plan 109i-39: ds:049D, shared by every scroll - a printed number (printf %d %u %o %x, the '#' substitution)
 // sets it to (value != 1); the '/' (049D == 0) and '\\' (!= 0) sections of a name follow it; 1 at start
 static bool u6_plural;
 static void u6_number(int n) { u6_plural = (uint16)n != 1; }

 MsgScroll(Configuration *cfg, Font *f);
 MsgScroll() : GUI_Widget(NULL, 0, 0, 0, 0)
 {
  config = NULL; game_type = 0; font = NULL; scroll_height = 0; scroll_width = 0;
  callback_target = NULL; callback_user_data = NULL; input_mode = false;
  permit_input = NULL; page_break = false; just_finished_page_break = false; u6_line_filled = 0;
  u6_word = 0; u6_wait_due = false; u6_wait_defer = false; u6_input_filled = 0; u6_held_line = NULL; u6_cursor_phase = 0;
  permit_inputescape = false; input_keyboard_only = false; input_max_length = 0; cursor_wait = 0; screen_x = 0; screen_y = 0;
  bg_color = 0; keyword_highlight = true; talking = false; show_cursor = false;
  autobreak = false; scroll_updated = false; cursor_char = 0; cursor_x = 0;
  cursor_y = 0; line_count = 0; display_pos = 0; capitalise_next_letter = false;
  just_displayed_prompt = false; scrollback_height = MSGSCROLL_SCROLLBACK_HEIGHT;
  discard_whitespace = false; left_margin = 0;
  u6_input_line = NULL; u6_input_col = 0; u6_input_panel = false;
 }
 ~MsgScroll();
 MsgScroll(const MsgScroll &) = delete;
 MsgScroll &operator=(const MsgScroll &) = delete;

 void init(Configuration *cfg, Font *f);

 bool init(char *player_name);
 void page_up();
 void page_down();
 virtual void move_scroll_down();
 virtual void move_scroll_up();
 void set_using_target_cursor(bool val) { using_target_cursor = val; }

 void process_holding_buffer();
 bool prompt_text = false;             // plan 113s S3c-4b: display_prompt is printing
 unsigned u6_lines = 0;               // plan 113l: lines begun so far
 std::string u6_test_line(int back);  // plan 113s S3c-4 (test only): the characters of a line from the end, 0x80 in the runic font
 int u6_cell_char(uint16 col, uint16 row); // plan 113l: the character shown in a cell of the text window (0: none)

 MsgText *holding_buffer_get_token();
 bool is_holding_buffer_empty() { return holding_buffer.empty(); }
 virtual bool can_display_prompt() { return (!just_displayed_prompt); }

 virtual bool parse_token(MsgText *token);
 void add_token(MsgText *token);
 bool remove_char();

 virtual void set_font(uint8 font_type);
 virtual bool is_garg_font();

 int printf(const std::string format,...);

 virtual void display_string(std::string s, Font *f, bool include_on_map_window);
 void display_string(std::string s, Font *f, uint8 color, bool include_on_map_window, bool zero_width_at = false);
 void display_u6_converse_text(std::string s);
 void display_string(std::string s, uint16 length, uint8 lang_num);
 void display_string(std::string s, bool include_on_map_window=true);
 void display_string(std::string s, uint8 color, bool include_on_map_window);
 bool utf8_ready(); // plan 134: translated text can be shown now (else the caller prints the English one)
 bool display_utf8(const std::string &text, const char *english = NULL); // plan 133: translated text (english: what it stands for, for the test log); false: not shown
 void display_english(const std::string &s); // plan 137: s as it is, not taken for one of the engine's sentences
 std::string lang_count(bool from_here); // plan 136 (test only)
 void display_fmt_string(const char *format, ...);
 void message(const char *string) { display_string(string); display_prompt(); }

 bool set_prompt(const char *new_prompt, Font *f=NULL);
 virtual void display_prompt();
 // [U6 orig] plan 126: ds:033B - the main loop prints "\n%s:\n%>" once, after the others' turns (0x145FD 0x2AB7A, 0x14603 0x1312A, 0x14611)
 bool u6_prompt_due = false;
 void u6_quiet_text(const char *s) { const bool kept = just_displayed_prompt; display_string(s); just_displayed_prompt = kept; } // plan 129: a text of the turns that leaves 033B alone
 void command_prompt(); // a command's end: U6 (original style) sets 033B, else the line break and the prompt at once
 bool u6_prompt_show(); // 0x14618: true when printed (not in a talk, a line input or a page's wait: still due)
 virtual void display_converse_prompt();

 void set_keyword_highlight(bool state);
 bool get_keyword_highlight() const { return keyword_highlight; }

 void set_input_mode(bool state, const char *allowed = NULL,
                     bool can_escape = true, bool use_target_cursor = false,
                     bool set_numbers_only_to_true = false);
 virtual void set_talking(bool state,  Actor *actor = NULL) { talking = state; input_char = 0; }
 bool is_talking() { return talking; }
 void set_show_cursor(bool state) { show_cursor = state; }

 void set_autobreak(bool state) { autobreak = state; }
 void set_discard_whitespace(bool discard) { discard_whitespace = discard;}

 bool get_page_break() { return(page_break); }

 GUI_status KeyDown(SDL_Keysym key);
 GUI_status KeyUp(SDL_Keysym key);
 GUI_status MouseUp(int x, int y, int button);
 GUI_status MouseWheel(sint32 x, sint32 y);
 virtual std::string get_token_string_at_pos(uint16 x, uint16 y);
 //void updateScroll();
 void Display(bool full_redraw);

 void clearCursor(uint16 x, uint16 y);
 virtual void drawCursor(uint16 x, uint16 y);

 void set_page_break();

 virtual bool input_buf_add_char(char c);
 virtual bool input_buf_remove_char();

 /* Converse uses this to tell if the scroll has finished displaying the converse dialog */
 virtual bool is_converse_finished() { return true; }

 bool has_input();
 bool was_input_escaped() { return input_escaped; }
 bool is_input_open() { return input_mode; } // (the self-test answer hook, plan 110c-4)
 void set_input_keyboard_only() { input_keyboard_only = true; }
 void set_input_max_length(uint16 n) { input_max_length = n; }
 void u6_line_rewind(); // plan 123: 0x174CF back to where the last line input began
 void u6_edit_image(const uint8 **img, const bool **set) const { *img = u6_ed_img; *set = u6_ed_set; } // plan 109 §513 2b C3c
 bool u6_line_input() const { return input_mode && u6_line_reader; }   // plan 109 §513 W6-1b-0: 0x1737A reads
 void u6_end_page_break() { process_page_break(); }                    // plan 109 §513 W6-1b-1a: any key ends it
 bool u6_break_is_explicit() const { return page_break && u6_break_explicit; } // plan 109 §513 W6-1b-6b-4a
 bool u6_talk_latch_take();                                                    // (the talk's 0x17099 read takes the latch)
 void u6_set_key_wait() { u6_line_reader = false; u6_key_wait = true; } // (after set_input_mode)
 bool u6_any_key_wait() const { return input_mode && (u6_key_wait || (permit_input && !strcmp(permit_input, "\n"))); }
 // [U6 orig] plan 109 §513 W6-1b-6b-2b-4 (read-only): a 0x17099 key wait, the read's requester and its permitted keys
 bool u6_key_wait_on() const { return input_mode && u6_key_wait; }
 CallBack *u6_input_target() const { return callback_target; }
 void *u6_input_user_data() const { return callback_user_data; }
 const char *u6_permit() const { return permit_input; }
 bool u6_fountain_question() const;
 bool u6_fountain_answer(uint16 code);
 std::string get_input();
 void lang_read_begin(uint32 script); // plan 135: (after set_input_mode) this line may be typed in the translation's language
 void lang_read_abort() { if(lang_reading) lang_read_end(false); }
 const std::string &lang_typed_for(const std::string &english) const { return !lang_typed.empty() && english == lang_english ? lang_typed : english; } // plan 135: $Z as the player typed it
 std::string lang_state() const; // (test only)
 std::string lang_window_text(); // (test only)
 void lang_set_method(InputMethod *method); // (test only)
 const char *peek_at_input();
 void request_input(CallBack *caller, void *user_data);
 void cancel_input_request() { request_input(NULL, NULL); }
 void clear_scroll();

 protected:

 void set_scroll_dimensions(uint16 w, uint16 h);
 void delete_front_line();
 virtual MsgLine *add_new_line();
 void drawLine(Screen *screen, MsgLine *msg_line, uint16 line_y);
 inline void clear_page_break();

 virtual void set_permitted_input(const char *allowed);
 virtual void clear_permitted_input();
 virtual bool can_fit_token_on_msgline(MsgLine *msg_line, MsgText *token);
 void increase_input_char();
 void decrease_input_char();
 uint8 get_char_from_input_char();
 virtual uint8 get_input_font_color() { return font_color; }


};


#endif /* __MsgScroll_h__ */

