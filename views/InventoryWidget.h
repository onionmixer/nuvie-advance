#ifndef __InventoryWidget_h__
#define __InventoryWidget_h__

/*
 *  InventoryWidget.h
 *  Nuvie
 *
 *  Created by Eric Fry on Mon Sep 01 2003.
 *  Copyright (c) 2003 The Nuvie Team. All rights reserved.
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

#include <vector>
#include "GUI_widget.h"
#include "ObjManager.h"
#include "InventoryMessage.h"

class Configuration;
class TileManager;
class Actor;
class Font;

class InventoryWidget : public GUI_Widget {

protected:
 Configuration *config;

 int game_type;

 TileManager *tile_manager;
 ObjManager *obj_manager;
 Font *font;

 Actor *actor;
 Obj *container_obj;

 Obj *selected_obj, *target_obj, *ready_obj;
 Obj *target_cont;
 bool target_up; // the drop hit the icon that leads up (target_cont = the shown container's parent)
 uint16 row_offset;
 uint8 icon_x;
 uint32 icon_right_press; // GUI right press id of the last right press on the top icon (plan 46)
 uint8 bg_color;
 uint8 objlist_offset_x, objlist_offset_y;
 uint8 obj_font_color;
 
 const Tile *empty_tile;

 public:
 void u6_grid_trace_mark(int cell, Obj *o, uint16 win = 0xB6D0) { if(cell >= 0 && cell < 12) { u6_grid_trace[cell] = o; u6_grid_trace_win[cell] = win; } }
 void u6_set_row(uint16 r) { row_offset = r; } // plan 109 §513 C3-1b: 0x1E45A / 0x1E48E's 07CE (= 4 x row)
 void u6_draw_1df45_parts(uint8 bg); // plan 109 §513 C3-2: the icon, the arrows (cleared), the cells
 void u6_raw_cells() const; // plan 113s S3c-2c
 static int u6_first_glyph_cell(Actor *a, bool *stack); // plan 109 §513 R2b-2b3a: the first page cell reaching 0x15250's entry-9 plot (-1: none)
 static int u6_first_glyph_cell_list(U6LList *inv, int skip, bool *stack);
 static bool u6_obj_glyph(Obj *obj, uint16 window, bool *stack); // (R2b-2b3b-1b-2b: 0x15371 over obj plots a glyph bit) // (R2b-2b3b-1b-3a: the shown list, skip listed objects first)
 int u6_first_glyph_cell_shown(bool *stack, int row = -1) const; // (R2b-2b3b-1b-3a: the grid's own list - container or actor - from row (-1: row_offset) * 4)
 void u6_draw_1df45_hang(int k, bool stack); // plan 109 §513 R2b-2b3a: 0x1DF45's icon and cells 0..k-1, cell k's 0x19B (a stack class)
 // [U6 orig] plan 114c: Move ends with 033A 0, so a thing it took out of the shown list (B6B3 changed in its direction read) stays drawn
 // until the next 0x1DF45
 void u6_keep_drawn();
 void u6_drop_drawn() { u6_drawn.clear(); }
 std::vector<Obj> u6_drawn; // (12 cells, obj_n 0: empty)
 int u6_cell_limit = -1; // (R2b-2b3a: display_inventory_list stops at this cell; -1 none)
 void u6_grid_trace_clear() { for(int i = 0; i < 12; i++) u6_grid_trace[i] = NULL; }
 void selftest_mouse_down_arrow(); // plan 109 §513 C1a (test only): a left click on the down arrow
 void selftest_mouse_top() { int x = area.x + icon_x + 8, y = area.y + 8; MouseDown(x, y, 1); MouseUp(x, y, 1); } // plan 109 §513 (test only): a left click on the top icon
 InventoryWidget(Configuration *cfg, GUI_CallBack *callback = NULL);
 ~InventoryWidget();

 bool init(Actor *a, uint16 x, uint16 y, TileManager *tm, ObjManager *om, Font *f);
 void set_actor(Actor *a);
 void u6_set_root(Actor *a, Obj *c); // plan 109 §513 W6-1b-3a: E709 = c (or a) at once - one 0x1DA30 for that root
 Actor *get_actor() { return(actor); }
 Obj *get_container() { return(container_obj); }
 void set_container(Obj *obj); // §220m: also notes the shown inventory root
 void u6_forget_container(Obj *obj, Obj *made = NULL) { if(obj && container_obj == obj) { container_obj = made; row_offset = 0; Redraw(); } } // plan 112o: its object goes (made: what its record is now); no recount (set_container's 0x1DA30)
 bool u6_in_grid(int x, int y) const; // §220n: inside the 4 x 3 slots (widget-local)
 Obj *get_prev_container();
 void set_prev_container();
 bool is_showing_container() { return (container_obj != NULL ? true : false); }
 void Display(bool full_redraw);

 virtual GUI_status MouseDown(int x, int y, int button);
 virtual GUI_status MouseUp(int x,int y,int button);
 virtual GUI_status MouseMotion(int x,int y,Uint8 state);
 GUI_status MouseDouble(int x, int y, int button);
 GUI_status MouseClick(int x,int y,int button);
 GUI_status MouseDelayed(int x, int y, int button);
 GUI_status MouseWheel(sint32 x, sint32 y);
 void drag_drop_success(int x, int y, int message, void *data);
 void drag_drop_failed(int x, int y, int message, void *data);

 bool drag_accept_drop(int x, int y, int message, void *data);
 void drag_perform_drop(int x, int y, int message, void *data);

 void drag_draw(int x, int y, int message, void* data);

 uint8 get_num_rows() { return game_type == NUVIE_GAME_U6 ? 3 : 4; }

 protected:

 GUI_CallBack *callback_object; // object-selected callback

 inline uint16 get_list_position(int x, int y);
 void display_inventory_container();
 void display_inventory_list();
 inline void display_qty_string(uint16 x, uint16 y, uint16 qty);
 void u6_draw_cell(uint16 cx, uint16 cy, Obj *obj, const Tile *tile, int cell = -1);   // plan 109 §513
 Obj *u6_grid_trace[12]; // plan 109 §513 C3: the cells 0x16125(0) left - redrawn by 0x15371 in the current window
 uint16 u6_grid_trace_win[12]; // (C3-1b: that window, ds:04DF at the restore)
 inline void display_special_char(uint16 x, uint16 y, uint8 quality);
 void display_arrows();

 bool drag_set_target_obj(int x, int y);
 void try_click();

 public:
 bool up_arrow();
 bool down_arrow();
 Obj *get_obj_at_location(int x, int y);
 // plan 109i-42 section 198 self-test only: the object in grid cell k (0..11, the first page)
 Obj *selftest_grid_obj(int k) { return get_obj_at_location(objlist_offset_x + (k % 4) * 16, objlist_offset_y + (k / 4) * 16); }
 void selftest_set_row(int r) { row_offset = r; } // the page scrolled down by r rows
 void selftest_cell_xy(int k, uint16 &x, uint16 &y) { x = area.x + objlist_offset_x + (k % 4) * 16; y = area.y + objlist_offset_y + (k / 4) * 16; } // plan 109 §513
 uint16 u6_row_offset() const { return row_offset; } // plan 109 S14c: ds:07CE = 4 * this
 uint32 u6_shown_count();
 static uint8 u6_count_listed(Actor *a, Obj *c); // plan 109 §513 C1a: 0x1DA30 / 0x1D998's E6F6 over a root (uint8)
 void u6_cache_shown();                          // plan 109 §513 C1a: recount E6F6 over the shown root (E709)
 void u6_1df45_correct(); // plan 109 §513 2b-1: 0x1DF45's one-row correction (1DF45.c:24)
 void u6_enter_container(Obj *obj); // plan 109 §513 2b-2: 0x171E1 -> 0x171E4 (07CE = 0, 0x1E272)
 void u6_leave_container();         // plan 109 §513 2b-2: 0x171D9 -> 0x171E4 // plan 109 S14c: ds:E6F6 - the listed objects (grid_skip's filter)
 std::vector<uint16> *selftest_qty_sink; // plan 109i-42 section 205: test only, the counts drawn while set
 int selftest_arrows = 0; // plan 109 §513 the row (test only): display_arrows' last drawing - 1 top, 2 bottom


};

#endif /* __InventoryWidget_h__ */

