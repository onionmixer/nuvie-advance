#ifndef __SpellView_h__
#define __SpellView_h__

/*
 *  SpellView.h
 *  Nuvie
 *
 *  Created by Eric Fry on Sun Jun 19 2011.
 *  Copyright (c) 2011. All rights reserved.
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

#include "DraggableView.h"
#include "KeysEnum.h"
#include "Obj.h"

class Configuration;
class TileManager;
class ObjManager;
class Screen;
class Actor;
class Font;
class U6Bmp;
class Spell;

class SpellView : public DraggableView {

 U6Bmp *background;
 bool all_spells_mode;

protected:
 bool event_mode; //this means we are reporting the spell_num back to the event class. Used by the enchant spell.

 Obj *spell_container;
 Obj *spell_container2; // [U6 orig] plan 109i-42 §186: ds:EB98, the other readied book (NULL: one book)
 uint16 u6_bits[8];     // [U6 orig] 0x213E1's ds:EB9A, made once when the list opens
 // [U6 orig] plan 109i-42 §187: the original's page (globals kept between openings: unwritten EBB6 cells stay stale)
 uint16 u6_pbits[8];    // the bitmap the page walks (u6_bits; every spell with nuvie's unlimited casting)
 uint8 u6_ebb1;         // ds:EBB1, the page's first ordinal in the flattened list (FF: none)
 uint8 u6_ebb6[8];      // ds:EBB6, the page's spells
 uint8 u6_ebaa;         // ds:EBAA, rows drawn
 uint8 u6_ebb3;         // ds:EBB3, the list's cursor (0x213E1 / 0x15FD1); a row press writes the books' quality only (259E6.c 78-83)
 uint8 u6_tgt[4];       // ds:EBAD..EBB0: <<, <, >, >> (FF: none)
 sint8 u6_page_circle;  // the drawn page's circle (-1: none)
 sint16 u6_row_spell;   // a clicked row's spell for the cast it starts (-1: none)
 sint8 u6_list_focus = -1; // [U6 orig] 0x141E1 / 0x13D85: entry 0492, -1 once the selection route is uncertain
 bool u6_map_press = false; // [U6 orig] PB-4b-5c-5a: a physical press, 0492 kept (the raw key's u6_map_cast: not yet)
 bool u6_map_cast;      // [U6 orig] plan 109i-42 §190: a map press started the cast (0x15DC6 -> 0x15747, [bp-4] = 1)
 bool u6_row_keep = false; // W6-1a-2a: the row spell came from a returned key (no B6AF / B6B1 write)
 bool u6_kept = false;   // PB-4b-5c-5d-3d: the list left on screen, its read over
 Actor *caster;
 uint16 caster_reagents[8];

 uint8 level;
 uint8 spell_num;

 sint16 cur_spells[16];

 uint8 num_spells_per_page;

public:
 void u6_page_key(bool next, bool move); // [U6 orig] 0xA3 / 0xA4 (0x17299 / 0x17303) -> 0x17056
 void u6_circle_key(bool next);          // [U6 orig] plan 109 §513 W6-1b-5a: 0xA2 / 0xA5 (0x1720B / 0x1724F) -> 0x21833
 uint8 u6_page_ebb1() const { return u6_ebb1; }
 int u6_page_rows() const { return u6_ebaa; }          // plan 109 §513 W6-1a-2b-4c: EBAA
 int u6_page_circle_n() const { return u6_page_circle; }
 uint8 u6_page_tgt(int k) const { return u6_tgt[k & 3]; }
 uint8 u6_page_ebb3() const { return u6_ebb3; }
 bool u6_page_no_target(uint16 c) const; // plan 109 §513 4b-3o1: 0xA2..0xA5 would read a target FF
 // plan 109i-42 §263 (test only): the count the list shows for a spell (signed, as 0x216F9's %d)
 sint16 u6_shown_count(uint8 n, Actor *who = NULL); // who: whose reagents (0x21833: roster[04B3]); NULL: the caster's
 SpellView(Configuration *cfg);
 ~SpellView();

 virtual bool init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om);

 void set_spell_caster(Actor *actor, Obj *s_container, bool eventMode, Obj *second_container = NULL);
 // [U6 orig] plan 109i-42 §187: the keyboard Enter (0x16F8A / 0x16855): the spell found, or -1 ("nothing"); a clicked row's
 // spell taken once (-1: none)
 sint16 u6_enter(sint16 saved = -1); // saved: a typed match (0x168E2), else EB96's quality
 sint16 u6_take_row_spell() { sint16 s = u6_row_spell; u6_row_spell = -1; return s; }
 sint8 u6_list_dispatch_focus() const {
     if(u6_row_keep || (u6_map_cast && !u6_map_press) || u6_overdraw)
         return -1;
     if(u6_row_spell >= 0 || u6_map_press)
         return u6_list_focus; // [U6 orig] 0x15C80: a row keeps the focus, 0x15E37: a map press too (PB-4b-5c-5a)
     // [U6 orig] 0x16F8A: on 0xA1, focus 2 skips the inventory/stats Enter (16399.c 255-266).
     // [U6 orig] 0x16855: plain Enter from C also sets 0492 to 1.
     return u6_list_focus == 0 || u6_list_focus == 2 || u6_list_focus == 3 ? 1 : -1;
 }
 void u6_list_focus_hide() { u6_list_focus = 0; } // [U6 orig] PB-4b-5c-5c: 0x169EB: space / ESC at the map cursor, the list's read goes on
 bool u6_own_list_key(ActionKeyType k, SDL_Keycode sym); // PB-4b-5c-5c-2a
 bool u6_list_enter() const { return !u6_row_keep && !u6_map_cast && !u6_map_press && u6_row_spell < 0; } // (the list's Enter starts the cast)
 // [U6 orig] plan 109 §513 W6-1a-2a: 0x259E6's EBB6[B6B3] (local_6 = 0) for a key the list returned - the pick words kept
 void u6_set_row_spell(sint16 s, bool keep_pick) { u6_row_spell = s; u6_row_keep = keep_pick; }
 bool u6_take_row_keep() { bool k = u6_row_keep; u6_row_keep = false; return k; }
 uint8 u6_cell_spell(int cell) const { return u6_ebb6[cell & 7]; }
 void u6_ebbd_dec() { u6_ebb6[7]--; } // [U6 orig] plan 114c: 0x21827 with B6B3 -1 - ds:EBBD is EBB6[7]
 // [U6 orig] plan 109 §513 W6-1a-2b-4a: 0x1DF45 drawn over the list (0x95 / 0x96 in it): 1 whole, 2 the residue after a
 // 0x21833 page (its clearing x 0xB0..0x12F, y 0x0E..0x4F leaves the strip and the weights' row), 0 none
 uint8 u6_overdraw = 0;
 void u6_set_overdraw(uint8 s) { u6_overdraw = s; update_display = true; }
 bool u6_is_map_press() const { return u6_map_press; }
 bool u6_take_map_cast() { bool m = u6_map_cast; u6_map_cast = false; return m; }
 void u6_set_map_cast(bool m) { u6_map_cast = m; } // §220o: the icon Cast's raw key casts the cursor spell as a map press
 bool u6_look_key(const SDL_Keysym &key);
 bool u6_classic_view() { return u6_classic(); }
 // [U6 orig] PB-4b-5c-5d-3d: 04C0 stays 0xA1 after Enchant's read (0x2498C) until the Cast's end: drawn, no input
 void u6_set_kept(bool k) { u6_kept = k; }
 bool u6_is_kept() const { return u6_kept; }
 bool u6_event_read() const { return event_mode && !u6_kept; }
 sint16 get_selected_spell() { if(spell_container) { return spell_container->quality; } else return -1; }
 void Display(bool full_redraw);
 void PlaceOnScreen(Screen *s, GUI_DragManager *dm, int x, int y);
 void close_look();
 GUI_status KeyDown(SDL_Keysym key);
 GUI_status MouseDown(int x, int y, int button);

 GUI_status MouseUp(int x, int y, int button) { return GUI_YUM; }
 GUI_status MouseMotion(int x, int y, Uint8 state) { return GUI_YUM; }
 GUI_status MouseEnter(Uint8 state) { return GUI_YUM; }
 GUI_status MouseLeave(Uint8 state) { return GUI_YUM; }
 GUI_status MouseClick(int x, int y, int button) { return GUI_YUM; }
 GUI_status MouseDouble(int x, int y, int button) { return GUI_YUM; }
 GUI_status MouseDelayed(int x, int y, int button) { return GUI_YUM; }
 GUI_status MouseHeld(int x, int y, int button) { return GUI_YUM; }
 GUI_status MouseWheel(sint32 x, sint32 y);

 // plan 109i-42 §186 (U6_SELFTEST only): the circles' lists "c:a,b|..." (the level restored), the level, the view's
 // selected spell; a cursor move (0 up, 1 down, 2 left, 3 right); the view's DO_ACTION_KEY branch (GUI_PASS: Cast)
 std::string u6_selftest_state();
 void u6_selftest_move(int dir);
 GUI_status u6_selftest_action();
 // plan 109i-42 §187: the page as drawn "label L rows a,b arrow R left V right V" (+ the original's page state when kept);
 // a row clicked; a page button (0 left, 1 right); a wheel step
 virtual std::string u6_selftest_page();
 void u6_selftest_click(int row);
 void u6_selftest_button(int right);
 GUI_status u6_selftest_cancel() { return cancel_spell(); }           // §189: the production cancellation
 uint8 u6_press_panel(sint16 x, sint16 y, bool look = false); // 0x15C2B at the 320 x 200 pixel
 void u6_look_result(uint8 code, int rec);
 void u6_selftest_mouse(int x, int y, int button) { MouseDown(area.x + x, area.y + y, button); }

 protected:

 void event_mode_select_spell();

 void add_command_icons(Screen *tmp_screen, void *view_manager);
 void hide_buttons();
 void show_buttons();
 void update_buttons();

 void move_left();
 void move_right();
 GUI_status move_up();
 GUI_status move_down();

 void set_prev_level();
 void set_cursor(sint16 spell); // [U6 orig] 0x15FD1: the cursor into both books
 virtual bool u6_classic(); // the original's page model (U6, this view; SpellViewGump keeps nuvie's)
 void u6_page_from_cursor(); // [U6 orig] 0x213E1's end: EBB1 from EBB3
 void u6_draw_page();        // [U6 orig] 0x21833: EBB6, EBAA, EBAD..EBB0
 uint8 u6_circle_start(uint8 circle);
 void u6_dir_key(int dir);   // [U6 orig] 0x16016: 0 up, 4 down, 6 left, 2 right
 sint8 u6_find(uint8 q);
 void u6_row_press(int row); // [U6 orig] 0x15C80
 void set_next_level();

 virtual uint8 fill_cur_spell_list();
 sint8 get_selected_index();

 void display_level_text();
 void draw_label(const char *english, uint16 x, uint16 y); // plan 137
 void display_spell_list_text();
 void display_spell_text(Spell *spell, uint16 line_num, uint8 selected_spell);
 void show_spell_description();
 GUI_status cancel_spell();
 uint16 get_available_spell_count(Spell *s);

 GUI_status callback(uint16 msg, GUI_CallBack *caller, void *data);
};

#endif /* __SpellView_h__ */

