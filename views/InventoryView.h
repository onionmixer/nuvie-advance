#ifndef __InventoryView_h__
#define __InventoryView_h__

/*
 *  InventoryView.h
 *  Nuvie
 *
 *  Created by Eric Fry on Tue May 13 2003.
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

#include "View.h"

class Configuration;
class TileManager;
class ObjManager;
class Screen;
class Actor;
class Font;
class Party;
class DollWidget;
class InventoryWidget;
class MapCoord;

class InventoryView : public View {

 DollWidget *doll_widget;
 InventoryWidget *inventory_widget;
 GUI_Button *combat_button;
 bool is_party_member;
 bool picking_pocket;
 Actor* outside_actor;
 bool u6_e70d_view; // plan 109 §513 2c-1: an outside actor shown as 0x1E2B5's E70D (no name; its weights)
 // plan 109 §513 W6-1b-2b-1: 0x1E2B5 with 04B3 past the roster - the root E709 (after the E6F9 + N write), the name and the
 // member icons only with E70D 0 before that write, the combat line of A = ds:3533 + N (0x1D40C; NULL: not drawn)
 bool u6_oob_view = false, u6_oob_icons = false;
 std::string u6_oob_name;
 Actor *u6_oob_combat = NULL;
 bool lock_actor;
 unsigned long long u6_content_version;

 enum invarea
 {
    INVAREA_LIST = 0, // cursor is over the inventory list (x,y)
    INVAREA_TOP,      // the actor or container icon
    INVAREA_DOLL,     // the readied-items list (0-7)
    INVAREA_COMMAND   // the command icons (0-4)
 };
 struct invcursor_pos_s
 {
    enum invarea area;
    uint8 x, y; // y is only used for inventory list
    uint32 px, py;
 } cursor_pos;
 Tile *cursor_tile;
 bool show_cursor;

 public:
 InventoryView(Configuration *cfg);
 ~InventoryView();

 bool init(Screen *tmp_screen, void *view_manager, uint16 x, uint16 y, Font *f, Party *p, TileManager *tm, ObjManager *om);
 bool set_party_member(uint8 party_member);
 bool set_actor(Actor *actor, bool pickpocket = false, bool u6_as_outsider = false); // (plan 109 §513 P1: a party-member Pickpocket target shown as E70D's)
 unsigned long long u6_actor_version() const { return u6_content_version; }
 void set_show_cursor(bool state);
 void u6_draw_hang_frame(); // plan 109 §513 R2b-2b: 0x1E2B5's frame drawn before its store hangs (E70D set)
 void u6_draw_ecc4_hang_frame(int k, bool stack); // plan 109 §513 R2b-2b3a: the frame up to cell k's plot (ECC4 lo = 0)
 void u6_draw_latent_hang_frame(int k, bool stack); // plan 109 §513 R2b-2b3b-1b-1: a later refresh (E70D 0) up to cell k's plot
 void u6_draw_scroll_hang_frame(int k, bool stack); // plan 109 §513 R2b-2b3b-1b-3a: a grid scroll's 0x1DF45 up to cell k's plot
 bool selftest_show_cursor() const { return show_cursor; } // plan 109i-42 §220b (test only)
 bool get_show_cursor() const { return show_cursor; }
 void moveCursorToSlot(uint8 slot_num);
 void moveCursorToInventory(uint8 inv_x = 0, uint8 inv_y = 0);
 void moveCursorRelative(sint8 new_x, sint8 new_y);
 void moveCursorToButton(uint8 button_num = 0);
 void moveCursorToTop();
 bool select_obj(Obj *obj, const MapCoord *use_square=NULL);
 void select_objAtCursor();
 Obj *get_objAtCursor();
 // plan 109 S14a: the cursor cell for 0x16125(0)'s B6B3 write - area 0 list (x, y), 1 the owner icon, 2 doll slot x
 // (nuvie location), 3 command icon x
 void u6_cursor_cell(int &area, int &x, int &y) const { area = cursor_pos.area; x = cursor_pos.x; y = cursor_pos.y; }
 void u6_cursor_move(sint8 dx, sint8 dy); // plan 109 S14c: 0x16399:292-340 (U6, classic)
 enum U6CursorStep { U6_MOVE, U6_IGNORE, U6_PAGE_UP, U6_PAGE_DOWN };
 U6CursorStep u6_cursor_step(int &x, int &y, int dx, int dy) const;
 sint8 u6_top_col = -1; // S14c: ds:0499 kept on the owner icon (a doll column too: NE from (2,0)); -1 = cursor_pos.x + 3
 void u6_cursor_0499(int &c, int &r) const;   // plan 109 §513 W6-1a-2b-3b-2: the cursor as 0499 / 049A
 void u6_cursor_set_0499(int c, int r);       // W6-1a-2b-3b-2: put on 0499 / 049A (no erase)
 InventoryWidget *get_inventory_widget(){return(inventory_widget);};
 DollWidget *get_doll_widget(){return(doll_widget);};
 void u6_draw_1df45_parts(); // plan 109 §513 C3-2: 0x1DF45's own drawing (1DF45.c 13-95), over whatever the panel shows // the U6_SELFTEST right press helper (plan 46)

 void Display(bool full_redraw);
 void PlaceOnScreen(Screen *s, GUI_DragManager *dm, int x, int y);
 GUI_status KeyDown(SDL_Keysym key);
 void simulate_CB_callback();
 bool is_picking_pocket() { return picking_pocket; }
 void u6_pp_view_restore() { picking_pocket = true; u6_e70d_view = false; } // plan 109 §513 PB-4b-2a: the prompt's display flags (EBB5 1) after a 0x13A67 refresh
 void u6_show_e70d(Actor *a); // plan 109 §513 2c-1: 0x1E2B5's E70D - that actor, a party member or not, without name / arrows
 bool u6_e70d_shown() const { return u6_e70d_view; }
 void u6_show_oob(Actor *root, bool icons, const std::string &name, Actor *combat); // plan 109 §513 W6-1b-2b-1
 void u6_display_oob_text();
 void u6_oob_restore_icon(bool need_shown = true);
 bool u6_oob_shown() const { return u6_oob_view; }
 Actor *u6_oob_root(); // (E709 of the out-of-roster panel: the widget's root, which 0x1E272 calls move)
 bool u6_oob_icons_shown() const { return u6_oob_icons; } // (test only)
 void u6_oob_combat_icon(); // [U6 orig] plan 109 §513 2b: 0x159A4 with 04B3 past the roster
 void lock_to_actor(bool value) { lock_actor = value; }
 bool u6_showing_member() const { return is_party_member; } // (plan 109 §513 W6-1b-3a: not an outside actor of nuvie's own)
 bool selftest_locked() const { return lock_actor; } // (test only: plan 109 §513 C2a-2's Ready driver)

 protected:

 void display_name();
 void add_command_icons(Screen *tmp_screen, void *view_manager);
 void display_inventory_weights();
 void display_combat_mode();
 void update_cursor();
 public:
 void selftest_update_cursor() { update_cursor(); } // plan 109 §513 2b-2 (test only): the pixels of the cursor's cell, no erase
 protected:
 void hide_buttons();
 void show_buttons();
 GUI_status MouseDown(int x, int y, int button);
 GUI_status MouseWheel(sint32 x, sint32 y);
 GUI_status callback(uint16 msg, GUI_CallBack *caller, void *data);
};

#endif /* __InventoryView_h__ */

