#ifndef __ViewManager_h__
#define __ViewManager_h__

#include "U6DrvBlock.h"

/*
 *  ViewManager.h
 *  Nuvie
 *
 *  Created by Eric Fry on Tue May 20 2003.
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

#include <list>
#include <map>
#include <string>
#include <cstring>

class Configuration;
class GUI;
class TileManager;
class ObjManager;
class Portrait;
class Party;
class Player;
class Font;
class Actor;
class Obj;
class MapCoord;

class View;
class PartyView;
class PortraitView;
class InventoryView;
class ActorView;
class SpellView;
class ContainerViewGump;
class DollViewGump;
class DraggableView;
class SunMoonRibbon;
class MDSkyStripWidget;

using std::list;

typedef enum { CURSOR_HEAD, CURSOR_NECK, CURSOR_CHEST, CURSOR_RIGHT_HAND, CURSOR_LEFT_HAND, CURSOR_RIGHT_RING, CURSOR_LEFT_RING, CURSOR_FEET,
               CURSOR_LEFT, CURSOR_RIGHT, CURSOR_COMBAT, CURSOR_CHECK, CURSOR_HEART, CURSOR_PARTY, CURSOR_INVENTORY } gumpCursorPos;

class DollWidget;

class ViewManager
{
 protected:
 int u6_033a;
 int u6_e70d;
 uint8 u6_e6f6; // plan 109 §513 C1a: ds:E6F6, the grid count cache (0x1DA30 / 0x1D998)
 uint16 u6_e6f4, u6_e6f7; // plan 109 §513 C1b: ds:E6F4 (readied weight bytes) / E6F7 (the rest, with contents)
 int u6_slot[8];          // plan 109 §513 C2a: ds:E6E4[0..7], record numbers (0 empty, 1 the marked other hand); only with the shadow
 uint8 u6_e6f9_hi[7];     // plan 109 §513 W6-1b-2b-2b: ds:E702..E708 = the byte E6F9 + N for N 9..0xF (zeroed at start only: the
                          // original load does not restore them, 14A6A.c 30-40)
 uint16 u6_e70f[12];      // plan 109 §513 2b: ds:E70F..E726, 0x1DF45's grid cells (records; 0 empty) - the byte E6F9 + N for N 0x16..0x2D
                          // (0x1E272 0x1E27E clears them, 0x1DF45 0x1E0EA / 0x1E105 writes them; BSS 0 at start)
 bool u6_e70f_ok, u6_slot_ok; // plan 109 §513 PB-4b-4b-2: the cells as the last whole u6_e70f_capture wrote them (a clear / a stop: unknown until the
                             // next capture); the slots known (a whole clearing fill; a fill without the clear keeps the earlier state)
 int u6_e70f_root, u6_e70f_skip; // plan 109 §513 PB-4b-4b-2: the E709 / 07CE that capture used
 uint16 u6_e7a1;          // plan 109 §513 2b C3a: ds:E7A1, the conversation's script base (BSS 0, no explicit writer; N 0xA8 / 0xA9)
 uint8 u6_e727;           // plan 109 §513 2b C3a: ds:E727 (N 0x2E) - no dedicated reference: only the indexed E6F9 + 04B3 accesses
 uint8 u6_e7a3[4];        // plan 109 §513 2b C3a: ds:E7A3..E7A6 (N 0xAA..0xAD) - the same (no dedicated reference)
 uint8 u6_svar[1000];     // plan 109 §513 2b C3a-2: ds:E7AD..EB94, the string variables $0..$9 (100 bytes each; N 0xB4..0x49B)
 uint8 u6_ebb4;           // plan 109 §513 2b C3b: ds:EBB4, the Seance flag (0x24DA2 1 / 0x24DC5 0; N 0x4BB)
 uint8 u6_e79c;           // plan 109 §513 2b C3c: ds:E79C, the keyword-block flag (1 at 0x20A5B, 0 at 0x21001; N 0xA3)
 uint8 u6_e732[50];       // plan 109 §513 2b C3c: ds:E732..E763, the input line (F7 / F9 / FB lines, FC / FA / F8 keys; N 0x39..0x6A)
 bool u6_b773;            // plan 109 §513 2b C3c: ds:B773 ($Z) points at E732 (0x21039 has run once)
 uint16 u6_e79d, u6_e79f; // plan 109 §513 2b C3b-2: ds:E79D (the "look" rerun offset, 0x20D63 / 0x2105E; N 0xA4 / 0xA5), ds:E79F (0x20D5F, no reader; N 0xA6 / 0xA7)
 uint8 u6_e6f9[9];        // plan 109 §513 C2a: ds:E6F9[roster slot] (two-handed), [8] = ds:E701 (a root outside the roster)
 uint8 u6_e70b;           // plan 109 §513 C2a: ds:E70B (two-handed, E70D's actor)
 bool u6_ecc4_latent;
 const char *u6_latent_what = "scroll"; // (R2b-2b3b-1b-3b: the trace's caller name)     // plan 109 §513 R2b-2b3b-1a: ds:ECC4 lo = 0 left by the refresh (N 0x5CB, no glyph cell) - kept for the ViewManager's life

 Configuration *config;
 int game_type;
 GUI *gui;
 Font *font;
 TileManager *tile_manager;
 ObjManager *obj_manager;
 Party *party;
 Portrait *portrait;

 ActorView *actor_view;
 InventoryView *inventory_view;
 PortraitView *portrait_view;
 PartyView *party_view;
 SpellView *spell_view;

 View *current_view;

 std::list<DraggableView *> container_gumps;
 std::list<DraggableView *> doll_gumps;
 std::list<DraggableView *> gumps;
 std::map<DraggableView *, unsigned long long> u6_prompt_owners;
 unsigned long long u6_prompt_serial, u6_view_version;

 uint8 doll_next_party_member;

 SunMoonRibbon *ribbon;
 MDSkyStripWidget *mdSkyWidget;

 std::string DollDataDirString;

 public:
 bool u6_text_pair_frozen() const { return u6_ecc4_latent; } // plan 109 §513 R2b-2b3b-1a: the char draw's colours stay 0x48 / 0x31

 ViewManager(Configuration *cfg);
 virtual ~ViewManager();

 bool init(GUI *g, Font *f, Party *p, Player *player, TileManager *tm, ObjManager *om, Portrait *por);
 void reload();

 void update();

 void set_portrait_mode(Actor *actor, const char *name);
 void set_inventory_mode();
 void set_party_mode();
 void set_actor_mode(bool u6_shared_cell = false);
 void set_spell_mode(Actor *caster, Obj *spell_container, bool eventMode=false, Obj *second_container=NULL);

 void close_spell_mode();

 View *get_current_view() { return(current_view); }
 // [U6 orig] plan 109i-39b2: the status panel's last printed number (ds:049D) - 0x13A67 / the commands' 0x1E272
 void u6_panel_raw(bool command); // plan 113s S3c-2c
 void u6_status_number(bool command, bool doll = true); // (doll false: 0x13A67's 0x16125(1) alone - no 0x1DB44, the snapshot kept)
 // [U6 orig] plan 109 §513 2b-1: ds:033A (redraw the status panel) and its consumer 0x13A67
 void u6_set_033a() { if(game_type == NUVIE_GAME_U6) { u6_033a = 1; U6DrvBlock::panel_due(true, true); } } // (plan 115a: the original draws it before the next wait)
 void u6_clear_033a() { u6_033a = 0; } // plan 109 §513 W6-1b-1b-i: 0x13AE0 after a nested 0x2F969 returns
 void u6_over_prepare(View *v); // plan 109 §513 W6-1b-1b-i / 2a': 0x13A67 inside the Look wait - v's panel state, as u6_panel_refresh / set_current_view
 // [U6 orig] plan 109 §513 W6-1b-1b-i: ds:04C0 apart from the drawn panel - 0x2F969's end restores 04C0 and leaves the
 // pixels until the next 033A (0x13A67 then draws 04C0's panel); NULL: the shown view is 04C0
 View *u6_logical = NULL;
 // [U6 orig] plan 109 §513 W6-1a-2a: 0x259E6's EBAB (04C0 before the Cast list), restored after the choice (259E6.c 82-84)
 // and after the spell (108-112); u6_cast_list: the open list is the Cast's (not an event list / the spellbook's Look)
 View *u6_cast_ebab = NULL;
 bool u6_cast_list = false;
 bool u6_ebab_later = false; // "nothing" (259E6.c 114-118): 033A + 1 without its own 0x13A67 - the next read's
 void u6_restore_ebab();
 View *u6_look_prev = NULL; // 04C0 at the latest 0x2F969's start (its wait frame keeps it)
 View *u6_logical_view() { return u6_logical ? u6_logical : current_view; }
 void u6_set_logical(View *v) { u6_logical = (v == current_view) ? NULL : v; }
 int u6_033a_pending() const { return u6_033a; } // (test only: plan 109 §513 2b-4a)
 void u6_033a_if_shown(Actor *holder);
 void u6_033a_if_status(); // plan 122: 033A + 1 while ds:04C0 is 0x91 / 0x90
 void u6_view_state_sync();
 // [U6 orig] plan 109 §513 C1a: ds:E6F6 - set only where the original counts (0x1DA30 / 0x1D998), from that root
 void u6_cache_count(Actor *a, Obj *c = NULL);
 void u6_cache_count_member(); // roster[04B3]: the inventory view's member
 void u6_cache_count_selected(); // roster[2C54]: the selected actor
 void u6_cache_count_shown();    // E709: the inventory's shown root
 uint8 u6_cache_e6f6() const { return u6_e6f6; }
 uint16 u6_cache_e6f4() const { return u6_e6f4; }
 uint16 u6_cache_e6f7() const { return u6_e6f7; }
 uint16 u6_cache_load() const { return (uint16)(u6_e6f4 + u6_e6f7); } // E6F4 + E6F7 (a word)
 bool u6_cache_classic() const; // classic U6: the readers use the cache
 void u6_cache_fill(Actor *a, Obj *c, bool clear); // plan 109 §513 C2a: 0x1DA30's slots over a root (clear: 0x1E272 with an actor root)
 void u6_cache_fill_shown();                       // 0x1E272(E709)
 void u6_cache_fill_member();                      // 0x1E272(roster[04B3])
 int u6_cache_slot(int k) const { return (k >= 0 && k < 8) ? u6_slot[k] : 0; }
 bool u6_cache_slots_known() const { return u6_slot_ok && u6_slots_live(); } // plan 109 §513 PB-4b-4b-2: E6E4 as the model last filled it
 int u6_cache_cell(int k) const; // plan 109 §513 PB-4b-4b-2: E70F[k] when captured for the shown E709 / 07CE with the shadow on, else -1
 void selftest_cache_unknown() { u6_e70f_ok = u6_slot_ok = false; } // (test only: PB-4b-4b-2 - the caches unknown)
 void u6_cache_set_slot(int k, int r) { if(k >= 0 && k < 8) u6_slot[k] = r; }
 void u6_cache_set_flag_member(); // Ready's class 8: E6F9[04B3] = 1 (1E69B.c 36)
 bool u6_look_fill(Actor *actor);
 bool u6_two_hand_flag() const;
 void u6_doll_snapshot(DollWidget *dw, bool flag);
 int u6_doll_cut(uint8 location); // plan 112j: the slot's number when its record is outside the main list, else -1
 Obj *u6_doll_pick(Actor *a, uint8 location); // plan 109 §513 C2b-2: 0x1E55E's B6B3 = E6E4[slot] (0 / 1: none) // plan 109 §513 C2b-1: the cache 0x1DB44 draws (reset without the shadow)
 bool u6_look_flag;
 uint16 u6_window;         // plan 109 §513 C3-1b: the current text window ds:04DF (0xB6D0 in play; 0xB6BE after a refused raw page turn)
 // plan 109 §513 C3-1b stages 2 / 3a: the window 0xB6BE (x 0x16, y 1, 17 x 12 cells, [8] 0x01) as 0x1753A writes it - the cells
 // a diverted text left on the panel, the cursor ([4] col / [5] row) and the shared line buffer (ds:B651, 057A / 057B / 057C)
 struct U6PanelText {
   // 17 columns of the window plus the 18th: 0x15592 draws at column 17 (screen column 0x16 + 17 = 39) before it wraps
   uint8 ch[12][18]; bool garg[12][18];
   uint16 look[12][18]; // plan 115a: the look a cell was printed with (U6DrvBlock::look; 0 the plain one)
   uint8 cc[12][18]; uint8 bcol[40]; uint8 fg; // plan 109 §513 W4: the colour per cell / per buffered char (ds:B67A) and [6]
   int col, row;
   uint8 buf[40]; bool bgarg[40]; int len057a, start057b; bool word057c;
   bool cap_next, garg_mode;
   U6PanelText() { clear_cells(); col = row = 0; len057a = start057b = 0; word057c = false; cap_next = garg_mode = false; fg = 0x48;
                   for(int i = 0; i < 40; i++) bcol[i] = 0x48; }
   void clear_cells() { for(int r = 0; r < 12; r++) for(int c = 0; c < 18; c++) { ch[r][c] = 0; garg[r][c] = false; cc[r][c] = 0x48; look[r][c] = 0; } }
   void draw_buf(int from, int to) { for(int i = from; i < to && i < 17; i++) if(i >= 0) { ch[row][i] = buf[i]; garg[row][i] = bgarg[i]; cc[row][i] = bcol[i]; look[row][i] = U6DrvBlock::printed(bcol[i]); } }
   void put(int c);                 // 0x1753A with [8] 0x01 (a negative c: the flush)
   void cursor(int r, int c) { put(-1); col = c; row = r; put(-1); } // 0x174CF (no clamp needed for the seeds)
 } u6_ptext;
 // [U6 orig] plan 109 §513 W6-1a-2b-4c: 0x21833 over a switched panel (the Cast list hidden) - its clearing (x 0xB0..0x12F,
 // y 0x0E..0x4F), the page's text (B6BE cells) and the two arrow tiles, drawn after u6_ptext's cells; off at a panel redraw
 U6PanelText u6_spell_text;
 bool u6_spell_named[12] = { false };  // plan 137: the row holds a spell's own name (not one altered in memory)
 bool u6_spell_over = false;
 int u6_panel_x = 176, u6_panel_y = 8; SDL_Rect u6_panel_area(); // plan 113q
 bool u6_spell_under_1df45 = false; // (a 0x1DF45 came after the page: its parts go over the page again)
 uint16 u6_spell_tiles[2] = { 0x19B, 0x19B };
 // [U6 orig] plan 109 §513 4b-3o2: the screen keeps the call order - 0x21833 calls no 0x16125, so the cursor drawn before it lies under the
 // page until the next 0x16125(1); a cell 0x16125(0) redrew lies over it (bits: 049A * 7 + 0499, 21 + 0499 the command row, 26 the icon)
 bool u6_spell_cursor_low = false;
 uint32 u6_spell_cells = 0;
 U6PanelText u6_ptext_under; // 4b-3o3: 0xB6BE's cells drawn before the page (u6_ptext keeps those after it)
 void u6_spell_over_off() { u6_spell_over = false; u6_spell_under_1df45 = false; u6_spell_cursor_low = false; u6_spell_cells = 0; u6_spell_text.clear_cells(); u6_ptext_under.clear_cells(); }
 void u6_page_cell(int c, int r); // (0x16125(0) at 0499 c / 049A r)
 bool u6_page_cursor_low() const { return u6_spell_over && u6_spell_cursor_low; }
 void u6_spell_page_over(class SpellView *sv, Actor *who = NULL);        // the flag 0x2F969's own doll draw reads (E70B / E6F9[its slot]), set by u6_look_fill    // plan 109 §513 C2a-3c-2: E70D ? E70B : E6F9[04B3] (16125.c 84-86, 1DB44 case 5)
 int selftest_e6f9_hi(int k) const { return (k >= 0 && k < 7) ? u6_e6f9_hi[k] : -1; } // (test only)
 int selftest_e70f(int k) const { return (k >= 0 && k < 12) ? u6_e70f[k] : -1; } // (test only)
 uint16 u6_e7a1_get() const { return u6_e7a1; } // plan 109 §513 2b C3a: ds:E7A1 (ConverseInterpret::u6_loc)
 uint8 *u6_svar_img() { return u6_svar; } // plan 109 §513 2b C3a-2: $k = the bytes from 100k (Converse::get_svar / set_svar)
 uint8 u6_ebb4_get() const { return u6_ebb4; } void u6_ebb4_set(uint8 v) { u6_ebb4 = v; } // plan 109 §513 2b C3b
 uint8 u6_e79c_get() const { return u6_e79c; } void u6_e79c_set(uint8 v) { u6_e79c = v; } // plan 109 §513 2b C3c
 bool u6_e732_str(std::string &out) const; // plan 109 §513 2b C3c: E732 as a C string (false: no NUL in its 50 bytes)
 const char *u6_e732_cstr() const { return memchr(u6_e732, 0, sizeof(u6_e732)) ? (const char *)u6_e732 : NULL; }
 void u6_e732_line(const std::string &s); void u6_e732_key(uint8 k);
 void u6_e732_edit(const uint8 *img, const bool *set, size_t len, bool escaped); // plan 109 §513 2b C3c: 0x1737A's in-place line // plan 109 §513 2b C3c: 0x1737A's line / a key read
 bool u6_b773_get() const { return u6_b773; } void u6_b773_set() { u6_b773 = true; }
 uint16 u6_e79d_get() const { return u6_e79d; } void u6_e79d_set(uint16 v) { u6_e79d = v; u6_e79f = (v & 0x8000) ? 0xFFFF : 0; } // plan 109 §513 2b C3b-2 (0x20D5E cdq)
 void selftest_set_e7a1(uint16 v) { u6_e7a1 = v; } // (test only: plan 109 §513 2b C3a)
 int u6_n_word_read(int n) const; // plan 109 §513 2b D1: EBE9 / EBF5 / EBF7's byte N (-1: not one)
 int u6_ebb2_byte() const; // plan 109 §513 2b EBB2 E5: ds:EBB2 (Script's g_u6_spell_result)
 int selftest_c3a_byte(int n) const { return n == 0x2E ? u6_e727 : n == 0xA8 ? (u6_e7a1 & 0xFF) : n == 0xA9 ? (u6_e7a1 >> 8) : (n >= 0xAA && n <= 0xAD) ? u6_e7a3[n - 0xAA] : (n >= 0xB4 && n <= 0x49B) ? u6_svar[n - 0xB4] : n == 0x4BB ? u6_ebb4 : n == 0x4B9 ? u6_ebb2_byte() : u6_n_word_read(n) >= 0 ? u6_n_word_read(n) : n == 0xA3 ? u6_e79c : (n >= 0x39 && n <= 0x6A) ? u6_e732[n - 0x39] : n == 0xA4 ? (u6_e79d & 0xFF) : n == 0xA5 ? (u6_e79d >> 8) : n == 0xA6 ? (u6_e79f & 0xFF) : n == 0xA7 ? (u6_e79f >> 8) : -1; } // (test only)
 int u6_e70f_byte(int i) const { return u6_e70f_ok ? (u6_e70f[i >> 1] >> (8 * (i & 1))) & 0xFF : -1; } // plan 114a
 void u6_e70f_clear(); // plan 109 §513 2b: 0x1E272 0x1E27E - the 12 cells = 0 (before its 0x1DA30 / 0x1DF45)
 void u6_e70f_capture(); // plan 109 §513 2b: 0x1DF45's grid loop 0x1DFB6-0x1E138 on the model (E709, 07CE)
 void u6_e70f_1e272(); // plan 109 §513 2b: a 0x1E272 whose redraw is not modelled - clear, 0x1DF45's 07CE correction, capture
 void u6_e70f_after_status(); // plan 109 §513 2b: after u6_status_number(true) - capture (inventory: corrected there), else u6_e70f_1e272
 View *u6_e70f_view; // plan 109 §513 2b: 04C0's view for 0x1DF45's party skip while nuvie shows the inventory (the talk 0xBE), else NULL
 int selftest_e70d() const { return u6_e70d; } int selftest_e70b() const { return u6_e70b; } int selftest_e6f9(int k) const { return u6_e6f9[k]; } // (test only)
 void selftest_set_e70d_e70b(int d, int b) { u6_e70d = d; u6_e70b = (uint8)b; } // (test only)
 void selftest_set_e6f9(int k, uint8 v) { if(k >= 0 && k <= 8) u6_e6f9[k] = v; } // (test only)
 void selftest_set_e70f(int k, uint16 v) { if(k >= 0 && k < 12) u6_e70f[k] = v; } // (test only: plan 109 §513 2b)
 void selftest_set_two_hand_flag(uint8 v); // (test only) E6F9[04B3] = v  // plan 109 §513 C2a-3c: 0x2F969's 04B3 / E70B / slot fill (true: 04B3 written)
 // plan 109 §513 C2a-3b: 0x1E644 + the caller's clear - the record's slot to 0 (not found: E6E4[-1] = 0, ds:E6E2); with
 // class 8 also E6F9[slot] = 0 and E6EE = 0
 void u6_cache_clear_record(int rec, bool two_handed, int flag_slot, bool oob_byte = false, int oob_n = -1); // oob_byte: Unready's ds:E6F9 + 04B3 (2b-2b); oob_n: the N kept (Move, R2b-2c-2)
 bool u6_slots_live() const; // the slots are kept (classic U6 with the shadow)
 bool u6_slot_names(int rec) const { for(int k = 0; u6_slots_live() && k < 8; k++) if(u6_slot[k] == rec) return true; return false; } // plan 112h D
 void u6_cache_set(uint8 n, uint16 e6f4, uint16 e6f7) { if(game_type == NUVIE_GAME_U6) { u6_e6f6 = n; u6_e6f4 = e6f4; u6_e6f7 = e6f7; } } // taken earlier (the well / cow: before the spill)
 void u6_panel_refresh();
 void u6_redraw_1df45(const char *what = "use"); // plan 109 §513 2b-3: a direct 0x1DF45 (the Use family, rest; R2b-2b3b-1b-3i: what - the latent trace)
 void u6_redraw_1df45_ungated(); // plan 109 §513 C3-2: a 0x1DF45 with no 04C0 0x92 test of its caller
 void u6_redraw_1df45_ungated_draw(); // (its drawing part; the wrapper adds the cells' capture)
 void u6_ptext_seed_full();   // plan 109 §513 C3-1b: 0x1E2B5 (+ 0x1D40C) - every cell repainted, the cursor after the combat mode
 void u6_ptext_seed_1df45();  // 0x1DF45 - its footprint repainted, the cursor after the I: number
 void u6_ptext_feed(const std::string &s, bool literal = false); // the text 0x1753A puts into 0xB6BE while it is current
 void u6_ptext_seed_stats();  // plan 109 §513 C3-1b stage 3b: 0x1D4DA - its last print, "%d%/%d" (level / exp) at (0xB, 10)
 void u6_ptext_seed_party();  // 0x1D25C - its last print, the last listed name "%s\n" at ((k - top) * 2 + 3, 3)
 void u6_ptext_seed_look(const char *name); // 0x2F969 - the name "%s\n" at (10, (17 - len) / 2)
 void u6_ptext_replay(int r, int c, const std::string &s);
 void u6_weight_cells(Actor *a, bool labels, U6PanelText &out); // plan 109 §513 W1: 0x1E2B5 / 0x1DF45's weight line in 0xB6BE
 void u6_stats_cells(Actor *a, const char *name, U6PanelText &before, U6PanelText &after); // plan 109 §513 W4: 0x1D4DA's text
 void u6_draw_cells(const U6PanelText &t, int row0, int row1, uint8 bg); // those cells, opaque, on the panel
 // plan 136 d: the names and words of the panels in the translation's language, over the English - the cells above stay English
 uint8 lang_ch[12][18];               // the English character of a cell drawn over (0: none), for the model that reads the screen
 void lang_clear() { memset(lang_ch, 0, sizeof(lang_ch)); }
 std::string lang_panel_text(const std::string &english, bool name); // (as it is when there is none)
 std::string lang_spell(const std::string &english); // plan 137: a spell's name (as it is when there is none)
 bool lang_draw(const std::string &english, bool name, int row, int col, int field, int width, int most); // at most `most' cells; field >= 0: in the middle of `width' cells from there
 bool lang_draw_text(const std::string &english, std::string text, int row, int col, int field, int width, int most);
 void lang_row(const U6PanelText &t, int r, bool window);
 void u6_refresh_hang(int n, int e70d, int k = -1, bool stack = false, int latent = 0); // (latent 1: a refresh, 2: a grid scroll, 3: a doll slot k left by the cursor)
 bool u6_latent_scroll_hang() { return u6_latent_1df45_hang(false, "scroll"); } // plan 109 §513 R2b-2b3b-1b-3a: a grid scroll (0x1E45A / 0x1E48E) in the latent state
 bool u6_latent_doll_hang(uint8 location, Obj *obj);
 void u6_latent_map_hang(uint16 x, uint16 y, uint8 z);
 void u6_latent_map_rain(uint8 z);
 void u6_latent_peer_hang();
 void u6_fill_panel_margin(uint16 x1); // plan 109 §513 N12 (N1): the panel draws' fill (0xA8,6)-(x1,0x67) with the panel colour (U6, orig style)
 void u6_latent_pickpocket(Actor *victim); // plan 109 §513 R2b-2b3b-1e: Pickpocket's 0x1E2B5 of the victim in the latent state - hangs at its first glyph cell // plan 109 §513 R2b-2b3b-1d: the peer view's first plot (0x397A4) in the latent state - never returns // plan 109 §513 R2b-2b3b-1c2: the map compose's ds:2C69 dots in the latent state - never returns // plan 109 §513 R2b-2b3b-1c: the map compose's clock (0x128E1) in the latent state - never returns // plan 109 §513 R2b-2b3b-1b-2b: 0x16125(0) leaving a doll slot whose record plots a glyph (0x15371) in the latent state; true: hung
 bool u6_latent_1df45_hang(bool correct, const char *what); // (R2b-2b3b-1b-3b: correct - 0x1E272's 0x1DF45: the one-row correction on the cached E6F6 first) // plan 109 §513 R2b-2b: 0x1E2B5's store ECBA / ECBB := 0 - the frame, then the hang (R2b-2b3a: k >= 0 - ECC4 lo := 0, the hang at cell k's plot; R2b-2b3b-1b-1: latent - a later refresh of root e70d)
 void u6_ptext_echo(int c);
 bool u6_ptext_input;          // plan 109 §513 C3-1b stage 3d: an input waits in 0xB6BE (0x154AE's cursor glyph at the cursor)
 uint8 u6_ptext_phase, u6_ptext_wait; // the glyph 5 + phase, advanced every MSGSCROLL_CURSOR_DELAY draws (as MsgScroll's ankh)
 void u6_ptext_poll();         // 0x154AE before a read: the cursor at / past the width -> 0x1753A(0)
 void u6_ptext_key();          // 0x154AE after a key: a space in the cursor cell
 void u6_ptext_wait_cell();    // plan 109 §513 4b-3o3: one 0x154AE iteration of a key read while 0xB6BE is the window (no glyph)
 void u6_ptext_glyph();        // 0x154AE's glyph, after everything else on the panel
 void u6_ptext_mode_fill();    // 0x1D40C's fill (0x67, 0x137, 0x60, 0x100): row 11, columns 10..16
 void u6_ptext_combat(Actor *a); // 0x1D40C: the combat mode's cells repainted and printed (the window kept)
 void u6_ptext_hp(Actor *a);   // 0x2C2E5: a listed member's HP "%3d\n" printed in 0xB6BE, then 0xB6D0   // plan 109 §513 C3-1b stage 3c: 0x15592 - an input char drawn at the cursor (8: back one, a space)
 bool u6_ptext_diverting() const { return game_type == NUVIE_GAME_U6 && u6_window == 0xB6BE; } // the cursor, the text, the flush - the panel's own cells kept out
 void u6_ptext_draw(const uint8 *low_cursor = NULL, uint16 px = 0, uint16 py = 0); // the cells drawn over the inventory panel (after its own paint); low_cursor: the cursor tile's pixels, under the page
 void u6_talk_inventory(Actor *npc, int arg); // plan 109 §513 2c-2: the talk opcode 0xBE (0x20834-0x20886)
 void u6_pickpocket_end(bool zero_guard); // plan 109 §513 PB-3: Pickpocket's end 0x2454D-0x24563 (E70D / E70B; 04B3 / 07CE / 033A)
 void u6_draw_1e2b5(int slot = -1); // plan 109 §513 2b-4b / 2c-2: 0x1E2B5 at once (Resurrect / Enchant: 2C54; talk 0xBE: a slot)
 // [U6 orig] plan 109 §513 2c-1: ds:E70D - an actor outside the party whose inventory 0x1E2B5 shows instead of the member
 // (Pickpocket's 0x2438E; cleared only by 0x2F969's end 0x2FC94 / the talk opcode 0x2083B)
 // (kept as the actor number, as ds:E70D: the original does not reset it on a load - ActorManager::load frees the actors)
 void u6_set_e70d(Actor *a);
 Actor *u6_e70d_actor() const;
 void u6_show_1e2b5_root(); // the 0x1E2B5 root: E70D's actor or the member
 // [U6 orig] plan 109 §513 W6-1b-2b-1: ds:04B3 past the roster - 0x1713C / 0x17154 store B6B3 (>= 0) with no bound. One
 // word in the original; here apart from the views' cur_party_member (which stays a valid member for nuvie's readers).
 // -1: none. Cleared by any set_party_member outside a carry (the calls that only copy 04B3 between views / restore it)
 sint16 u6_oob = -1;
 int u6_oob_carry = 0;
 // [U6 orig] plan 109 §513 W6-1b-2b-2a: the mouse struct ds:3416 (FUN_3af3_0000 / 009f): +0 left & 1, +1 right & 2, +2 x (CX >> 1),
 // +4 y - as the input wait's poll last saw them: SDL's state at the first loop frame, then each mouse event in its order (GUI::HandleEvent;
 // Game::update_once's discarded ones too)
 uint8 u6_mouse_btn = 0; sint16 u6_mouse_x = 0, u6_mouse_y = 0; bool u6_mouse_seen = false;
 void u6_mouse_note(uint8 btn, sint32 sx, sint32 sy);
 void u6_mouse_begin();
 bool u6_e6f9_n_modelled(int n, uint8 v) const; // plan 109 §513 W6-1b-2b-2b: the byte ds:E6F9 + N written with v
 void u6_e6f9_n_write(int n, uint8 v);
 int u6_e6f9_n_read(int n) const; // plan 113s: the byte ds:E6F9 + n, -1: not modelled
 int u6_e6f9_n_e709(int n, uint8 v) const;      // E709 after that write // seen false: SDL's current state (FUN_3af3_0000's reset + first poll), once
 struct U6OobCarry { ViewManager *v; U6OobCarry(ViewManager *x) : v(x) { if(v) v->u6_oob_carry++; } ~U6OobCarry() { if(v) v->u6_oob_carry--; } };
 void u6_oob_clear(const char *why);
 bool u6_oob_step(View *v);                     // 0x1715C past the roster: 04B3 - 1, 033A (into the roster: that member)
 bool u6_ds_byte(uint16 off, uint8 &v) const;   // the DS bytes 0x1D4DA / 0x1E2B5 read past the roster, from modelled tables
 // A = ds:3533 + n and the name at ds:3236 + 0xE n to its NUL; false (why) on a byte nuvie does not model
 bool u6_oob_panel(int n, Actor *&a, std::string &name, std::string &why) const;
 void u6_top_to_party();    // plan 109 §513 2c-1 stage 2: the top icon 0x171AF -> 0x171B7 (04C0 = 0x91, 04B3 = 0, 033A)   // plan 109 §513 2b-4b: 04C0 = 0x92 and 0x1E2B5(roster[2C54]) at once (Resurrect / Enchant)
 unsigned long long u6_current_view_version() const { return u6_view_version; }
 unsigned long long begin_u6_prompt() { return ++u6_prompt_serial; }
 void open_u6_prompt_views(Actor *actor, unsigned long long owner);
 void finish_u6_prompt_views(unsigned long long owner, bool close);
 unsigned selftest_gumps() const { return gumps.size(); }
 unsigned selftest_prompt_gumps() const { return u6_prompt_owners.size(); }
 ActorView *get_actor_view() { return(actor_view); }
 InventoryView *get_inventory_view() { return(inventory_view); }
 PortraitView *get_portrait_view() { return(portrait_view); }
 PartyView *get_party_view() { return(party_view); }
 bool u6_party_panel_shown(); // plan 113n: ds:04C0 0x91 and the party list (0x1D25C) is what the panel shows
 SpellView *get_spell_view() { return(spell_view); }
 MDSkyStripWidget *get_mdSkyWidget() { return mdSkyWidget; }

 void close_current_view();

 void open_doll_view(Actor *actor, unsigned long long owner=0);

 void open_container_view(Obj *obj) { open_container_view(NULL, obj); }
 void open_container_view(Actor *actor) { open_container_view(actor, NULL); }
 ContainerViewGump *selftest_container_view(Obj *obj) { return get_container_view(NULL, obj); } // plan 109i-42 section 198 self-test only

 void close_container_view(Actor *actor);

 void open_mapeditor_view();
 void open_portrait_gump(Actor *a);
 void open_sign_gump(const char *sign_text, uint16 length);
 void open_scroll_gump(const char *text, uint16 length, const std::string *lang_text = NULL);
 void close_gump(DraggableView *gump);
 void close_all_gumps();
 void u6_close_container_of(Obj *obj); // plan 112o
 bool gumps_are_active() { return !gumps.empty(); }

 bool set_current_view(View *view);
 void double_click_obj(Obj *obj, const MapCoord *use_square=NULL);
 unsigned int get_display_weight(float weight);
 static int u6_weight_display(uint16 w); // [U6 orig] 0x1DF06
 bool u6_weights(Actor *actor, int *equip, int *total, bool panel = false); // U6: the status view's two numbers (0x1E1FA / 0x1E245); panel: the classic panel's cache
 bool u6_weight_strings(Actor *actor, char *e, char *i, size_t n, bool panel = false); // U6: "E:%d/%ds" and "I:%d/%ds" as the inventory view draws them

// custom doll functions shared between DollWidget and DollViewGump
 std::string getDollDataDirString();
 SDL_Surface *loadAvatarDollImage(SDL_Surface *avatar_doll, bool orig = false);
 SDL_Surface *loadCustomActorDollImage(SDL_Surface *actor_doll, uint8 actor_num, bool orig = false);
 SDL_Surface *loadGenericDollImage(bool orig);

 protected:

 Actor *doll_view_get_next_party_member();
 DollViewGump *get_doll_view(Actor *actor);
 ContainerViewGump *get_container_view(Actor *actor, Obj *obj);
 void open_container_view(Actor *actor, Obj *obj, unsigned long long owner=0);
 void add_gump(DraggableView *gump);
 void add_view(View *view);
 void move_gump_to_top(DraggableView *gump);
};

#endif /* __ViewManager_h__ */

